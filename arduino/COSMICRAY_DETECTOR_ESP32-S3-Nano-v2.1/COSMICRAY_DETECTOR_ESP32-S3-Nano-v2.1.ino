/*
  Accel Kitchen Cosmic Detector - ESP32-S3-Nano Version (v2.1 board)
  - https://accel-kitchen.com/
  - info@accel-kitchen.com

  Target board  : Arduino Nano ESP32 (ESP32-S3)
                  Tools -> Pin Numbering -> "By GPIO number (legacy)" が必須（FW-04）
  Target circuit: cosmic-ray-detector v2.1（cosmic-ray-detector.kicad_sch、review.html 改訂 5）

  ============================================================================
  v2 ファームからの変更（括弧は review.html の指摘番号）
  ============================================================================
  回路の変更に合わせたもの
    - ピン割り当てを v2.1 に合わせた（FW-01）。Trigger は D8、HV_MON は D2、
      ブザーは A6、microSD のカード検出は D10、ANA_IN3 は A3。
      ピークホールドを撤去したので TriggerReset（旧 D8）はない。
    - コンパレータのしきい値 VTH は MCP4728 の ch A、ベースラインの持ち上げは
      ch C（R38 100 kΩ 経由で AMP_IN へ）。ch B・ch D と D0・D1 は使わない。
      HV は 29.0 V 固定・常時オンなのでファームからは触らない（監視だけ）。
    - A0 はピークホールドの値ではなく整形パルス（τ 47 µs、ピークはトリガの
      約 46 µs 後）。ADC1 を DMA（83.3 kHz、12 µs 間隔）で常時取り込み、
      トリガの時刻からピークを探す（FW-06）。直前の点の平均をベースライン
      として引くので、ダークパルスによるゆっくりした揺れも一部消える（AN-11）。

  起動と較正
    - 起動時は DAC の ch A・ch C を書いてから Trigger の割り込みを有効にする。
      MCP4728 の工場出荷値（ch A = 0 V）のままだとコンパレータが反転し続ける（FW-01）。
    - ch C の値は、2.048 V とその 0.6 V 下（低ゲインでは 0.2 V 下）で A0 の静止値を測った傾きから
      「+90 mV 持ち上がる値」を決め、A0 が 55 mV 以上あるか確かめる（AN-10・AN-08）。
      決めた ch A・ch C は MCP4728 の EEPROM にも書く（電源投入直後から正しい値になる）。
    - 較正は初回とコマンド（CALIBRATE ほか）のときだけ。以後は保存値を使い、
      起動時はゲインの測り直しと A0 の静止値の確認だけをする（FW-07）。

  構造の変更
    - BLE のコマンドは受信コールバックでキューに積み、loop() で実行する（FW-02・FW-03）。
    - 出力はリングバッファに積んで loop() で少しずつ送る。BLE は MTU 単位、
      SD の flush は 1 秒ごと（FW-09）。loop() が止まっても、トリガは割り込みが、
      波形は DMA が拾っているので、計数は止まらない。
    - COIN_OUT は Trigger の割り込みで立て、GPTimer で 100 µs 後に落とす。
      DIG_IN もエッジの時刻を割り込みで取り、|Δt| < 窓 で同時と判定して Δt もログに残す（FW-05）。
    - 時刻は esp_timer_get_time()（64 bit µs）（FW-10）。
    - デッドタイムは「1 イベントあたりの整形パルスの長さ（300 µs）」と
      「較正・HV の読み取り・DMA のあふれで測れなかった区間」の和（FW-08）。
    - HV_MON を読み、範囲外なら警告する（HV-04）。
    - microSD のカード検出（D10）を読み、抜けたら記録を止める（MC-06）。
    - コマンドは 64 文字まで。あふれた行は実行しない（FW-12）。ループのウォッチドッグを有効にした。

  ログの 1 行（FMT:3、空白区切り。先頭 13 列は v2 と同じ並び）
    Event Time[us] ADC Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3
    Ana1 Ana2 Ana3 Base[ADC] Peak[mV] PeakT[us] Flags Dt1[us] Dt2[us] Dt3[us]
      ADC   : 整形パルスの高さ（ピーク − 直前のベースライン、ADC カウント）
      Peak  : 同じ高さを ADC の較正で mV にしたもの
      PeakT : ピークのトリガからの時刻（約 46 µs になるはず）
      Flags : 1=前後のパルスと重なり 2=ADC 飽和 4=窓の端でピーク 8=ANALOG トリガ
              16=ベースラインが 55 mV 未満（AN-10 の余裕不足）

  Library requirements:
    1. Adafruit SSD1306
    2. Adafruit GFX Library
    3. Adafruit BME280 Library  (+ Adafruit Unified Sensor)
    4. ESP32 Arduino Core 3.x (BLE, Preferences, esp_adc, gptimer)
*/

#include <Arduino.h>
// Serial の中身はボードの設定で変わる。"ESP32S3 Dev Module" は HWCDC（USB-Serial-JTAG）、
// "Arduino Nano ESP32" は USBCDC（TinyUSB）。USB 送信の手当て（usbWatch）は HWCDC だけのもの。
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
#define SERIAL_IS_HWCDC 1
#include "hal/usb_serial_jtag_ll.h"
#else
#define SERIAL_IS_HWCDC 0
#endif
#include <Adafruit_SSD1306.h>
#include <Adafruit_GFX.h>
#include <Adafruit_BME280.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <math.h>
#include <stdarg.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include "esp_adc/adc_continuous.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "driver/gptimer.h"
#include "driver/pulse_cnt.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_err.h"
#include "freertos/stream_buffer.h"

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || (ESP_ARDUINO_VERSION_MAJOR < 3)
#error "ESP32 Arduino Core 3.x が必要です。"
#endif

// ピン番号はすべて GPIO 番号で書いている。DMA・GPTimer・GPIO の API は GPIO 番号を
// 取るので、Arduino のピン番号に読み替えるビルドでは正しく動かない（FW-04）。
#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
#error "Tools -> Pin Numbering -> By GPIO number (legacy) を選んでください（review.html FW-04）。"
#endif

#define FW_VERSION "2.1.3"
#define BOARD_REV  "v2.1"
static constexpr int LOG_FORMAT = 3;

// ==========================================
//   型（Arduino の自動プロトタイプより前に置く）
// ==========================================
// 変換 [gA, gB] のうち、あるチャンネルの点の平均と最大値
struct ChScan {
  int    n = 0;
  float  mean = 0.0f;
  int    maxv = -1;
  int64_t maxg = 0;
};

// A0 の静止値の分布（生の値のヒストグラムから求める）
struct A0Stats {
  uint32_t n = 0;
  float meanMv = NAN, rmsMv = NAN, trimMv = NAN, trimRaw = NAN;
  int p2 = 0, p50 = 0, p98 = 0, minv = 0, maxv = 0;
  uint32_t zeros = 0;
};

// コマンドの 1 行（64 文字まで）
struct LineBuf {
  char buf[65];
  int idx = 0;
  bool overflow = false;
};

// ==========================================
//   ピン割り当て（v2.1 基板、GPIO 番号）
// ==========================================
static constexpr int A0_SIG_PIN    = 1;   // A0  ANA_OUT（整形出力）  ADC1_CH0
static constexpr int ANA_IN_PINS[3] = { 2, 3, 4 };  // A1..A3 ANA_IN1..3  ADC1_CH1..3
static constexpr int HV_MON_PIN    = 5;   // D2  HV_MON = HV / 11       ADC1_CH4
static constexpr int LED_PIN       = 6;   // D3  LED1
static constexpr int DIG_IN_PINS[3] = { 9, 8, 7 };  // D6, D5, D4 = DIG_IN1..3
static constexpr int COIN_OUT_PIN  = 10;  // D7  COIN_OUT -> J3
static constexpr int TRIGGER_PIN   = 17;  // D8  コンパレータ出力
static constexpr int SD_CS_PIN     = 18;  // D9
static constexpr int SD_CD_PIN     = 21;  // D10 カード検出（SWB は GND。内部プルアップで読む）
static constexpr int SD_MOSI_PIN   = 38;  // D11
static constexpr int SD_MISO_PIN   = 47;  // D12
static constexpr int SD_SCK_PIN    = 48;  // D13（Nano 上の LED も光る）
static constexpr int I2C_SDA_PIN   = 11;  // A4  BME280 0x76 / OLED 0x3C / MCP4728 0x60
static constexpr int I2C_SCL_PIN   = 12;  // A5
static constexpr int BUZZER_PIN    = 13;  // A6
static constexpr int VIB_PIN       = 14;  // A7  Q2 のゲート
// D0(GPIO44)・D1(GPIO43) は空き（UART0 と兼用。MC-05）。B0(GPIO46)・B1(GPIO0) はストラッピング。

#if defined(ARDUINO_NANO_ESP32)
static_assert(A0 == A0_SIG_PIN && A3 == 4 && D2 == HV_MON_PIN && D8 == TRIGGER_PIN &&
              D10 == SD_CD_PIN && A6 == BUZZER_PIN, "GPIO 番号のビルドになっていない（FW-04）");
#endif

static constexpr adc_channel_t A0_ADC_CH  = ADC_CHANNEL_0;
static constexpr adc_channel_t HV_ADC_CH  = ADC_CHANNEL_4;

static constexpr uint32_t SD_SPI_FREQ_HZ = 4000000;

// ==========================================
//   回路の定数（review.html 付録 B）
// ==========================================
static constexpr float OFS_INJECT     = 0.0015f;  // ch C -> AMP_IN の注入率（(R4+R12)/(R38+R4+R12)）。出力では x G
// ch C で持ち上げる量（AN-10）。改訂 5 では 50 mV だったが、実機 2 枚（×31・×50）を遮光すると
// ch C = 0 のときの A0 は約 −20 mV（0 V より下に行こうとする）で、+50 mV では A0 が 30 mV 前後にしかならない。
// 57.5 mV への足し増しで 55 mV にぎりぎり届くだけで、測りのばらつきで CALIBRATE が失敗した（2026-11-21）。
// +90 mV なら A0 は 70 mV 前後になり、足し増し無しで 55 mV を越える
static constexpr float LIFT_MV_DEFAULT = 90.0f;
static constexpr float BASE_MIN_MV    = 55.0f;    // TP2・TP3 の静止電圧の下限（これ未満で 0.1 MIP が欠け始める）
static constexpr float BASE_TOPUP_MV  = 57.5f;    // 足りないときに足す先（55〜60 mV の中央）
static constexpr float COMP_HYST_MV   = 22.0f;    // コンパレータの外付けヒステリシス（3.3 V x R35/(R35+R36)）
static constexpr float HV_K_DEFAULT   = 11.0f;    // HV = V(HV_MON) x 11（R50 1 MΩ、R51 100 kΩ）
static constexpr float HV_MIN_V       = 27.0f;    // 29.0 V ± 部品の誤差。外れたら警告
static constexpr float HV_MAX_V       = 31.0f;
static constexpr int   SHAPING_TAU_US = 47;

// ==========================================
//   ADC（DMA）
// ==========================================
static constexpr int      ADC_BITS = 12;
static constexpr int      ADC_MAX  = (1 << ADC_BITS) - 1;   // 4095
static constexpr uint32_t ADC_FS_HZ = 83333;                // ESP32-S3 の連続モードの上限（12 µs/点）
static constexpr uint32_t FRAME_RESULTS = 64;               // 1 フレーム = 64 変換 = 0.77 ms
static constexpr uint32_t FRAME_BYTES   = FRAME_RESULTS * SOC_ADC_DIGI_RESULT_BYTES;
static constexpr uint32_t POOL_BYTES    = 32768;            // ドライバのプール = 8192 変換 ≈ 98 ms
static constexpr uint32_t CONV_RING     = 16384;            // 自前のリング ≈ 197 ms（2 のべき乗）
static constexpr uint32_t CONV_RING_MASK = CONV_RING - 1;
static constexpr uint16_t CONV_INVALID  = 0xFFFF;

// イベントの窓（トリガ時刻からの µs）。τ 47 µs の整形パルスはピークが +46 µs、1 % まで 290 µs。
static constexpr int BASE_FROM_US     = 144;  // ベースライン: [-144, -24] µs の A0 の平均
static constexpr int BASE_TO_US       = 24;   // トリガの割り込みが遅れても立ち上がりの点が入らないよう 2 点空ける
static constexpr int PEAK_FROM_US     = 12;   // ピーク: [-12, +120] µs の A0 の最大値
static constexpr int PEAK_TO_US       = 120;
static constexpr int SWBASE_FROM_US   = 204;  // ANALOG（ソフト）トリガは立ち上がりの途中で掛かるので早めに切る
static constexpr int SWBASE_TO_US     = 60;
static constexpr int EXT_BASE_FROM_US = 250;  // 外部の ANA_IN: 相手のトリガは前後どちらにもずれうる
static constexpr int EXT_BASE_TO_US   = 60;
static constexpr int EXT_PEAK_FROM_US = 50;
static constexpr int EXT_PEAK_TO_US   = 200;
static constexpr int PRE_NEEDED_US    = 260;  // 再開直後にこれより前のデータが要る
static constexpr uint32_t EVENT_DEAD_US = 300;  // 1 イベントのデッドタイム（パルスが 1 % まで戻る時間）
static constexpr int PILEUP_BEFORE_US = 400;
static constexpr int PILEUP_AFTER_US  = 150;
// トリガからこの時間 [us] までの再エッジは、同じパルスの続きとみなして Flags の 1 を付けない。
// CsI のように長く光る結晶では、減っていく光でコンパレータが何度も鳴るため（SET_PILEUP_MIN で変える）。
static constexpr int PILEUP_MIN_DEFAULT_US = 3;
static int pileupMinUs = PILEUP_MIN_DEFAULT_US;

// オシロ（WF 行）。計数を止めずに、トリガの掛かったイベントの A0 を出す。
static constexpr int SCOPE_PRE  = 32;
static constexpr int SCOPE_POST = 128;
static constexpr uint32_t SCOPE_RATE_MAX = 20;

// ==========================================
//   しきい値・較正
// ==========================================
static constexpr int      SIG_THRESH_DEFAULT  = 12;   // ADC カウント（ベースラインからの高さ）
static constexpr int      AUTO_MARGIN_DEFAULT = 10;
static constexpr uint32_t AUTO_VTH_TARGET_DEFAULT = 50;   // [edges/s] これ以下なら「静か」
static constexpr float    AUTO_VTH_MARGIN_DEFAULT = 4.0f; // [mV] ニーからの余裕
static constexpr uint16_t VTH_SAFE_CODE   = 4000;     // 2000 mV。較正前でもトリガが走らない値
static constexpr uint16_t OFS_DEFAULT_CODE = 3182;    // 1591 mV（x21 で +50 mV）

// ==========================================
//   その他の設定
// ==========================================
const byte OLED = 1;
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_BME280 bme;
bool bmeReady = false;
bool oledReady = false;

static constexpr unsigned long DISPLAY_INTERVAL_MS = 2000;
static constexpr unsigned long TEMP_READ_INTERVAL_MS = 2000;
static constexpr unsigned long SD_FLUSH_INTERVAL_MS = 1000;
static constexpr unsigned long HV_INTERVAL_MS = 60000;
static constexpr unsigned long LED_BLINK_MS = 20;
static constexpr unsigned int  COIN_OUT_PULSE_US = 100;
static constexpr uint16_t COIN_WIN_DEFAULT_US = 100;
static constexpr uint16_t COIN_WIN_MAX_US = 10000;

// ブザー・振動（v2 と同じ。波高の対数で音程と振動時間を決める）
unsigned int  beepFreqMinHz = 500;
unsigned int  beepFreqMaxHz = 4000;
unsigned long beepMs = 25;
static constexpr unsigned int BEEP_FREQ_LIMIT_HZ = 20000;
unsigned int vibMinMs = 20;
unsigned int vibMaxMs = 120;
static constexpr unsigned int VIB_MS_LIMIT = 500;

enum TriggerMode : uint8_t {
  TRIGGER_MODE_DIGITAL_ONLY = 0,   // コンパレータ（既定）
  TRIGGER_MODE_DUAL = 1,           // コンパレータ + 波高が SIGNAL_THRESHOLD 以上
  TRIGGER_MODE_ANALOG_ONLY = 2,    // A0 の DMA の流れに対するソフトのしきい値
};

// ==========================================
//   BLE UART Service (Nordic UART Service)
// ==========================================
#define SERVICE_UUID "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

