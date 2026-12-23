/*
  Accel Kitchen Cosmic Detector - v2.1 board shaping probe (ESP32-S3-Nano)
  - https://accel-kitchen.com/
  - info@accel-kitchen.com

  ============================================================================
  これは何のためのスケッチか
  ============================================================================
  v2.1 基板の A0 に出ている「整形パルス」を実測するための診断専用ファーム。計数はしない。
  wave_plotter.html から使う（行の形式は v2 のプローブと同じ）。

  v2 との違い:
    v2 の A0 はピークホールドの出力で、測る対象はホールドの整定・ドループ・リセット復帰だった。
    v2.1 ではピークホールドを撤去し、U2B を 2 極の整形段（τ 47 µs ×2、パルスに ×101、直流 ×1）
    にした。A0 の波形は

        v(t) ≈ Vpk · (t/τ) · e^(1 − t/τ)    ピークはトリガの約 46 µs 後、1 % まで約 290 µs、
                                            その後 −2.4 % のアンダーシュートが 4.7 ms で戻る

    になるはずなので、それを確かめる（review.html 14 章の 1・3・4・11）。

      U2A LT1807(アンプ) -+-> U5 LTC6752 (コンパレータ) -> D8 (Trigger)   しきい値 = MCP4728 ch A
                          |
                          +-> U2B 整形段 -> A0                            持ち上げ = MCP4728 ch C

  測れるもの:
    - 整形パルスの形とピーク時刻（SET_TRIG:COMP。t=0 はコンパレータの立ち上がり）
      #WFSTAT の peak_us（直近）・peak_mean_us（平均）に出る
    - ベースラインの分布（NOISE[:<ms>]）。静止値・rms・下側が ADC の 0 に当たっていないか（AN-08・AN-11）
    - ADC の DMA で取った最大値のばらつき（波形を PC に取り込んで計算する。14 章の 4）

  ============================================================================
  ビルド設定
  ============================================================================
    ESP32 Arduino Core 3.x 必須（esp_adc/adc_continuous.h と gptimer を使うため）。
    ボード : Arduino Nano ESP32 + Tools -> Pin Numbering -> By GPIO number (legacy)
             または ESP32S3 Dev Module + USB CDC On Boot = Enabled

  必要ライブラリ:
    1. Adafruit SSD1306
    2. Adafruit GFX Library
*/

#include <Arduino.h>

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || (ESP_ARDUINO_VERSION_MAJOR < 3)
#error "ESP32 Arduino Core 3.x が必要（esp_adc/adc_continuous.h と esp_cpu.h）。"
#endif

#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
#error "Tools -> Pin Numbering -> By GPIO number (legacy) を選んでください（review.html FW-04）。"
#endif

#include <Adafruit_SSD1306.h>
#include <Adafruit_GFX.h>
#include <Wire.h>
#include <math.h>
#include <stdarg.h>
#include "esp_adc/adc_continuous.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_cpu.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "esp32-hal-periman.h"  // ADC1 の所有権を oneshot から DMA へ渡すため

// ==========================================
//   型（Arduino の自動プロトタイプより前に置く）
// ==========================================
struct A0Stats {
  uint32_t n = 0;
  float meanMv = NAN, rmsMv = NAN, trimMv = NAN;
  int p2 = 0, p50 = 0, p98 = 0, minv = 0, maxv = 0;
  uint32_t zeros = 0;
};

// ==========================================
//   ピン割り当て（v2.1 基板、GPIO 番号）
// ==========================================
static constexpr int SIG_IN_PIN     = 1;   // A0  ANA_OUT（整形出力）  ADC1_CH0
static constexpr int TRIGGER_IN_PIN = 17;  // D8  コンパレータ出力
static constexpr int LED_PIN        = 6;   // D3
static constexpr int I2C_SDA        = 11;  // A4
static constexpr int I2C_SCL        = 12;  // A5
// ADC1 のほかのピン（A1〜A3 と HV_MON）。DMA へ渡すときに oneshot の所有権を剥がす。
static constexpr int ADC1_OTHER_PINS[4] = { 2, 3, 4, 5 };

#if defined(ARDUINO_NANO_ESP32)
static_assert(A0 == SIG_IN_PIN && D8 == TRIGGER_IN_PIN && D3 == LED_PIN && A4 == I2C_SDA,
              "GPIO 番号のビルドになっていない（FW-04）");
#endif

#if defined(ARDUINO_BOARD)
#define BOARD_NAME_STR ARDUINO_BOARD
#else
#define BOARD_NAME_STR "unknown"
#endif

static constexpr adc_channel_t SIG_ADC_CHANNEL = ADC_CHANNEL_0;   // GPIO1

// ==========================================
//   OLED
// ==========================================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
bool oledReady   = false;
bool oledEnabled = true;
uint8_t oledRotation = 2;   // SET_OLED_ROT:<0-3>
void updateDisplay();

// ==========================================
//   ADC / 取得パラメータ
// ==========================================
static constexpr int ADC_BITS = 12;
static constexpr int ADC_MAX  = (1 << ADC_BITS) - 1;
static constexpr uint32_t FS_MAX = 83333;   // ESP32-S3 の連続モードの上限
static constexpr uint32_t FS_MIN = 611;
static constexpr int WF_MAX_SAMPLES = 512;
static constexpr int PRE_MAX  = 128;
static constexpr int POST_MAX = 384;

// 既定はパルス全体（1 % まで 290 µs）とアンダーシュートの入口が入る長さ。
// アンダーシュート（時定数 4.7 ms）まで見るときは SET_POST:384（83.3 kHz で 4.6 ms）。
int  preSamples  = 32;
int  postSamples = 192;
uint32_t sampleFreqHz = FS_MAX;

// A0 のしきい値（ADC カウント、絶対値）。LEVEL トリガと、COMP の波高ゲートに使う。
static constexpr int SIGNAL_THRESHOLD_DEFAULT = 200;
static constexpr int RESET_GAP_DEFAULT        = 20;
static constexpr int AUTO_MARGIN_DEFAULT      = 20;
int SIGNAL_THRESHOLD = SIGNAL_THRESHOLD_DEFAULT;
int RESET_THRESHOLD  = SIGNAL_THRESHOLD_DEFAULT - RESET_GAP_DEFAULT;
int resetGap    = RESET_GAP_DEFAULT;
int autoMargin  = AUTO_MARGIN_DEFAULT;
int baselineAdc = 0;

uint32_t maxRate = 20;   // 波形の出力レート上限[/s]。0 = 無制限
uint32_t adcReadNs = 0;  // BENCH の実測値
uint32_t cpuMhz = 240;

