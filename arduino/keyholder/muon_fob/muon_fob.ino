/*
  MUON FOB ファームウェア v0.2  (Seeed XIAO nRF52840)

  v2 コンソール (cosmic-ray-detector-v2/arduino/v2/console) でそのまま使えるように、
  v2 (ESP32-S3) ファームと同じ行の形式・同じコマンドで話す。

  ボード: 「Seeed nRF52 Boards」(Adafruit 系コア) > Seeed XIAO nRF52840
          arduino-cli の FQBN は Seeeduino:nrf52:xiaonRF52840
  ライブラリ: Adafruit NeoPixel (LED)。Bluefruit / InternalFileSystem はコアに入っている

  ---- v2 との違い (基板が違うので) ----------------------------------------------------------
  * 信号: v2 はピークホールド回路 + コンパレータ。キーホルダーは SiPM -> アンプ (x21) -> D0 だけ。
    そこで D0 (P0.02 = AIN0) を SAADC で 166.7 kS/s (6 us 間隔) で取り続け (EasyDMA の 2 面バッファ)、
    ソフトでしきい値を越えたパルスを探して、山の 3 点に放物線を当てて波高を出す。
    トリガーは ANALOG だけ (MODE:ANALOG)。PWM / AUTO_PWM は「無し」(PWM:0) と答える。
  * 時刻: TIMER2 (1 MHz) を基準にし、SAADC のバッファの終わりを PPI で TIMER2 に記録する。
    イベントの Time[us] はトリガーの標本の時刻 (6 us 刻み)。
  * デッドタイム: 「数えていなかった標本」をすべて足す。パルスの最中 (しきい値 - 8 に戻るまで)、
    LED・ブザー・振動が動いている間と、その後 10 ms (光と電気の雑音でにせのイベントを数えないため)、
    オシロの間、バッファが間に合わなかった時間 (フラッシュ書き込みなど)。
    コンソールの計数率 = 件数 / (経過 - デッドタイム) がこれで正しくなる。
  * 機能スイッチ: OLED のスイッチ = 3 個の RGB LED。SD・EXT はこの基板に無いので常に OFF。
  * Temp[C] は nRF52840 のダイ温度 (外気温ではない。SiPM の利得の温度変化を見る目安)。
    湿度・気圧は nan、外部入力は 0。
  * HV: SET_HV:25.9 | 27.1 | 27.9 (V)。HV_TRIM ピンを High / Hi-Z / Low にする (回路は design.py)。

  ---- ピン (kicad/tools/design.py の U1) -------------------------------------------------------
  D0  P0.02  SIG      アンプ出力 (AIN0)
  D2  P0.28  HV_EN    TPS61040 の EN (High で昇圧)
  D3  P0.29  HV_TRIM  Hi-Z 27.1 V / Low 27.9 V / High 25.9 V
  D5  P0.05  MOT      振動モーターの N-ch のゲート (High で回る)
  D6  P1.11  AMP_PWR  アンプ (TLV314) の電源。高駆動の出力にする
  D7  P1.12  LED_EN   LED 電源の P-ch のゲート。Low で点く、Hi-Z (入力) で消える (R9 で VBAT へ引き上げ)
  D8  P1.13  LED_DIN  WS2812C x3
  D9  P1.14  BZ_A     圧電素子 (tone)
  D10 P1.15  BZ_B     圧電素子のもう片側 (Low に固定)
*/

#include <Arduino.h>
#include <bluefruit.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
#include <Adafruit_NeoPixel.h>
#include <math.h>
#include <stdarg.h>

using namespace Adafruit_LittleFS_Namespace;

#define FW_NAME    "MuonFob"
#define FW_VERSION "0.2"

// ================================================================ ピン
static const uint8_t PIN_HV_EN   = 2;
static const uint8_t PIN_HV_TRIM = 3;
static const uint8_t PIN_MOT     = 5;
static const uint8_t PIN_AMP_PWR = 6;
static const uint8_t PIN_LED_EN  = 7;
static const uint8_t PIN_LED_DIN = 8;
static const uint8_t PIN_BZ_A    = 9;
static const uint8_t PIN_BZ_B    = 10;

// ================================================================ 定数
static const int      ADC_MAX  = 4095;            // 12 bit (ゲイン 1/6、内部基準 0.6 V -> 0..3.6 V)
static const uint32_t SAADC_CC = 96;              // 16 MHz / 96 = 166.67 kHz (取得 3 us + 変換 2 us より長く)
static const uint32_t TS_US    = 6;               // 標本の間隔 [us]
static const uint32_t TS_NS    = 6000;
static const int      NBUF     = 2048;            // 1 面の標本数 (12.3 ms)
static const uint32_t SPAN_US  = NBUF * TS_US;

static const int      TRIG_HYST        = 8;                 // しきい値 - 8 に戻ったら次を待つ
static const uint32_t MAX_PULSE_SAMPLE = 2000 / TS_US;      // 2 ms 越えたままなら打ち切る (ベースラインのずれ)

static const int      SCOPE_PRE  = 16;                      // オシロ: トリガー前 16 点 + 1 + 後 64 点 = 81 点 (486 us)
static const int      SCOPE_POST = 64;
static const int      SCOPE_N    = SCOPE_PRE + 1 + SCOPE_POST;
static const uint32_t SCOPE_RATE_MAX = 20;
static const unsigned long SCOPE_IDLE_TIMEOUT_MS = 0;       // 0 = 自動で閉じない（2026-12-19: スコープを出しっぱなしにしたい用途のため）。60000 で旧動作（60 s コマンドが無ければ閉じる）

static const uint32_t LED_MS      = 10;
static const uint32_t SETTLE_MS   = 10;                     // 光・音・振動が止まってから数え直すまで
static const uint8_t  LED_BRIGHT  = 48;
static const unsigned BEEP_FREQ_LIMIT_HZ = 20000;
static const unsigned VIB_MS_LIMIT = 500;
static const size_t   BLE_NAME_MAX = 24;
static const int      AUTO_MARGIN_DEFAULT = 50;
static const int      CAL_SAMPLES = 100;                    // v2 と同じ 100 点 (ここでは 12.3 ms ごとに 1 点)
static const size_t   CMD_BUF = 64;

static const char* CFG_PATH = "/muonfob.cfg";
static const uint32_t CFG_MAGIC = 0x3146424DUL;             // "MBF1"

// ================================================================ 設定 (内部フラッシュに保存)
struct Settings {
  uint32_t magic;
  int16_t  thresh;
  int16_t  autoMargin;
  uint8_t  led, buzzer, vib, hvLevel;     // hvLevel 0 = 25.9 V, 1 = 27.1 V, 2 = 27.9 V
  uint16_t beepMin, beepMax, beepMs;
  uint16_t vibMin, vibMax;
  char     bleName[BLE_NAME_MAX + 1];
};
static Settings cfg;

// コマンドの 1 行 (USB と BLE で別々)。Arduino が関数の宣言を前に差し込むので、型はここで先に定義する
struct CmdLine { char buf[CMD_BUF]; size_t len; bool overflow; };
static CmdLine usbLine = {}, bleLine = {};
struct Ev { uint32_t n; uint16_t adc; uint64_t t; uint64_t dead; };