BLEServer* pServer = nullptr;
BLECharacteristic* pTxCharacteristic = nullptr;
volatile bool bleDeviceConnected = false;
bool bleOldDeviceConnected = false;
unsigned long bleReadvertiseAtMs = 0;
static StreamBufferHandle_t bleRxStream = nullptr;
static volatile bool bleTxFailed = false;
static constexpr size_t BLE_NAME_MAX = 24;
char bleName[BLE_NAME_MAX + 1] = "CosmicRay";

// ==========================================
//   設定値（Preferences に保存）
// ==========================================
Preferences prefs;
int SIGNAL_THRESHOLD = SIG_THRESH_DEFAULT;
int autoMargin = AUTO_MARGIN_DEFAULT;
TriggerMode triggerMode = TRIGGER_MODE_DIGITAL_ONLY;
bool sdEnabled   = true;
bool extEnabled  = true;
bool oledEnabled = true;
// ブザーは既定で OFF。ノイズに近いしきい値では毎秒数十回鳴り続けてうるさく、鳴らす音が
// アナログ段に回り込んで自分で数える心配もまだ確かめていない（FW-11）。使う人が SET_BUZZER:ON で入れる
bool buzzerEnabled = false;
bool vibEnabled = true;
uint16_t vthCode = VTH_SAFE_CODE;     // MCP4728 ch A（0.5 mV/LSB）
uint16_t ofsCode = OFS_DEFAULT_CODE;  // MCP4728 ch C
bool     dacCalibrated = false;       // 一度でも CALIBRATE を通したか
float    ofsSlope = 0.0f;             // A0 の静止値の ch C に対する傾き [mV/mV]（0 = 未測定）
float    liftMv = LIFT_MV_DEFAULT;
float    hvK = HV_K_DEFAULT;
uint8_t  extAnaCount = 0;             // 外部の ANA_IN を DMA で取る本数（0〜3）
uint16_t coinWinUs = COIN_WIN_DEFAULT_US;

// ==========================================
//   状態
// ==========================================
int64_t  start_time_us = 0;
uint64_t total_deadtime_us = 0ULL;
unsigned long count = 0UL;
unsigned long lastDisplayMs = 0;
unsigned long lastTempReadMs = 0;
unsigned long lastHvMs = 0;
unsigned long ledOffMs = 0;
unsigned long vibOffMs = 0;
bool ledOn = false;
unsigned long restartAtMs = 0;

float temperatureC = NAN;
float humidityPct = NAN;
float pressureHPa = NAN;
float hvVolts = NAN;
float hvMonMv = NAN;
bool  hvWarned = false;
float baseMvNow = NAN;     // 最後に測った A0 の静止値 [mV]
float tp2EstMv = NAN;      // AUTO_VTH の解放点から推定した TP2 [mV]
bool  dacPresent = false;
bool  baseLow = false;
bool  measuring = false;   // setup() が終わるまでトリガを受け付けない

// オシロ
bool     scopeOn = false;
uint32_t scopeRate = 3;
uint32_t scopeEmitted = 0;
unsigned long scopeEnterMs = 0;
unsigned long scopeLastEmitMs = 0;

// 統計（GET_STAT）
uint32_t statTrig = 0, statRejected = 0, statDiscarded = 0, statOverflow = 0;
uint32_t statRestarts = 0, statTxDrop = 0, statBleDrop = 0;

// ==========================================
//   プロトタイプ
// ==========================================
void executeCommand(const char* cmd);
void emit(const char* s, bool toSd = true);
void emitf(const char* fmt, ...);
void sdWriteLine(const char* s);
void dmaService();
void eventService(bool final);
void txService();
void serviceWait(uint32_t ms, bool withEvents);
void applyTriggerMode();
void savePrefs();
void printCfg();
void updateDisplay();

// ==========================================
//   出力（リングバッファ）  FW-09
// ==========================================
// Serial と BLE それぞれにリングを持ち、loop() で空いている分だけ送る。
// 1 行は丸ごと積むか、丸ごと捨てるかのどちらか（途中で切れた行を出さない）。
struct TxRing {
  char*  buf;
  size_t mask;
  size_t head = 0;  // 書き込み位置（単調増加）
  size_t tail = 0;  // 読み出し位置
  TxRing(char* b, size_t cap) : buf(b), mask(cap - 1) {}
  size_t used() const { return head - tail; }
  size_t space() const { return (mask + 1) - used(); }
  bool pushLine(const char* s, size_t n) {
    if (n + 1 > space()) return false;
    for (size_t i = 0; i < n; i++) buf[(head + i) & mask] = s[i];
    buf[(head + n) & mask] = '\n';
    head += n + 1;
    return true;
  }
  size_t contiguous() const {
    size_t u = used();
    size_t toEnd = (mask + 1) - (tail & mask);
    return u < toEnd ? u : toEnd;
  }
  void clear() { tail = head; }
};
static char serTxBuf[16384];
static char bleTxBuf[8192];
static TxRing serTx(serTxBuf, sizeof(serTxBuf));
static TxRing bleTx(bleTxBuf, sizeof(bleTxBuf));
static unsigned long serLastProgressMs = 0;
static unsigned long bleNextMs = 0;

void emitLine(const char* s, bool toSd, bool toBle) {
  const size_t n = strlen(s);
  if (!serTx.pushLine(s, n)) statTxDrop++;
  if (toBle && bleDeviceConnected) {
    if (!bleTx.pushLine(s, n)) statBleDrop++;
  }
  if (toSd) sdWriteLine(s);
}

void emit(const char* s, bool toSd) { emitLine(s, toSd, true); }

void emitf(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  emit(buf);
}

// USB の送信が止まったままになることがある（実機で 1 回。計数は続いていた）。原因は未確認。送信の割り込みは
// PC が前の分を受け取った合図 (IN_EMPTY) で動くので、合図が失われた場合を疑っている。
// コアの送信バッファに残りがあるのに 100 ms 減らなければ、FIFO を flush して合図を作り直し、割り込みも許可し直す。
// 合図をわざと消した試験では、これで動き出した。PC がポートを開いていないだけのときも同じに見えるが、害は無い。
static bool usbKicked = false;
static uint32_t statUsbKick = 0, usbRaw = 0, usbEna = 0, usbConf = 0;   // 止まったあと手当てで動き出した回数と、止まったときのレジスタ
static int usbFree = 0, usbFreeMax = 0;
#if SERIAL_IS_HWCDC
void usbWatch() {
  static unsigned long moveMs = 0, kickMs = 0;
  const int fr = Serial.availableForWrite();
  const unsigned long now = millis();
  if (fr > usbFreeMax) usbFreeMax = fr;
  if (fr >= usbFreeMax || fr > usbFree) {   // 空、または減った
    if (usbKicked) { usbKicked = false; statUsbKick++; }
    usbFree = fr;
    moveMs = now;
    return;
  }
  if (now - moveMs < 100 || now - kickMs < 100) return;
  kickMs = now;
  if (!usbKicked) { usbKicked = true; usbRaw = USB_SERIAL_JTAG.int_raw.val; usbEna = USB_SERIAL_JTAG.int_ena.val; usbConf = USB_SERIAL_JTAG.ep1_conf.val; }
  usb_serial_jtag_ll_txfifo_flush();
  usb_serial_jtag_ll_ena_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY);
}
#endif
void serialService() {
#if SERIAL_IS_HWCDC
  usbWatch();
#endif
  if (serTx.used() == 0) { serLastProgressMs = millis(); return; }
  const int space = Serial.availableForWrite();
  size_t n = serTx.contiguous();
  if (space <= 0) {   // 一杯。100 ms ごとに 1 バイトだけ試す（write() が USB の部品をつつく）
    // ポートを開いていない間は溜めておかない（v2 の送信タイムアウト 0 と同じ考え方）
    const unsigned long now = millis();
    if (now - serLastProgressMs > 1000) { statTxDrop++; serTx.clear(); }
    static unsigned long tryMs = 0;
    if (now - serLastProgressMs < 100 || now - tryMs < 100 || serTx.used() == 0) return;
    tryMs = now;
    n = 1;
  } else if (n > (size_t)space) n = (size_t)space;
  const size_t w = Serial.write((const uint8_t*)&serTx.buf[serTx.tail & serTx.mask], n);
  serTx.tail += w;
  if (w) {
    serLastProgressMs = millis();
    usbFree = Serial.availableForWrite();
  }
}

void bleService() {
  if (!bleDeviceConnected || !pTxCharacteristic) { bleTx.clear(); return; }
  if (bleTx.used() == 0) return;
  const unsigned long now = millis();
  if ((long)(now - bleNextMs) < 0) return;

  uint16_t mtu = pServer ? pServer->getPeerMTU(pServer->getConnId()) : 23;
  size_t chunk = (mtu > 23) ? (size_t)(mtu - 3) : 20;
  if (chunk > 244) chunk = 244;
  size_t n = bleTx.used();
  if (n > chunk) n = chunk;

  uint8_t tmp[244];
  for (size_t i = 0; i < n; i++) tmp[i] = (uint8_t)bleTx.buf[(bleTx.tail + i) & bleTx.mask];
  bleTxFailed = false;
  pTxCharacteristic->setValue(tmp, n);
  pTxCharacteristic->notify();
  if (bleTxFailed) {
    // NimBLE の送信バッファが一杯。進めずに少し待つ（delay で止めない）
    bleNextMs = now + 20;
    return;
  }
  bleTx.tail += n;
  bleNextMs = now + 3;
}

void txService() {
  serialService();
  bleService();
}

// ==========================================
//   BLE
// ==========================================
class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* s) override { bleDeviceConnected = true; }
  void onDisconnect(BLEServer* s) override { bleDeviceConnected = false; }
};

// BLE の受信は BLE のタスク（コア 0）で走る。ここでコマンドを実行すると loop() と
// 同時に SD や DMA を触ってしまうので、文字をキューに積むだけにする（FW-02）。
// getValue() は String を値で返すので、いったん受けてから使う（FW-03）。
class MyRXCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    if (v.length() && bleRxStream) {
      xStreamBufferSend(bleRxStream, v.c_str(), v.length(), 0);
    }
  }
};

class MyTXCallbacks : public BLECharacteristicCallbacks {
  void onStatus(BLECharacteristic* c, Status s, uint32_t code) override {
    if (s == Status::ERROR_GATT) bleTxFailed = true;
  }
};

// アドバタイズのたびに A0 に小さな雑音が乗り、ANALOG ではにせのイベントになる（THRESH 300 の実機で、止めると
// 毎秒 66 件が 24 件に減った。DIGITAL では影響なし）。
// 起動と切断の後 60 秒は速く（つなぎやすい）、そのあとは 1 秒ごとにする。SET_BLE:OFF なら出さない。
static bool bleEnabled = true;
static bool bleAdvSlow = false;
static unsigned long bleAdvStartMs = 0;
void bleAdvertise(bool slow) {
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->stop();
  if (!bleEnabled) return;
  adv->setMinInterval(slow ? 1600 : 48);    // 0.625 ms 単位: 1000 ms / 30 ms
  adv->setMaxInterval(slow ? 1760 : 96);    // 1100 ms / 60 ms
  adv->start();
  bleAdvSlow = slow;
  bleAdvStartMs = millis();
}

void initBLE() {
  bleRxStream = xStreamBufferCreate(512, 1);
  BLEDevice::init(bleName);
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());
  BLEService* pService = pServer->createService(SERVICE_UUID);
  pTxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_TX, BLECharacteristic::PROPERTY_NOTIFY);
#if defined(CONFIG_BLUEDROID_ENABLED)
  pTxCharacteristic->addDescriptor(new BLE2902());   // NimBLE では自動で付く
#endif
  pTxCharacteristic->setCallbacks(new MyTXCallbacks());
  BLECharacteristic* pRx = pService->createCharacteristic(
    CHARACTERISTIC_UUID_RX, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  pRx->setCallbacks(new MyRXCallbacks());
  pService->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  adv->setMinPreferred(0x06);
  bleAdvertise(false);
  if (bleEnabled) emitf("BLE: Advertising as '%s'", bleName);
  else emit("BLE: off (SET_BLE:ON to use it)");
}

void bleConnService() {
  // 切断後の再アドバタイズ。v2 は delay(500) で loop() を止めていた（FW-08）
  if (!bleDeviceConnected && bleOldDeviceConnected) {
    bleOldDeviceConnected = false;
    bleReadvertiseAtMs = millis() + 500;
  }
  if (bleDeviceConnected && !bleOldDeviceConnected) {
    bleOldDeviceConnected = true;
    bleTx.clear();
    bleReadvertiseAtMs = 0;
  }
  if (bleReadvertiseAtMs && (long)(millis() - bleReadvertiseAtMs) >= 0) {
    bleReadvertiseAtMs = 0;
    bleAdvertise(false);
  }
  if (bleEnabled && !bleDeviceConnected && !bleReadvertiseAtMs && !bleAdvSlow && millis() - bleAdvStartMs > 60000) bleAdvertise(true);
}

// ==========================================
//   MCP4728（4 ch 12 bit DAC、I2C 0x60）
// ==========================================
// ch A = VTH（コンパレータのしきい値、R25 + C12 で τ 1 ms）
// ch C = OFS（ベースラインの持ち上げ、R38 100 kΩ 経由で AMP_IN へ）
// ch B・ch D は未接続。内部基準 2.048 V・ゲイン x1 で使う（0.5 mV/LSB）。
// LDAC は GND 固定なので、書いた値はすぐ出力に出る。
static constexpr uint8_t DAC_ADDR = 0x60;
static constexpr uint8_t DAC_CH_A = 0;
static constexpr uint8_t DAC_CH_C = 2;
uint16_t dacRegCode[4] = { 0, 0, 0, 0 };
uint16_t dacEeCode[4]  = { 0, 0, 0, 0 };
bool     dacEeVref[4]  = { false, false, false, false };

static inline float codeToMv(uint16_t code) { return code * 0.5f; }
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
    const uint8_t* r = &b[ch * 6];
    dacRegCode[ch] = (uint16_t)(((r[1] & 0x0F) << 8) | r[2]);
    dacEeCode[ch]  = (uint16_t)(((r[4] & 0x0F) << 8) | r[5]);
    dacEeVref[ch]  = (r[4] & 0x80) != 0;
  }
  return true;
}

bool mcpWaitReady(uint32_t timeoutMs) {
  const uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    if (Wire.requestFrom((int)DAC_ADDR, 1) == 1) {
      if (Wire.read() & 0x80) return true;   // RDY/BSY = 1: EEPROM の書き込みが終わった
    }
    delay(2);
  }
  return false;
}

// eeprom=true は Single Write（入力レジスタと EEPROM の両方）。EEPROM の書き換え回数には
// 上限があるので、値が変わったときだけ書く。
bool mcpWrite(uint8_t ch, uint16_t code, bool eeprom) {
  if (!dacPresent) return false;
  if (code > 4095) code = 4095;
  const uint8_t cmd = (eeprom ? 0x58 : 0x40) | (uint8_t)(ch << 1);  // UDAC = 0
  const uint8_t hi  = 0x80 | (uint8_t)((code >> 8) & 0x0F);         // VREF 内部、PD 通常、Gain x1
  Wire.beginTransmission(DAC_ADDR);
  Wire.write(cmd);
  Wire.write(hi);
  Wire.write((uint8_t)(code & 0xFF));
  if (Wire.endTransmission() != 0) return false;
  dacRegCode[ch] = code;
  if (eeprom) {
    if (!mcpWaitReady(100)) return false;
    dacEeCode[ch] = code;
    dacEeVref[ch] = true;
  }
  return true;
}

void setVthCode(uint16_t code) {
  vthCode = code;
  if (dacPresent && !mcpWrite(DAC_CH_A, code, false)) emit("### ERROR: MCP4728 write failed (ch A / VTH).");
}
void setOfsCode(uint16_t code) {
  ofsCode = code;
  if (dacPresent && !mcpWrite(DAC_CH_C, code, false)) emit("### ERROR: MCP4728 write failed (ch C / OFS).");
}

// 決めた ch A・ch C を EEPROM に書く。電源を入れた直後から正しい値が出るので、
// ファームが起動するまでの間にコンパレータが反転し続けることもなくなる（FW-01）。
bool mcpSaveEeprom() {
  if (!dacPresent) return false;
  bool ok = true;
  if (!(dacEeCode[DAC_CH_A] == vthCode && dacEeVref[DAC_CH_A])) ok &= mcpWrite(DAC_CH_A, vthCode, true);
  if (!(dacEeCode[DAC_CH_C] == ofsCode && dacEeVref[DAC_CH_C])) ok &= mcpWrite(DAC_CH_C, ofsCode, true);
  return ok;
}