// ==========================================
//   MCP4728（ch A = VTH、ch C = OFS）
// ==========================================
// 本番ファーム（COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.1）の CALIBRATE が EEPROM に書いた値が
// 電源投入時に出ている。このスケッチは EEPROM を書き換えない（SET_VTH・SET_OFS は一時的）。
static constexpr uint8_t DAC_ADDR = 0x60;
static constexpr uint8_t DAC_CH_A = 0;
static constexpr uint8_t DAC_CH_C = 2;
static constexpr float   OFS_INJECT = 0.0015f;
static constexpr float   COMP_HYST_MV = 22.0f;
static constexpr float   BASE_MIN_MV = 55.0f;
static constexpr float   BASE_TOPUP_MV = 57.5f;
bool dacPresent = false;
uint16_t dacCode[4] = { 0, 0, 0, 0 };
uint16_t dacEe[4]   = { 0, 0, 0, 0 };
float ofsSlope = 0.0f;
float tp2EstMv = NAN;

static inline float codeToMv(uint16_t c) { return c * 0.5f; }
static inline uint16_t mvToCode(float mv) {
  long c = lroundf(mv * 2.0f);
  if (c < 0) c = 0;
  if (c > 4095) c = 4095;
  return (uint16_t)c;
}

bool mcpReadAll() {
  if (Wire.requestFrom((int)DAC_ADDR, 24) != 24) return false;
  uint8_t b[24];
  for (int i = 0; i < 24; i++) b[i] = (uint8_t)Wire.read();
  for (int ch = 0; ch < 4; ch++) {
    dacCode[ch] = (uint16_t)(((b[ch * 6 + 1] & 0x0F) << 8) | b[ch * 6 + 2]);
    dacEe[ch]   = (uint16_t)(((b[ch * 6 + 4] & 0x0F) << 8) | b[ch * 6 + 5]);
  }
  return true;
}

bool mcpWrite(uint8_t ch, uint16_t code) {
  if (!dacPresent) return false;
  if (code > 4095) code = 4095;
  Wire.beginTransmission(DAC_ADDR);
  Wire.write((uint8_t)(0x40 | (ch << 1)));                   // Multi-Write（EEPROM は書かない）
  Wire.write((uint8_t)(0x80 | ((code >> 8) & 0x0F)));        // VREF 内部 2.048 V、Gain x1
  Wire.write((uint8_t)(code & 0xFF));
  if (Wire.endTransmission() != 0) return false;
  dacCode[ch] = code;
  return true;
}

// ==========================================
//   出力
// ==========================================
void say(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.println(buf);
}

static char   lineBuf[4096];
static size_t lineLen = 0;
static inline void lbChar(char c) { if (lineLen < sizeof(lineBuf) - 1) lineBuf[lineLen++] = c; }
static void lbStr(const char* s) { while (*s) lbChar(*s++); }
static void lbUInt(uint32_t v) {
  char t[12];
  int n = 0;
  do { t[n++] = (char)('0' + (v % 10)); v /= 10; } while (v);
  while (n) lbChar(t[--n]);
}
static void lbFlush() {
  lbChar('\n');
  Serial.write((const uint8_t*)lineBuf, lineLen);
  lineLen = 0;
}

// ==========================================
//   ADC の較正（生の値 -> mV）
// ==========================================
static int16_t adcMvLut[4096];
bool adcCaliOk = false;

void adcCaliInit() {
  adc_cali_handle_t h = nullptr;
  adc_cali_curve_fitting_config_t c = {};
  c.unit_id = ADC_UNIT_1;
  c.chan = SIG_ADC_CHANNEL;
  c.atten = ADC_ATTEN_DB_12;
  c.bitwidth = ADC_BITWIDTH_12;
  adcCaliOk = (adc_cali_create_scheme_curve_fitting(&c, &h) == ESP_OK);
  for (int r = 0; r < 4096; r++) {
    int mv = 0;
    if (adcCaliOk && adc_cali_raw_to_voltage(h, r, &mv) == ESP_OK) adcMvLut[r] = (int16_t)mv;
    else adcMvLut[r] = (int16_t)((r * 3100L) / 4095);
  }
  if (adcCaliOk) adc_cali_delete_scheme_curve_fitting(h);
}

// ==========================================
//   コンパレータの割り込み
// ==========================================
// 時刻（esp_timer、64 bit µs）を積むだけ。v2 は 32 bit の micros() を後で 64 bit に戻していた。
static constexpr uint32_t COMP_EDGE_SLOTS = 16;
volatile int64_t  compEdgeUs[COMP_EDGE_SLOTS];
volatile uint32_t compEdgeHead = 0;
uint32_t compEdgeTail = 0;
volatile uint32_t compEdgeTotal = 0;

void IRAM_ATTR compIsr() {
  const uint32_t h = compEdgeHead;
  compEdgeUs[h & (COMP_EDGE_SLOTS - 1)] = esp_timer_get_time();
  compEdgeHead = h + 1;
  compEdgeTotal = compEdgeTotal + 1;
}

enum TrigMode : uint8_t { TRIG_COMP = 0, TRIG_LEVEL = 1 };
TrigMode trigMode = TRIG_COMP;

// ピークの時刻と高さ（COMP のとき。t=0 はコンパレータの立ち上がり）
int32_t  lastPeakTenths = 0;   // 0.1 µs
int      lastHeight = 0;
double   peakSum = 0.0;
uint32_t peakN = 0;

// ==========================================
//   状態
// ==========================================
bool running = false;
uint32_t evtCount   = 0;
uint32_t ovfCount   = 0;
uint32_t dropCount  = 0;
uint32_t noiseCount = 0;
uint32_t startMs    = 0;
uint32_t lastStatCompEdges = 0;
int      lastPeakAdc = 0;
unsigned long lastOledMs = 0;
unsigned long lastStatMs = 0;
uint32_t      lastStatEvt = 0;
unsigned long lastEmitMs = 0;

// ==========================================
//   DMA（ADC 連続モード）
// ==========================================
// 変換フレームが終わるたびに割り込みで時刻を取り、トリガの時刻をサンプル番号に直す。
// v2 のプローブは「経過時間 × 実効レート」で換算していたが、実効レートの推定に
// ドライバの取り出し遅れ（最大 1 フレーム）が入り、約 61 時間で 64 bit の掛け算もあふれた。
adc_continuous_handle_t adcHandle = nullptr;
static constexpr uint32_t FRAME_RESULTS = 64;
static constexpr uint32_t FRAME_BYTES = FRAME_RESULTS * SOC_ADC_DIGI_RESULT_BYTES;
static constexpr size_t DMA_RING_SIZE = 8192;
static constexpr size_t DMA_RING_MASK = DMA_RING_SIZE - 1;
static uint16_t dmaRing[DMA_RING_SIZE];
static int64_t  dmaWritten = 0;
static int64_t  segStartUs = 0;
// ESP32-S3 の DMA の実際の周波数は 2.5 MHz / 整数（80 MHz / 16 / 2。adc_ll.h の既定の分周）。
// SET_FS:70000 は実際には 71429 Hz になるので、周期はこちらで計算する。
static inline double actualFsHz(uint32_t f) {
  const uint32_t div = 2500000UL / f;
  return 2500000.0 / (div ? div : 1);
}
static double   convPeriodNs = 1e9 / actualFsHz(FS_MAX);
static volatile uint32_t frameDone = 0;
static volatile int64_t  frameEndUs[32];
static volatile int32_t  firstDropFrame = -1;
alignas(4) static uint8_t dmaReadBuf[FRAME_BYTES * 4];