static void cfgDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = CFG_MAGIC;
  cfg.thresh = 200;
  cfg.autoMargin = AUTO_MARGIN_DEFAULT;
  cfg.led = 1;          // キーホルダーなので、音と振動は既定で切っておく
  cfg.buzzer = 0;
  cfg.vib = 0;
  cfg.hvLevel = 1;
  cfg.beepMin = 1000; cfg.beepMax = 4000; cfg.beepMs = 25;   // 圧電素子は 4 kHz 前後でよく鳴る
  cfg.vibMin = 20;    cfg.vibMax = 120;
}

static void cfgSanitize() {
  if (cfg.thresh < 0 || cfg.thresh > ADC_MAX) cfg.thresh = 200;
  if (cfg.autoMargin < 0 || cfg.autoMargin > ADC_MAX) cfg.autoMargin = AUTO_MARGIN_DEFAULT;
  cfg.led = cfg.led ? 1 : 0; cfg.buzzer = cfg.buzzer ? 1 : 0; cfg.vib = cfg.vib ? 1 : 0;
  if (cfg.hvLevel > 2) cfg.hvLevel = 1;
  if (cfg.beepMin < 50 || cfg.beepMin > BEEP_FREQ_LIMIT_HZ) cfg.beepMin = 1000;
  if (cfg.beepMax <= cfg.beepMin || cfg.beepMax > BEEP_FREQ_LIMIT_HZ) cfg.beepMax = 4000;
  if (cfg.beepMs < 1 || cfg.beepMs > 500) cfg.beepMs = 25;
  if (cfg.vibMin < 1 || cfg.vibMin > VIB_MS_LIMIT) cfg.vibMin = 20;
  if (cfg.vibMax <= cfg.vibMin || cfg.vibMax > VIB_MS_LIMIT) cfg.vibMax = 120;
  cfg.bleName[BLE_NAME_MAX] = '\0';
  for (size_t i = 0; cfg.bleName[i]; i++) {
    if (cfg.bleName[i] < 0x20 || cfg.bleName[i] > 0x7E) { cfg.bleName[0] = '\0'; break; }
  }
}

static void cfgLoad() {
  cfgDefaults();
  InternalFS.begin();
  File f(InternalFS);
  if (f.open(CFG_PATH, FILE_O_READ)) {
    Settings tmp;
    if (f.read((uint8_t*)&tmp, sizeof(tmp)) == sizeof(tmp) && tmp.magic == CFG_MAGIC) cfg = tmp;
    f.close();
  }
  cfgSanitize();
}

// フラッシュの消去中は CPU が止まる。SAADC は DMA で取り続けるが、間に合わなかった分は
// 割り込みが「バッファあふれ」として見つけてデッドタイムに入れる。
static void cfgSave() {
  InternalFS.remove(CFG_PATH);                      // FILE_O_WRITE は追記なので、先に消す
  File f(InternalFS);
  if (f.open(CFG_PATH, FILE_O_WRITE)) {
    f.write((const uint8_t*)&cfg, sizeof(cfg));
    f.close();
  }
}

// ================================================================ 取り込み (割り込みと共有)
static int16_t dmaBuf[2][NBUF];
static volatile uint8_t  g_active = 0;            // いま埋まっている面
static volatile uint8_t  g_queued = 0;            // 次の START で使う面
static volatile uint64_t g_tLast  = 0;            // 最後の END の時刻 [us] (TIMER2 を 64 bit に伸ばしたもの)
static volatile uint64_t g_tStart = 0;            // 計数の起点 [us] (起動・RESET)
static volatile uint64_t g_dead   = 0;            // デッドタイムの累計 [us]
static volatile uint32_t g_count  = 0;
static volatile uint32_t g_overruns = 0;
static volatile int      g_thr = 200;
static volatile uint64_t g_blankFrom = 0, g_blankUntil = 0;   // LED などが動いている時間帯

// 検出の状態 (割り込みの中だけで使う)
enum { ST_ARMED, ST_PULSE, ST_HOLD };
static uint8_t  st = ST_HOLD;
static int      prevV = 0, vmax = 0, vprev = 0, vnext = 0;
static bool     needNext = false;
static uint32_t pulseLen = 0;
static uint64_t tTrig = 0, deadAtTrig = 0;

// イベントの受け渡し (割り込み -> loop)
static const uint8_t EVQ = 32;
static Ev evq[EVQ];
static volatile uint8_t  evHead = 0, evTail = 0;
static volatile uint32_t evDropped = 0;

// 自動しきい値
static volatile int calLeft = 0, calMin = ADC_MAX, calMax = 0;

// オシロ
static volatile bool     g_scopeOn = false;
static volatile bool     g_scopeFree = false;
static volatile uint32_t g_scopeEvery = 1000000UL / 3 / TS_US;   // 波形の間隔 [標本]
static volatile int      g_scopeRearmLevel = 195;
static uint16_t ring[256];
static uint32_t ringW = 0, lastScopeW = 0, capTrigW = 0, capPostLeft = 0;
static bool     capPending = false, scopeArmed = false;
static uint16_t frame[SCOPE_N];
static volatile bool frameReady = false;

static inline int clampAdc(int v) { return v < 0 ? 0 : (v > ADC_MAX ? ADC_MAX : v); }

// 山の 3 点 (vprev, vmax, vnext) に放物線を当てた頂点。6 us 間隔の取りこぼしを補う (補正は最大で差の 1/8)
static uint16_t peakEstimate() {
  if (needNext || vmax >= ADC_MAX - 2) return (uint16_t)vmax;   // 右の点が無い・振り切れ
  const float a = (float)vprev, b = (float)vmax, c = (float)vnext;
  const float d = a - 2.0f * b + c;
  if (d > -1.0f) return (uint16_t)vmax;
  float p = b - (a - c) * (a - c) / (8.0f * d);
  if (p > ADC_MAX) p = ADC_MAX;
  return (uint16_t)(p + 0.5f);
}

static void finishPulse(uint64_t tStart) {
  if (tTrig < tStart) return;                       // RESET より前に始まったパルスは数えない
  const uint32_t n = ++g_count;
  const uint8_t h = evHead, next = (uint8_t)((h + 1) % EVQ);
  if (next == evTail) { evDropped++; return; }      // 行は落とすが件数には入れる (コンソールは件数の差で計数率を出す)
  evq[h].n = n;
  evq[h].adc = peakEstimate();
  evq[h].t = tTrig - tStart;
  evq[h].dead = deadAtTrig;
  evHead = next;
}

static inline void scopeStartCapture(uint32_t w) {
  capPending = true; capTrigW = w; capPostLeft = SCOPE_POST; lastScopeW = w;
}

static inline void scopeSample(int v) {
  const uint32_t w = ringW++;
  ring[w & 255] = (uint16_t)v;
  if (capPending) {
    if (--capPostLeft == 0) {
      capPending = false;
      if (!frameReady) {
        const uint32_t s = capTrigW - SCOPE_PRE;
        for (int i = 0; i < SCOPE_N; i++) frame[i] = ring[(s + i) & 255];
        frameReady = true;
      }
    }
    return;
  }
  const uint32_t since = w - lastScopeW;
  if (g_scopeFree) {
    if (since >= g_scopeEvery) scopeStartCapture(w);
  } else if (scopeArmed && v > g_thr && since >= g_scopeEvery) {
    scopeStartCapture(w);
    scopeArmed = false;
  } else if (v <= g_scopeRearmLevel) {
    scopeArmed = true;
  }
}