void printVth()  { emitf("VTH:%.1f", codeToMv(vthCode)); }
void printOfs()  { emitf("OFS:%.1f", codeToMv(ofsCode)); }
void printDac() {
  emitf("DAC:VTH=%.1f,OFS=%.1f,EE_VTH=%.1f,EE_OFS=%.1f,PRESENT=%d",
        codeToMv(vthCode), codeToMv(ofsCode),
        codeToMv(dacEeCode[DAC_CH_A]), codeToMv(dacEeCode[DAC_CH_C]), dacPresent ? 1 : 0);
}

// ==========================================
//   ADC の較正（生の値 -> mV）
// ==========================================
// DMA の生の値を ESP32-S3 の eFuse の較正で mV にする。4096 点の表を起動時に作る。
static int16_t adcMvLut[4096];
bool adcCaliOk = false;

void adcCaliInit() {
  adc_cali_handle_t h = nullptr;
  adc_cali_curve_fitting_config_t c = {};
  c.unit_id = ADC_UNIT_1;
  c.chan = A0_ADC_CH;
  c.atten = ADC_ATTEN_DB_12;
  c.bitwidth = ADC_BITWIDTH_12;
  adcCaliOk = (adc_cali_create_scheme_curve_fitting(&c, &h) == ESP_OK);
  for (int r = 0; r < 4096; r++) {
    int mv = 0;
    if (adcCaliOk && adc_cali_raw_to_voltage(h, r, &mv) == ESP_OK) adcMvLut[r] = (int16_t)mv;
    else adcMvLut[r] = (int16_t)((r * 3100L) / 4095);  // 較正が無いときのおおよその値
  }
  if (adcCaliOk) adc_cali_delete_scheme_curve_fitting(h);
}

// 小数の生の値（平均値）を mV にする。隣の 2 点を直線でつなぐ。
float mvFromRaw(float raw) {
  if (raw <= 0.0f) return adcMvLut[0];
  if (raw >= 4095.0f) return adcMvLut[4095];
  const int i = (int)raw;
  const float f = raw - i;
  return adcMvLut[i] + f * (adcMvLut[i + 1] - adcMvLut[i]);
}

// ==========================================
//   ADC1 の DMA（連続変換）  FW-06
// ==========================================
// A0 を 12 µs ごとに取り続け、自前のリングに積む。トリガの時刻（esp_timer）を
// 変換の通し番号に直すため、変換フレームが終わるたびに割り込みで時刻を記録する。
// フレーム k の最後の変換の時刻 ≈ その割り込みの時刻 なので、
//   offset = T_k − ((k+1)·N − 1)·period
// の最小値（割り込みの遅れは常に正なので、最小が一番正しい）を基準にする。
static adc_continuous_handle_t adcH = nullptr;
static uint16_t convRing[CONV_RING];       // (ch << 12) | data。無効な変換は 0xFFFF
static int64_t  gWritten = 0;              // この区間で読んだ変換の数
static int64_t  segStartUs = 0;            // この区間（DMA の開始）の時刻
static uint8_t  patCh[6] = { 0 };
static uint8_t  patLen = 1;
static uint8_t  a0Stride = 1;              // A0 が何変換ごとに来るか
// ESP32-S3 の DMA の実際の周波数は 80 MHz / 16 / 2 / 整数（IDF の adc_continuous と adc_ll.h の
// 既定の分周）。83333 Hz を頼むと 2.5 MHz / 30 = 83333.3 Hz、周期はちょうど 12 µs になる。
static inline double actualFsHz(uint32_t f) {
  const uint32_t div = 2500000UL / f;
  return 2500000.0 / (div ? div : 1);
}
static double   convPeriodNs = 1e9 / actualFsHz(ADC_FS_HZ);
static volatile uint32_t frameDone = 0;
static volatile int64_t  frameEndUs[32];
static volatile int32_t  firstDropFrame = -1;
alignas(4) static uint8_t dmaReadBuf[FRAME_BYTES * 4];
static bool     refSet = false;
static uint32_t refK = 0;
static int64_t  refT = 0;

static bool IRAM_ATTR onConvDone(adc_continuous_handle_t h, const adc_continuous_evt_data_t* e, void* u) {
  const uint32_t k = frameDone;
  frameEndUs[k & 31] = esp_timer_get_time();
  frameDone = k + 1;
  return false;
}

// プールがあふれた。そのフレームは捨てられているので、それより前のデータだけが正しい。
static bool IRAM_ATTR onPoolOvf(adc_continuous_handle_t h, const adc_continuous_evt_data_t* e, void* u) {
  if (firstDropFrame < 0) firstDropFrame = (int32_t)frameDone - 1;
  return false;
}

void dmaStop() {
  if (!adcH) return;
  adc_continuous_stop(adcH);
  adc_continuous_deinit(adcH);
  adcH = nullptr;
}

bool dmaStartPattern(const uint8_t* chs, uint8_t n) {
  dmaStop();
  adc_continuous_handle_cfg_t hc = {};
  hc.max_store_buf_size = POOL_BYTES;
  hc.conv_frame_size = FRAME_BYTES;
  esp_err_t err = adc_continuous_new_handle(&hc, &adcH);
  if (err != ESP_OK) {
    emitf("### ERROR: adc_continuous_new_handle failed: %s", esp_err_to_name(err));
    adcH = nullptr;
    return false;
  }
  adc_digi_pattern_config_t pat[6] = {};
  for (uint8_t i = 0; i < n; i++) {
    pat[i].atten = ADC_ATTEN_DB_12;
    pat[i].channel = chs[i];
    pat[i].unit = ADC_UNIT_1;
    pat[i].bit_width = ADC_BITS;
  }
  adc_continuous_config_t cc = {};
  cc.pattern_num = n;
  cc.adc_pattern = pat;
  cc.sample_freq_hz = ADC_FS_HZ;
  cc.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  cc.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  err = adc_continuous_config(adcH, &cc);
  if (err == ESP_OK) {
    adc_continuous_evt_cbs_t cbs = {};
    cbs.on_conv_done = onConvDone;
    cbs.on_pool_ovf = onPoolOvf;
    err = adc_continuous_register_event_callbacks(adcH, &cbs, nullptr);
  }
  if (err != ESP_OK) {
    emitf("### ERROR: adc_continuous_config failed: %s", esp_err_to_name(err));
    adc_continuous_deinit(adcH);
    adcH = nullptr;
    return false;
  }
  for (uint8_t i = 0; i < n; i++) patCh[i] = chs[i];
  patLen = n;
  a0Stride = (n == 1) ? 1 : 2;
  frameDone = 0;
  firstDropFrame = -1;
  gWritten = 0;
  refSet = false;
  convPeriodNs = 1e9 / actualFsHz(ADC_FS_HZ);
  segStartUs = esp_timer_get_time();
  err = adc_continuous_start(adcH);
  if (err != ESP_OK) {
    emitf("### ERROR: adc_continuous_start failed: %s", esp_err_to_name(err));
    adc_continuous_deinit(adcH);
    adcH = nullptr;
    return false;
  }
  return true;
}

// 計数用のパターン。外部の ANA_IN を取るときは A0 と交互にして、A0 の間隔を 24 µs に抑える。
//   0 本: A0                    A0 12 µs
//   1 本: A0 A1                 A0・A1 24 µs
//   2 本: A0 A1 A0 A2           A0 24 µs、A1・A2 48 µs
//   3 本: A0 A1 A0 A2 A0 A3     A0 24 µs、A1〜A3 72 µs
bool dmaStartNormal() {
  static const uint8_t p0[] = { 0 };
  static const uint8_t p1[] = { 0, 1 };
  static const uint8_t p2[] = { 0, 1, 0, 2 };
  static const uint8_t p3[] = { 0, 1, 0, 2, 0, 3 };
  const uint8_t k = extEnabled ? extAnaCount : 0;
  bool ok;
  switch (k) {
    case 1:  ok = dmaStartPattern(p1, sizeof(p1)); break;
    case 2:  ok = dmaStartPattern(p2, sizeof(p2)); break;
    case 3:  ok = dmaStartPattern(p3, sizeof(p3)); break;
    default: ok = dmaStartPattern(p0, sizeof(p0)); break;
  }
  if (ok) statRestarts++;
  return ok;
}

// µs -> 変換の数（切り上げ）。周期の推定が 12 µs をわずかに下回っても 12 µs が 2 点に
// ならないよう、ほんの少し引いてから切り上げる。
static inline int64_t slotsFor(int us) {
  return (int64_t)ceil((double)us * 1000.0 / convPeriodNs - 1e-3);
}

// 時刻 -> 変換の通し番号。フレームの時刻がまだ 2 つ無ければ false。
bool mapTimeToConv(int64_t tUs, int64_t* g) {
  const uint32_t k1 = frameDone;
  if (k1 < 2) return false;

  // 実際の変換周期を、区間の最初と最新のフレームの時刻から求める。
  // 割り込みが大きく遅れた点を掴まないよう、公称値から 200 ppm 以内のときだけ使う。
  if (!refSet && k1 >= 4) {
    refK = k1 - 1;
    refT = frameEndUs[refK & 31];
    refSet = true;
  } else if (refSet) {
    const uint32_t kL = k1 - 1;
    const int64_t TL = frameEndUs[kL & 31];
    if (TL - refT > 2000000) {
      const double p = (double)(TL - refT) * 1000.0 / ((double)(kL - refK) * FRAME_RESULTS);
      const double nominal = 1e9 / actualFsHz(ADC_FS_HZ);
      if (fabs(p / nominal - 1.0) < 200e-6) convPeriodNs = p;
    }
  }

  double best = 1e300;
  const uint32_t n = (k1 < 24) ? k1 : 24;
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t k = k1 - 1 - i;
    const int64_t T = frameEndUs[k & 31] - segStartUs;
    const double off = (double)T * 1000.0 - ((double)(k + 1) * FRAME_RESULTS - 1.0) * convPeriodNs;
    if (off < best) best = off;
  }
  const double gd = ((double)(tUs - segStartUs) * 1000.0 - best) / convPeriodNs;
  *g = (int64_t)llround(gd);
  return true;
}

// 変換の通し番号 -> 時刻（ANALOG トリガとあふれの区間の計算に使う）
int64_t convToTimeUs(int64_t g) {
  const uint32_t k1 = frameDone;
  if (k1 < 1) return segStartUs;
  double best = 1e300;
  const uint32_t n = (k1 < 24) ? k1 : 24;
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t k = k1 - 1 - i;
    const int64_t T = frameEndUs[k & 31] - segStartUs;
    const double off = (double)T * 1000.0 - ((double)(k + 1) * FRAME_RESULTS - 1.0) * convPeriodNs;
    if (off < best) best = off;
  }
  return segStartUs + (int64_t)llround((best + (double)g * convPeriodNs) / 1000.0);
}

ChScan scanChannel(int64_t gA, int64_t gB, uint8_t ch) {
  ChScan r;
  int64_t sum = 0;
  if (gA < 0) gA = 0;
  for (int64_t g = gA; g <= gB; g++) {
    const uint16_t rec = convRing[g & CONV_RING_MASK];
    if (rec == CONV_INVALID || (rec >> 12) != ch) continue;
    const int v = rec & 0x0FFF;
    sum += v;
    r.n++;
    if (v > r.maxv) { r.maxv = v; r.maxg = g; }
  }
  if (r.n) r.mean = (float)sum / r.n;
  return r;
}

// ==========================================
//   A0 の統計と ANALOG（ソフト）トリガ
// ==========================================
// NOISE・AUTO_THRESH・較正の平均は、DMA の流れの A0 をヒストグラムに積んで求める。
static uint32_t a0Hist[4096];
static uint32_t a0HistN = 0;
static bool     a0Acc = false;

static bool    swTrigEnabled = false;
static bool    swArmed = false;
static bool    swInit = true;
static int32_t swBaseQ8 = 0;     // ベースラインの移動平均（x256）
static int64_t swHoldoffG = 0;

void pushSwTrigger(int64_t t);

static inline void onA0Sample(int v, int64_t g) {
  if (a0Acc) { a0Hist[v]++; a0HistN++; }
  if (!swTrigEnabled) return;
  if (swInit) { swBaseQ8 = v << 8; swInit = false; swArmed = false; swHoldoffG = g; }
  const int32_t diffQ8 = (v << 8) - swBaseQ8;
  const int32_t thrQ8 = SIGNAL_THRESHOLD << 8;
  if (swArmed) {
    if (diffQ8 >= thrQ8 && g >= swHoldoffG) {
      swArmed = false;
      swHoldoffG = g + slotsFor(EVENT_DEAD_US);
      pushSwTrigger(convToTimeUs(g));
    } else {
      swBaseQ8 += (diffQ8 + 512) >> 10;   // τ ≈ 1024 点（四捨五入。切り捨てだと低めに偏る）
    }
  } else if (g >= swHoldoffG) {
    if (diffQ8 < thrQ8 / 2) swArmed = true;
    else swBaseQ8 += (diffQ8 + 2048) >> 12;  // 張り付いたままにならないよう、ゆっくり追う
  }
}

// ==========================================
//   DMA の読み出し
// ==========================================
void handleOverflow();

void dmaService() {
  if (!adcH) return;
  int64_t limit = INT64_MAX;
  bool dropped = false;
  for (int iter = 0; iter < 32; iter++) {
    uint32_t outLen = 0;
    if (adc_continuous_read(adcH, dmaReadBuf, sizeof(dmaReadBuf), &outLen, 0) != ESP_OK || outLen == 0) break;
    // あふれたフレームより後ろ（穴の向こう側）のデータは使わない
    const int32_t fd = firstDropFrame;
    if (fd >= 0) { limit = (int64_t)fd * FRAME_RESULTS; dropped = true; }
    for (uint32_t off = 0; off + SOC_ADC_DIGI_RESULT_BYTES <= outLen; off += SOC_ADC_DIGI_RESULT_BYTES) {
      if (gWritten >= limit) break;
      const adc_digi_output_data_t* p = (const adc_digi_output_data_t*)&dmaReadBuf[off];
      const uint32_t ch = p->type2.channel;
      uint16_t rec = CONV_INVALID;
      if (p->type2.unit == 0 && ch < 10) rec = (uint16_t)((ch << 12) | p->type2.data);
      convRing[gWritten & CONV_RING_MASK] = rec;
      if (rec != CONV_INVALID && ch == 0) onA0Sample(p->type2.data, gWritten);
      gWritten++;
    }
    if (gWritten >= limit) break;
  }
  if (!dropped && firstDropFrame >= 0) { dropped = true; limit = (int64_t)firstDropFrame * FRAME_RESULTS; }
  if (dropped && gWritten >= limit) handleOverflow();
}

// ==========================================
//   Trigger・DIG_IN の割り込みと COIN_OUT
// ==========================================
static constexpr uint32_t TRIGQ = 64;
static volatile int64_t  trigQT[TRIGQ];
static volatile uint8_t  trigQSrc[TRIGQ];
static volatile uint32_t trigHead = 0;
static volatile uint32_t trigTail = 0;
static portMUX_TYPE trigMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool trigAccept = false;   // false の間はエッジを数えるだけ（較正中など）
static volatile bool coinEnabled = false;
static volatile int64_t lastAcceptT = -1000000;
static volatile uint32_t compEdgeCount = 0;
static volatile uint32_t trigMerged = 0;
static volatile uint32_t trigLost = 0;
static bool trigIsrAttached = false;
static bool digIsrAttached = false;
// 同じパルスとしてまとめたエッジの時刻（後ろに重なったパルスの検出に使う）
static volatile int64_t  mergedT[8];
static volatile uint32_t mergedN = 0;
// 割り込みの嵐の保護。VTH がノイズの中にあるとエッジが数百 kHz で来て CPU が止まり、
// ウォッチドッグで再起動を繰り返す。10 ms に STORM_EDGES を超えたら割り込みを止め、
// loop() が 200 ms 後に戻す（止めていた間はデッドタイム）。
static constexpr uint32_t STORM_EDGES = 1000;
static volatile int64_t  stormWinStart = 0;
static volatile uint32_t stormCnt = 0;
static volatile bool     stormTripped = false;
static volatile int64_t  stormAtUs = 0;
uint32_t statStorms = 0;

static gptimer_handle_t coinTimer = nullptr;
static gptimer_alarm_config_t coinAlarm = {};

static bool IRAM_ATTR coinOffCb(gptimer_handle_t t, const gptimer_alarm_event_data_t* e, void* u) {
  gpio_set_level((gpio_num_t)COIN_OUT_PIN, 0);
  return false;
}