bool dmaArmed = false;
bool pendValid = false;
int64_t pendTrigG = 0;

// NOISE と AUTO_THRESH 用のヒストグラム
static uint32_t a0Hist[4096];
static uint32_t a0HistN = 0;
static bool a0Acc = false;

static bool IRAM_ATTR onConvDone(adc_continuous_handle_t h, const adc_continuous_evt_data_t* e, void* u) {
  const uint32_t k = frameDone;
  frameEndUs[k & 31] = esp_timer_get_time();
  frameDone = k + 1;
  return false;
}

static bool IRAM_ATTR onPoolOvf(adc_continuous_handle_t h, const adc_continuous_evt_data_t* e, void* u) {
  if (firstDropFrame < 0) firstDropFrame = (int32_t)frameDone - 1;
  return false;
}

void dmaFail(const char* what, esp_err_t err) {
  say("### ERROR: %s failed: %s (0x%x)", what, esp_err_to_name(err), (unsigned)err);
}

bool dmaStart() {
  if (adcHandle) return true;
  // analogRead()（BENCH）が作った oneshot ユニットが ADC1 を握っているので剥がす
  for (int i = 0; i < 4; i++) perimanClearPinBus(ADC1_OTHER_PINS[i]);
  perimanClearPinBus(SIG_IN_PIN);

  adc_continuous_handle_cfg_t hcfg = {};
  hcfg.max_store_buf_size = 32768;
  hcfg.conv_frame_size    = FRAME_BYTES;
  esp_err_t err = adc_continuous_new_handle(&hcfg, &adcHandle);
  if (err != ESP_OK) { dmaFail("adc_continuous_new_handle", err); adcHandle = nullptr; return false; }

  adc_digi_pattern_config_t pat = {};
  pat.atten     = ADC_ATTEN_DB_12;
  pat.channel   = (uint8_t)SIG_ADC_CHANNEL;
  pat.unit      = ADC_UNIT_1;
  pat.bit_width = ADC_BITS;
  adc_continuous_config_t ccfg = {};
  ccfg.pattern_num    = 1;
  ccfg.adc_pattern    = &pat;
  ccfg.sample_freq_hz = sampleFreqHz;
  ccfg.conv_mode      = ADC_CONV_SINGLE_UNIT_1;
  ccfg.format         = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  err = adc_continuous_config(adcHandle, &ccfg);
  if (err == ESP_OK) {
    adc_continuous_evt_cbs_t cbs = {};
    cbs.on_conv_done = onConvDone;
    cbs.on_pool_ovf = onPoolOvf;
    err = adc_continuous_register_event_callbacks(adcHandle, &cbs, nullptr);
  }
  if (err != ESP_OK) {
    dmaFail("adc_continuous_config", err);
    adc_continuous_deinit(adcHandle);
    adcHandle = nullptr;
    return false;
  }
  frameDone = 0;
  firstDropFrame = -1;
  dmaWritten = 0;
  convPeriodNs = 1e9 / actualFsHz(sampleFreqHz);
  dmaArmed = false;
  pendValid = false;
  segStartUs = esp_timer_get_time();
  compEdgeTail = compEdgeHead;   // 溜まっていた古いエッジは捨てる
  err = adc_continuous_start(adcHandle);
  if (err != ESP_OK) {
    dmaFail("adc_continuous_start", err);
    adc_continuous_deinit(adcHandle);
    adcHandle = nullptr;
    return false;
  }
  return true;
}

void dmaStop() {
  if (!adcHandle) return;
  adc_continuous_stop(adcHandle);
  adc_continuous_deinit(adcHandle);
  adcHandle = nullptr;
}

// 時刻 -> サンプル番号。フレーム k の最後の変換 ≈ その割り込みの時刻。割り込みの遅れは
// 常に正なので、直近 24 フレームから求めた基準のうち最小のものを使う。
bool indexFromUs(int64_t tUs, int64_t* g) {
  const uint32_t k1 = frameDone;
  if (k1 < 2) return false;
  double best = 1e300;
  const uint32_t n = (k1 < 24) ? k1 : 24;
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t k = k1 - 1 - i;
    const double off = (double)(frameEndUs[k & 31] - segStartUs) * 1000.0 -
                       ((double)(k + 1) * FRAME_RESULTS - 1.0) * convPeriodNs;
    if (off < best) best = off;
  }
  *g = (int64_t)llround(((double)(tUs - segStartUs) * 1000.0 - best) / convPeriodNs);
  return true;
}

// ==========================================
//   波形の切り出しと出力
// ==========================================
void emitWindow(int64_t gTrig) {
  int npre = preSamples;
  if (gTrig < (int64_t)npre) npre = (int)gTrig;
  const int64_t gFirst = gTrig - npre;
  const int ntot = npre + 1 + postSamples;
  if (dmaWritten - gFirst > (int64_t)DMA_RING_SIZE) { dropCount++; return; }

  const uint32_t periodNs = (uint32_t)llround(convPeriodNs);
  lineLen = 0;
  lbStr("WF,");  lbUInt(evtCount);
  lbChar(',');   lbUInt(millis() - startMs);
  lbStr(",U,");  lbUInt((uint32_t)npre);
  lbChar(',');   lbUInt((uint32_t)ntot);
  lbChar(',');   lbUInt(periodNs);
  int peak = -1;
  for (int i = 0; i < ntot; i++) {
    const uint16_t v = dmaRing[(size_t)(gFirst + i) & DMA_RING_MASK];
    lbChar(',');
    lbUInt(v);
    if ((int)v > peak) peak = v;
  }
  lbFlush();
  lastPeakAdc = peak;
  evtCount++;
}

// ピークの時刻と高さ。ベースラインはトリガ直前の点（最後の 1 点は除く）の平均。
// τ 47 µs ならピークはトリガの約 46 µs 後のはず（review.html 付録 B）。
void measurePeak(int64_t gTrig, int npre) {
  const int64_t gFirst = gTrig - npre;
  if (dmaWritten - gFirst > (int64_t)DMA_RING_SIZE) return;
  int base = 0;
  if (npre > 1) {
    int32_t s = 0;
    for (int i = 0; i < npre - 1; i++) s += dmaRing[(size_t)(gFirst + i) & DMA_RING_MASK];
    base = s / (npre - 1);
  }
  int hi = -1, hiIdx = 0;
  for (int i = 0; i <= postSamples; i++) {
    const int v = dmaRing[(size_t)(gTrig + i) & DMA_RING_MASK];
    if (v > hi) { hi = v; hiIdx = i; }
  }
  lastHeight = hi - base;
  if (lastHeight < 20) return;   // 小さすぎて時刻に意味が無い
  lastPeakTenths = (int32_t)llround((double)hiIdx * convPeriodNs / 100.0);
  peakSum += lastPeakTenths;
  peakN++;
}