// 埋まった 1 面を調べる。tFirst = 先頭の標本の時刻 [us]
static void processBuffer(const int16_t* b, uint64_t tFirst) {
  const uint64_t tStart = g_tStart;
  const uint64_t tEndBuf = tFirst + SPAN_US;

  int j0 = 0;                                        // RESET より前の標本は数えない (生きた時間にも死んだ時間にも入れない)
  if (tFirst < tStart) {
    const uint64_t d = (tStart - tFirst + TS_US - 1) / TS_US;
    j0 = d >= (uint64_t)NBUF ? NBUF : (int)d;
  }

  int jb0 = NBUF, jb1 = NBUF;                        // LED などが動いている標本の範囲
  const uint64_t bf = g_blankFrom, bu = g_blankUntil;
  if (bu > tFirst && bf < tEndBuf) {
    jb0 = bf <= tFirst ? 0 : (int)((bf - tFirst) / TS_US);
    jb1 = bu >= tEndBuf ? NBUF : (int)((bu - tFirst + TS_US - 1) / TS_US);
  }

  if (calLeft > 0 && !(NBUF / 2 >= jb0 && NBUF / 2 < jb1)) {
    const int v = clampAdc(b[NBUF / 2]);
    if (v < calMin) calMin = v;
    if (v > calMax) calMax = v;
    calLeft = calLeft - 1;
  }

  const bool scope = g_scopeOn;
  const int thr = g_thr, rearm = thr - TRIG_HYST;
  uint32_t deadN = 0;

  for (int j = 0; j < NBUF; j++) {
    // 速い道: 待ち受け中で、何も動いていない区間は、しきい値を越える点まで読み飛ばす
    if (st == ST_ARMED && !scope && j >= j0 && (j < jb0 || j >= jb1)) {
      const int lim = (j < jb0) ? jb0 : NBUF;
      while (j < lim && b[j] <= thr) j++;
      if (j >= lim) { if (lim > 0) prevV = clampAdc(b[lim - 1]); j = lim - 1; continue; }
      if (j > 0) prevV = clampAdc(b[j - 1]);
    }

    const int v = clampAdc(b[j]);
    if (scope) scopeSample(v);
    if (j < j0) { prevV = v; continue; }

    if (scope || (j >= jb0 && j < jb1)) {            // 数えていない時間
      deadN++;
      if (st != ST_HOLD) st = ST_HOLD;               // 途中のパルスは捨て、一度しきい値の下に戻ってから待つ
      prevV = v;
      continue;
    }

    switch (st) {
      case ST_ARMED:
        if (v > thr) {
          st = ST_PULSE;
          tTrig = tFirst + (uint64_t)j * TS_US;
          deadAtTrig = g_dead + (uint64_t)deadN * TS_US;
          vmax = v; vprev = prevV; needNext = true; pulseLen = 1;
          deadN++;
        }
        break;
      case ST_PULSE:
        deadN++; pulseLen++;
        if (needNext) { vnext = v; needNext = false; }
        if (v > vmax) { vprev = prevV; vmax = v; needNext = true; }
        if (v <= rearm)                         { finishPulse(tStart); st = ST_ARMED; }
        else if (pulseLen >= MAX_PULSE_SAMPLE)  { finishPulse(tStart); st = ST_HOLD; }
        break;
      default:  // ST_HOLD
        deadN++;
        if (v <= rearm) st = ST_ARMED;
        break;
    }
    prevV = v;
  }
  g_dead = g_dead + (uint64_t)deadN * TS_US;
}

extern "C" void SAADC_IRQHandler(void) {
  if (NRF_SAADC->EVENTS_END) {
    NRF_SAADC->EVENTS_END = 0;
    (void)NRF_SAADC->EVENTS_END;
    const uint32_t lo = NRF_TIMER2->CC[1];                 // END の瞬間を PPI で記録した値
    const uint64_t tPrev = g_tLast;
    const uint64_t tEnd = tPrev + (uint32_t)(lo - (uint32_t)tPrev);
    const uint64_t gap = tEnd - tPrev;
    const uint64_t ts = g_tStart;
    if (gap <= SPAN_US + SPAN_US / 2) {
      processBuffer(dmaBuf[g_active], tEnd - SPAN_US);
      if (gap > SPAN_US && tPrev >= ts) g_dead = g_dead + (gap - SPAN_US);   // 面の切り替えの隙間 (数 us)
    } else {
      // 割り込みが 1 面ぶん以上遅れた (フラッシュの消去など)。中身は信用できないので捨て、時間はデッドタイムへ
      g_overruns = g_overruns + 1;
      const uint64_t from = tPrev > ts ? tPrev : ts;
      if (tEnd > from) g_dead = g_dead + (tEnd - from);
      st = ST_HOLD;
      capPending = false;
    }
    g_tLast = tEnd;
  }
  if (NRF_SAADC->EVENTS_STARTED) {
    NRF_SAADC->EVENTS_STARTED = 0;
    (void)NRF_SAADC->EVENTS_STARTED;
    g_active = g_queued;
    g_queued = g_queued ^ 1;
    NRF_SAADC->RESULT.PTR = (uint32_t)dmaBuf[g_queued];   // 次の START で使う面 (レジスタは 2 重化されている)
  }
}

// いまの時刻 [us]。TIMER2 (32 bit) を最後の END の時刻からの差で 64 bit に伸ばす
static uint64_t now64() {
  __disable_irq();
  NRF_TIMER2->TASKS_CAPTURE[2] = 1;
  const uint32_t lo = NRF_TIMER2->CC[2];
  const uint64_t base = g_tLast;
  __enable_irq();
  return base + (uint32_t)(lo - (uint32_t)base);
}