// COIN_OUT を立て、GPTimer で COIN_OUT_PULSE_US 後に落とす。パルス幅が loop() の
// 混み具合に左右されない（v2 は数〜10 ms に伸びていた。FW-05）。
static inline void IRAM_ATTR coinPulse() {
  gpio_set_level((gpio_num_t)COIN_OUT_PIN, 1);
  if (coinTimer) {
    gptimer_set_raw_count(coinTimer, 0);
    gptimer_set_alarm_action(coinTimer, &coinAlarm);
  }
}

void coinTimerInit() {
  gptimer_config_t c = {};
  c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
  c.direction = GPTIMER_COUNT_UP;
  c.resolution_hz = 1000000;
  if (gptimer_new_timer(&c, &coinTimer) != ESP_OK) { coinTimer = nullptr; return; }
  gptimer_event_callbacks_t cbs = {};
  cbs.on_alarm = coinOffCb;
  gptimer_register_event_callbacks(coinTimer, &cbs, nullptr);
  coinAlarm.alarm_count = COIN_OUT_PULSE_US;
  coinAlarm.reload_count = 0;
  coinAlarm.flags.auto_reload_on_alarm = false;
  gptimer_enable(coinTimer);
  gptimer_start(coinTimer);
}

static inline void IRAM_ATTR pushTrigRaw(int64_t t, uint8_t src) {
  const uint32_t h = trigHead;
  if (h - trigTail < TRIGQ) {
    trigQT[h % TRIGQ] = t;
    trigQSrc[h % TRIGQ] = src;
    trigHead = h + 1;
  } else {
    trigLost = trigLost + 1;
  }
}

// コンパレータの立ち上がり。時刻を記録して COIN_OUT を立てるだけ。
// 前のトリガから EVENT_DEAD_US 以内は同じパルス（またはパイルアップ）として数えない。
void IRAM_ATTR onTriggerISR() {
  const int64_t t = esp_timer_get_time();
  compEdgeCount = compEdgeCount + 1;
  if (t - stormWinStart > 10000) { stormWinStart = t; stormCnt = 0; }
  stormCnt = stormCnt + 1;
  if (stormCnt > STORM_EDGES) {
    gpio_intr_disable((gpio_num_t)TRIGGER_PIN);
    stormTripped = true;
    stormAtUs = t;
    return;
  }
  if (!trigAccept) return;
  if (t - lastAcceptT < (int64_t)EVENT_DEAD_US) {
    trigMerged = trigMerged + 1;
    const uint32_t m = mergedN;
    mergedT[m & 7] = t;
    mergedN = m + 1;
    return;
  }
  lastAcceptT = t;
  if (coinEnabled) coinPulse();
  portENTER_CRITICAL_ISR(&trigMux);
  pushTrigRaw(t, 0);
  portEXIT_CRITICAL_ISR(&trigMux);
}

void pushSwTrigger(int64_t t) {
  if (coinEnabled) coinPulse();   // ANALOG モードの COIN_OUT は DMA の読み出しの分（〜1 ms）遅れる
  portENTER_CRITICAL(&trigMux);
  pushTrigRaw(t, 1);
  portEXIT_CRITICAL(&trigMux);
}

// DIG_IN（相手の COIN_OUT）の立ち上がりの時刻。チャンネルごとに直近 8 個を持つ。
static volatile int64_t  digEdgeT[3][8];
static volatile uint32_t digEdgeN[3] = { 0, 0, 0 };
static inline void IRAM_ATTR digRecord(int k) {
  const int64_t t = esp_timer_get_time();
  const uint32_t n = digEdgeN[k];
  digEdgeT[k][n & 7] = t;
  digEdgeN[k] = n + 1;
}
void IRAM_ATTR digIsr0() { digRecord(0); }
void IRAM_ATTR digIsr1() { digRecord(1); }
void IRAM_ATTR digIsr2() { digRecord(2); }

bool findCoincidence(int k, int64_t t, int32_t* dt) {
  const uint32_t n = digEdgeN[k];
  bool found = false;
  int64_t best = 0;
  for (uint32_t i = 0; i < 8 && i < n; i++) {
    const int64_t d = digEdgeT[k][(n - 1 - i) & 7] - t;
    const int64_t ad = d < 0 ? -d : d;
    if (ad <= (int64_t)coinWinUs && (!found || ad < (best < 0 ? -best : best))) { best = d; found = true; }
  }
  if (found) *dt = (int32_t)best;
  return found;
}

void attachTrigIsr(bool on) {
  if (on && !trigIsrAttached) {
    attachInterrupt(digitalPinToInterrupt(TRIGGER_PIN), onTriggerISR, RISING);
    trigIsrAttached = true;
  } else if (!on && trigIsrAttached) {
    detachInterrupt(digitalPinToInterrupt(TRIGGER_PIN));
    trigIsrAttached = false;
  }
}

void attachDigIsr(bool on) {
  static void (*const isrs[3])() = { digIsr0, digIsr1, digIsr2 };
  if (on && !digIsrAttached) {
    for (int i = 0; i < 3; i++) attachInterrupt(digitalPinToInterrupt(DIG_IN_PINS[i]), isrs[i], RISING);
    digIsrAttached = true;
  } else if (!on && digIsrAttached) {
    for (int i = 0; i < 3; i++) detachInterrupt(digitalPinToInterrupt(DIG_IN_PINS[i]));
    digIsrAttached = false;
  }
}

// トリガの経路をモードに合わせる。DAC の ch A を書く前に呼んではいけない（FW-01）。
void applyTriggerMode() {
  attachDigIsr(extEnabled);
  coinEnabled = extEnabled;
  portENTER_CRITICAL(&trigMux);
  lastAcceptT = -1000000;
  portEXIT_CRITICAL(&trigMux);
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY || !dacPresent) {
    trigAccept = false;
    attachTrigIsr(false);
    swInit = true;
    swTrigEnabled = measuring;
  } else {
    swTrigEnabled = false;
    attachTrigIsr(true);
    trigAccept = measuring;
  }
}

// ==========================================
//   測れなかった区間（デッドタイム）
// ==========================================
struct DeadIv { int64_t from; int64_t to; };
static DeadIv deadIv[8] = {};
static uint8_t deadIvHead = 0;
static float calSlope = 0.0f;   // 最後に較正したときの傾き（Preferences の ofs_slope）。ofsSlope は今の傾き

void addDeadInterval(int64_t from, int64_t to) {
  if (to <= from) return;
  deadIv[deadIvHead++ & 7] = { from, to };
  const int64_t f = (from < start_time_us) ? start_time_us : from;
  if (to > f) total_deadtime_us += (uint64_t)(to - f);
}

bool inDeadInterval(int64_t t) {
  for (int i = 0; i < 8; i++) {
    if (t >= deadIv[i].from && t < deadIv[i].to) return true;
  }
  return false;
}

int postNeededUs() {
  int p = PEAK_TO_US + 12;
  if (extEnabled && extAnaCount && p < EXT_PEAK_TO_US + 12) p = EXT_PEAK_TO_US + 12;
  if (scopeOn) {
    const int s = (int)(SCOPE_POST * a0Stride * convPeriodNs / 1000.0) + 12;
    if (p < s) p = s;
  }
  return p;
}

// 較正や HV の読み取りの前に呼ぶ。待っているイベントを今のデータで片付け、
// それ以降のトリガは受け付けない。
int64_t pauseBegin() {
  const uint32_t t0 = millis();
  while (trigTail != trigHead && millis() - t0 < 40) {
    dmaService();
    eventService(false);
    txService();
    delay(1);
  }
  trigAccept = false;
  swTrigEnabled = false;
  return esp_timer_get_time();
}

void pauseEnd(int64_t t0) {
  // 再開の直後はベースラインに使う手前のデータが無いので、その分も止めていた時間に含める
  addDeadInterval(t0, esp_timer_get_time() + PRE_NEEDED_US);
  applyTriggerMode();
}

void handleOverflow() {
  // loop() が 98 ms 以上止まってプールがあふれた。穴の手前までで処理できるものは処理し、
  // DMA を張り直す。穴の区間はデッドタイムに入れる。
  statOverflow++;
  const int64_t lastValidUs = convToTimeUs(gWritten - 1);
  eventService(true);
  dmaStartNormal();
  addDeadInterval(lastValidUs - postNeededUs(), esp_timer_get_time() + PRE_NEEDED_US);
}

// ==========================================
//   イベントの処理
// ==========================================
static int64_t lastProcT = -1000000000LL;

void scopeEmit(int64_t g0);

void processEvent(int64_t t, uint8_t src, int64_t g0) {
  const bool sw = (src == 1);
  const ChScan b = scanChannel(g0 - slotsFor(sw ? SWBASE_FROM_US : BASE_FROM_US),
                               g0 - slotsFor(sw ? SWBASE_TO_US : BASE_TO_US), 0);
  const ChScan p = scanChannel(g0 - slotsFor(PEAK_FROM_US), g0 + slotsFor(PEAK_TO_US), 0);
  if (b.n == 0 || p.n == 0) { statDiscarded++; return; }

  int height = (int)lroundf((float)p.maxv - b.mean);
  if (height < 0) height = 0;
  const float baseMv = mvFromRaw(b.mean);
  float peakMv = (float)adcMvLut[p.maxv] - baseMv;
  if (peakMv < 0.0f) peakMv = 0.0f;
  const int peakUs = (int)lround((double)(p.maxg - g0) * convPeriodNs / 1000.0);

  uint8_t flags = 0;
  if (t - lastProcT < PILEUP_BEFORE_US) flags |= 1;
  {
    // 後ろに重なったパルスは割り込みで同じパルスとしてまとめられているので、その時刻で見る
    const uint32_t m = mergedN;
    for (uint32_t i = 0; i < 8 && i < m; i++) {
      const int64_t d = mergedT[(m - 1 - i) & 7] - t;
      if (d > pileupMinUs && d <= PILEUP_AFTER_US) flags |= 1;
    }
  }
  lastProcT = t;
  if (p.maxv >= ADC_MAX) flags |= 2;
  if (p.maxg + a0Stride > g0 + slotsFor(PEAK_TO_US)) flags |= 4;
  if (sw) flags |= 8;
  if (baseMv < BASE_MIN_MV) flags |= 16;
  baseMvNow = baseMv;
  baseLow = (baseMv < BASE_MIN_MV);

  if (triggerMode == TRIGGER_MODE_DUAL && !sw && height < SIGNAL_THRESHOLD) {
    statRejected++;
    return;
  }

  int ana[3] = { 0, 0, 0 };
  int dig[3] = { 0, 0, 0 };
  int32_t dt[3] = { 0, 0, 0 };
  if (extEnabled) {
    for (int k = 0; k < (int)extAnaCount && k < 3; k++) {
      const ChScan eb = scanChannel(g0 - slotsFor(EXT_BASE_FROM_US), g0 - slotsFor(EXT_BASE_TO_US), (uint8_t)(k + 1));
      const ChScan ep = scanChannel(g0 - slotsFor(EXT_PEAK_FROM_US), g0 + slotsFor(EXT_PEAK_TO_US), (uint8_t)(k + 1));
      if (eb.n && ep.n) {
        const int h = (int)lroundf((float)ep.maxv - eb.mean);
        ana[k] = h > 0 ? h : 0;
      }
    }
    for (int k = 0; k < 3; k++) dig[k] = findCoincidence(k, t, &dt[k]) ? 1 : 0;
  }

  count++;

  // ブザーと振動（v2 と同じ。高さの対数で音程と時間を決める）
  const int thr = (SIGNAL_THRESHOLD > 1) ? SIGNAL_THRESHOLD : 1;
  float x = 0.0f;
  if (height > thr && ADC_MAX > thr) {
    x = (logf((float)height) - logf((float)thr)) / (logf((float)ADC_MAX) - logf((float)thr));
    if (x < 0.0f) x = 0.0f; else if (x > 1.0f) x = 1.0f;
  }
  // tone() は前の音が終わるまでキューで待つので、鳴っている間の事象では鳴らさない。
  // そうしないと計数率が 1000/beepMs [/s] を超えたときに loop() が止まる。
  static unsigned long lastBeepMs = 0;
  if (buzzerEnabled && (millis() - lastBeepMs) >= beepMs + 2) {
    lastBeepMs = millis();
    unsigned int f = beepFreqMinHz;
    if (beepFreqMaxHz > beepFreqMinHz) {
      f = (unsigned int)(beepFreqMinHz * expf(x * logf((float)beepFreqMaxHz / (float)beepFreqMinHz)) + 0.5f);
    }
    tone(BUZZER_PIN, f, beepMs);
  }
  if (vibEnabled) {
    unsigned int d = vibMinMs;
    if (vibMaxMs > vibMinMs) {
      d = (unsigned int)(vibMinMs * expf(x * logf((float)vibMaxMs / (float)vibMinMs)) + 0.5f);
    }
    digitalWrite(VIB_PIN, HIGH);
    const unsigned long off = millis() + d;
    if (!vibOffMs || (long)(off - vibOffMs) > 0) vibOffMs = off;
  }
  digitalWrite(LED_PIN, HIGH);
  ledOn = true;
  ledOffMs = millis() + LED_BLINK_MS;

  char line[224];
  snprintf(line, sizeof(line),
           "%lu %llu %d %llu %.1f %.1f %.1f %d %d %d %d %d %d %d %.1f %d %u %ld %ld %ld",
           count, (unsigned long long)(t - start_time_us), height,
           (unsigned long long)total_deadtime_us,
           temperatureC, humidityPct, pressureHPa,
           dig[0], dig[1], dig[2], ana[0], ana[1], ana[2],
           (int)lroundf(b.mean), peakMv, peakUs, (unsigned)flags,
           (long)dt[0], (long)dt[1], (long)dt[2]);
  emit(line);

  if (scopeOn) scopeEmit(g0);
}

void eventService(bool final) {
  for (int guard = 0; guard < 16; guard++) {
    const uint32_t tail = trigTail;
    if (tail == trigHead) return;
    int64_t t;
    uint8_t src;
    portENTER_CRITICAL(&trigMux);
    t = trigQT[tail % TRIGQ];
    src = trigQSrc[tail % TRIGQ];
    portEXIT_CRITICAL(&trigMux);
    const int64_t now = esp_timer_get_time();

    if (inDeadInterval(t) || !adcH) { trigTail = tail + 1; statDiscarded++; continue; }
    int64_t g0;
    if (!mapTimeToConv(t, &g0)) {
      if (final || now - t > 150000) { trigTail = tail + 1; statDiscarded++; continue; }
      return;
    }
    const int64_t gFirst = g0 - slotsFor(PRE_NEEDED_US);
    const int64_t gLast = g0 + slotsFor(postNeededUs());
    if (gFirst < 0 || gWritten - gFirst > (int64_t)CONV_RING) {
      trigTail = tail + 1; statDiscarded++; continue;   // 区間の始まりより前、またはリングから消えた
    }
    if (gWritten <= gLast) {
      if (final || now - t > 150000) { trigTail = tail + 1; statDiscarded++; continue; }
      return;
    }
    // 相手の COIN_OUT（DIG_IN）がトリガより後に来ることもあるので、窓の分は待つ
    if (!final && extEnabled && now < t + (int64_t)coinWinUs + 50) return;

    trigTail = tail + 1;
    statTrig++;
    total_deadtime_us += EVENT_DEAD_US;
    processEvent(t, src, g0);
  }
}

// ==========================================
//   オシロ（WF 行）
// ==========================================
static char scopeLine[1600];
static size_t scopeLen = 0;
static inline void slChar(char c) { if (scopeLen < sizeof(scopeLine) - 1) scopeLine[scopeLen++] = c; }
static void slStr(const char* s) { while (*s) slChar(*s++); }
static void slUInt(uint32_t v) {
  char t[12];
  int n = 0;
  do { t[n++] = (char)('0' + (v % 10)); v /= 10; } while (v);
  while (n) slChar(t[--n]);
}