// ==========================================
//   取得サービス
// ==========================================
void acqService() {
  if (!adcHandle) return;

  int64_t limit = INT64_MAX;
  for (int iter = 0; iter < 32; iter++) {
    uint32_t outLen = 0;
    if (adc_continuous_read(adcHandle, dmaReadBuf, sizeof(dmaReadBuf), &outLen, 0) != ESP_OK || outLen == 0) break;
    const int32_t fd = firstDropFrame;
    if (fd >= 0) limit = (int64_t)fd * FRAME_RESULTS;
    for (uint32_t off = 0; off + SOC_ADC_DIGI_RESULT_BYTES <= outLen; off += SOC_ADC_DIGI_RESULT_BYTES) {
      if (dmaWritten >= limit) break;
      const adc_digi_output_data_t* p = (const adc_digi_output_data_t*)&dmaReadBuf[off];
      const int64_t g = dmaWritten;
      // 無効な変換でも番号は進める（飛ばすと時刻とサンプル番号の対応がずれる）。値は直前の点を使う。
      const bool valid = (p->type2.unit == 0 && p->type2.channel == (uint32_t)SIG_ADC_CHANNEL);
      const uint16_t v = valid ? (uint16_t)p->type2.data : (g > 0 ? dmaRing[(g - 1) & DMA_RING_MASK] : 0);
      dmaRing[g & DMA_RING_MASK] = v;
      dmaWritten = g + 1;
      if (a0Acc && valid) { a0Hist[v]++; a0HistN++; }

      // LEVEL トリガのときだけ、ストリーム上でしきい値超えを探す
      if (running && trigMode == TRIG_LEVEL && !pendValid) {
        if (!dmaArmed) {
          if ((int)v <= RESET_THRESHOLD) dmaArmed = true;
        } else if ((int)v > SIGNAL_THRESHOLD) {
          dmaArmed = false;
          pendTrigG = g;
          pendValid = true;
        }
      }
    }
    if (dmaWritten >= limit) break;
  }
  if (firstDropFrame >= 0 && dmaWritten >= (int64_t)firstDropFrame * FRAME_RESULTS) {
    // プールがあふれた。張り直してサンプル番号と時刻の対応を作り直す。
    ovfCount++;
    dmaStop();
    dmaStart();
    return;
  }
  if (!running) return;

  // --- COMP トリガ: ISR が積んだエッジの時刻をサンプル番号に直す ---
  if (trigMode == TRIG_COMP && !pendValid) {
    while (compEdgeTail != compEdgeHead) {
      if ((uint32_t)(compEdgeHead - compEdgeTail) > COMP_EDGE_SLOTS) compEdgeTail = compEdgeHead - COMP_EDGE_SLOTS;
      const int64_t evUs = compEdgeUs[compEdgeTail & (COMP_EDGE_SLOTS - 1)];
      int64_t g;
      if (!indexFromUs(evUs, &g)) break;
      compEdgeTail++;
      if (evUs < segStartUs || g < (int64_t)preSamples) continue;   // DMA を張り直す前のエッジ
      pendTrigG = g;
      pendValid = true;
      break;
    }
  }

  // --- 後ろのサンプルが揃ったら出す ---
  if (pendValid && dmaWritten >= pendTrigG + (int64_t)postSamples + 1) {
    const unsigned long now = millis();
    const unsigned long minMs = (maxRate > 0) ? (1000UL / maxRate) : 0UL;
    // COMP の波高ゲート: コンパレータがノイズで鳴っていると中身の無い窓が続くので、
    // 窓の最大値が SIGNAL_THRESHOLD 未満なら捨てる（SIGNAL_THRESHOLD=0 でゲート無し）
    bool gated = false;
    if (trigMode == TRIG_COMP && SIGNAL_THRESHOLD > 0) {
      int hi = 0;
      for (int i = 0; i <= postSamples; i++) {
        const int v = dmaRing[(size_t)(pendTrigG + i) & DMA_RING_MASK];
        if (v > hi) hi = v;
      }
      if (hi < SIGNAL_THRESHOLD) { gated = true; noiseCount++; }
    }
    if (!gated) {
      if (minMs == 0 || (now - lastEmitMs) >= minMs) {
        int npre = preSamples;
        if (pendTrigG < (int64_t)npre) npre = (int)pendTrigG;
        if (trigMode == TRIG_COMP) measurePeak(pendTrigG, npre);
        emitWindow(pendTrigG);
        lastEmitMs = now;
      } else {
        dropCount++;
      }
    }
    pendValid = false;
    if (trigMode == TRIG_LEVEL) dmaArmed = false;
  }
}

// ==========================================
//   A0 の統計（NOISE・AUTO_THRESH・較正）
// ==========================================
void a0AccBegin() { memset(a0Hist, 0, sizeof(a0Hist)); a0HistN = 0; a0Acc = true; }

A0Stats a0AccEnd() {
  a0Acc = false;
  A0Stats s;
  s.n = a0HistN;
  if (!s.n) return s;
  const uint32_t q2 = s.n * 2 / 100, q50 = s.n / 2, q98 = (uint32_t)((uint64_t)s.n * 98 / 100);
  uint32_t cum = 0;
  bool first = true, g2 = false, g50 = false, g98 = false;
  double sum = 0.0, sumSq = 0.0;
  for (int r = 0; r < 4096; r++) {
    const uint32_t c = a0Hist[r];
    if (!c) continue;
    if (first) { s.minv = r; first = false; }
    s.maxv = r;
    if (!g2 && cum + c > q2) { s.p2 = r; g2 = true; }
    if (!g50 && cum + c > q50) { s.p50 = r; g50 = true; }
    if (!g98 && cum + c > q98) { s.p98 = r; g98 = true; }
    cum += c;
    const double mv = adcMvLut[r];
    sum += mv * c;
    sumSq += mv * mv * c;
  }
  s.meanMv = (float)(sum / s.n);
  const double var = sumSq / s.n - (sum / s.n) * (sum / s.n);
  s.rmsMv = (float)(var > 0.0 ? sqrt(var) : 0.0);
  double tSum = 0.0;
  uint32_t tN = 0;
  for (int r = s.p50 - 40; r <= s.p50 + 40; r++) {
    if (r < 0 || r > 4095) continue;
    tSum += (double)adcMvLut[r] * a0Hist[r];
    tN += a0Hist[r];
  }
  if (tN) s.trimMv = (float)(tSum / tN);
  s.zeros = a0Hist[0];
  return s;
}

void serviceWait(uint32_t ms) {
  const uint32_t t0 = millis();
  do { acqService(); delay(1); } while (millis() - t0 < ms);
}

A0Stats measureA0(uint32_t ms) {
  const bool wasRunning = running;
  running = false;
  if (!adcHandle) dmaStart();
  a0AccBegin();
  serviceWait(ms);
  running = wasRunning;
  return a0AccEnd();
}