static void acqStart() {
  // TIMER2: 1 MHz で回しっぱなし
  NRF_TIMER2->TASKS_STOP = 1;
  NRF_TIMER2->MODE = TIMER_MODE_MODE_Timer;
  NRF_TIMER2->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  NRF_TIMER2->PRESCALER = 4;                               // 16 MHz / 2^4
  NRF_TIMER2->TASKS_CLEAR = 1;
  NRF_TIMER2->TASKS_START = 1;

  // SAADC: AIN0、ゲイン 1/6、内部基準、取得 3 us、12 bit、内部タイマーで連続
  NRF_SAADC->ENABLE = 0;
  for (int i = 0; i < 8; i++) { NRF_SAADC->CH[i].PSELP = 0; NRF_SAADC->CH[i].PSELN = 0; }
  NRF_SAADC->CH[0].CONFIG =
      (SAADC_CH_CONFIG_RESP_Bypass   << SAADC_CH_CONFIG_RESP_Pos)   |
      (SAADC_CH_CONFIG_RESN_Bypass   << SAADC_CH_CONFIG_RESN_Pos)   |
      (SAADC_CH_CONFIG_GAIN_Gain1_6  << SAADC_CH_CONFIG_GAIN_Pos)   |
      (SAADC_CH_CONFIG_REFSEL_Internal << SAADC_CH_CONFIG_REFSEL_Pos) |
      (SAADC_CH_CONFIG_TACQ_3us      << SAADC_CH_CONFIG_TACQ_Pos)   |
      (SAADC_CH_CONFIG_MODE_SE       << SAADC_CH_CONFIG_MODE_Pos)   |
      (SAADC_CH_CONFIG_BURST_Disabled << SAADC_CH_CONFIG_BURST_Pos);
  NRF_SAADC->CH[0].PSELP = SAADC_CH_PSELP_PSELP_AnalogInput0;
  NRF_SAADC->CH[0].PSELN = SAADC_CH_PSELN_PSELN_NC;
  NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;
  NRF_SAADC->OVERSAMPLE = SAADC_OVERSAMPLE_OVERSAMPLE_Bypass;
  NRF_SAADC->SAMPLERATE = (SAADC_SAMPLERATE_MODE_Timers << SAADC_SAMPLERATE_MODE_Pos) |
                          (SAADC_CC << SAADC_SAMPLERATE_CC_Pos);
  NRF_SAADC->INTENCLR = 0xFFFFFFFFUL;
  NRF_SAADC->ENABLE = 1;

  // オフセットの較正。その後に STOP しておく (較正の直後の START で 1 点書かれる不具合の回避)
  NRF_SAADC->EVENTS_CALIBRATEDONE = 0;
  NRF_SAADC->TASKS_CALIBRATEOFFSET = 1;
  for (uint32_t i = 0; i < 100000 && !NRF_SAADC->EVENTS_CALIBRATEDONE; i++) {}
  NRF_SAADC->EVENTS_CALIBRATEDONE = 0;
  NRF_SAADC->EVENTS_STOPPED = 0;
  NRF_SAADC->TASKS_STOP = 1;
  for (uint32_t i = 0; i < 100000 && !NRF_SAADC->EVENTS_STOPPED; i++) {}
  NRF_SAADC->EVENTS_STOPPED = 0;

  // PPI (SoftDevice が動いているので sd_ppi_* で): END -> 次の面を START、END -> TIMER2 の時刻を記録
  sd_ppi_channel_assign(0, &NRF_SAADC->EVENTS_END, &NRF_SAADC->TASKS_START);
  sd_ppi_channel_assign(1, &NRF_SAADC->EVENTS_END, &NRF_TIMER2->TASKS_CAPTURE[1]);
  sd_ppi_channel_enable_set((1UL << 0) | (1UL << 1));

  g_active = 0; g_queued = 0;
  NRF_SAADC->RESULT.PTR = (uint32_t)dmaBuf[0];
  NRF_SAADC->RESULT.MAXCNT = NBUF;
  NRF_SAADC->EVENTS_END = 0;
  NRF_SAADC->EVENTS_STARTED = 0;
  NRF_SAADC->INTENSET = SAADC_INTENSET_END_Msk | SAADC_INTENSET_STARTED_Msk;
  NVIC_SetPriority(SAADC_IRQn, 3);                         // SoftDevice の予約 (0, 1, 4) を避ける
  NVIC_ClearPendingIRQ(SAADC_IRQn);
  NVIC_EnableIRQ(SAADC_IRQn);

  NRF_TIMER2->TASKS_CAPTURE[2] = 1;
  g_tLast = NRF_TIMER2->CC[2];
  NRF_SAADC->TASKS_START = 1;                              // STARTED の割り込みで次の面を用意する
  for (uint32_t i = 0; i < 100000 && g_queued == 0; i++) {}
  NRF_SAADC->TASKS_SAMPLE = 1;                             // 内部タイマーが動き出し、STOP まで取り続ける
}

// ================================================================ 出力 (USB と BLE の両方へ)
BLEUart bleuart;
static bool usbWasConnected = false;
static uint32_t warnOv = 0, warnDrop = 0;

static void out(const char* s) {
  const size_t n = strlen(s);
  if (Serial) { Serial.write(s, n); Serial.write("\r\n", 2); }
  if (Bluefruit.connected() && bleuart.notifyEnabled()) {
    char buf[600];
    if (n + 1 < sizeof(buf)) {
      memcpy(buf, s, n); buf[n] = '\n';
      bleuart.write((const uint8_t*)buf, n + 1);
    }
  }
}