void scopeEmit(int64_t g0) {
  const unsigned long now = millis();
  const unsigned long minMs = scopeRate ? (1000UL / scopeRate) : 0UL;
  if (minMs && scopeEmitted && (now - scopeLastEmitMs) < minMs) return;
  scopeLastEmitMs = now;

  int64_t gA = g0 - (int64_t)SCOPE_PRE * a0Stride;
  const int64_t gB = g0 + (int64_t)SCOPE_POST * a0Stride;
  if (gA < 0) gA = 0;                                       // 区間の始まりより前は無い
  if (gWritten - gA > (int64_t)CONV_RING) gA = gWritten - CONV_RING;
  int npre = 0, ntot = 0;
  for (int64_t g = gA; g <= gB; g++) {
    const uint16_t rec = convRing[g & CONV_RING_MASK];
    if (rec == CONV_INVALID || (rec >> 12) != 0) continue;
    if (g < g0) npre++;
    ntot++;
  }
  const uint32_t periodNs = (uint32_t)lround(convPeriodNs * a0Stride);
  scopeLen = 0;
  slStr("WF,");  slUInt(scopeEmitted);
  slChar(',');   slUInt((uint32_t)(now - scopeEnterMs));
  slStr(",U,");  slUInt((uint32_t)npre);
  slChar(',');   slUInt((uint32_t)ntot);
  slChar(',');   slUInt(periodNs);
  for (int64_t g = gA; g <= gB; g++) {
    const uint16_t rec = convRing[g & CONV_RING_MASK];
    if (rec == CONV_INVALID || (rec >> 12) != 0) continue;
    slChar(',');
    slUInt(rec & 0x0FFF);
  }
  scopeLine[scopeLen] = '\0';
  emitLine(scopeLine, false, true);   // SD には書かない
  scopeEmitted++;
}

void printScope() { emit(scopeOn ? "SCOPE:ON" : "SCOPE:OFF"); }
void printScopeRate() { emitf("SCOPE_RATE:%lu", (unsigned long)scopeRate); }

void scopeSetOn(bool on) {
  if (on == scopeOn) { printScope(); return; }
  scopeOn = on;
  if (on) {
    scopeEnterMs = millis();
    scopeEmitted = 0;
    scopeLastEmitMs = 0;
    emit("### SCOPE: ON - counting continues (v2.1: the DMA keeps running).");
    emit("###        A0 is the shaped pulse (tau 47 us, peak ~46 us after the trigger).");
    if (bleDeviceConnected) emit("### WARN: scope over BLE is slow (one waveform = several notifications).");
  } else {
    emit("### SCOPE: OFF");
  }
  printScope();
}

// ==========================================
//   A0 の測定（較正・NOISE・AUTO_THRESH）
// ==========================================

void a0AccBegin() {
  memset(a0Hist, 0, sizeof(a0Hist));
  a0HistN = 0;
  a0Acc = true;
}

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
  // パルスを除いた平均（中央値 ±40 カウント）。較正にはこちらを使う。
  double tSum = 0.0, tRaw = 0.0;
  uint32_t tN = 0;
  for (int r = s.p50 - 40; r <= s.p50 + 40; r++) {
    if (r < 0 || r > 4095) continue;
    const uint32_t c = a0Hist[r];
    tSum += (double)adcMvLut[r] * c;
    tRaw += (double)r * c;
    tN += c;
  }
  if (tN) { s.trimMv = (float)(tSum / tN); s.trimRaw = (float)(tRaw / tN); }
  s.zeros = a0Hist[0];
  return s;
}

bool wdtOn = false;

void serviceWait(uint32_t ms, bool withEvents) {
  const uint32_t t0 = millis();
  do {
    dmaService();
    if (withEvents) eventService(false);
    txService();
    if (wdtOn) feedLoopWDT();
    delay(1);
  } while (millis() - t0 < ms);
}

A0Stats measureA0(uint32_t ms, bool withEvents) {
  a0AccBegin();
  serviceWait(ms, withEvents);
  return a0AccEnd();
}

void printBase(const A0Stats& st) {
  emitf("BASE:%.1f RAW:%.1f SLOPE:%.5f GAIN:%.1f OFS:%.1f",
        st.trimMv, st.trimRaw, ofsSlope, ofsSlope > 0 ? ofsSlope / OFS_INJECT : 0.0f, codeToMv(ofsCode));
}

// ==========================================
//   ベースラインの持ち上げ（ch C）  AN-10・AN-08
// ==========================================
// 1. ch C を 2.048 V と 1.448 V（A0 が低ければ 1.848 V）にして A0 の静止値を測り、傾き s = ΔA0 / ΔVc を求める。
//    s / 0.0015 がゲインの推定値になる（AN-06 の確認にも使える）。
// 2. ch C = lift / s にする（本来の静止電圧から +lift。既定 90 mV）。
// 3. A0 が 55 mV 未満なら 57.5 mV になるまで足す。2.048 V でも届かなければ警告する。
// U2B のずれの分だけ TP2 は A0 と違うので、最初の基板では TP2・TP3 をテスタでも確かめること。
// ch C を上の端とその下の 2 点にして、A0 の傾きを測る。200 mV の幅では 1 回ごとに約 6 % ばらついた（x64 の実機で
// 標準偏差 3.6）ので、A0 に余裕があるときは 600 mV 動かす（同じ基板で 1.0）。ゲインが低いと下の点が 0 で切れるので 200 mV。
// 終わったとき ch C は下の点のまま。
float measureSlope(A0Stats* hi, A0Stats* lo, float* loMv) {
  setOfsCode(4095);
  serviceWait(300, false);   // 整形段の C14 の戻り（4.7 ms）を十分待つ
  *hi = measureA0(150, false);
  const uint16_t step = hi->trimMv > 100.0f ? 1200 : 400;
  setOfsCode(4095 - step);
  serviceWait(300, false);
  *lo = measureA0(150, false);
  *loMv = codeToMv(4095 - step);
  return (hi->trimMv - lo->trimMv) / (2047.5f - *loMv);
}

bool autoBase(float lift) {
  if (!dacPresent) { emit("### AUTO_BASE: MCP4728 not found."); return false; }
  const int64_t t0 = pauseBegin();
  const uint16_t oldOfs = ofsCode;
  const A0Stats before = measureA0(100, false);
  emitf("### AUTO_BASE: measuring the A0 slope against ch C (lift %.0f mV)...", lift);

  A0Stats hi, lo;
  float loMv = 0.0f;
  const float s = measureSlope(&hi, &lo, &loMv);
  emitf("### AUTO_BASE: A0 %.1f mV @ch C 2047.5 mV, %.1f mV @%.1f mV -> slope %.5f (gain ~x%.1f)",
        hi.trimMv, lo.trimMv, loMv, s, s / OFS_INJECT);
  if (!(s > 0.004f)) {
    emit("### AUTO_BASE: ERROR slope too small. Check MCP4728 ch C and R38, or the gain trimmer R10. ch C restored.");
    setOfsCode(oldOfs);
    serviceWait(300, false);
    pauseEnd(t0);
    return false;
  }
  ofsSlope = calSlope = s;

  float vc = lift / s;
  bool clipped = false;
  if (vc > 2047.5f) { vc = 2047.5f; clipped = true; }
  setOfsCode(mvToCode(vc));
  serviceWait(300, false);
  A0Stats st = measureA0(200, false);
  if (st.trimMv < BASE_MIN_MV && !clipped) {
    vc += (BASE_TOPUP_MV - st.trimMv) / s;
    if (vc > 2047.5f) { vc = 2047.5f; clipped = true; }
    setOfsCode(mvToCode(vc));
    serviceWait(300, false);
    st = measureA0(200, false);
  }
  baseMvNow = st.trimMv;
  baseLow = (st.trimMv < BASE_MIN_MV);

  // VTH は絶対値なので、ベースラインが動いた分だけ動かしてベースラインからの高さを保つ
  if (vthCode != VTH_SAFE_CODE && !isnan(before.trimMv)) {
    setVthCode(mvToCode(codeToMv(vthCode) + (st.trimMv - before.trimMv)));
  }

  printBase(st);
  // 届くゲインの下限は lift / (0.0015 × 2047.5 mV)。+90 mV なら ×29。それより下でも A0 が 55 mV あれば使える
  if (clipped) emitf("### AUTO_BASE: WARN ch C is at its maximum (2.048 V). Below about x%.0f the +%.0f mV lift is not reachable. "
                     "Raise the gain with R10 if A0 stays below 55 mV (or R38 22 kOhm for x5-x10).",
                     lift / (OFS_INJECT * 2047.5f), lift);
  if (baseLow) emitf("### AUTO_BASE: WARN A0 baseline %.1f mV < %.0f mV. Small pulses may be clipped (AN-10).", st.trimMv, BASE_MIN_MV);
  emit("### AUTO_BASE: on the first board, check TP2 and TP3 with a meter (both >= 55 mV).");
  savePrefs();
  pauseEnd(t0);
  return !baseLow;
}

// 起動のたびにゲインを測り直す（約 1.2 秒）。R10 を回したあとも #CFG の GAIN が古いままだったため。
// 較正したときから 20 % 以上変わっていたら知らせる（VTH・THRESH・ch C は較正したときの値のまま）。
void checkGain() {
  if (!(calSlope > 0.004f)) return;
  const uint16_t c0 = ofsCode;
  A0Stats hi, lo;
  float loMv = 0.0f;
  const float s = measureSlope(&hi, &lo, &loMv);
  setOfsCode(c0);
  serviceWait(300, false);
  if (!(s > 0.004f)) { emitf("### WARN: gain check failed (slope %.5f). Check R10 and MCP4728 ch C.", s); return; }
  ofsSlope = s;
  emitf("### Gain check: x%.1f (x%.1f at the last calibration)", s / OFS_INJECT, calSlope / OFS_INJECT);
  if (fabsf(s / calSlope - 1.0f) > 0.20f) emit("### WARN: the gain changed since the last calibration. Run CALIBRATE (VTH and THRESH are still the old ones).");
}

// 起動時の確認。A0 が 55 mV 未満なら、測ってある傾きで ch C を足す（無ければ AUTO_BASE）。
void checkBaseline(bool topUp) {
  A0Stats st = measureA0(200, false);
  baseMvNow = st.trimMv;
  baseLow = (st.trimMv < BASE_MIN_MV);
  printBase(st);
  if (!baseLow || !topUp || !dacPresent) return;
  emitf("### WARN: A0 baseline %.1f mV < %.0f mV (gain changed?). Raising ch C...", st.trimMv, BASE_MIN_MV);
  if (ofsSlope > 0.004f && ofsCode < 4095) {
    const float before = st.trimMv;
    float vc = codeToMv(ofsCode) + (BASE_TOPUP_MV - st.trimMv) / ofsSlope;
    if (vc > 2047.5f) vc = 2047.5f;
    setOfsCode(mvToCode(vc));
    serviceWait(300, false);
    st = measureA0(200, false);
    baseMvNow = st.trimMv;
    baseLow = (st.trimMv < BASE_MIN_MV);
    if (vthCode != VTH_SAFE_CODE) setVthCode(mvToCode(codeToMv(vthCode) + (st.trimMv - before)));
    printBase(st);
    savePrefs();
    mcpSaveEeprom();
  } else {
    autoBase(liftMv);
  }
  if (baseLow) emit("### WARN: baseline still below 55 mV. Run CALIBRATE, or check the gain (x20-x105).");
}

// ==========================================
//   コンパレータのエッジをハードで数える（PCNT）
// ==========================================
// AUTO_VTH の掃引ではしきい値がノイズの山を横切るので、エッジが数百 kHz になることがある。
// 割り込みで数えると CPU が止まるので、その間は Trigger の割り込みを外して PCNT で数える。
static pcnt_unit_handle_t pcntUnit = nullptr;
static pcnt_channel_handle_t pcntChan = nullptr;

bool pcntBegin() {
  pcnt_unit_config_t uc = {};
  uc.low_limit = -1;
  uc.high_limit = 32767;
  if (pcnt_new_unit(&uc, &pcntUnit) != ESP_OK) { pcntUnit = nullptr; return false; }
  pcnt_chan_config_t cc = {};
  cc.edge_gpio_num = TRIGGER_PIN;
  cc.level_gpio_num = -1;
  if (pcnt_new_channel(pcntUnit, &cc, &pcntChan) != ESP_OK) {
    pcnt_del_unit(pcntUnit);
    pcntUnit = nullptr;
    pcntChan = nullptr;
    return false;
  }
  pcnt_channel_set_edge_action(pcntChan, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD);
  pcnt_unit_enable(pcntUnit);
  pcnt_unit_clear_count(pcntUnit);
  pcnt_unit_start(pcntUnit);
  return true;
}

void pcntEnd() {
  if (!pcntUnit) return;
  pcnt_unit_stop(pcntUnit);
  pcnt_unit_disable(pcntUnit);
  if (pcntChan) pcnt_del_channel(pcntChan);
  pcnt_del_unit(pcntUnit);
  pcntChan = nullptr;
  pcntUnit = nullptr;
  gpio_pullup_dis((gpio_num_t)TRIGGER_PIN);   // PCNT が入れたプルアップを外す（U5 が駆動しているので実害は無い）
}

// ms の間の立ち上がりの数。32767 であふれないよう 5 ms ごとに読んで足す（6.5 MHz まで）。
uint32_t countEdges(uint32_t ms) {
  if (!pcntUnit) {
    const uint32_t e0 = compEdgeCount;
    serviceWait(ms, false);
    return compEdgeCount - e0;
  }
  uint32_t total = 0;
  pcnt_unit_clear_count(pcntUnit);
  const uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    serviceWait(5, false);
    int c = 0;
    pcnt_unit_get_count(pcntUnit, &c);
    pcnt_unit_clear_count(pcntUnit);
    if (c > 0) total += (uint32_t)c;
  }
  return total;
}