// ==========================================
//   BENCH
// ==========================================
void benchOne(const char* name, int kind, uint32_t n) {
  uint32_t mn = 0xFFFFFFFFu, mx = 0;
  double sum = 0.0, sumSq = 0.0;
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t c0 = esp_cpu_get_cycle_count();
    switch (kind) {
      case 0: (void)analogRead(SIG_IN_PIN); break;
      case 1: (void)analogReadMilliVolts(SIG_IN_PIN); break;
      default: break;
    }
    const uint32_t d = esp_cpu_get_cycle_count() - c0;
    if (d < mn) mn = d;
    if (d > mx) mx = d;
    sum += d;
    sumSq += (double)d * (double)d;
  }
  const double meanCyc = sum / n;
  const double varCyc  = sumSq / n - meanCyc * meanCyc;
  const double sdCyc   = (varCyc > 0.0) ? sqrt(varCyc) : 0.0;
  const double toNs    = 1000.0 / (double)cpuMhz;
  say("BENCH:%s,%lu,%lu,%lu,%lu,%lu", name, (unsigned long)n,
      (unsigned long)(mn * toNs), (unsigned long)(meanCyc * toNs),
      (unsigned long)(mx * toNs), (unsigned long)(sdCyc * toNs));
  if (kind == 0) adcReadNs = (uint32_t)(meanCyc * toNs);
}

void runBench() {
  const bool wasRunning = running;
  const bool wasDma = (adcHandle != nullptr);
  running = false;
  if (wasDma) dmaStop();
  Serial.println("### BENCH n,min_ns,mean_ns,max_ns,sd_ns");
  benchOne("loop", 2, 2000);
  benchOne("analogRead", 0, 2000);
  benchOne("analogReadMilliVolts", 1, 2000);
  if (wasDma) dmaStart();
  running = wasRunning;
}

// ==========================================
//   しきい値・DAC の較正
// ==========================================
// A0 のしきい値: ピークホールドが無いので放電は要らない。DMA の流れから 0.5 秒分の
// 分布を取り、p98 + margin を LEVEL のしきい値にする（途中に事象が入っても跳ねない）。
void calibrateThreshold(int margin) {
  const A0Stats st = measureA0(500);
  if (!st.n) { Serial.println("### Calib: no samples (DMA?)"); return; }
  baselineAdc = st.p50;
  SIGNAL_THRESHOLD = constrain(st.p98 + margin, 0, ADC_MAX);
  RESET_THRESHOLD  = constrain(SIGNAL_THRESHOLD - resetGap, 0, ADC_MAX);
  say("### Calib: n=%lu min=%d med=%d p98=%d max=%d mean=%.1f mV rms=%.2f mV margin=%d -> sig=%d rst=%d",
      (unsigned long)st.n, st.minv, st.p50, st.p98, st.maxv, st.meanMv, st.rmsMv, margin,
      SIGNAL_THRESHOLD, RESET_THRESHOLD);
}

// 本番ファームと同じ既定（遮光した実機では ch C = 0 の A0 が約 −20 mV で、+50 mV では足りなかった。AN-10）
static constexpr float LIFT_MV_DEFAULT = 90.0f;

// ch C の傾きを測って +lift mV 持ち上げる（本番ファームの AUTO_BASE と同じ手順。AN-10）
bool autoBase(float lift) {
  if (!dacPresent) { Serial.println("### AUTO_BASE: MCP4728 not found."); return false; }
  const bool wasRunning = running;
  running = false;
  const uint16_t oldOfs = dacCode[DAC_CH_C];
  const A0Stats before = measureA0(100);
  mcpWrite(DAC_CH_C, 4095);
  serviceWait(300);
  const A0Stats hi = measureA0(150);
  mcpWrite(DAC_CH_C, 4095 - 400);
  serviceWait(300);
  const A0Stats lo = measureA0(150);
  const float s = (hi.trimMv - lo.trimMv) / 200.0f;
  say("### AUTO_BASE: A0 %.1f mV @2047.5, %.1f mV @1847.5 -> slope %.5f (gain ~x%.1f)",
      hi.trimMv, lo.trimMv, s, s / OFS_INJECT);
  if (!(s > 0.004f)) {
    Serial.println("### AUTO_BASE: ERROR slope too small (check ch C / R38 / gain). ch C restored.");
    mcpWrite(DAC_CH_C, oldOfs);
    serviceWait(300);
    running = wasRunning;
    return false;
  }
  ofsSlope = s;
  float vc = lift / s;
  if (vc > 2047.5f) vc = 2047.5f;
  mcpWrite(DAC_CH_C, mvToCode(vc));
  serviceWait(300);
  A0Stats st = measureA0(200);
  if (st.trimMv < BASE_MIN_MV && vc < 2047.5f) {
    vc += (BASE_TOPUP_MV - st.trimMv) / s;
    if (vc > 2047.5f) vc = 2047.5f;
    mcpWrite(DAC_CH_C, mvToCode(vc));
    serviceWait(300);
    st = measureA0(200);
  }
  // VTH は絶対値なので、ベースラインが動いた分だけ動かす（動かさないとコンパレータが High に張り付く）
  if (!isnan(before.trimMv) && !isnan(st.trimMv)) {
    mcpWrite(DAC_CH_A, mvToCode(codeToMv(dacCode[DAC_CH_A]) + (st.trimMv - before.trimMv)));
  }
  say("### AUTO_BASE: ch C %.1f mV, A0 baseline %.1f mV%s, VTH %.1f mV", codeToMv(dacCode[DAC_CH_C]), st.trimMv,
      st.trimMv < BASE_MIN_MV ? "  WARN < 55 mV (AN-10)" : "", codeToMv(dacCode[DAC_CH_A]));
  running = wasRunning;
  return true;
}

// VTH を下から上げて、コンパレータが High に張り付いた状態から抜ける点（解放点 ≈ TP2 +
// ヒステリシス）と、エッジの数が target 以下になる点（ニー）を探す。
static constexpr uint32_t AUTO_VTH_TARGET_DEFAULT = 50;
static constexpr float    AUTO_VTH_MARGIN_DEFAULT = 4.0f;