static char* putU64(char* p, uint64_t v) {
  char tmp[21]; int i = 0;
  do { tmp[i++] = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
  while (i) *p++ = tmp[--i];
  return p;
}
static char* putStr(char* p, const char* s) { while (*s) *p++ = *s++; return p; }

static void outf(const char* fmt, ...) {
  char buf[160];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
  out(buf);
}

// ================================================================ 温度 (ダイ温度、0.1 °C 単位)
static int32_t tempTenths = 0;
static bool tempValid = false;
static unsigned long lastTempMs = 0;

static void serviceTemp(bool force = false) {
  if (!force && millis() - lastTempMs < 2000) return;
  lastTempMs = millis();
  int32_t t4 = 0;                                          // 0.25 °C 単位
  if (sd_temp_get(&t4) == NRF_SUCCESS) {
    tempTenths = (t4 * 25 + (t4 >= 0 ? 5 : -5)) / 10;
    tempValid = true;
  }
}

static char* putTemp(char* p) {
  if (!tempValid) return putStr(p, "nan");
  int32_t t = tempTenths;
  if (t < 0) { *p++ = '-'; t = -t; }
  p = putU64(p, (uint64_t)(t / 10));
  *p++ = '.';
  *p++ = (char)('0' + (int)(t % 10));
  return p;
}

// ================================================================ LED・ブザー・振動
static Adafruit_NeoPixel strip(3, PIN_LED_DIN, NEO_GRB + NEO_KHZ800);
static unsigned long ledOffAt = 0, vibOffAt = 0;

static void ledPower(bool on) {
  if (on) {
    pinMode(PIN_LED_EN, OUTPUT);
    digitalWrite(PIN_LED_EN, LOW);
  } else {
    pinMode(PIN_LED_DIN, OUTPUT);                          // データ線から LED へ回り込まないよう Low にしてから切る
    digitalWrite(PIN_LED_DIN, LOW);
    pinMode(PIN_LED_EN, INPUT);                            // Hi-Z: R9 がゲートを VBAT へ引き上げて消える
  }
}

static void ledFlash(uint32_t rgb) {
  ledPower(true);
  delayMicroseconds(500);                                  // LED の電源が立ち上がるまで
  for (int i = 0; i < 3; i++) strip.setPixelColor(i, rgb);
  strip.show();
}

// 数えるのを止める時間帯 [now, now + ms + 10 ms) を足す。割り込みは最大 1 面ぶん遅れて
// 処理するので、前の時間帯が終わって 2 面ぶん経つまでは新しい時間帯とつなげる (取りこぼし防止)
static void blankFor(uint32_t ms) {
  const uint64_t now = now64();
  const uint64_t until = now + (uint64_t)(ms + SETTLE_MS) * 1000ULL;
  __disable_irq();
  if (g_blankUntil + 2 * SPAN_US < now) g_blankFrom = now;
  if (until > g_blankUntil) g_blankUntil = until;
  __enable_irq();
}

// 波高 -> 0..1 (対数)。v2 と同じ: x = (ln adc - ln thr) / (ln 4095 - ln thr)
static float energyX(int adc) {
  const int thr = cfg.thresh > 1 ? cfg.thresh : 1;
  if (adc <= thr || ADC_MAX <= thr) return 0.0f;
  float x = (logf((float)adc) - logf((float)thr)) / (logf((float)ADC_MAX) - logf((float)thr));
  return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static void actuate(int adc) {
  if (!cfg.led && !cfg.buzzer && !cfg.vib) return;
  const float x = energyX(adc);
  const unsigned beepF = (unsigned)(cfg.beepMin * expf(x * logf((float)cfg.beepMax / (float)cfg.beepMin)) + 0.5f);
  const unsigned vibMs = (unsigned)(cfg.vibMin * expf(x * logf((float)cfg.vibMax / (float)cfg.vibMin)) + 0.5f);
  uint32_t hold = 0;
  if (cfg.led) hold = LED_MS + 1;
  if (cfg.buzzer && cfg.beepMs > hold) hold = cfg.beepMs;
  if (cfg.vib && vibMs > hold) hold = vibMs;
  blankFor(hold);                                          // 動かす前に「数えない」を入れる

  if (cfg.led) {
    const uint16_t hue = (uint16_t)(32768UL + (uint32_t)(x * 21845.0f));   // シアン (弱) -> マゼンタ (強)
    ledFlash(strip.gamma32(strip.ColorHSV(hue, 255, LED_BRIGHT)));
    ledOffAt = millis() + LED_MS;
  }
  if (cfg.buzzer) tone(PIN_BZ_A, beepF, cfg.beepMs);
  if (cfg.vib) {
    digitalWrite(PIN_MOT, HIGH);
    const unsigned long off = millis() + vibMs;
    if (!vibOffAt || (long)(off - vibOffAt) > 0) vibOffAt = off;
  }
}

static void serviceActuators() {
  if (ledOffAt && (long)(millis() - ledOffAt) >= 0) { ledPower(false); ledOffAt = 0; }
  if (vibOffAt && (long)(millis() - vibOffAt) >= 0) { digitalWrite(PIN_MOT, LOW); vibOffAt = 0; }
}

// ================================================================ HV とアンプ
static const char* hvText(uint8_t lv) { return lv == 0 ? "25.9" : (lv == 2 ? "27.9" : "27.1"); }

static void hvApply() {
  if (cfg.hvLevel == 0)      { pinMode(PIN_HV_TRIM, OUTPUT); digitalWrite(PIN_HV_TRIM, HIGH); }
  else if (cfg.hvLevel == 2) { pinMode(PIN_HV_TRIM, OUTPUT); digitalWrite(PIN_HV_TRIM, LOW); }
  else                       { pinMode(PIN_HV_TRIM, INPUT); }
}

static void ampPowerOn() {
  // P1.11 を高駆動の出力にして High (アンプは 150 uA、C7 10 uF の充電もある)
  const uint32_t p = g_ADigitalPinMap[PIN_AMP_PWR];
  NRF_GPIO_Type* port = (p >= 32) ? NRF_P1 : NRF_P0;
  const uint32_t pin = p & 31;
  port->PIN_CNF[pin] = (GPIO_PIN_CNF_DIR_Output << GPIO_PIN_CNF_DIR_Pos) |
                       (GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos) |
                       (GPIO_PIN_CNF_PULL_Disabled << GPIO_PIN_CNF_PULL_Pos) |
                       (GPIO_PIN_CNF_DRIVE_H0H1 << GPIO_PIN_CNF_DRIVE_Pos);
  port->OUTSET = 1UL << pin;
}

// ================================================================ 状態の表示 (v2 と同じ形)
static uint32_t scopeRate = 3;
static int scopeRearmOffset = 5;

static void printThresholds() { outf("THRESH:%d DUTY:0", cfg.thresh); }
static void printPwm()        { out("PWM:0"); }
static void printMode()       { out("MODE:ANALOG"); }
static void printSd()         { out("SD:OFF"); }
static void printExt()        { out("EXT:OFF"); }
static void printOled()       { out(cfg.led ? "OLED:ON" : "OLED:OFF"); }
static void printBuzzer()     { out(cfg.buzzer ? "BUZZER:ON" : "BUZZER:OFF"); }
static void printVib()        { out(cfg.vib ? "VIB:ON" : "VIB:OFF"); }
static void printVibMs()      { outf("VIBMS:%u,%u", cfg.vibMin, cfg.vibMax); }
static void printBeep()       { outf("BEEP:%u,%u,%u", cfg.beepMin, cfg.beepMax, cfg.beepMs); }
static void printAutoMargin() { outf("AUTO_MARGIN:%d", cfg.autoMargin); }
static void printBleName()    { outf("BLENAME:%s", cfg.bleName); }
static void printScope()      { out(g_scopeOn ? "SCOPE:ON" : "SCOPE:OFF"); }
static void printScopeRate()  { outf("SCOPE_RATE:%lu", (unsigned long)scopeRate); }
static void printScopeRearm() { outf("SCOPE_REARM:%d", scopeRearmOffset); }
static void printScopeTrig()  { out(g_scopeFree ? "SCOPE_TRIG:FREE" : "SCOPE_TRIG:NORMAL"); }
static void printHv()         { outf("### HV: %s V (HV_TRIM %s)", hvText(cfg.hvLevel),
                                     cfg.hvLevel == 0 ? "High" : (cfg.hvLevel == 2 ? "Low" : "Hi-Z")); }

static void printBtAddr() {
  uint8_t mac[6] = {0};
  Bluefruit.getAddr(mac);
  outf("BTADDR:%02X:%02X:%02X:%02X:%02X:%02X", mac[5], mac[4], mac[3], mac[2], mac[1], mac[0]);
}

static void printBootHeader() {
  const char* hdr = "##########################################################################################";
  out(hdr);
  outf("### " FW_NAME " v" FW_VERSION " (XIAO nRF52840) - cosmic-ray-detector-keyholder");
  outf("### Signal threshold: %d (Duty 0)", cfg.thresh);
  printMode();
  printSd();
  printExt();
  printOled();
  printVib();
  out("### Trigger: ANALOG only. SIG (amplifier output, no peak-hold) sampled every 6 us; peak = 3-point parabola.");
  out("### OLED switch = the 3 RGB LEDs (no OLED on this board). SD / EXT are not fitted.");
  out("### Temp = nRF52840 die temperature (not ambient). Hum / Press = nan.");
  out("### Deadtime = pulse length + LED/buzzer/vibration on-time + 10 ms + scope + ADC overruns.");
  printHv();
  out("### Event Time[us] ADC[0-4095] Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3");
  out(hdr);
}

// ================================================================ しきい値
static void setThreshold(int t) {
  if (t < 0) t = 0;
  if (t > ADC_MAX) t = ADC_MAX;
  cfg.thresh = (int16_t)t;
  g_thr = t;
  const int r = t - scopeRearmOffset;
  g_scopeRearmLevel = r < 0 ? 0 : r;
}

static void autoThresh() {
  out("### Auto-calibrating threshold...");
  __disable_irq();
  calMin = ADC_MAX; calMax = 0; calLeft = CAL_SAMPLES;
  __enable_irq();
  const unsigned long t0 = millis();
  while (calLeft > 0 && millis() - t0 < 4000) delay(5);
  const int mn = calMin, mx = calMax;
  if (calLeft > 0) {
    calLeft = 0;
    setThreshold(cfg.thresh);                              // 起動時に止めていた計数を、もとのしきい値で戻す
    out("### Auto-threshold calib: timed out (ADC not running?), threshold unchanged.");
    return;
  }
  setThreshold(mx + cfg.autoMargin);
  outf("### Auto-threshold calib: min=%d max=%d margin=%d -> thr=%d", mn, mx, cfg.autoMargin, cfg.thresh);
}

static void resetCounters() {
  const uint64_t now = now64();
  __disable_irq();
  g_tStart = now;
  g_dead = 0;
  g_count = 0;
  evTail = evHead;                                          // 送りかけの行も捨てる
  __enable_irq();
}

// ================================================================ オシロ
static unsigned long scopeEnterMs = 0, lastCommandMs = 0;
static uint32_t scopeEmitted = 0;

static void scopeApplyRate() { g_scopeEvery = 1000000UL / scopeRate / TS_US; }

static void scopeSet(bool on) {
  if (on == g_scopeOn) { printScope(); return; }
  if (on) {
    scopeEnterMs = millis();
    scopeEmitted = 0;
    __disable_irq();
    frameReady = false; capPending = false; scopeArmed = false; lastScopeW = ringW;
    g_scopeOn = true;
    __enable_irq();
    out("### SCOPE: ON - counting is PAUSED while the scope is open.");
    out("###        SIG is the raw amplifier output (this board has no peak-hold).");
    if (g_scopeFree) outf("###        FREE-RUN: no trigger, one window every %lu ms.", (unsigned long)(1000UL / scopeRate));
    else outf("###        trigger above %d, re-arm at or below %d (threshold - %d).",
              cfg.thresh, (int)g_scopeRearmLevel, scopeRearmOffset);
    if (Bluefruit.connected()) out("### WARN: scope over BLE is slow (one waveform = several notifications).");
  } else {
    g_scopeOn = false;
    out("### SCOPE: OFF - counting resumed.");
  }
  printScope();
}

static void serviceScope() {
  if (!g_scopeOn) return;
  if (SCOPE_IDLE_TIMEOUT_MS > 0 && millis() - lastCommandMs > SCOPE_IDLE_TIMEOUT_MS) {
    out("### SCOPE: no command for 60 s, turning the scope OFF to resume counting.");
    scopeSet(false);
    return;
  }
  if (!frameReady) return;
  char line[16 + 40 + SCOPE_N * 6];
  char* p = line;
  p = putStr(p, "WF,");  p = putU64(p, scopeEmitted);
  *p++ = ',';            p = putU64(p, (uint32_t)(millis() - scopeEnterMs));
  p = putStr(p, ",U,");  p = putU64(p, SCOPE_PRE);
  *p++ = ',';            p = putU64(p, SCOPE_N);
  *p++ = ',';            p = putU64(p, TS_NS);
  for (int i = 0; i < SCOPE_N; i++) { *p++ = ','; p = putU64(p, frame[i]); }
  *p = '\0';
  frameReady = false;
  out(line);
  scopeEmitted++;
}

// ================================================================ イベントの行
static void drainEvents() {
  while (evTail != evHead) {
    const Ev e = evq[evTail];
    evTail = (uint8_t)((evTail + 1) % EVQ);
    char line[128];
    char* p = line;
    p = putU64(p, e.n);    *p++ = ' ';
    p = putU64(p, e.t);    *p++ = ' ';
    p = putU64(p, e.adc);  *p++ = ' ';
    p = putU64(p, e.dead); *p++ = ' ';
    p = putTemp(p);
    p = putStr(p, " nan nan 0 0 0 0 0 0");
    *p = '\0';
    out(line);
    actuate(e.adc);
  }
}

// ================================================================ コマンド (v2 と同じ名前)
static bool parseOnOff(const char* a, uint8_t& dst) {
  if (strcmp(a, "ON") == 0)  { dst = 1; return true; }
  if (strcmp(a, "OFF") == 0) { dst = 0; return true; }
  return false;
}

static void printStat() {
  const uint64_t now = now64();
  __disable_irq();
  const uint64_t ts = g_tStart, dead = g_dead;
  const uint32_t n = g_count, ov = g_overruns, dr = evDropped;
  __enable_irq();
  char line[200]; char* p = line;
  p = putStr(p, "### STAT count=");      p = putU64(p, n);
  p = putStr(p, " elapsed_us=");          p = putU64(p, now > ts ? now - ts : 0);
  p = putStr(p, " dead_us=");             p = putU64(p, dead);
  p = putStr(p, " overruns=");            p = putU64(p, ov);
  p = putStr(p, " dropped_lines=");       p = putU64(p, dr);
  p = putStr(p, " thr=");                 p = putU64(p, (uint32_t)cfg.thresh);
  p = putStr(p, " hv=");                  p = putStr(p, hvText(cfg.hvLevel));
  *p = '\0';
  out(line);
}

static void printHelp() {
  out("### Commands (same names as the v2 board):");
  out("###  GET_THRESH | SET_THRESH:<0-4095> | AUTO_THRESH[:<margin>] | GET/SET_AUTO_MARGIN[:<n>] | RESET");
  out("###  GET/SET_OLED (= LEDs) | GET/SET_BUZZER | GET/SET_VIB :ON|OFF | GET/SET_BEEP:<min>,<max>[,<ms>] | BEEP_TEST");
  out("###  GET/SET_VIB_MS:<min>,<max> | VIB_TEST | GET/SET_BLENAME:<name> | GET_BTADDR");
  out("###  SET_SCOPE:ON|OFF | SET_SCOPE_RATE:<1-20> | SET_SCOPE_TRIG:NORMAL|FREE | SET_SCOPE_REARM:<n>");
  out("###  MuonFob only: GET_HV | SET_HV:25.9|27.1|27.9 | GET_STAT | HELP");
}

static void runCommand(const char* cmd) {
  lastCommandMs = millis();

  if (strncmp(cmd, "SET_THRESH:", 11) == 0) {
    int sig;
    if (sscanf(cmd + 11, "%d", &sig) == 1 && sig >= 0 && sig <= ADC_MAX) { setThreshold(sig); cfgSave(); }
    printThresholds();
  } else if (strcmp(cmd, "GET_THRESH") == 0) {
    printThresholds();
  } else if (strncmp(cmd, "SET_PWM:", 8) == 0 || strncmp(cmd, "AUTO_PWM", 8) == 0) {
    out("### MuonFob has no comparator threshold (ANALOG trigger only).");
    printPwm();
  } else if (strcmp(cmd, "GET_PWM") == 0) {
    printPwm();
  } else if (strcmp(cmd, "AUTO_THRESH") == 0) {
    autoThresh(); cfgSave(); printThresholds();
  } else if (strncmp(cmd, "AUTO_THRESH:", 12) == 0) {
    int m;
    if (sscanf(cmd + 12, "%d", &m) == 1) cfg.autoMargin = (int16_t)(m < 0 ? 0 : (m > ADC_MAX ? ADC_MAX : m));
    autoThresh(); cfgSave(); printThresholds(); printAutoMargin();
  } else if (strcmp(cmd, "RESET") == 0) {
    resetCounters();
    out("RESET:OK");
  } else if (strcmp(cmd, "GET_AUTO_MARGIN") == 0) {
    printAutoMargin();
  } else if (strncmp(cmd, "SET_AUTO_MARGIN:", 16) == 0) {
    int m;
    if (sscanf(cmd + 16, "%d", &m) == 1) { cfg.autoMargin = (int16_t)(m < 0 ? 0 : (m > ADC_MAX ? ADC_MAX : m)); cfgSave(); }
    printAutoMargin();
  } else if (strncmp(cmd, "SET_MODE:", 9) == 0) {
    if (strcmp(cmd + 9, "ANALOG") != 0) out("### MuonFob: only the ANALOG trigger is available (no comparator).");
    printMode();
  } else if (strcmp(cmd, "GET_MODE") == 0) {
    printMode();
  } else if (strncmp(cmd, "SET_SD:", 7) == 0) {
    out("### MuonFob: no microSD on this board."); printSd();
  } else if (strcmp(cmd, "GET_SD") == 0) {
    printSd();
  } else if (strncmp(cmd, "SET_EXT:", 8) == 0) {
    out("### MuonFob: no external inputs on this board."); printExt();
  } else if (strcmp(cmd, "GET_EXT") == 0) {
    printExt();
  } else if (strncmp(cmd, "SET_OLED:", 9) == 0) {
    if (parseOnOff(cmd + 9, cfg.led)) { cfgSave(); if (!cfg.led) { ledPower(false); ledOffAt = 0; } }
    printOled();
  } else if (strcmp(cmd, "GET_OLED") == 0) {
    printOled();
  } else if (strncmp(cmd, "SET_BUZZER:", 11) == 0) {
    if (parseOnOff(cmd + 11, cfg.buzzer)) { cfgSave(); if (!cfg.buzzer) noTone(PIN_BZ_A); }
    printBuzzer();
  } else if (strcmp(cmd, "GET_BUZZER") == 0) {
    printBuzzer();
  } else if (strncmp(cmd, "SET_VIB:", 8) == 0) {
    if (parseOnOff(cmd + 8, cfg.vib)) { cfgSave(); if (!cfg.vib) { digitalWrite(PIN_MOT, LOW); vibOffAt = 0; } }
    printVib();
  } else if (strcmp(cmd, "GET_VIB") == 0) {
    printVib();
  } else if (strncmp(cmd, "SET_VIB_MS:", 11) == 0) {
    int a = 0, b = 0;
    if (sscanf(cmd + 11, "%d,%d", &a, &b) == 2 && a >= 1 && b > a && b <= (int)VIB_MS_LIMIT) {
      cfg.vibMin = (uint16_t)a; cfg.vibMax = (uint16_t)b; cfgSave();
    }
    printVibMs();
  } else if (strcmp(cmd, "GET_VIB_MS") == 0) {
    printVibMs();
  } else if (strcmp(cmd, "VIB_TEST") == 0) {
    const unsigned mid = (unsigned)(sqrtf((float)cfg.vibMin * cfg.vibMax) + 0.5f);
    const unsigned d[3] = { cfg.vibMin, mid, cfg.vibMax };
    blankFor(d[0] + d[1] + d[2] + 600);
    for (int i = 0; i < 3; i++) { digitalWrite(PIN_MOT, HIGH); delay(d[i]); digitalWrite(PIN_MOT, LOW); delay(200); }
    vibOffAt = 0;
    printVibMs();
  } else if (strncmp(cmd, "SET_BEEP:", 9) == 0) {
    int fmin = 0, fmax = 0, ms = -1;
    const int n = sscanf(cmd + 9, "%d,%d,%d", &fmin, &fmax, &ms);
    if (n >= 2 && fmin >= 50 && fmax > fmin && fmax <= (int)BEEP_FREQ_LIMIT_HZ) {
      cfg.beepMin = (uint16_t)fmin; cfg.beepMax = (uint16_t)fmax;
      if (n == 3 && ms >= 1 && ms <= 500) cfg.beepMs = (uint16_t)ms;
      cfgSave();
    }
    printBeep();
  } else if (strcmp(cmd, "GET_BEEP") == 0) {
    printBeep();
  } else if (strcmp(cmd, "BEEP_TEST") == 0) {
    const unsigned mid = (unsigned)(sqrtf((float)cfg.beepMin * cfg.beepMax) + 0.5f);
    const unsigned f[3] = { cfg.beepMin, mid, cfg.beepMax };
    blankFor(3 * 200);
    for (int i = 0; i < 3; i++) { tone(PIN_BZ_A, f[i]); delay(200); }
    noTone(PIN_BZ_A);
    printBeep();
  } else if (strncmp(cmd, "SET_SCOPE:", 10) == 0) {
    if (strcmp(cmd + 10, "ON") == 0) scopeSet(true);
    else if (strcmp(cmd + 10, "OFF") == 0) scopeSet(false);
    else printScope();
  } else if (strcmp(cmd, "GET_SCOPE") == 0) {
    printScope();
  } else if (strncmp(cmd, "SET_SCOPE_RATE:", 15) == 0) {
    const int r = atoi(cmd + 15);
    if (r >= 1 && r <= (int)SCOPE_RATE_MAX) { scopeRate = (uint32_t)r; scopeApplyRate(); }
    printScopeRate();
  } else if (strcmp(cmd, "GET_SCOPE_RATE") == 0) {
    printScopeRate();
  } else if (strncmp(cmd, "SET_SCOPE_REARM:", 16) == 0) {
    int v;
    if (sscanf(cmd + 16, "%d", &v) == 1 && v >= 0 && v <= ADC_MAX) { scopeRearmOffset = v; setThreshold(cfg.thresh); }
    printScopeRearm();
  } else if (strcmp(cmd, "GET_SCOPE_REARM") == 0) {
    printScopeRearm();
  } else if (strncmp(cmd, "SET_SCOPE_TRIG:", 15) == 0) {
    if (strcmp(cmd + 15, "FREE") == 0) g_scopeFree = true;
    else if (strcmp(cmd + 15, "NORMAL") == 0) g_scopeFree = false;
    printScopeTrig();
  } else if (strcmp(cmd, "GET_SCOPE_TRIG") == 0) {
    printScopeTrig();
  } else if (strcmp(cmd, "GET_BLENAME") == 0) {
    printBleName();
  } else if (strcmp(cmd, "GET_BTADDR") == 0) {
    printBtAddr();
  } else if (strncmp(cmd, "SET_BLENAME:", 12) == 0) {
    const char* nm = cmd + 12;
    const size_t len = strlen(nm);
    bool ok = len > 0 && len <= BLE_NAME_MAX;
    for (size_t i = 0; ok && i < len; i++) if (nm[i] < 0x20 || nm[i] > 0x7E) ok = false;
    if (ok) {
      strncpy(cfg.bleName, nm, BLE_NAME_MAX);
      cfg.bleName[BLE_NAME_MAX] = '\0';
      cfgSave();
      printBleName();
      out("### BLE name saved. Restarting in 1s...");
      delay(1000);
      NVIC_SystemReset();
    } else {
      out("### BLE name invalid (1-24 printable ASCII chars).");
      printBleName();
    }
  } else if (strcmp(cmd, "GET_HV") == 0) {
    printHv();
  } else if (strncmp(cmd, "SET_HV:", 7) == 0) {
    const char* a = cmd + 7;
    int lv = -1;
    if (strcmp(a, "25.9") == 0 || strcmp(a, "0") == 0) lv = 0;
    else if (strcmp(a, "27.1") == 0 || strcmp(a, "1") == 0) lv = 1;
    else if (strcmp(a, "27.9") == 0 || strcmp(a, "2") == 0) lv = 2;
    if (lv >= 0) {
      cfg.hvLevel = (uint8_t)lv; hvApply(); cfgSave();
      blankFor(50);                                         // HV が落ち着くまで数えない
      out("### HV changed: run AUTO_THRESH after a few seconds (the gain moved).");
    } else {
      out("### SET_HV: use 25.9, 27.1 or 27.9");
    }
    printHv();
  } else if (strcmp(cmd, "GET_STAT") == 0) {
    printStat();
  } else if (strcmp(cmd, "HELP") == 0) {
    printHelp();
  } else if (cmd[0]) {
    outf("### Unknown command: %s (HELP for the list)", cmd);
  }
}

static void feed(CmdLine& L, char c) {
  if (c == '\n' || c == '\r') {
    if (L.overflow) {
      outf("### ERROR: command too long (max %u chars), ignored.", (unsigned)(CMD_BUF - 1));
    } else if (L.len) {
      L.buf[L.len] = '\0';
      while (L.len && L.buf[L.len - 1] == ' ') L.buf[--L.len] = '\0';
      runCommand(L.buf);
    }
    L.len = 0; L.overflow = false;
    return;
  }
  if (L.len < CMD_BUF - 1) L.buf[L.len++] = c; else L.overflow = true;
}

static void pollCommands() {
  while (Serial.available()) feed(usbLine, (char)Serial.read());
  while (bleuart.available()) feed(bleLine, (char)bleuart.read());
}

// ================================================================ BLE
static void onConnect(uint16_t) { bleLine.len = 0; bleLine.overflow = false; }
static void onDisconnect(uint16_t, uint8_t) { bleLine.len = 0; bleLine.overflow = false; }

static void bleStart() {
  Bluefruit.autoConnLed(false);                            // XIAO の青 LED は点けない (光と電池)
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  Bluefruit.begin();
  Bluefruit.setTxPower(0);

  if (!cfg.bleName[0]) {                                   // 既定の名前: MuonFob-XXXX (アドレスの下 4 桁)
    uint8_t mac[6] = {0};
    Bluefruit.getAddr(mac);
    snprintf(cfg.bleName, sizeof(cfg.bleName), "MuonFob-%02X%02X", mac[1], mac[0]);
  }
  Bluefruit.setName(cfg.bleName);
  Bluefruit.Periph.setConnectCallback(onConnect);
  Bluefruit.Periph.setDisconnectCallback(onDisconnect);
  bleuart.begin();

  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addName();                         // コンソールは名前で探す
  Bluefruit.ScanResponse.addService(bleuart);              // NUS の UUID は応答パケットへ (名前の場所を空ける)
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(160, 1600);            // 100 ms -> 30 s 後から 1 s
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);
}

// ================================================================ setup / loop
void setup() {
  // 先に安全な状態へ: 昇圧・モーター・圧電は止め、LED の電源は切る
  pinMode(PIN_HV_EN, OUTPUT);   digitalWrite(PIN_HV_EN, LOW);
  pinMode(PIN_MOT, OUTPUT);     digitalWrite(PIN_MOT, LOW);
  pinMode(PIN_BZ_A, OUTPUT);    digitalWrite(PIN_BZ_A, LOW);
  pinMode(PIN_BZ_B, OUTPUT);    digitalWrite(PIN_BZ_B, LOW);
  ledPower(false);

  // 電池電圧の分圧の下側 (P0.14)。コアは起動時に High にするが、High のまま充電すると分圧の中点 P0.31 が
  // ピンの上限 (3.6 V) 近くまで上がる。Seeed の注意に従って Low にする (分圧に流れるのは 3 µA ほど)。
  pinMode(VBAT_ENABLE, OUTPUT); digitalWrite(VBAT_ENABLE, LOW);

  Serial.begin(115200);
  Serial.println("\nBooting " FW_NAME " v" FW_VERSION "...");

  cfgLoad();
  setThreshold(cfg.thresh);
  g_thr = ADC_MAX;                                         // 自動しきい値が終わるまでは数えない (起動の過渡で行が詰まらないように)
  scopeApplyRate();
  bleStart();

  // SAADC の内部タイマーと TIMER2 は HFCLK で動く。時刻を正確にするため水晶 (HFXO) を常に使う
  sd_clock_hfclk_request();
  for (int i = 0; i < 100; i++) {
    uint32_t running = 0;
    sd_clock_hfclk_is_running(&running);
    if (running) break;
    delay(1);
  }

  ampPowerOn();
  hvApply();
  digitalWrite(PIN_HV_EN, HIGH);                           // 昇圧を入れる (27.1 V 既定)

  strip.begin();
  ledFlash(strip.Color(0, LED_BRIGHT, LED_BRIGHT));        // 起動の合図
  delay(150);
  ledPower(false);

  acqStart();
  delay(400);                                              // HV (R4 C4) とアンプ (C7) が落ち着くまで

  Serial.println("### Auto-calibrating threshold on boot...");
  const int16_t savedThr = cfg.thresh;
  autoThresh();
  if (cfg.thresh != savedThr) cfgSave();                   // 変わったときだけ書く (フラッシュの寿命)
  serviceTemp(true);
  resetCounters();                                         // ここから数える
  printBootHeader();
  lastCommandMs = millis();
  usbWasConnected = (bool)Serial;
  warnOv = g_overruns;                                     // 起動中のフラッシュ書き込みのぶんは警告しない
  warnDrop = evDropped;
}

void loop() {
  pollCommands();
  drainEvents();
  serviceScope();
  serviceActuators();
  serviceTemp();

  // USB を開いたとき (DTR が立ったとき)、起動時の見出しを見ていないコンソールのためにもう一度出す
  const bool usb = (bool)Serial;
  if (usb && !usbWasConnected) printBootHeader();
  usbWasConnected = usb;

  static unsigned long lastWarnMs = 0;
  if (millis() - lastWarnMs > 5000) {
    const uint32_t ov = g_overruns, dr = evDropped;
    if (ov != warnOv) { outf("### WARN: ADC buffer overrun x%lu (counted as deadtime).", (unsigned long)(ov - warnOv)); warnOv = ov; }
    if (dr != warnDrop) { outf("### WARN: %lu event lines dropped (queue full); the count still includes them.", (unsigned long)(dr - warnDrop)); warnDrop = dr; }
    lastWarnMs = millis();
  }

  delay(1);
}