// ==========================================
//   コンパレータのしきい値（ch A）  F-1
// ==========================================
// 1. VTH を A0 の静止値の 100 mV 下から 2 mV ずつ上げ、コンパレータの出力が
//    High に張り付いた状態から Low に戻る点（解放点）を探す。
//    解放点 ≈ TP2 の静止電圧 + ヒステリシス（約 22 mV）なので、TP2 の推定にもなる。
// 2. 解放点から上へ、エッジの数が target [/s] 以下になる点（ニー）を探す。
// 3. VTH = ニー + margin。
bool autoVth(uint32_t target, float margin) {
  if (!dacPresent) { emit("### AUTO_VTH: MCP4728 not found."); return false; }
  const int64_t t0 = pauseBegin();
  attachTrigIsr(false);     // 掃引中は割り込みを使わず PCNT で数える
  const bool hwCount = pcntBegin();
  if (!hwCount) {
    emit("### AUTO_VTH: WARN PCNT unavailable, counting edges with the interrupt.");
    attachTrigIsr(true);
    trigAccept = false;
  }
  const A0Stats st = measureA0(100, false);
  const float base = isnan(st.trimMv) ? 60.0f : st.trimMv;

  auto findRelease = [&](float from, float to) -> float {
    bool firstStep = true;
    for (float v = from; v <= to && v <= 2047.0f; v += 2.0f) {
      setVthCode(mvToCode(v));
      serviceWait(firstStep ? 20 : 6, false);   // R25 + C12（τ 1 ms）
      firstStep = false;
      int lows = 0;
      for (int i = 0; i < 20; i++) {
        if (gpio_get_level((gpio_num_t)TRIGGER_PIN) == 0) lows++;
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
  if (release < 0.0f || release == 0.0f) {
    if (release < 0.0f) emit("### AUTO_VTH: ERROR Trigger stayed HIGH up to A0 + 300 mV. Check U5, R35/R36 and the MCP4728 ch A line.");
    else emit("### AUTO_VTH: ERROR Trigger is LOW even at VTH = 0 V. Check U5, R27 and D8.");
    setVthCode(VTH_SAFE_CODE);
    pcntEnd();
    pauseEnd(t0);
    return false;
  }

  emit("### AUTO_VTH sweep: VTH[mV],comp_rate[/s]");
  float knee = -1.0f, v = release;
  for (; v <= release + 400.0f && v <= 2047.0f; v += 2.0f) {
    setVthCode(mvToCode(v));
    serviceWait(6, false);
    const uint32_t rate = countEdges(100) * 10;
    emitf("### %.1f,%lu", v, (unsigned long)rate);
    if (rate <= target) { knee = v; break; }
  }
  if (knee < 0.0f) {
    knee = v - 2.0f;
    emit("### AUTO_VTH: WARN rate never dropped below target within +400 mV. Raise the target or look for a noise source.");
  }
  float vth = knee + margin;
  if (vth > 2047.0f) vth = 2047.0f;
  setVthCode(mvToCode(vth));
  serviceWait(10, false);
  const uint32_t finalRate = countEdges(500) * 2;
  pcntEnd();

  tp2EstMv = release - COMP_HYST_MV;
  emitf("### AUTO_VTH: release %.1f mV (TP2 ~%.1f mV), knee %.1f mV, VTH %.1f mV = TP2 + %.1f mV, rate %lu/s (target <= %lu/s)",
        release, tp2EstMv, knee, codeToMv(vthCode), codeToMv(vthCode) - tp2EstMv,
        (unsigned long)finalRate, (unsigned long)target);
  if (tp2EstMv < BASE_MIN_MV) {
    emitf("### AUTO_VTH: WARN TP2 estimate %.1f mV < 55 mV. Run AUTO_BASE (AN-10).", tp2EstMv);
  }
  savePrefs();
  pauseEnd(t0);
  printVth();
  return true;
}

// ==========================================
//   ソフトのしきい値（SIGNAL_THRESHOLD）  FW-07
// ==========================================
// DUAL の棄却と ANALOG のトリガに使う。A0 を 1 秒集め、ベースラインの揺れの上側
// （p98 − 中央値）に margin を足す。v2 の「最大値 + margin」と違い、途中に本物の
// パルスが入っても跳ね上がらない。計数は止めない。
void autoThresh(int margin) {
  emit("### Auto-calibrating threshold...");
  const A0Stats st = measureA0(1000, true);
  if (!st.n) { emit("### AUTO_THRESH: ERROR no A0 samples (DMA stopped?)"); return; }
  int thr = (st.p98 - st.p50) + margin;
  if (thr < 1) thr = 1;
  if (thr > ADC_MAX) thr = ADC_MAX;
  SIGNAL_THRESHOLD = thr;
  emitf("### Auto-threshold calib: n=%lu p2=%d p50=%d p98=%d max=%d rms=%.2f mV margin=%d -> thr=%d",
        (unsigned long)st.n, st.p2, st.p50, st.p98, st.maxv, st.rmsMv, margin, thr);
  savePrefs();
}

bool calibrateAll() {
  emit("### CALIBRATE: AUTO_BASE -> AUTO_VTH -> AUTO_THRESH -> MCP4728 EEPROM");
  bool ok = autoBase(liftMv);
  ok = autoVth(AUTO_VTH_TARGET_DEFAULT, AUTO_VTH_MARGIN_DEFAULT) && ok;
  autoThresh(autoMargin);
  // 失敗したときは EEPROM に書かず、「較正済み」にもしない。次の起動でもう一度やり直す。
  if (ok) {
    if (mcpSaveEeprom()) emit("### CALIBRATE: ch A / ch C written to the MCP4728 EEPROM.");
    else emit("### CALIBRATE: WARN MCP4728 EEPROM write failed.");
  } else {
    emit("### CALIBRATE: FAILED. Fix the cause and send CALIBRATE again (it also runs at the next boot).");
  }
  dacCalibrated = ok;
  savePrefs();
  printCfg();
  return ok;
}

// ==========================================
//   HV の監視  HV-04
// ==========================================
// HV_MON（GPIO5、ADC1_CH4）は A0 と同じ ADC1 なので、DMA を一時的に HV_MON だけに
// 切り替えて読む（約 10 ms。止めていた時間はデッドタイムに入れる）。
bool hvMeasure() {
  const int64_t t0 = pauseBegin();
  static const uint8_t hvPat[] = { (uint8_t)HV_ADC_CH };
  float mv = NAN;
  if (dmaStartPattern(hvPat, 1)) {
    const uint32_t ms0 = millis();
    while (gWritten < 64 + 256 && millis() - ms0 < 60) { dmaService(); delay(1); }
    double sum = 0.0;
    int n = 0;
    for (int64_t g = 64; g < gWritten && g < 64 + 256; g++) {   // 切り替え直後の 1 フレームは捨てる
      const uint16_t rec = convRing[g & CONV_RING_MASK];
      if (rec == CONV_INVALID || (rec >> 12) != HV_ADC_CH) continue;
      sum += adcMvLut[rec & 0x0FFF];
      n++;
    }
    if (n) mv = (float)(sum / n);
  }
  dmaStartNormal();
  pauseEnd(t0);
  if (isnan(mv)) return false;
  hvMonMv = mv;
  hvVolts = mv / 1000.0f * hvK;
  return true;
}

void printHv() { emitf("HV:%.2f MON:%.1f K:%.4f", hvVolts, hvMonMv, hvK); }

void hvCheckWarn() {
  const bool sat = !isnan(hvMonMv) && hvMonMv > 3000.0f;
  const bool bad = isnan(hvVolts) || hvVolts < HV_MIN_V || hvVolts > HV_MAX_V || sat;
  if (bad && !hvWarned) {
    if (sat) emit("### WARN: HV_MON is near the ADC limit (> 3.0 V). HV may be above 33 V.");
    emitf("### WARN: HV %.2f V is outside %.0f-%.0f V. Measure C18 with a meter. HV is fixed in hardware and cannot be switched off by the firmware.",
          hvVolts, HV_MIN_V, HV_MAX_V);
  } else if (!bad && hvWarned) {
    emitf("### HV back in range: %.2f V", hvVolts);
  }
  hvWarned = bad;
}

// ==========================================
//   NOISE（A0 の静止値の分布）  14 章の 3・11
// ==========================================
bool noiseActive = false;
unsigned long noiseEndMs = 0;

void finishNoise() {
  noiseActive = false;
  const A0Stats s = a0AccEnd();
  if (!s.n) { emit("NOISE:n=0"); return; }
  emitf("NOISE:n=%lu mean=%.2f rms=%.2f p2=%d p50=%d p98=%d min=%d max=%d zero=%lu raw_p50=%d trim=%.2f",
        (unsigned long)s.n, s.meanMv, s.rmsMv, adcMvLut[s.p2], adcMvLut[s.p50], adcMvLut[s.p98],
        adcMvLut[s.minv], adcMvLut[s.maxv], (unsigned long)s.zeros, s.p50, s.trimMv);
}

// ==========================================
//   microSD
// ==========================================
File sdLogFile;
bool sdReady = false;
bool sdWriteFailed = false;
char sdLogPath[16] = { 0 };
int  sdCdPresentLevel = LOW;
bool sdCdKnown = false;
int  sdCdLast = -1;
bool sdCdPending = false;
unsigned long sdCdChangedMs = 0;
unsigned long sdLastFlushMs = 0;

void sdWriteLine(const char* s) {
  if (!sdReady || !sdLogFile) return;
  const size_t n = strlen(s);
  if (sdLogFile.write((const uint8_t*)s, n) != n || sdLogFile.write((uint8_t)'\n') != 1) {
    sdReady = false;
    sdLogFile.close();
    if (!sdWriteFailed) {
      sdWriteFailed = true;
      emitLine("SD: write failed", false, true);
    }
  }
}

// 次の LOGnnnn.TXT を作る。v2 は SD.exists() を 1 から順に呼んでいて、1 回ごとにディレクトリを
// 読み直すのでファイルが数百あると数秒かかった（ウォッチドッグに掛かる）。1 回の走査で最大の番号を探す。
bool openNextSdLogFile() {
  unsigned int maxIdx = 0;
  File root = SD.open("/");
  if (root) {
    int n = 0;
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
      const char* nm = f.name();
      const char* base = strrchr(nm, '/');
      base = base ? base + 1 : nm;
      unsigned int idx = 0;
      if (strlen(base) == 11 && strncasecmp(base, "LOG", 3) == 0 && strcasecmp(base + 7, ".TXT") == 0 &&
          sscanf(base + 3, "%4u", &idx) == 1 && idx > maxIdx) {
        maxIdx = idx;
      }
      f.close();
      if (wdtOn && (++n & 31) == 0) feedLoopWDT();
    }
    root.close();
  }
  if (maxIdx >= 9999) { sdLogPath[0] = '\0'; return false; }
  snprintf(sdLogPath, sizeof(sdLogPath), "/LOG%04u.TXT", maxIdx + 1);
  sdLogFile = SD.open(sdLogPath, FILE_WRITE);
  return (bool)sdLogFile;
}

void sdInit() {
  pinMode(SD_CD_PIN, INPUT_PULLUP);
  pinMode(SD_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);
  pinMode(SD_MISO_PIN, INPUT_PULLUP);
  delay(20);
  const int cd = digitalRead(SD_CD_PIN);
  sdCdLast = cd;

  const uint32_t freqs[] = { SD_SPI_FREQ_HZ, 1000000, 400000 };
  bool ok = false;
  for (size_t i = 0; i < sizeof(freqs) / sizeof(freqs[0]); i++) {
    SD.end();
    SPI.end();
    delay(5);
    SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);  // CS を渡すので D10（SS）は触られない
    delay(5);
    if (SD.begin(SD_CS_PIN, SPI, freqs[i])) {
      ok = true;
      emitf("SD: init OK at %lu Hz", (unsigned long)freqs[i]);
      break;
    }
    if (wdtOn) feedLoopWDT();
  }
  if (!ok) {
    emitf("SD: init failed (CS=%d MOSI=%d MISO=%d SCK=%d CD=%s)", SD_CS_PIN, SD_MOSI_PIN, SD_MISO_PIN, SD_SCK_PIN,
          cd ? "HIGH" : "LOW");
    emit("SD: check card insert, FAT32 format, and SPI wiring");
    return;
  }
  // カードが読めた = 今の D10 のレベルが「カードあり」（極性は未確認なので実物から覚える。MC-06）
  sdCdPresentLevel = cd;
  sdCdKnown = true;
  if (!openNextSdLogFile()) { emit("SD: log file create failed"); return; }
  sdReady = true;
  sdWriteFailed = false;
  sdLastFlushMs = millis();
  emit("SD: ready");
  emitf("SD: logging to %s (card detect D10 = %s when inserted)", sdLogPath, cd ? "HIGH" : "LOW");
  // 計測中に作り直したファイルにも、列の説明と設定を先頭に入れる（起動時は setup() が書く）
  if (measuring) printBootHeader();
}

void sdClose(const char* why) {
  if (sdLogFile) { sdLogFile.flush(); sdLogFile.close(); }
  if (sdReady) emitf("SD: logging stopped (%s)", why);
  sdReady = false;
  if (sdEnabled) emitf("SD: not recording (%s)", why);   // コンソールはこの行で警告を出す
}

void sdService() {
  const unsigned long now = millis();
  const int cd = digitalRead(SD_CD_PIN);
  if (cd != sdCdLast) { sdCdLast = cd; sdCdChangedMs = now; sdCdPending = true; }
  if (sdCdPending && now - sdCdChangedMs > 300) {
    sdCdPending = false;
    if (sdReady && sdCdKnown && cd != sdCdPresentLevel) {
      sdClose("card removed");
    } else if (!sdReady && sdEnabled) {
      emit("SD: card detect changed, trying to mount...");
      sdInit();
    }
  }
  if (sdReady && now - sdLastFlushMs >= SD_FLUSH_INTERVAL_MS) {
    sdLastFlushMs = now;
    sdLogFile.flush();
  }
}

void applySdEnable() {
  if (!sdEnabled) sdClose("SD:OFF");
  else if (!sdReady) sdInit();
}

// ==========================================
//   Preferences（namespace "cosmic21"。v2 の "cosmic" とは分ける）
// ==========================================
void loadPrefs() {
  prefs.begin("cosmic21", true);
  const bool hasName = prefs.isKey("ble_name");
  SIGNAL_THRESHOLD = prefs.getInt("sig_thresh", SIG_THRESH_DEFAULT);
  autoMargin = prefs.getInt("auto_margin", AUTO_MARGIN_DEFAULT);
  uint8_t m = prefs.getUChar("trig_mode", TRIGGER_MODE_DIGITAL_ONLY);
  triggerMode = (m <= TRIGGER_MODE_ANALOG_ONLY) ? (TriggerMode)m : TRIGGER_MODE_DIGITAL_ONLY;
  sdEnabled     = prefs.getUChar("sd_en", 1) != 0;
  extEnabled    = prefs.getUChar("ext_en", 1) != 0;
  oledEnabled   = prefs.getUChar("oled_en", 1) != 0;
  buzzerEnabled = prefs.getUChar("buzz_en", 0) != 0;   // 保存が無ければ OFF（上の既定と同じ）
  vibEnabled    = prefs.getUChar("vib_en", 1) != 0;
  beepFreqMinHz = prefs.getUInt("beep_fmin", beepFreqMinHz);
  beepFreqMaxHz = prefs.getUInt("beep_fmax", beepFreqMaxHz);
  beepMs        = prefs.getULong("beep_ms", beepMs);
  vibMinMs      = prefs.getUInt("vib_min", vibMinMs);
  vibMaxMs      = prefs.getUInt("vib_max", vibMaxMs);
  vthCode       = prefs.getUShort("vth_code", VTH_SAFE_CODE);
  ofsCode       = prefs.getUShort("ofs_code", OFS_DEFAULT_CODE);
  dacCalibrated = prefs.getUChar("dac_cal", 0) != 0;
  ofsSlope      = prefs.getFloat("ofs_slope", 0.0f);
  liftMv        = prefs.getFloat("lift_mv", LIFT_MV_DEFAULT);
  hvK           = prefs.getFloat("hv_k", HV_K_DEFAULT);
  extAnaCount   = prefs.getUChar("ext_ana", 0);
  coinWinUs     = prefs.getUShort("coin_win", COIN_WIN_DEFAULT_US);
  pileupMinUs   = prefs.getInt("pileup_min", PILEUP_MIN_DEFAULT_US);
  bleEnabled    = prefs.getUChar("ble_en", 1) != 0;
  String n = prefs.getString("ble_name", "CosmicRay");
  prefs.end();

  if (!hasName) {
    // v2 で付けた BLE 名があれば引き継ぐ
    if (prefs.begin("cosmic", true)) {
      String old = prefs.getString("ble_name", "");
      prefs.end();
      if (old.length()) n = old;
    }
  }
  strncpy(bleName, n.c_str(), BLE_NAME_MAX);
  bleName[BLE_NAME_MAX] = '\0';
  if (bleName[0] == '\0') strncpy(bleName, "CosmicRay", BLE_NAME_MAX);

  // 壊れた値の健全化
  if (SIGNAL_THRESHOLD < 1 || SIGNAL_THRESHOLD > ADC_MAX) SIGNAL_THRESHOLD = SIG_THRESH_DEFAULT;
  if (autoMargin < 0 || autoMargin > ADC_MAX) autoMargin = AUTO_MARGIN_DEFAULT;
  if (beepFreqMinHz < 50 || beepFreqMinHz > BEEP_FREQ_LIMIT_HZ) beepFreqMinHz = 500;
  if (beepFreqMaxHz <= beepFreqMinHz || beepFreqMaxHz > BEEP_FREQ_LIMIT_HZ) beepFreqMaxHz = 4000;
  if (beepMs < 1 || beepMs > 500) beepMs = 25;
  if (vibMinMs < 1 || vibMinMs > VIB_MS_LIMIT) vibMinMs = 20;
  if (vibMaxMs <= vibMinMs || vibMaxMs > VIB_MS_LIMIT) vibMaxMs = 120;
  if (vthCode > 4095) vthCode = VTH_SAFE_CODE;
  if (ofsCode > 4095) ofsCode = OFS_DEFAULT_CODE;
  if (!(liftMv >= 10.0f && liftMv <= 300.0f)) liftMv = LIFT_MV_DEFAULT;
  if (!(hvK > 5.0f && hvK < 20.0f)) hvK = HV_K_DEFAULT;
  if (!(ofsSlope >= 0.0f && ofsSlope < 1.0f)) ofsSlope = 0.0f;
  calSlope = ofsSlope;
  if (extAnaCount > 3) extAnaCount = 0;
  if (pileupMinUs < 0 || pileupMinUs >= PILEUP_AFTER_US) pileupMinUs = PILEUP_MIN_DEFAULT_US;
  if (coinWinUs < 1 || coinWinUs > COIN_WIN_MAX_US) coinWinUs = COIN_WIN_DEFAULT_US;
}

void savePrefs() {
  prefs.begin("cosmic21", false);
  prefs.putInt("sig_thresh", SIGNAL_THRESHOLD);
  prefs.putInt("auto_margin", autoMargin);
  prefs.putUChar("trig_mode", (uint8_t)triggerMode);
  prefs.putUChar("sd_en", sdEnabled ? 1 : 0);
  prefs.putUChar("ext_en", extEnabled ? 1 : 0);
  prefs.putUChar("oled_en", oledEnabled ? 1 : 0);
  prefs.putUChar("buzz_en", buzzerEnabled ? 1 : 0);
  prefs.putUChar("vib_en", vibEnabled ? 1 : 0);
  prefs.putUInt("beep_fmin", beepFreqMinHz);
  prefs.putUInt("beep_fmax", beepFreqMaxHz);
  prefs.putULong("beep_ms", beepMs);
  prefs.putUInt("vib_min", vibMinMs);
  prefs.putUInt("vib_max", vibMaxMs);
  prefs.putUShort("vth_code", vthCode);
  prefs.putUShort("ofs_code", ofsCode);
  prefs.putUChar("dac_cal", dacCalibrated ? 1 : 0);
  prefs.putFloat("ofs_slope", calSlope);
  prefs.putFloat("lift_mv", liftMv);
  prefs.putFloat("hv_k", hvK);
  prefs.putUChar("ext_ana", extAnaCount);
  prefs.putUShort("coin_win", coinWinUs);
  prefs.putInt("pileup_min", pileupMinUs);
  prefs.putUChar("ble_en", bleEnabled ? 1 : 0);
  prefs.putString("ble_name", bleName);
  prefs.end();
}

// ==========================================
//   状態の表示
// ==========================================
const char* modeName() {
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY || !dacPresent) return "ANALOG";
  if (triggerMode == TRIGGER_MODE_DUAL) return "DUAL";
  return "DIGITAL";
}
void printThresholds() { emitf("THRESH:%d VTH:%.1f", SIGNAL_THRESHOLD, codeToMv(vthCode)); }
void printTriggerMode() { emitf("MODE:%s", modeName()); }
void printSdStatus() {
  emit(sdEnabled ? "SD:ON" : "SD:OFF");
  if (sdEnabled && !sdReady) emit("SD: not recording (no card, or the card could not be used)");
}
void printPileupMin()   { emitf("PILEUP_MIN:%d", pileupMinUs); }
void printBleOnOff()    { emit(bleEnabled ? "BLE:ON" : "BLE:OFF"); }
void printExtStatus()   { emit(extEnabled ? "EXT:ON" : "EXT:OFF"); }
void printOledStatus()  { emit(oledEnabled ? "OLED:ON" : "OLED:OFF"); }
void printBuzzerStatus(){ emit(buzzerEnabled ? "BUZZER:ON" : "BUZZER:OFF"); }
void printVibStatus()   { emit(vibEnabled ? "VIB:ON" : "VIB:OFF"); }
void printVibMs()       { emitf("VIBMS:%u,%u", vibMinMs, vibMaxMs); }
void printBeep()        { emitf("BEEP:%u,%u,%lu", beepFreqMinHz, beepFreqMaxHz, beepMs); }
void printBleName()     { emitf("BLENAME:%s", bleName); }
void printAutoMargin()  { emitf("AUTO_MARGIN:%d", autoMargin); }
void printExtAna()      { emitf("EXT_ANA:%u", (unsigned)extAnaCount); }
void printCoinWin()     { emitf("COIN_WIN:%u", (unsigned)coinWinUs); }
void printVersion()     { emitf("VER:FW=%s BOARD=%s FMT=%d", FW_VERSION, BOARD_REV, LOG_FORMAT); }
void printBtAddr()      { emitf("BTADDR:%s", BLEDevice::getAddress().toString().c_str()); }