bool autoVth(uint32_t target, float margin) {
  if (!dacPresent) { Serial.println("### AUTO_VTH: MCP4728 not found."); return false; }
  const bool wasRunning = running;
  running = false;
  const A0Stats st = measureA0(100);
  const float base = isnan(st.trimMv) ? 60.0f : st.trimMv;

  auto findRelease = [&](float from, float to) -> float {
    bool firstStep = true;
    for (float v = from; v <= to && v <= 2047.0f; v += 2.0f) {
      mcpWrite(DAC_CH_A, mvToCode(v));
      serviceWait(firstStep ? 20 : 6);
      firstStep = false;
      int lows = 0;
      for (int i = 0; i < 20; i++) {
        if (gpio_get_level((gpio_num_t)TRIGGER_IN_PIN) == 0) lows++;
        delayMicroseconds(200);
      }
      if (lows >= 18) return v;
    }
    return -1.0f;
  };

  float startMv = base - 100.0f;
  if (startMv < 0.0f) startMv = 0.0f;
  float release = findRelease(startMv, base + 300.0f);
  if (release >= 0.0f && release <= startMv && startMv > 0.0f) release = findRelease(0.0f, base + 300.0f);
  if (release <= 0.0f) {
    Serial.println(release < 0.0f ? "### AUTO_VTH: ERROR Trigger stayed HIGH (check U5 / ch A)."
                                  : "### AUTO_VTH: ERROR Trigger is LOW even at VTH = 0 V (check U5 / D8).");
    mcpWrite(DAC_CH_A, 4000);
    running = wasRunning;
    return false;
  }
  Serial.println("### AUTO_VTH sweep: VTH[mV],comp_rate[/s]");
  float knee = -1.0f, v = release;
  for (; v <= release + 400.0f && v <= 2047.0f; v += 2.0f) {
    mcpWrite(DAC_CH_A, mvToCode(v));
    serviceWait(6);
    const uint32_t e0 = compEdgeTotal;
    serviceWait(100);
    const uint32_t rate = (compEdgeTotal - e0) * 10;
    say("### %.1f,%lu", v, (unsigned long)rate);
    if (rate <= target) { knee = v; break; }
  }
  if (knee < 0.0f) { knee = v - 2.0f; Serial.println("### AUTO_VTH: WARN never dropped below target."); }
  float vth = knee + margin;
  if (vth > 2047.0f) vth = 2047.0f;
  mcpWrite(DAC_CH_A, mvToCode(vth));
  tp2EstMv = release - COMP_HYST_MV;
  serviceWait(10);
  const uint32_t e0 = compEdgeTotal;
  serviceWait(500);
  say("### AUTO_VTH: release %.1f mV (TP2 ~%.1f mV), knee %.1f mV, VTH %.1f mV, rate %lu/s",
      release, tp2EstMv, knee, codeToMv(dacCode[DAC_CH_A]), (unsigned long)((compEdgeTotal - e0) * 2));
  running = wasRunning;
  return true;
}

// ==========================================
//   応答出力
// ==========================================
void printHeader() {
  const uint32_t periodNs = (uint32_t)llround(convPeriodNs);
  char buf[320];
  snprintf(buf, sizeof(buf),
           "#WF ver=2 mode=DMA board_rev=v2.1 trig=%s period_ns=%lu fs_hz=%lu fs_act_hz=%.1f "
           "pre=%d post=%d thr=%d rst=%d base=%d bits=%d atten=12db "
           "vth_mv=%.1f ofs_mv=%.1f tau_us=47 adc_read_ns=%lu maxrate=%lu cpu_mhz=%lu board=%s",
           trigMode == TRIG_COMP ? "COMP" : "LEVEL",
           (unsigned long)periodNs, (unsigned long)sampleFreqHz, actualFsHz(sampleFreqHz),
           preSamples, postSamples, SIGNAL_THRESHOLD, RESET_THRESHOLD,
           baselineAdc, ADC_BITS, codeToMv(dacCode[DAC_CH_A]), codeToMv(dacCode[DAC_CH_C]),
           (unsigned long)adcReadNs, (unsigned long)maxRate, (unsigned long)cpuMhz, BOARD_NAME_STR);
  Serial.println(buf);
}

void printStat() {
  const uint32_t up = (millis() - startMs) / 1000;
  const uint32_t dtMs = millis() - lastStatMs;
  const float rate = (dtMs > 0) ? ((evtCount - lastStatEvt) * 1000.0f / dtMs) : 0.0f;
  lastStatMs = millis();
  lastStatEvt = evtCount;
  const float peakMean = peakN ? (float)(peakSum / peakN / 10.0) : 0.0f;
  // コンパレータの発火レート。SET_VTH を振ってこれを見ながら合わせる。
  const uint32_t edgesNow = compEdgeTotal;
  const float compRate = (dtMs > 0) ? ((edgesNow - lastStatCompEdges) * 1000.0f / dtMs) : 0.0f;
  lastStatCompEdges = edgesNow;
  say("#WFSTAT evt=%lu rate=%.1f ovf=%lu drop=%lu noise=%lu up_s=%lu run=%d "
      "comp_edges=%lu comp_rate=%.1f peak_us=%.1f peak_mean_us=%.1f peak_n=%lu height=%d fs_act=%lu",
      (unsigned long)evtCount, rate, (unsigned long)ovfCount, (unsigned long)dropCount,
      (unsigned long)noiseCount, (unsigned long)up, running ? 1 : 0,
      (unsigned long)edgesNow, compRate, lastPeakTenths / 10.0f, peakMean, (unsigned long)peakN,
      lastHeight, (unsigned long)llround(1e9 / convPeriodNs));
}

void printTrig() { Serial.println(trigMode == TRIG_COMP ? "TRIG:COMP" : "TRIG:LEVEL"); }
void printVth()  { say("VTH:%.1f", codeToMv(dacCode[DAC_CH_A])); }
void printOfs()  { say("OFS:%.1f", codeToMv(dacCode[DAC_CH_C])); }

void applyTrigMode() {
  static bool trigIsrAttached = false;
  if (!trigIsrAttached) {
    // COMP でなくてもエッジは数える（コンパレータが動いているかの確認に使える）
    attachInterrupt(digitalPinToInterrupt(TRIGGER_IN_PIN), compIsr, RISING);
    trigIsrAttached = true;
  }
  compEdgeTail = compEdgeHead;
  pendValid = false;
  dmaArmed = false;
}

void resetCounters() {
  evtCount = 0; ovfCount = 0; dropCount = 0; noiseCount = 0;
  startMs = millis();
  lastStatMs = millis(); lastStatEvt = 0;
  lastStatCompEdges = compEdgeTotal;
  lastPeakAdc = 0; lastHeight = 0;
  peakSum = 0.0; peakN = 0; lastPeakTenths = 0;
  pendValid = false; dmaArmed = false;
  compEdgeTail = compEdgeHead;
}

// ==========================================
//   コマンド
// ==========================================
void executeCommand(const char* cmd) {
  if (strcmp(cmd, "START") == 0) {
    if (adcHandle) dmaStop();
    if (!dmaStart()) Serial.println("### ERROR: DMA (re)start failed. Nothing will be captured.");
    resetCounters();
    running = true;
    printHeader();
    Serial.println("RUN:1");

  } else if (strcmp(cmd, "STOP") == 0) {
    running = false;
    Serial.println("RUN:0");

  } else if (strcmp(cmd, "RESET") == 0) {
    resetCounters();
    Serial.println("RESET:OK");

  } else if (strcmp(cmd, "GET_CFG") == 0) {
    printHeader();
    printStat();

  } else if (strcmp(cmd, "BENCH") == 0) {
    runBench();

  } else if (strncmp(cmd, "SET_TRIG:", 9) == 0) {
    if (strcmp(cmd + 9, "COMP") == 0)       { trigMode = TRIG_COMP;  applyTrigMode(); }
    else if (strcmp(cmd + 9, "LEVEL") == 0) { trigMode = TRIG_LEVEL; applyTrigMode(); }
    printTrig();

  } else if (strcmp(cmd, "GET_TRIG") == 0) {
    printTrig();

  } else if (strncmp(cmd, "SET_VTH:", 8) == 0) {
    const float mv = atof(cmd + 8);
    if (mv >= 0.0f && mv <= 2047.5f) mcpWrite(DAC_CH_A, mvToCode(mv));
    printVth();

  } else if (strcmp(cmd, "GET_VTH") == 0) {
    printVth();

  } else if (strncmp(cmd, "AUTO_VTH", 8) == 0 || strncmp(cmd, "AUTO_PWM", 8) == 0) {
    uint32_t target = AUTO_VTH_TARGET_DEFAULT;
    float margin = AUTO_VTH_MARGIN_DEFAULT;
    if (cmd[8] == ':') {
      long t = 0;
      float m = 0;
      const int n = sscanf(cmd + 9, "%ld,%f", &t, &m);
      if (n >= 1 && t >= 0) target = (uint32_t)t;
      if (n >= 2 && m >= 0.0f) margin = m;
    }
    autoVth(target, margin);
    printVth();

  } else if (strncmp(cmd, "SET_OFS:", 8) == 0) {
    const float mv = atof(cmd + 8);
    if (mv >= 0.0f && mv <= 2047.5f) mcpWrite(DAC_CH_C, mvToCode(mv));
    printOfs();

  } else if (strcmp(cmd, "GET_OFS") == 0) {
    printOfs();

  } else if (strncmp(cmd, "AUTO_BASE", 9) == 0) {
    float lift = LIFT_MV_DEFAULT;
    if (cmd[9] == ':') { const float l = atof(cmd + 10); if (l >= 10.0f && l <= 300.0f) lift = l; }
    autoBase(lift);
    printOfs();

  } else if (strcmp(cmd, "NOISE") == 0 || strncmp(cmd, "NOISE:", 6) == 0) {
    // A0 の静止値の分布。トリガを掛けずに連続で取る（14 章の 3・11）
    long ms = 1000;
    if (cmd[5] == ':') ms = atol(cmd + 6);
    ms = constrain(ms, 100L, 60000L);
    const A0Stats s = measureA0((uint32_t)ms);
    say("NOISE:n=%lu mean=%.2f rms=%.2f p2=%d p50=%d p98=%d min=%d max=%d zero=%lu raw_p50=%d trim=%.2f",
        (unsigned long)s.n, s.meanMv, s.rmsMv, adcMvLut[s.p2], adcMvLut[s.p50], adcMvLut[s.p98],
        adcMvLut[s.minv], adcMvLut[s.maxv], (unsigned long)s.zeros, s.p50, s.trimMv);

  } else if (strncmp(cmd, "SET_PWM:", 8) == 0 || strcmp(cmd, "GET_PWM") == 0 ||
             strncmp(cmd, "SET_HOLDRESET:", 14) == 0 || strcmp(cmd, "GET_HOLDRESET") == 0 ||
             strcmp(cmd, "HOLDRESET_NOW") == 0) {
    Serial.println("### v2.1 has no PWM threshold and no peak-hold. Use SET_VTH:<mV> / AUTO_VTH.");
    printVth();

  } else if (strncmp(cmd, "SET_THRESH:", 11) == 0) {
    int sig = 0, rst = 0;
    const int n = sscanf(cmd + 11, "%d,%d", &sig, &rst);
    if (n == 2 && sig > rst && rst >= 0 && sig <= ADC_MAX) {
      SIGNAL_THRESHOLD = sig; RESET_THRESHOLD = rst; resetGap = sig - rst;
    } else if (n == 1 && sig >= 0 && sig <= ADC_MAX) {
      SIGNAL_THRESHOLD = sig;
      RESET_THRESHOLD  = constrain(sig - resetGap, 0, ADC_MAX);
    }
    say("THRESH:%d,%d", SIGNAL_THRESHOLD, RESET_THRESHOLD);

  } else if (strcmp(cmd, "GET_THRESH") == 0) {
    say("THRESH:%d,%d", SIGNAL_THRESHOLD, RESET_THRESHOLD);

  } else if (strncmp(cmd, "AUTO_THRESH", 11) == 0) {
    int m = autoMargin;
    if (cmd[11] == ':') sscanf(cmd + 12, "%d", &m);
    autoMargin = constrain(m, 0, ADC_MAX);
    calibrateThreshold(autoMargin);
    say("THRESH:%d,%d", SIGNAL_THRESHOLD, RESET_THRESHOLD);

  } else if (strncmp(cmd, "SET_PRE:", 8) == 0) {
    preSamples = constrain(atoi(cmd + 8), 0, PRE_MAX);
    if (preSamples + 1 + postSamples > WF_MAX_SAMPLES) postSamples = WF_MAX_SAMPLES - 1 - preSamples;
    printHeader();

  } else if (strncmp(cmd, "SET_POST:", 9) == 0) {
    postSamples = constrain(atoi(cmd + 9), 1, POST_MAX);
    if (preSamples + 1 + postSamples > WF_MAX_SAMPLES) preSamples = WF_MAX_SAMPLES - 1 - postSamples;
    printHeader();

  } else if (strncmp(cmd, "SET_FS:", 7) == 0) {
    const uint32_t f = (uint32_t)atol(cmd + 7);
    if (f >= FS_MIN && f <= FS_MAX) {
      sampleFreqHz = f;
      if (adcHandle) { dmaStop(); dmaStart(); }
    }
    printHeader();

  } else if (strncmp(cmd, "SET_MAXRATE:", 12) == 0) {
    const long r = atol(cmd + 12);
    maxRate = (r < 0) ? 0 : (uint32_t)r;
    printHeader();

  } else if (strncmp(cmd, "SET_OLED:", 9) == 0) {
    if (strcmp(cmd + 9, "ON") == 0) {
      oledEnabled = true;
    } else if (strcmp(cmd + 9, "OFF") == 0) {
      oledEnabled = false;
      if (oledReady) { display.clearDisplay(); display.display(); }
    }
    Serial.println(oledEnabled ? "OLED:ON" : "OLED:OFF");

  } else if (strncmp(cmd, "SET_OLED_ROT:", 13) == 0) {
    oledRotation = (uint8_t)(constrain(atoi(cmd + 13), 0, 3));
    if (oledReady) { display.setRotation(oledRotation); updateDisplay(); }
    say("OLED_ROT:%u", oledRotation);

  } else if (strncmp(cmd, "SET_MODE:", 9) == 0) {
    // wave_plotter の「取得モード」。v2.1 のプローブは DMA だけ（POLL は v1 用）
    Serial.println("MODE:DMA");
    if (strcmp(cmd + 9, "DMA") != 0) Serial.println("### v2.1 probe supports DMA only (POLL is for the v1 probe).");

  } else if (strcmp(cmd, "GET_BOARD") == 0) {
    say("BOARD:ESP32S3-WAVE-V2.1,%d", ADC_BITS);
  }
  // 未知コマンドは無視
}