void printCfg() {
  emitf("#CFG FW=%s BOARD=%s FMT=%d MODE=%s VTH_mV=%.1f OFS_mV=%.1f BASE_mV=%.1f TP2_mV=%.1f GAIN=%.1f "
        "HV_V=%.2f TAU_us=%d THRESH=%d EXT=%d EXT_ANA=%u COIN_WIN_us=%u DAC=%d",
        FW_VERSION, BOARD_REV, LOG_FORMAT, modeName(), codeToMv(vthCode), codeToMv(ofsCode),
        baseMvNow, tp2EstMv, ofsSlope > 0 ? ofsSlope / OFS_INJECT : 0.0f, hvVolts, SHAPING_TAU_US,
        SIGNAL_THRESHOLD, extEnabled ? 1 : 0, (unsigned)extAnaCount, (unsigned)coinWinUs, dacPresent ? 1 : 0);
}

void printStat() {
  const int64_t now = esp_timer_get_time();
  const double live = (double)(now - start_time_us) - (double)total_deadtime_us;
  emitf("STAT:count=%lu trig=%lu rejected=%lu merged=%lu lost=%lu discarded=%lu overflow=%lu restarts=%lu "
        "edges=%lu storms=%lu txdrop=%lu bledrop=%lu live_s=%.1f dead_s=%.3f",
        count, (unsigned long)statTrig, (unsigned long)statRejected, (unsigned long)trigMerged,
        (unsigned long)trigLost, (unsigned long)statDiscarded, (unsigned long)statOverflow,
        (unsigned long)statRestarts, (unsigned long)compEdgeCount, (unsigned long)statStorms, (unsigned long)statTxDrop,
        (unsigned long)statBleDrop, live / 1e6, total_deadtime_us / 1e6);
  emitf("### USB: kicks=%lu raw=%lx ena=%lx conf=%lx", (unsigned long)statUsbKick, (unsigned long)usbRaw, (unsigned long)usbEna, (unsigned long)usbConf);
}

void printHelp() {
  emit("### Commands (v2.1):");
  emit("###  GET_THRESH SET_THRESH:<adc> AUTO_THRESH[:<margin>] GET/SET_AUTO_MARGIN");
  emit("###  GET_VTH SET_VTH:<mV> AUTO_VTH[:<rate/s>[,<margin mV>]]");
  emit("###  GET_OFS SET_OFS:<mV> AUTO_BASE[:<lift mV>] GET_BASE CALIBRATE SAVE_DAC GET_DAC");
  emit("###  GET_HV SET_HV_CAL:<volts on C18>  NOISE[:<ms>]  GET_STAT GET_CFG GET_VER");
  emit("###  SET_MODE:DIGITAL|DUAL|ANALOG  SET_EXT:ON|OFF  SET_EXT_ANA:<0-3>  SET_COIN_WIN:<us>");
  emit("###  SET_SD SET_OLED SET_BUZZER SET_VIB :ON|OFF  SET_BEEP:<min>,<max>[,<ms>] SET_VIB_MS:<min>,<max>");
  emit("###  BEEP_TEST VIB_TEST  SET_SCOPE:ON|OFF SET_SCOPE_RATE:<1-20>  SET_BLENAME:<name> GET_BTADDR  RESET");
  emit("###  SET_BLE:ON|OFF  SET_PILEUP_MIN:<us> (CsI: 50)");
}

void printBootHeader() {
  const char* bar = "##########################################################################################";
  emit(bar);
  emit("### Accel Kitchen");
  emit("### https://accel-kitchen.com/");
  emit("### info@accel-kitchen.com");
  emitf("### FMT:%d FW:%s BOARD:%s", LOG_FORMAT, FW_VERSION, BOARD_REV);
  if (sdReady) emitf("### SD log file: %s", sdLogPath);
  emitf("### Signal threshold: %d (VTH %.1f mV)", SIGNAL_THRESHOLD, codeToMv(vthCode));
  printCfg();
  printTriggerMode();
  printSdStatus();
  printExtStatus();
  printOledStatus();
  printVibStatus();
  emit("### Event Time[us] ADC Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 "
       "Base[ADC] Peak[mV] PeakT[us] Flags Dt1[us] Dt2[us] Dt3[us]");
  emit(bar);
}

// ==========================================
//   コマンド（Serial / BLE。どちらも loop() から呼ばれる）
// ==========================================
static bool parseOnOff(const char* s, bool* v) {
  if (strcmp(s, "ON") == 0) { *v = true; return true; }
  if (strcmp(s, "OFF") == 0) { *v = false; return true; }
  return false;
}

void executeCommand(const char* cmd) {
  if (strncmp(cmd, "SET_THRESH:", 11) == 0) {
    int sig;
    if (sscanf(cmd + 11, "%d", &sig) == 1 && sig >= 1 && sig <= ADC_MAX) { SIGNAL_THRESHOLD = sig; savePrefs(); }
    printThresholds();
  } else if (strcmp(cmd, "GET_THRESH") == 0) {
    printThresholds();
  } else if (strcmp(cmd, "AUTO_THRESH") == 0 || strncmp(cmd, "AUTO_THRESH:", 12) == 0) {
    if (cmd[11] == ':') {
      int m;
      if (sscanf(cmd + 12, "%d", &m) == 1) autoMargin = constrain(m, 0, ADC_MAX);
    }
    noiseActive = false;
    autoThresh(autoMargin);
    printThresholds();
    printAutoMargin();
  } else if (strcmp(cmd, "GET_AUTO_MARGIN") == 0) {
    printAutoMargin();
  } else if (strncmp(cmd, "SET_AUTO_MARGIN:", 16) == 0) {
    int m;
    if (sscanf(cmd + 16, "%d", &m) == 1) { autoMargin = constrain(m, 0, ADC_MAX); savePrefs(); }
    printAutoMargin();

  // ---- コンパレータのしきい値（ch A） ----
  } else if (strncmp(cmd, "SET_VTH:", 8) == 0) {
    const float mv = atof(cmd + 8);
    if (mv >= 0.0f && mv <= 2047.5f) { setVthCode(mvToCode(mv)); savePrefs(); }
    printVth();
    printThresholds();
  } else if (strcmp(cmd, "GET_VTH") == 0) {
    printVth();
  } else if (strncmp(cmd, "AUTO_VTH", 8) == 0 || strncmp(cmd, "AUTO_PWM", 8) == 0) {
    // AUTO_PWM は v2 の名前（Web の互換のため残す）
    uint32_t target = AUTO_VTH_TARGET_DEFAULT;
    float margin = AUTO_VTH_MARGIN_DEFAULT;
    if (cmd[8] == ':') {
      long tgt = 0;
      float mg = 0;
      const int n = sscanf(cmd + 9, "%ld,%f", &tgt, &mg);
      if (n >= 1 && tgt >= 0) target = (uint32_t)tgt;
      if (n >= 2 && mg >= 0.0f && mg <= 200.0f) margin = mg;
    }
    noiseActive = false;
    autoVth(target, margin);
    printThresholds();
  } else if (strncmp(cmd, "SET_PWM:", 8) == 0 || strcmp(cmd, "GET_PWM") == 0) {
    emit("### SET_PWM/GET_PWM are for the v2 board. On v2.1 use SET_VTH:<mV> (MCP4728 ch A).");
    printVth();

  // ---- ベースライン（ch C） ----
  } else if (strncmp(cmd, "SET_OFS:", 8) == 0) {
    const float mv = atof(cmd + 8);
    if (mv >= 0.0f && mv <= 2047.5f) {
      const int64_t t0 = pauseBegin();
      setOfsCode(mvToCode(mv));
      serviceWait(300, false);
      pauseEnd(t0);
      savePrefs();
      emit("### OFS changed: TP2 moved, so check VTH (AUTO_VTH).");
    }
    printOfs();
  } else if (strcmp(cmd, "GET_OFS") == 0) {
    printOfs();
  } else if (strncmp(cmd, "AUTO_BASE", 9) == 0 || strcmp(cmd, "SET_BASE") == 0) {
    if (cmd[0] == 'A' && cmd[9] == ':') {
      const float l = atof(cmd + 10);
      if (l >= 10.0f && l <= 300.0f) liftMv = l;
    }
    noiseActive = false;
    autoBase(liftMv);
    printOfs();
  } else if (strcmp(cmd, "GET_BASE") == 0) {
    noiseActive = false;
    const A0Stats st = measureA0(200, true);
    baseMvNow = st.trimMv;
    baseLow = (st.trimMv < BASE_MIN_MV);
    printBase(st);
  } else if (strcmp(cmd, "CALIBRATE") == 0) {
    noiseActive = false;
    calibrateAll();
    printThresholds();
  } else if (strcmp(cmd, "SAVE_DAC") == 0) {
    emit(mcpSaveEeprom() ? "### SAVE_DAC: written to the MCP4728 EEPROM." : "### SAVE_DAC: failed.");
    printDac();
  } else if (strcmp(cmd, "GET_DAC") == 0) {
    if (dacPresent) mcpReadAll();
    printDac();

  // ---- HV ----
  } else if (strcmp(cmd, "GET_HV") == 0) {
    hvMeasure();
    hvCheckWarn();
    printHv();
  } else if (strncmp(cmd, "SET_HV_CAL:", 11) == 0) {
    // テスタで測った C18 の電圧を渡すと、HV_MON の係数を合わせて保存する（HV-04）
    const float v = atof(cmd + 11);
    if (v > 10.0f && v < 40.0f && hvMeasure() && hvMonMv > 100.0f) {
      hvK = v / (hvMonMv / 1000.0f);
      hvVolts = v;
      savePrefs();
    } else {
      emit("### SET_HV_CAL: usage SET_HV_CAL:<volts measured on C18>, e.g. SET_HV_CAL:29.03");
    }
    printHv();

  // ---- 測定・診断 ----
  } else if (strcmp(cmd, "NOISE") == 0 || strncmp(cmd, "NOISE:", 6) == 0) {
    long ms = 1000;
    if (cmd[5] == ':') ms = atol(cmd + 6);
    if (ms < 100) ms = 100;
    if (ms > 60000) ms = 60000;
    a0AccBegin();
    noiseActive = true;
    noiseEndMs = millis() + (unsigned long)ms;
    emitf("### NOISE: collecting A0 for %ld ms (counting continues)...", ms);
  } else if (strcmp(cmd, "GET_STAT") == 0) {
    printStat();
  } else if (strcmp(cmd, "GET_CFG") == 0) {
    printCfg();
  } else if (strcmp(cmd, "GET_VER") == 0) {
    printVersion();
  } else if (strcmp(cmd, "HELP") == 0) {
    printHelp();
  } else if (strcmp(cmd, "RESET") == 0) {
    count = 0;
    start_time_us = esp_timer_get_time();
    total_deadtime_us = 0ULL;
    statTrig = statRejected = statDiscarded = 0;
    portENTER_CRITICAL(&trigMux);
    trigTail = trigHead;   // RESET より前のトリガは捨てる（時刻が負になるため）
    portEXIT_CRITICAL(&trigMux);
    lastProcT = -1000000000LL;
    emit("RESET:OK");

  // ---- モードと外部入力 ----
  } else if (strncmp(cmd, "SET_MODE:", 9) == 0) {
    if (strcmp(cmd + 9, "DIGITAL") == 0) triggerMode = TRIGGER_MODE_DIGITAL_ONLY;
    else if (strcmp(cmd + 9, "DUAL") == 0) triggerMode = TRIGGER_MODE_DUAL;
    else if (strcmp(cmd + 9, "ANALOG") == 0) triggerMode = TRIGGER_MODE_ANALOG_ONLY;
    if (!dacPresent && triggerMode != TRIGGER_MODE_ANALOG_ONLY) {
      emit("### MCP4728 not found: the comparator threshold is unknown, running in ANALOG until it is found.");
    }
    savePrefs();
    applyTriggerMode();
    printTriggerMode();
  } else if (strcmp(cmd, "GET_MODE") == 0) {
    printTriggerMode();
  } else if (strncmp(cmd, "SET_EXT:", 8) == 0) {
    bool v;
    if (parseOnOff(cmd + 8, &v) && v != extEnabled) {
      const int64_t t0 = pauseBegin();
      extEnabled = v;
      dmaStartNormal();   // 外部の ANA_IN を DMA に入れる・外す
      pauseEnd(t0);
      savePrefs();
    }
    printExtStatus();
  } else if (strcmp(cmd, "GET_EXT") == 0) {
    printExtStatus();
  } else if (strncmp(cmd, "SET_EXT_ANA:", 12) == 0) {
    const int k = atoi(cmd + 12);
    if (k >= 0 && k <= 3 && (uint8_t)k != extAnaCount) {
      const int64_t t0 = pauseBegin();
      extAnaCount = (uint8_t)k;
      dmaStartNormal();
      pauseEnd(t0);
      savePrefs();
      if (k > 0) emitf("### EXT_ANA:%d - A0 is now sampled every 24 us (peak >= 0.968), ANA_IN every %d us.", k, k == 1 ? 24 : (k == 2 ? 48 : 72));
    }
    printExtAna();
  } else if (strcmp(cmd, "GET_EXT_ANA") == 0) {
    printExtAna();
  } else if (strncmp(cmd, "SET_COIN_WIN:", 13) == 0) {
    const long w = atol(cmd + 13);
    if (w >= 1 && w <= COIN_WIN_MAX_US) { coinWinUs = (uint16_t)w; savePrefs(); }
    printCoinWin();
  } else if (strcmp(cmd, "GET_COIN_WIN") == 0) {
    printCoinWin();
  } else if (strncmp(cmd, "SET_PILEUP_MIN:", 15) == 0) {
    const long w = atol(cmd + 15);
    if (isdigit((unsigned char)cmd[15]) && w >= 0 && w < PILEUP_AFTER_US) { pileupMinUs = (int)w; savePrefs(); }
    printPileupMin();
  } else if (strcmp(cmd, "GET_PILEUP_MIN") == 0) {
    printPileupMin();

  // ---- 機能の ON/OFF ----
  } else if (strncmp(cmd, "SET_SD:", 7) == 0) {
    bool v;
    if (parseOnOff(cmd + 7, &v)) { sdEnabled = v; savePrefs(); applySdEnable(); }
    printSdStatus();
  } else if (strcmp(cmd, "GET_SD") == 0) {
    printSdStatus();
  } else if (strncmp(cmd, "SET_OLED:", 9) == 0) {
    bool v;
    if (parseOnOff(cmd + 9, &v)) {
      oledEnabled = v;
      savePrefs();
      if (!v && oledReady) { display.clearDisplay(); display.display(); }
    }
    printOledStatus();
  } else if (strcmp(cmd, "GET_OLED") == 0) {
    printOledStatus();
  } else if (strncmp(cmd, "SET_BUZZER:", 11) == 0) {
    bool v;
    if (parseOnOff(cmd + 11, &v)) { buzzerEnabled = v; savePrefs(); }
    printBuzzerStatus();
  } else if (strcmp(cmd, "GET_BUZZER") == 0) {
    printBuzzerStatus();
  } else if (strncmp(cmd, "SET_VIB:", 8) == 0) {
    bool v;
    if (parseOnOff(cmd + 8, &v)) {
      vibEnabled = v;
      if (!v) { digitalWrite(VIB_PIN, LOW); vibOffMs = 0; }
      savePrefs();
    }
    printVibStatus();
  } else if (strcmp(cmd, "GET_VIB") == 0) {
    printVibStatus();
  } else if (strncmp(cmd, "SET_VIB_MS:", 11) == 0) {
    int vmin = 0, vmax = 0;
    if (sscanf(cmd + 11, "%d,%d", &vmin, &vmax) == 2 && vmin >= 1 && vmax > vmin && vmax <= (int)VIB_MS_LIMIT) {
      vibMinMs = (unsigned int)vmin;
      vibMaxMs = (unsigned int)vmax;
      savePrefs();
    }
    printVibMs();
  } else if (strcmp(cmd, "GET_VIB_MS") == 0) {
    printVibMs();
  } else if (strcmp(cmd, "VIB_TEST") == 0) {
    // 短→中→長。待っている間も DMA とトリガは動いているので、計数は止まらない
    const unsigned int mid = (unsigned int)(sqrtf((float)vibMinMs * (float)vibMaxMs) + 0.5f);
    const unsigned int durs[3] = { vibMinMs, mid, vibMaxMs };
    for (int i = 0; i < 3; i++) {
      digitalWrite(VIB_PIN, HIGH);
      serviceWait(durs[i], true);
      digitalWrite(VIB_PIN, LOW);
      serviceWait(200, true);
    }
    vibOffMs = 0;
    printVibMs();
  } else if (strncmp(cmd, "SET_BEEP:", 9) == 0) {
    int fmin = 0, fmax = 0, ms = -1;
    const int n = sscanf(cmd + 9, "%d,%d,%d", &fmin, &fmax, &ms);
    if (n >= 2 && fmin >= 50 && fmax > fmin && fmax <= (int)BEEP_FREQ_LIMIT_HZ) {
      beepFreqMinHz = (unsigned int)fmin;
      beepFreqMaxHz = (unsigned int)fmax;
      if (n == 3 && ms >= 1 && ms <= 500) beepMs = (unsigned long)ms;
      savePrefs();
    }
    printBeep();
  } else if (strcmp(cmd, "GET_BEEP") == 0) {
    printBeep();
  } else if (strcmp(cmd, "BEEP_TEST") == 0) {
    const unsigned int mid = (unsigned int)(sqrtf((float)beepFreqMinHz * (float)beepFreqMaxHz) + 0.5f);
    tone(BUZZER_PIN, beepFreqMinHz, 200);
    tone(BUZZER_PIN, mid, 200);
    tone(BUZZER_PIN, beepFreqMaxHz, 200);
    printBeep();

  // ---- オシロ ----
  } else if (strncmp(cmd, "SET_SCOPE:", 10) == 0) {
    bool v;
    if (parseOnOff(cmd + 10, &v)) scopeSetOn(v);
    else printScope();
  } else if (strcmp(cmd, "GET_SCOPE") == 0) {
    printScope();
  } else if (strncmp(cmd, "SET_SCOPE_RATE:", 15) == 0) {
    const int r = atoi(cmd + 15);
    if (r >= 1 && r <= (int)SCOPE_RATE_MAX) scopeRate = (uint32_t)r;
    printScopeRate();
  } else if (strcmp(cmd, "GET_SCOPE_RATE") == 0) {
    printScopeRate();

  // ---- BLE ----
  } else if (strncmp(cmd, "SET_BLE:", 8) == 0) {
    bool v;
    if (parseOnOff(cmd + 8, &v) && v != bleEnabled) {
      bleEnabled = v;
      savePrefs();
      if (!bleDeviceConnected) bleAdvertise(false);   // つながっている間はそのまま。切れたあとは出さない
    }
    printBleOnOff();
  } else if (strcmp(cmd, "GET_BLE") == 0) {
    printBleOnOff();
  } else if (strcmp(cmd, "GET_BLENAME") == 0) {
    printBleName();
  } else if (strcmp(cmd, "GET_BTADDR") == 0) {
    printBtAddr();
  } else if (strncmp(cmd, "SET_BLENAME:", 12) == 0) {
    const char* nm = cmd + 12;
    const size_t len = strlen(nm);
    bool valid = (len > 0 && len <= BLE_NAME_MAX);
    for (size_t i = 0; valid && i < len; i++) {
      if (nm[i] < 0x20 || nm[i] > 0x7E) valid = false;
    }
    if (valid) {
      strncpy(bleName, nm, BLE_NAME_MAX);
      bleName[BLE_NAME_MAX] = '\0';
      savePrefs();
      printBleName();
      emit("### BLE name saved. Restarting in 1s...");
      restartAtMs = millis() + 1000;   // 応答を送り切ってから再起動する
    } else {
      emit("### BLE name invalid (1-24 printable ASCII chars).");
      printBleName();
    }
  } else {
    emitf("### Unknown command: %s (HELP for the list)", cmd);
  }
}