void processSerialCommand() {
  static char buf[65];
  static int idx = 0;
  static bool overflow = false;
  while (Serial.available()) {
    const char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (overflow) Serial.println("### ERROR: command too long (max 64 chars), ignored.");
      else if (idx > 0) { buf[idx] = '\0'; executeCommand(buf); }
      idx = 0;
      overflow = false;
    } else if (idx < 64) {
      buf[idx++] = c;
    } else {
      overflow = true;
    }
  }
}

// ==========================================
//   表示
// ==========================================
void updateDisplay() {
  if (!oledReady || !oledEnabled) return;
  const uint32_t dtMs = millis() - startMs;
  const float rate = (dtMs > 0) ? (evtCount * 1000.0f / dtMs) : 0.0f;
  display.clearDisplay();
  display.setCursor(0, 0);
  display.print(F("V2.1 shaping "));
  display.println(trigMode == TRIG_COMP ? F("CMP") : F("LVL"));
  display.print(F("Wf:"));
  display.print(evtCount);
  display.print(F(" "));
  display.print(rate, 1);
  display.println(F("/s"));
  display.print(F("Comp:"));
  display.println(compEdgeTotal);
  // ピーク時刻。ここが本命の数字（46 µs 前後のはず）なので PC 無しでも見えるようにする。
  display.print(F("Peak:"));
  if (peakN) {
    display.print(peakSum / peakN / 10.0, 1);
    display.println(F("us"));
  } else {
    display.println(F("--"));
  }
  display.print(F("H:"));
  display.print(lastHeight);
  display.print(F(" VTH:"));
  display.println(codeToMv(dacCode[DAC_CH_A]), 1);
  display.print(F("ovf:"));
  display.print(ovfCount);
  display.print(F(" drp:"));
  display.println(dropCount);
  display.println(running ? F("RUNNING") : F("stopped"));
  display.display();
}

// ==========================================
//   setup
// ==========================================
void setup() {
  Serial.begin(115200);
  // 1 行が長いので、途中で切れないよう有限の送信待ちを許す（計数はしないので害は無い）
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(50);
#endif
  const unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 1500)) delay(10);
  delay(200);

  analogReadResolution(ADC_BITS);
  analogSetAttenuation(ADC_11db);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(TRIGGER_IN_PIN, INPUT);
  cpuMhz = getCpuFrequencyMhz();
  adcCaliInit();

  Wire.begin(I2C_SDA, I2C_SCL);
  dacPresent = mcpReadAll();
  if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    oledReady = true;
    display.setRotation(oledRotation);
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println(F("Accel Kitchen"));
    display.println(F("V2.1 shaping probe"));
    display.display();
  }

  const char* bar = "##########################################################";
  Serial.println();
  Serial.println(bar);
  Serial.println("### Accel Kitchen - v2.1 board shaping probe");
  Serial.println("### 波形取得専用。計数はしません。");
  Serial.println("### A0 は整形パルス（τ 47 µs、ピークはトリガの約 46 µs 後）です。");
  say("### Build: board=%s cdc_on_boot=%d cpu=%luMHz core=%d.%d.%d",
      BOARD_NAME_STR, (int)ARDUINO_USB_CDC_ON_BOOT, (unsigned long)cpuMhz,
      ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  say("### Pins[GPIO]: SIG=%d(ADC1_CH%d) TRIG=%d LED=%d SDA=%d SCL=%d",
      SIG_IN_PIN, (int)SIG_ADC_CHANNEL, TRIGGER_IN_PIN, LED_PIN, I2C_SDA, I2C_SCL);
  Serial.println(oledReady ? "### OLED: init OK (0x3C)" : "### OLED: init FAILED");
  if (dacPresent) {
    say("### MCP4728: ch A (VTH) %.1f mV, ch C (OFS) %.1f mV  [EEPROM %.1f / %.1f]",
        codeToMv(dacCode[DAC_CH_A]), codeToMv(dacCode[DAC_CH_C]),
        codeToMv(dacEe[DAC_CH_A]), codeToMv(dacEe[DAC_CH_C]));
  } else {
    Serial.println("### ERROR: MCP4728 (0x60) not found. VTH / OFS cannot be set.");
  }

  runBench();
  applyTrigMode();
  if (!dmaStart()) Serial.println("### ERROR: DMA init failed. Nothing will be captured.");

  // EEPROM が工場出荷のまま（ch A = 0 V か ch C = 0 V）なら、ここで持ち上げとしきい値を決める。
  // 本番ファームで CALIBRATE 済みなら、その値をそのまま使う。
  if (dacPresent && (dacCode[DAC_CH_A] == 0 || dacCode[DAC_CH_C] == 0)) {
    Serial.println("### DAC looks uncalibrated: running AUTO_BASE and AUTO_VTH (not saved to EEPROM)...");
    autoBase(LIFT_MV_DEFAULT);
    autoVth(AUTO_VTH_TARGET_DEFAULT, AUTO_VTH_MARGIN_DEFAULT);
  }
  Serial.println("### Auto-calibrating the A0 level threshold...");
  calibrateThreshold(autoMargin);

  Serial.println("### Commands: START STOP RESET GET_CFG BENCH NOISE[:<ms>]");
  Serial.println("###   SET_TRIG:COMP|LEVEL  SET_VTH:<mV>  AUTO_VTH[:<rate/s>[,<mV>]]  SET_OFS:<mV>  AUTO_BASE[:<mV>]");
  Serial.println("###   SET_THRESH:<s>[,<r>] AUTO_THRESH[:<margin>]");
  Serial.println("###   SET_PRE:<n> SET_POST:<n> SET_FS:<hz> SET_MAXRATE:<ev/s> SET_OLED:ON|OFF SET_OLED_ROT:<0-3>");
  Serial.println("### 測り方:");
  Serial.println("###   パルスの形 : SET_TRIG:COMP  SET_FS:83333  SET_POST:192（ピーク 46 µs、1 % まで 290 µs）");
  Serial.println("###   戻り      : SET_TRIG:COMP  SET_FS:83333  SET_POST:384（アンダーシュート −2.4 %、4.7 ms）");
  Serial.println("###   静止値    : NOISE:5000（平均・rms・下側が 0 に当たっていないか）");
  Serial.println("### Line: WF,<evt>,<t_ms>,U,<npre>,<ntot>,<period_ns>,<samples...>");
  Serial.println(bar);

  resetCounters();
  printHeader();
  Serial.println("### STOPPED. START で取得開始。");
}

// ==========================================
//   loop
// ==========================================
void loop() {
  processSerialCommand();
  acqService();

  static int ledState = -1;
  const int want = running ? HIGH : LOW;
  if (ledState != want) { digitalWrite(LED_PIN, want); ledState = want; }

  const unsigned long now = millis();
  if (now - lastOledMs >= 1000) {
    lastOledMs = now;
    updateDisplay();
    printStat();
  }
}