// 1 行 64 文字まで。あふれた行は実行しない（v2 は 31 文字で切って実行していた。FW-12）
void feedChar(LineBuf& lb, char c) {
  if (c == '\n' || c == '\r') {
    if (lb.overflow) emit("### ERROR: command too long (max 64 chars), ignored.");
    else if (lb.idx > 0) { lb.buf[lb.idx] = '\0'; executeCommand(lb.buf); }
    lb.idx = 0;
    lb.overflow = false;
  } else if (lb.idx < 64) {
    lb.buf[lb.idx++] = c;
  } else {
    lb.overflow = true;
  }
}

void commandService() {
  static LineBuf serLine, bleLine;
  int guard = 0;
  while (Serial.available() && guard++ < 256) feedChar(serLine, (char)Serial.read());
  if (bleRxStream) {
    char tmp[64];
    size_t n;
    while ((n = xStreamBufferReceive(bleRxStream, tmp, sizeof(tmp), 0)) > 0) {
      for (size_t i = 0; i < n; i++) feedChar(bleLine, tmp[i]);
    }
  }
}

// ==========================================
//   BME280・OLED
// ==========================================
void updateBme() {
  if (!bmeReady) return;
  const float t = bme.readTemperature();
  if (!isnan(t)) temperatureC = t;
  const float h = bme.readHumidity();
  if (!isnan(h)) humidityPct = h;
  pressureHPa = bme.readPressure() / 100.0f;
}

void updateDisplay() {
  const int64_t now = esp_timer_get_time();
  const int64_t elapsed = now - start_time_us;
  const double live_s = ((double)elapsed - (double)total_deadtime_us) / 1e6;
  float avg = 0.0f, sd = 0.0f;
  if (count > 0 && live_s > 0) { avg = count / live_s; sd = sqrtf((float)count) / live_s; }

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println(F("Accel Kitchen v2.1"));
  char buf[24];
  const uint32_t hours = (uint32_t)(elapsed / 3600000000LL);
  const int minutes = (int)((elapsed / 60000000LL) % 60);
  const int seconds = (int)((elapsed / 1000000LL) % 60);
  display.print(F("Cnt:"));
  display.print(count);
  snprintf(buf, sizeof(buf), " T:%lu:%02d:%02d", (unsigned long)hours, minutes, seconds);
  display.println(buf);
  display.print(F("Rate:"));
  display.print(avg, 2);
  display.print(F("+/-"));
  display.println(sd, 2);
  snprintf(buf, sizeof(buf), "VTH:%.1f B:%.0f%s", codeToMv(vthCode), baseMvNow, baseLow ? " LOW" : "");
  display.println(buf);
  if (!isnan(hvVolts)) {
    snprintf(buf, sizeof(buf), "HV:%.1fV%s", hvVolts, hvWarned ? "!" : "");
    display.print(buf);
  }
  if (!isnan(temperatureC)) {
    display.print(F(" "));
    display.print(temperatureC, 1);
    display.println(F("C"));
    display.print(pressureHPa, 1);
    display.print(F("hPa "));
    display.print(humidityPct, 0);
    display.println(F("%"));
  } else {
    display.println();
  }
  if (!sdReady && sdEnabled) display.print(F("SD:none "));
  if (!dacPresent) display.print(F("DAC?"));
  display.display();
}

void openingScreen() {
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println(F("Accel Kitchen"));
  display.println(F("Cosmic Ray v2.1"));
  display.print(F("FW "));
  display.println(F(FW_VERSION));
  display.print(F("BLE: "));
  display.println(bleName);
  display.println(F("starting..."));
  display.display();
}

// ==========================================
//   setup
// ==========================================
void setup() {
  Serial.begin(9600);   // USB CDC なので速度は実際には関係ない（v2 と同じ値にしておく）
  // ポートを開いていないときに Serial.print() で止まらないよう、送信は待たない。
  // 実際の送信は txService() がリングから空いている分だけ行う。
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);
#endif
  const unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 1500)) delay(10);
  delay(200);
  emit("Booting v2.1...");

  pinMode(TRIGGER_PIN, INPUT);
  pinMode(COIN_OUT_PIN, OUTPUT);
  digitalWrite(COIN_OUT_PIN, LOW);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(VIB_PIN, OUTPUT);
  digitalWrite(VIB_PIN, LOW);
  for (int i = 0; i < 3; i++) pinMode(DIG_IN_PINS[i], INPUT);
  pinMode(SD_CD_PIN, INPUT_PULLUP);

  loadPrefs();
  coinTimerInit();

  // ---- DAC を先に書く（Trigger の割り込みはまだ有効にしない。FW-01） ----
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  dacPresent = mcpReadAll();
  if (dacPresent) {
    emitf("### MCP4728: found. EEPROM ch A %.1f mV, ch C %.1f mV", codeToMv(dacEeCode[DAC_CH_A]), codeToMv(dacEeCode[DAC_CH_C]));
    setVthCode(dacCalibrated ? vthCode : VTH_SAFE_CODE);
    setOfsCode(ofsCode);
  } else {
    // 保存したモードは書き換えない（一度見つからなかっただけで ANALOG が残らないように）
    emit("### ERROR: MCP4728 (0x60) not found. VTH and the baseline lift cannot be set; running in ANALOG mode.");
  }
  txService();

  adcCaliInit();
  if (!adcCaliOk) emit("### WARN: ADC eFuse calibration not available; mV values are approximate.");
  if (!dmaStartNormal()) emit("### ERROR: ADC DMA could not start. Pulse heights will not be measured.");

  initBLE();
  if (sdEnabled) sdInit();   // SD:OFF のときは初期化しない（FW-10）
  else emit("SD: disabled (SD:OFF)");
  txService();

  if (OLED == 1 && display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    oledReady = true;
    display.setRotation(2);
    openingScreen();
  } else {
    emit("OLED: not found");
  }
  if (bme.begin(0x76, &Wire) || bme.begin(0x77, &Wire)) {
    bmeReady = true;
    emit("BME280: OK");
    updateBme();
  } else {
    emit("BME280: not found");
  }

  enableLoopWDT();
  wdtOn = true;

  serviceWait(300, false);   // ch C を書いた後の整形段の戻りと DMA の立ち上がりを待つ

  if (hvMeasure()) {
    emitf("### HV: %.2f V (HV_MON %.1f mV x %.3f)", hvVolts, hvMonMv, hvK);
    hvCheckWarn();
  }
  lastHvMs = millis();

  if (dacPresent) {
    if (!dacCalibrated) {
      emit("### First boot on this board (no stored calibration): running CALIBRATE...");
      calibrateAll();
    } else {
      checkGain();
      checkBaseline(true);
      if (dacEeCode[DAC_CH_A] != vthCode || dacEeCode[DAC_CH_C] != ofsCode) mcpSaveEeprom();
    }
  }

  printBootHeader();
  if (oledReady && oledEnabled) updateDisplay();

  // ここで初めて Trigger を受け付ける（DAC の ch A・ch C はもう正しい値になっている）
  start_time_us = esp_timer_get_time();
  total_deadtime_us = 0ULL;
  count = 0;
  for (int i = 0; i < 8; i++) deadIv[i] = { 0, 0 };
  trigTail = trigHead;
  measuring = true;
  applyTriggerMode();
  lastDisplayMs = millis();
}

// ==========================================
//   loop
// ==========================================
// 割り込みの嵐で止めた Trigger を 200 ms 後に戻す。止めていた間はデッドタイム。
void stormService() {
  static bool active = false;
  static int64_t since = 0;
  static unsigned long lastWarnMs = 0;
  if (stormTripped && !active) {
    active = true;
    since = stormAtUs;
    statStorms++;
    if (lastWarnMs == 0 || millis() - lastWarnMs > 10000) {
      lastWarnMs = millis();
      emitf("### WARN: comparator fired > %lu times in 10 ms (VTH %.1f mV in the noise?). Trigger paused for 200 ms. Run AUTO_VTH.",
            (unsigned long)STORM_EDGES, codeToMv(vthCode));
    }
  }
  if (active && esp_timer_get_time() - since >= 200000) {
    const int64_t now = esp_timer_get_time();
    addDeadInterval(since, now);
    active = false;
    stormCnt = 0;
    stormWinStart = now;
    stormTripped = false;
    if (trigIsrAttached) gpio_intr_enable((gpio_num_t)TRIGGER_PIN);
  }
}

// DMA の張り直しに失敗して止まっていたら、1 秒ごとにやり直す
void dmaWatchService() {
  static int64_t downSince = 0;
  static unsigned long lastTryMs = 0;
  if (adcH) { downSince = 0; return; }
  if (!downSince) downSince = esp_timer_get_time();
  if (millis() - lastTryMs < 1000) return;
  lastTryMs = millis();
  if (dmaStartNormal()) {
    addDeadInterval(downSince, esp_timer_get_time() + PRE_NEEDED_US);
    emit("### ADC DMA restarted.");
    downSince = 0;
  }
}

void loop() {
  const unsigned long now = millis();

  if (ledOn && (long)(now - ledOffMs) >= 0) { digitalWrite(LED_PIN, LOW); ledOn = false; }
  if (vibOffMs && (long)(now - vibOffMs) >= 0) { digitalWrite(VIB_PIN, LOW); vibOffMs = 0; }

  commandService();
  dmaService();
  dmaWatchService();
  eventService(false);
  stormService();
  txService();
  sdService();
  bleConnService();

  if (noiseActive && (long)(now - noiseEndMs) >= 0) finishNoise();

  if (bmeReady && now - lastTempReadMs >= TEMP_READ_INTERVAL_MS) {
    lastTempReadMs = now;
    updateBme();
  }
  if (now - lastHvMs >= HV_INTERVAL_MS && trigTail == trigHead && !noiseActive) {
    lastHvMs = now;
    if (hvMeasure()) hvCheckWarn();
  }
  if (OLED == 1 && oledReady && oledEnabled && now - lastDisplayMs >= DISPLAY_INTERVAL_MS) {
    lastDisplayMs = now;
    updateDisplay();
  }
  if (restartAtMs && (long)(now - restartAtMs) >= 0) {
    if (sdReady) sdLogFile.flush();
    ESP.restart();
  }
}
