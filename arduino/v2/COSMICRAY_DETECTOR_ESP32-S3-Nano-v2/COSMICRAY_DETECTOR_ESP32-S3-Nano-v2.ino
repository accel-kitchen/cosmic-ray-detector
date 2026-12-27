/*
  Accel Kitchen Cosmic Detector - ESP32-S3-Nano Version (v2 board)
  - https://accel-kitchen.com/
  - info@accel-kitchen.com

  Target board : Arduino Nano ESP32 (ESP32-S3)
  Target circuit: cosmic-ray-detector-v2 (cosmic-ray-detector.kicad_sch)

  Main changes vs. the original ESP32-S3-Nano sketch:
    - Trigger is now a digital edge from an external comparator (D0).
      The comparator threshold is set by PWM duty on D2.
      Peak-hold is cleared by a short pulse on D8.
    - Buzzer on D1, Coincidence Out on D7 to the audio jack.
    - 3 external detectors on DIG_IN1..3 (D6,D5,D4) and ANA_IN1..3 (A1,A2,A6).
    - Temperature read from a BME280 on the shared I2C bus (U4), not an NTC.
    - Master/Slave pair mode removed.

  2026-12-26: 計数を割り込みの中で完結させた（下の「計数エンジン」）
    - USB・BLE・SD への出力や、自分の A0 のオシロの間も計数が止まらない。
    - 波高 (ADC) は、トリガから放電までの標本の最大値。以前の 1 回読みより大きく出る（1 台の実測で約 1.4 倍）ので、
      以前の記録や、しきい値・エネルギーの換算とはそのまま比べられない。
    - 起動時のモードは前回のもの。SET_THRESH で決めたしきい値は次の起動でも使う（AUTO_THRESH で自動に戻る）。

  Library requirements:
    1. Adafruit SSD1306
    2. Adafruit GFX Library
    3. Adafruit BME280 Library  (+ Adafruit Unified Sensor)
    4. ESP32 Arduino Core (BLE, Preferences)
*/

#include <Arduino.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_GFX.h>
#include <Adafruit_BME280.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <math.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include "esp_adc/adc_continuous.h"  // オシロスコープモードの DMA 連続サンプリング
#include "esp_err.h"
#include "esp_timer.h"               // GPS の PPS エッジを割り込み内で 64 ビット µs で刻む
#include "esp32-hal-periman.h"       // ADC1 の所有権を oneshot から DMA へ渡すため
#include "driver/gptimer.h"          // COIN_OUT・DIG_IN・放電の時刻を決めるタイマー
#include "driver/gpio.h"
// Serial の中身はボードの設定で変わる。"ESP32S3 Dev Module" は HWCDC（USB-Serial-JTAG。配布ファイルはこちら）、
// "Arduino Nano ESP32" は USBCDC（TinyUSB）。下の USB 送信の手当ては HWCDC だけのもの。
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
#define SERIAL_IS_HWCDC 1
#include "hal/usb_serial_jtag_ll.h"
#else
#define SERIAL_IS_HWCDC 0
#endif
#include "soc/gpio_struct.h"
#include "esp_cpu.h"
#include "esp_system.h"              // esp_reset_reason()（ボタンでの再起動を見分ける）
#include "face.h"                    // OLED の顔画面（描画と表情の切り替わり）

// オシロスコープモードで esp_adc/adc_continuous.h を使うため 3.x を要求する。
// これが無いと 2.x では意味の分かりにくいエラーになる。
#if !defined(ESP_ARDUINO_VERSION_MAJOR) || (ESP_ARDUINO_VERSION_MAJOR < 3)
#error "ESP32 Arduino Core 3.x が必要です。"
#endif

// ==========================================
//   ファームの版
// ==========================================
// GET_VER の応答 "VER:FW=.. BOARD=.. BUILD=.." と、起動時の "### Firmware: ..." 行で名乗る
// （形は v2.1 のファームの VER: と同じ）。書き込みページの bin を作り直したら、
// console/firmware/manifest-v2.json の "version" を FW_BUILD と同じ値にする。
// コンソールはこの 2 つを比べて、基板のファームが古ければ知らせる。
static constexpr const char* FW_VERSION = "2.0.0";
static constexpr const char* FW_BOARD   = "v2";
static constexpr const char* FW_BUILD   = "2026-12-27";

// ==========================================
//   設定
// ==========================================
const byte OLED = 1;

// Pin assignments for the v2 board.
const int SELF_SIG_IN  = 1;   // A0
const int TRIGGER_IN   = 44;  // D0
const int PWM_THRESH   = 5;   // D2
const int TRIG_RESET   = 17;  // D8
const int BUZZER_PIN   = 43;  // D1
const int COIN_OUT_PIN = 10;  // D7
const int DIG_IN_PINS[3] = { 9, 8, 7 };    // D6, D5, D4
const int ANA_IN_PINS[3] = { 2, 3, 13 };   // A1, A2, A6
const int LED_PIN      = 6;   // D3 (検出表示LED)
// ケースの「RESET」の穴のボタン (RESET1)。基板の配線は Nano ESP32 の B1 = GPIO0 で、リセットではなく
// 読めるボタンになる。押して離すとファームが自分で再起動し、名前どおりのリセットボタンとして働く。
// 押したまま電源を入れると書き込みモードになる。
const int BUTTON_PIN   = 0;
// 振動モーター (A7)。D13 は microSD の SCK なので使えない ── モーターを載せると
// SPI 波形が潰れて SD ログが壊れ、逆に SD アクセスのたびにモーターが唸る。
// v2 基板で未接続なヘッダピンは A3(GPIO4) と A7(GPIO14) の 2 本だけだった。
// A3 は GPS の PPS 入力に使う (下の GPS_PPS_PIN)。残る A7 は ADC2 側なので
// オシロモードが占有する ADC1 と一切干渉しない。
// 注意: 1027 コイン型の定格電流(~75-90mA)は GPIO の絶対最大定格 40mA を超える。
// トランジスタ/MOSFET + 還流ダイオードで駆動すること (MANUAL.html 参照)。
const int VIB_PIN      = 14;  // A7 (振動モーター)
static constexpr int SD_SPI_CS_PIN = 18;         // D9  / CS  -> microSD (J8, CS2)
static constexpr int SD_SPI_MOSI_PIN = 38;       // D11 / COPI
static constexpr int SD_SPI_MISO_PIN = 47;       // D12 / CIPO
static constexpr int SD_SPI_SCK_PIN = 48;        // D13 / SCK
static constexpr uint32_t SD_SPI_FREQ_HZ = 4000000;

// GPS (GT-502MGG-N)。J4-4 (旧 CS1 / D10 / GPIO21) に GPS の TXD、A3 (GPIO4) に PPS を配線する。
// J4 の SCLK / MOSI / MISO は microSD と共有なので何も繋がない。CS1 は J4 専用で SD は CS2 を使うため、
// UART 受信に転用しても SD には影響しない。GPS の TXD と衝突するので GPIO21 を OUTPUT にしてはいけない。
// モジュールの RXD は繋がない (既定の 9600bps / NMEA のまま使う)。
static constexpr int      GPS_RX_PIN  = 21;      // D10 / J4-4 : GPS TXD -> UART1 RX
static constexpr int      GPS_PPS_PIN = 4;       // A3        : GPS 1PPS
static constexpr uint32_t GPS_BAUD    = 9600;
// PPS の有効エッジ。データシートに極性の記載がないので実機をオシロで見て決める
// (Low アクティブなら FALLING)。
static constexpr int      GPS_PPS_EDGE = RISING;
// NMEA の時刻が PPS エッジの秒そのものなら 0。センテンスが PPS より先に届いて「次の秒」を
// 指しているモジュールなら -1 (実機で RMC と PPS の前後関係を見て決める)。
static constexpr int      GPS_RMC_SEC_OFFSET = 0;
// "### PPS" を出す間隔 [s]。UTC の秒がこの倍数のときだけ出す (1 行 約 35 バイト)。
static constexpr uint32_t GPS_MARK_INTERVAL_S = 10;
static constexpr uint32_t GPS_INFO_INTERVAL_S = 60;     // "### GPS" (位置) を出す間隔 [s]
// 秒と PPS の対応づけは GGA で行う。GT-502MGG-N の 1 秒ぶんの出力は GGA (PPS の 0.3〜0.5 秒後) で始まり、
// RMC はいちばん後ろ (1.2〜1.4 秒後 = 次の PPS より後) に届く (2026-12-27 実測)。RMC は日付にだけ使う。
// 時刻の文は自分の秒の PPS より前には届かないので、遅れた文は秒を小さく見せるだけになる。
// そこで PPS が 1 秒間隔で続いている間は、対応づけが古い秒へ戻る文を捨てる。
static constexpr uint64_t GPS_ASSOC_MAX_US = 1500000;   // PPS からこれより後は、PPS が止まったとみなす

// OLED設定
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
const int OLED_RESET = -1;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// BME280
Adafruit_BME280 bme;
bool bmeReady = false;

// しきい値 (0-4095 スケール, 12bit ADC / 8bit PWM Duty へ変換)
int SIGNAL_THRESHOLD = 120;

// ADC / PWM 分解能
static constexpr int ADC_BITS = 12;
static constexpr int ADC_MAX  = (1 << ADC_BITS) - 1;   // 4095
static constexpr int PWM_BITS = 8;
static constexpr int PWM_MAX  = (1 << PWM_BITS) - 1;   // 255
static constexpr uint32_t PWM_FREQ_HZ = 40000;
// コンパレータしきい値(D2 PWM)の自動較正パラメータ（AUTO_PWM）。
// duty を上げるとノイズ山を越えた所で comp_rate が急落する。最初に target 以下へ
// 落ちる点（ニー）にマージンを足して採用する。DIGITAL/DUAL トリガで使う。
static constexpr uint32_t AUTO_PWM_TARGET_DEFAULT = 50;   // [edges/s] これ以下なら「静か」
static constexpr int      AUTO_PWM_STEP           = 8;    // duty 掃引の刻み
static constexpr uint32_t AUTO_PWM_SETTLE_MS      = 80;   // PWM の RC 平滑待ち
static constexpr uint32_t AUTO_PWM_WINDOW_MS      = 120;  // エッジ計数窓
static constexpr int      AUTO_PWM_MARGIN_STEPS   = 2;    // ニーからの安全マージン
static constexpr uint32_t AUTO_PWM_NOISE_FLOOR    = 500;  // [/s] 未満ならノイズ山が見えていない
static constexpr int      PWM_DUTY_DEFAULT        = 96;   // 較正前フォールバック
static constexpr int LEGACY_ADC_BITS = 10;
static constexpr int LEGACY_ADC_MAX  = (1 << LEGACY_ADC_BITS) - 1;  // 1023
// Display refresh interval.
static constexpr unsigned long DISPLAY_INTERVAL_MS = 2000;
// 画面と BME280 は core 0 の別タスクが受け持つ（下の「画面タスク」）。loop() は core 1。
static constexpr BaseType_t SCREEN_TASK_CORE = 0;
static constexpr uint32_t SCREEN_TASK_PERIOD_MS = 10;
static constexpr uint32_t SCREEN_PUBLISH_MS = 20;     // loop() が値を渡し、ボタンを見る間隔
static constexpr uint32_t FACE_MIN_REDRAW_MS = 100;   // 表情が同じで数字だけ変わるときの描き直し間隔
// 1 にすると休まず描き直す。画面の通信や電流が計数にノイズを乗せないか、実機で確かめる用。
#ifndef SCREEN_STRESS_TEST
#define SCREEN_STRESS_TEST 0
#endif


// センサ読み出し間隔 (ms) とトリガーリセットパルス幅 (us)
static constexpr unsigned long TEMP_READ_INTERVAL_MS = 2000;
static constexpr unsigned int TRIG_RESET_PULSE_US = 20;
// COIN_OUT パルス幅 (us, 計数エンジンのタイマーで管理)
static constexpr unsigned int COIN_OUT_PULSE_US = 100;
// 自ボードが COIN_OUT HIGH を出してから DIG_IN を読むまでの同期待ち時間 (us)
// 相手ボードが自身の ISR を処理して COIN_OUT HIGH を立てるまでのマージン。
static constexpr unsigned int COIN_SYNC_DELAY_US = 50;
// ブザートーン (Hz) と鳴動時間 (ms)
// ブザー: 宇宙線イベント毎に波高(ADC=エネルギー)で音程を変える ("ピっ")
// 音の高さ ∝ log(エネルギー) の対数マッピング（後述 outputEvent 内）。
// 人の音感は対数（オクターブ=2倍）で、線源スペクトルも急峻に落ちるため、線形だと
// 大多数の低エネルギー事象が狭い低音域に潰れて聞き分けられない。対数なら
// 「エネルギー2倍 = 一定の音程差」になり波高差が耳で分かる。
// SET_BEEP:<min>,<max>,<ms> で実行時に調整でき、Preferences に保存される。
// 既定: 500Hz(しきい値/低エネ)〜4000Hz(ADC最大/高エネ)。高域はブザー共振・
// 人の可聴感度のピーク(2〜5kHz)寄りなので、稀な高エネ事象が目立って鳴る。
unsigned int  beepFreqMinHz = 500;    // 波高=しきい値時の周波数
unsigned int  beepFreqMaxHz = 4000;   // 波高=ADC最大時
// 鳴動時間。tone() はノンブロッキング(別タスク)なので測定デッドタイムには効かない。
// ただし単一チャンネル・キュー処理なので、~1000/beepMs [ev/s] を超えると音が詰まる。
// 25ms なら〜40/s まで。線源で高レートなら 12〜15ms、音程を聞き分けたいなら 30〜40ms。
unsigned long beepMs = 25;             // 鳴動時間
static constexpr unsigned int BEEP_FREQ_LIMIT_HZ = 20000;  // 設定上限
static constexpr unsigned long LED_BLINK_MS = 20;

// 振動モーター: 波高(エネルギー)に応じて「振動時間」を変える。
// ブザーが音程を log(エネルギー) にマップしているのと同じ考え方で、
// 触覚も刺激の対数に比例して感じる(Weber-Fechner)ため、線形マップだと
// 大多数の低エネ事象が同じ長さに潰れて区別が付かない。幾何補間なら
// 「エネルギー2倍 = 常に一定倍の振動時間」になり、大きい事象が手に伝わる。
// SET_VIB_MS:<min>,<max> で調整でき Preferences に保存される。
unsigned int vibMinMs = 20;    // 波高=しきい値時 ("こつっ")
unsigned int vibMaxMs = 120;   // 波高=ADC最大時 ("ぶるっ")
static constexpr unsigned int VIB_MS_LIMIT = 500;  // 設定上限

// loop() が画面タスクへ渡す値の写し（下の「画面タスク」）。
// Arduino が自動で足すプロトタイプより前に型が要るので、ここで定義する。
struct ScreenSnap {
  unsigned long count;
  uint64_t startUs;
  uint64_t deadUs;
  int threshold;
  int duty;
  bool oled;
  bool face;
};

// 計数エンジンが仕上げる 1 件（下の「計数エンジン」）。
struct EngEv {
  int64_t  t0;          // トリガの時刻（esp_timer の us）
  int64_t  tReset;      // 放電を始めた時刻。まだなら INT64_MAX
  uint64_t deadBefore;  // このイベントより前までのデッドタイムの合計
  uint32_t seq;         // トリガの通し番号（ana3Val の添字）
  uint32_t gTrig;       // T 以降で最初の A0 の標本の番号
  int16_t  adc;
  int16_t  ana[2];
  uint8_t  dig;         // bit0〜2 = 検出 + 50 us の DIG_IN 1〜3
  bool     scope;       // 波形も出す（窓が終わるまで放電を待つ）
};

enum TriggerMode : uint8_t {
  TRIGGER_MODE_DIGITAL_ONLY = 0,
  TRIGGER_MODE_DUAL = 1,
  TRIGGER_MODE_ANALOG_ONLY = 2,
};

// ==========================================
//   BLE UART Service (Nordic UART Service)
// ==========================================
#define SERVICE_UUID "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

BLEServer* pServer = nullptr;
BLECharacteristic* pTxCharacteristic = nullptr;
bool bleDeviceConnected = false;
bool bleOldDeviceConnected = false;
static volatile bool bleTxFailed = false;

// BLE advertising name (editable at runtime via SET_BLENAME).
// Max 24 printable ASCII chars + null. Applied on next boot.
static constexpr size_t BLE_NAME_MAX = 24;
char bleName[BLE_NAME_MAX + 1] = "CosmicRay";

// Auto-calibration margin (counts above the sampled ADC max).
static constexpr int AUTO_MARGIN_DEFAULT = 50;
int autoMargin = AUTO_MARGIN_DEFAULT;

// ==========================================
//   Preferences (EEPROM代替)
// ==========================================
Preferences prefs;
File sdLogFile;
bool sdReady = false;
bool sdWriteFailed = false;
char sdLogPath[16] = {0};

// ==========================================
//   グローバル変数
// ==========================================
uint64_t start_time_us = 0ULL;
uint64_t total_deadtime_us = 0ULL;
unsigned long count = 0UL;

// PC から受け取った時刻 (SET_TIME)。GPS の無い基板でも、SD のログが何時の測定か分かるようにする。
// 保存しない（再起動すると未設定に戻る）。コンソールは接続のたびに送る。
static bool     pcTimeSet = false;
static uint64_t pcTimeAnchorUs = 0;   // 受け取った瞬間の micros64() (start_time_us と同じ時計)
static uint64_t pcTimeAnchorMs = 0;   // その瞬間の UTC (unix ミリ秒)
// BME280 の値は画面タスクが書き、loop() がイベント行に使う（32 ビットなので読み書きは割れない）。
float temperatureC = NAN;
float humidityPct = NAN;
float pressureHPa = NAN;
int adc = 0;
int pwmDuty = 0;
TriggerMode triggerMode = TRIGGER_MODE_ANALOG_ONLY;
bool thrAuto     = true;   // しきい値を起動時に自動で合わせるか。SET_THRESH で決めたら false（保存した値をそのまま使う）
bool sdEnabled   = true;
bool extEnabled  = true;
bool oledEnabled = true;
bool faceEnabled = false;  // OLED に顔を出す。SET_FACE かボタンで切り替え、保存する。既定はデータ画面
bool oledReady   = false;  // display.begin() が通った
// 顔画面: 波高がこれ以上なら「宇宙線らしい」顔、未満なら「ガンマ線らしい」顔。目安であって粒子の判定ではない。
// 増幅の具合で変わるので SET_FACE_COSMIC:<0..4095> で直せる。保存する。
static constexpr int FACE_COSMIC_ADC_DEFAULT = 2000;
int faceCosmicAdc = FACE_COSMIC_ADC_DEFAULT;
static uint32_t faceEvents = 0;   // loop() が face::EV_* を立て、画面タスクが取り出して 0 に戻す
// ボタンで再起動したことを次の起動へ伝える印（再起動をまたいで残る RAM。電源を切ると不定になる）。
static constexpr uint32_t BUTTON_REBOOT_MAGIC = 0x52535442UL;
RTC_NOINIT_ATTR static uint32_t buttonRebootMark;
bool ledEnabled  = true;   // 検出表示 LED（D3）。SET_LED:OFF で光らせない。保存する
bool buzzerEnabled = false;   // 初期値は OFF（音は鳴らさない）。SET_BUZZER:ON で鳴らす。保存した値があればそちらを使う
bool vibEnabled = true;
bool gpsHeaderPending = false;
bool gpsEnabled = false;   // GPS モジュール (UART1 + 1PPS)。既定は OFF、Console のスイッチ / SET_GPS:ON で有効にする
unsigned long ledOffMs = 0;
unsigned long vibOffMs = 0;

// ==========================================
//   オシロスコープモードの状態
// ==========================================
// 自分の A0 だけを見るとき（既定）は、計数エンジンが取っている標本からイベントの前後を切り出して出す。
// 計数は止まらない。波形を出すイベント（SET_SCOPE_RATE の間隔）だけは、減衰まで見えるように
// 窓が終わるまで（約 1.6 ms）ピークホールドの放電を待つ。その時間は正直にデッドタイムへ入る。
//
// 外部入力（ANA_IN 1〜3）を選んだとき（scopeLegacy）は以前と同じ専用モードで、計数は止まる。
// ADC1 と ADC2 の並びを組み替えるため。滞在時間はデッドタイムに計上する。
//
// A0 はアンプの生出力ではなく【ピークホールドの出力】。
bool     scopeOn   = false;
bool     scopeLegacy = false;   // 外部入力（ANA_IN）を撮っている。このときだけ計数が止まる
uint32_t scopeRate = 3;
static constexpr uint32_t SCOPE_RATE_MAX = 20;
// 再アームの水準 = SIGNAL_THRESHOLD − scopeRearmOffset。波形を 1 本取ると、A0 がこの水準以下に
// 戻るまで次のトリガーを受け付けない。オフセットの既定は 5（SET_SCOPE_REARM:<offset> で変える）。
// 水準をしきい値からの差で持つので、しきい値を動かすと再アームの水準も一緒に動く。
// 以前は「しきい値の半分」に固定していた。実機の A0 のベースラインは約 86 なので、
// しきい値が 120〜170 のあいだ（既定 120、自動校正でもこのあたり）は半分が 60〜85 となり、
// ベースラインより下に出られずに、開いても波形が 1 本も出なかった。
int      scopeRearmOffset = 5;
// 連続撮影（トリガーなし）。SET_SCOPE_TRIG:FREE で ON。
// トリガーを待たず、いちばん新しい 161 点の窓を scopeRate の間隔で出し続ける。
// しきい値を超えない小さな信号や、ベースラインそのものを見るためのモード。
bool     scopeFree = false;
// 何を撮るか（ビットマスク）。bit0 = A0（自分のピークホールド出力）、bit1〜3 = 外部検出器 1〜3 の ANA_IN
// （オーディオジャックから来る相手の検出器のピークホールド出力）。複数を同時に撮れる。
// 永続化しない。次回起動時は必ず bit0 だけ（自分）。SET_SCOPE_CH:<0..3>[,<0..3>...]
uint8_t  scopeChMask = 0x01;
// 外部チャンネル 1〜3 それぞれのトリガー水準（ADC 値）。自分の SIGNAL_THRESHOLD とは別（相手は相手のしきい値で動いている）。
// SET_SCOPE_THR:<ch>,<n>。永続化しない。
int      scopeExtThr[3] = { 120, 120, 120 };
// オシロ中にコマンドがこの時間まったく来なければ、自分で OFF に戻して計数を再開する。
// ダッシュボードが SET_SCOPE:OFF を送れずに閉じても（タブを閉じた、PC が寝た、
// ケーブルを抜いた）夜通し計数が止まったままにならないための安全装置。
// ダッシュボードはオシロタブを開いている間 15 秒ごとに GET_SCOPE を送る。
static constexpr unsigned long SCOPE_IDLE_TIMEOUT_MS = 0;   // 0 = 自動で OFF に戻らない（2026-12-19: 利用者の依頼。OFF にするのは SET_SCOPE:OFF だけ）。60000 にすると 60 秒で戻る
unsigned long lastCommandMs = 0;

static constexpr int SCOPE_PRE  = 32;
static constexpr int SCOPE_POST = 128;
static constexpr uint32_t SCOPE_FS_HZ = 83333;  // ESP32-S3 の連続モード上限 = 12.0us/点
// チャンネル(0..3) -> ADC のユニットとチャンネル。A0 = GPIO1 = ADC1_CH0、A1 = GPIO2 = ADC1_CH1、A2 = GPIO3 = ADC1_CH2、
// A6 = GPIO13 = ADC2_CH2（ESP32-S3: GPIO11〜20 が ADC2）。
// 選んだチャンネルを昇順に「スロット」として 1 本の DMA で連続変換する。サンプリングは全スロット合計で 83.3 kHz が上限なので、
// 1 チャンネルあたりの間隔は 12 us × スロット数（1 つ 12 us、2 つ 24 us、3 つ 36 us、4 つ 48 us）。
// 外部 3（ADC2）だけを撮るときは ADC2 単独、他と一緒に撮るときは ADC1 + ADC2 を混ぜる（ADC_CONV_BOTH_UNIT。
// ESP32-S3 で受け付けるかは実機で確かめる必要がある。受け付けなければ外部 3 を外して撮る）。
static constexpr adc_channel_t SCOPE_CH_ADC_CHANNEL[4] = { ADC_CHANNEL_0, ADC_CHANNEL_1, ADC_CHANNEL_2, ADC_CHANNEL_2 };
static constexpr adc_unit_t    SCOPE_CH_ADC_UNIT[4]    = { ADC_UNIT_1, ADC_UNIT_1, ADC_UNIT_1, ADC_UNIT_2 };
static constexpr int SCOPE_MAX_SLOTS = 4;

adc_continuous_handle_t scopeAdc = nullptr;
volatile bool scopeOvfFlag = false;

static constexpr size_t SCOPE_RING      = 4096;
static constexpr size_t SCOPE_RING_MASK = SCOPE_RING - 1;
static uint16_t scopeRing[SCOPE_MAX_SLOTS][SCOPE_RING];   // スロットごとのリング
static uint64_t scopeCnt[SCOPE_MAX_SLOTS] = { 0, 0, 0, 0 };  // スロットごとに受け取った点数（同じ番号 = 同じ時刻の組）
static uint8_t  scopeSlotCh[SCOPE_MAX_SLOTS] = { 0, 0, 0, 0 };  // スロット -> チャンネル(0..3)
static int      scopeSlots = 0;       // 使っているスロットの数
static bool     scopeMixed = false;   // ADC1 と ADC2 を 1 本の DMA に混ぜている
static bool     scopeSync  = false;   // 先頭のスロットの点を見るまで、来た点を捨てる（組の位置合わせ）
static uint64_t scopeSyncUs = 0;      // 位置合わせした時刻（実際の点の間隔を測るため）

static constexpr size_t SCOPE_READ_BYTES = 512;  // 4 byte/sample なので 128 点
static uint8_t scopeReadBuf[SCOPE_READ_BYTES];

bool     scopeArmedS[SCOPE_MAX_SLOTS] = { false, false, false, false };  // スロットごとの再アーム状態
bool     scopePendValid = false;
uint64_t scopePendTrigG = 0;
int      scopePendSlot  = 0;
uint32_t scopeEmitted   = 0;
uint32_t scopeOvfCount  = 0;
unsigned long scopeEnterMs    = 0;
unsigned long scopeLastEmitMs = 0;

// ISR フラグ
volatile uint32_t compEdgeCount = 0;  // コンパレータ端の総数（onTriggerISR で加算、AUTO_PWM で使用）
static bool triggerIsrAttached = false;  // tracks whether the TRIGGER_IN ISR is currently attached

// ==========================================
//   GPS: UART1 受信 + 1PPS 割り込み
// ==========================================
// 役割は「イベント時刻を UTC に結びつける」こと。2 通りで残す。
//  (1) イベント行の末尾 5 列 (イベントごとに自己完結):
//        PPS_UTC[s] PPS_dt[us] PPS_period[us] Lat[deg] Lon[deg]
//      直前の PPS エッジの UTC、そこからの経過、その PPS の間隔、位置。GPS なしは 0 -1 0 nan nan。
//      UTC = PPS_UTC + PPS_dt / PPS_period [s] (間隔で割るのは水晶の誤差を消すため)。
//  (2) "###" で始まる行 (SD と USB。BLE には流さない):
//        ### PPS <t_us> <utc_epoch_s>
//            t_us は Event Time と同じ時計 (start_time_us 起点) で測った PPS エッジ、
//            utc_epoch_s はそのエッジの UTC (unix 秒)。
//        ### GPS fix=<q> sats=<n> lat=<deg> lon=<deg> alt=<m>
//      隣り合う 2 つの PPS の間を線形補間すれば、(1) より少し正確に UTC へ直せる。
//  (3) GPS が時刻を持っていないときは、PC の時刻 (SET_TIME) で同じ並びの行を残す (SD・USB・BLE):
//        ### TIME <t_us> <utc_epoch_s> src=PC
//            t_us の瞬間の UTC がちょうど utc_epoch_s 秒 (次の秒の境目を選ぶので t_us は少し先になる)。
//            SET_TIME を受けたとき・RESET のあと・SD を入れ直したときに出す。精度は USB で数十 ms 程度。
// イベント時刻 (Time[us]) は、DIGITAL / DUAL ではトリガ ISR が最初のエッジで取った時刻、
// ANALOG_ONLY ではしきい値超えを見つけた直後の時刻。COIN の待ち・追加の ADC・ブザー・
// リセットパルスの分は含めない。ANALOG_ONLY はループで拾うので、SD / BLE で
// ループが止まった分の遅れは残る。
static portMUX_TYPE ppsMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint64_t ppsTimeUs = 0;   // 直近の PPS エッジ (esp_timer の µs)
static volatile uint64_t ppsPrevTimeUs = 0; // その 1 つ前のエッジ (イベントより後に PPS が来た場合と、PPS 間隔の算出に使う)
static volatile uint32_t ppsCount  = 0;   // PPS エッジの総数
static volatile uint32_t ppsBreaks = 0;   // 間隔が 1 秒でなかった回数 (抜け・ノイズ・停止のあと)

static bool     gpsSeen = false;          // チェックサムの合う NMEA を 1 行でも受けた
static bool     gpsValid = false;         // 直近の RMC のステータスが A (有効)
static int      gpsFixQuality = 0;
static int      gpsSats = 0;
static double   gpsLat = NAN, gpsLon = NAN;
static float    gpsAlt = NAN;
static bool     gpsAnchored = false;      // PPS の通し番号と UTC 秒を結びつけられた
static uint32_t gpsAnchorCount = 0;       // 結びつけに使った PPS の通し番号
static uint32_t gpsAnchorEpoch = 0;       // その PPS の UTC (unix 秒)
static uint32_t gpsAnchorBreaks = 0;      // 結びつけたときの ppsBreaks
static uint32_t gpsEpoch = 0;             // 直近の有効な RMC の UTC (unix 秒)
static uint32_t gpsLinesOk = 0, gpsLinesBad = 0;
static uint32_t gpsSyncCount = 0;         // PPS と RMC を対応づけられた回数
static uint32_t gpsMarkedPpsCount = 0;    // 対応づけに使った PPS の通し番号
static uint32_t gpsPrevPpsCount = 0;
static uint64_t gpsPrevPpsUs = 0;
static uint32_t gpsPpsPeriodUs = 0;       // 直近の PPS 間隔 (1000000 からのずれ = 水晶の誤差)
static bool     gpsForceMark = true;      // 起動直後と RESET の直後は間隔を待たずに 1 本出す
static bool     gpsInfoLogged = false;
static bool     gpsBacklog = false;       // ループが止まって受信バッファに古いバイトが溜まっている
static uint64_t gpsLastServiceUs = 0;

// ==========================================
//   コマンド行の組み立て (Serial / BLE 共通)
// ==========================================
// 47 文字 + NUL。以前は 31 文字で、"SET_BLENAME:" (12) を引くと名前は 19 文字までしか
// 入らず、それより長い名前は黙って切り詰めて保存されていた。
static constexpr size_t CMD_BUF_SIZE = 48;

enum CmdFeedResult : uint8_t { CMD_NONE, CMD_READY, CMD_TOO_LONG };

struct CmdLine {
  char   buf[CMD_BUF_SIZE];
  size_t len;
  bool   overflow;
};

// 1 文字ずつ渡し、改行で行が確定したら CMD_READY（buf に NUL 終端のコマンド）。
// 長すぎた行は CMD_TOO_LONG で丸ごと捨てる。途中で切ったコマンドを実行すると、
// 切り詰めた BLE 名を保存して再起動する、といった事故になるため。
CmdFeedResult cmdFeed(CmdLine& l, char c) {
  if (c == '\n' || c == '\r') {
    const CmdFeedResult r = l.overflow ? CMD_TOO_LONG : (l.len > 0 ? CMD_READY : CMD_NONE);
    l.buf[l.len] = '\0';
    l.len = 0;
    l.overflow = false;
    return r;
  }
  if (l.len < CMD_BUF_SIZE - 1) l.buf[l.len++] = c;
  else l.overflow = true;
  return CMD_NONE;
}

// BLE の受信コールバックは BLE スタックのタスクで走る。そこから executeCommand() を
// 直接呼ぶと、SET_SCOPE:ON（ADC1 を DMA に渡す）や AUTO_PWM が loop() 側の
// analogRead / 計数処理と同時に走ってしまう。コールバックでは確定した行を
// キューに積むだけにし、実行は loop() の processBleCommands() で行う。
static constexpr UBaseType_t BLE_CMD_QUEUE_LEN = 8;
static QueueHandle_t bleCmdQueue = nullptr;
static CmdLine bleCmdLine = {};   // BLE タスクだけが触る

// ==========================================
//   プロトタイプ / Function prototypes
// ==========================================
void runCommand(const char* cmd);
void executeCommand(const char* cmd);
void processBleCommands();
void printCmdTooLong();
void waitMs(uint32_t ms);
void txDrain(uint32_t ms);
void txService();
void serPrintln(const char* s);
void sdFlushBuf();
void printDiag();
int  scopePostNow();
void dualPrintln(const char* str);
void writeSdLine(const char* str);
bool openNextSdLogFile();
void initSdLogging();
void printBootHeader();
void processSerialCommand();
void loadThresholds();
void saveThresholds();
void printThresholds();
void printTriggerMode();
void printSdStatus();
void printExtStatus();
void printOledStatus();
void printFaceStatus();
void printFaceCosmic();
void printVibStatus();
void printVibMs();
void printBleName();
void printBtAddr();
void printVersion();
void printTime();
void logPcTime();
void sdList();
void sdRead(const char* arg);
void printAutoMargin();
void applySdEnable();
void calibrateThreshold(int samples, int sigOffset);
void applyThresholdPwm();
void applyTriggerMode();
uint32_t measureCompRate(uint32_t windowMs);
int autoPwm(uint32_t targetRate);
void printPwm();
void updateBme();
void publishScreen();
void pollButton();
void screenTask(void*);
void OpeningScreen();
void initBLE();
void IRAM_ATTR onTriggerISR();
void IRAM_ATTR onPpsISR();
void initGps();
void gpsService();
void printGpsStatus();
void printGpsEnabled();
void printGpsHeader();
void stopGps();
void eventService();
int scaleAdcValue(int value, int fromBits, int toBits);
bool scopeSetOn(bool on);
bool scopeEnter();
void scopeLeave();
void scopeFreeService();
void scopeService();
void scopeHoldReset();
bool scopeAdcStart();
void scopeAdcStop();
void printScope();
void printScopeRate();
uint64_t micros64();

// ==========================================
//   BLE Callbacks
// ==========================================
// 接続の切り替わりで、組み立て途中のコマンド行を捨てる。残しておくと、20 バイトの
// 区切りで切れた前の接続の行に次の接続の最初のコマンドがつながり、
// "SET_BLENAME:LabStatiGET_BLENAME" のような有効な行になってしまう。
// どちらのコールバックも onWrite と同じ BLE タスクで走るので競合しない。
static void resetBleCmdLine() {
  bleCmdLine.len = 0;
  bleCmdLine.overflow = false;
}

class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) override {
    resetBleCmdLine();
    bleDeviceConnected = true;
  }
  void onDisconnect(BLEServer* pServer) override {
    bleDeviceConnected = false;
    resetBleCmdLine();
  }
};

// 送信が受け付けられなかったことを bleService() に知らせる。
class MyTXCallbacks : public BLECharacteristicCallbacks {
  void onStatus(BLECharacteristic* c, Status st, uint32_t code) override {
    if (st == Status::ERROR_GATT) bleTxFailed = true;
  }
};

class MyRXCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) override {
    // コア 3.x の getValue() は String を値で返す。getValue().c_str() と書くと
    // 一時オブジェクトが文の終わりで解放され、解放済みの領域を読むことになる。
    // 必ず変数に受けてから使う。長さも strlen ではなく length() で取る。
    String rx = pCharacteristic->getValue();
    const size_t rxLen = rx.length();
    for (size_t i = 0; i < rxLen; i++) {
      const CmdFeedResult r = cmdFeed(bleCmdLine, rx[i]);
      if (r == CMD_NONE) continue;
      char item[CMD_BUF_SIZE];
      if (r == CMD_READY) {
        memcpy(item, bleCmdLine.buf, CMD_BUF_SIZE);
      } else {
        item[0] = '\0';  // 空文字列 = 長すぎて捨てた行（loop 側でエラーを返す）
      }
      // 満杯なら捨てる。loop() が AUTO_PWM などで長く止まっているときだけ起きる。
      if (bleCmdQueue) xQueueSend(bleCmdQueue, item, 0);
    }
  }
};

// ==========================================
//   出力（USB・BLE・SD。どれも溜めてから少しずつ送る）
// ==========================================
// 1 行は丸ごと積むか、丸ごと捨てるかのどちらか（途中で切れた行を出さない）。送るのは loop() の txService()。
struct TxRing {
  char*  buf;
  size_t mask;
  size_t head = 0, tail = 0;
  TxRing(char* b, size_t cap) : buf(b), mask(cap - 1) {}
  size_t used() const { return head - tail; }
  size_t space() const { return mask + 1 - used(); }
  void   clear() { tail = head; }
  bool push(const char* s, size_t n, const char* eol, size_t ne) {
    if (n + ne > space()) return false;
    for (size_t i = 0; i < n; i++) buf[(head + i) & mask] = s[i];
    for (size_t i = 0; i < ne; i++) buf[(head + n + i) & mask] = eol[i];
    head += n + ne;
    return true;
  }
  size_t contiguous() const {
    const size_t u = used(), e = mask + 1 - (tail & mask);
    return u < e ? u : e;
  }
};
static char serTxBuf[16384];
static char bleTxBuf[8192];
static TxRing serTx(serTxBuf, sizeof(serTxBuf));
static TxRing bleTx(bleTxBuf, sizeof(bleTxBuf));
static uint32_t statTxDrop = 0, statBleDrop = 0, statSdMaxMs = 0, statSdBytes = 0;
static unsigned bleMtuNow = 0;
static unsigned long serLastOkMs = 0, serKickMs = 0, bleNextMs = 0;

void serPrintln(const char* s) { if (!serTx.push(s, strlen(s), "\r\n", 2)) statTxDrop++; }
void blePrintln(const char* s) {
  if (bleDeviceConnected && !bleTx.push(s, strlen(s), "\n", 1)) statBleDrop++;
}

// USB の送信が止まったままになることがある（コア 3.3.10。実機で V2.1 と V2 に 1 回ずつ。計数と SD は続いていた）。
// 送信の割り込みは、PC が前の分を受け取ったときの合図 (IN_EMPTY) で動く。合図が失われると、次に送るものが
// 無いので合図も二度と来ない（これを疑っている。実機の停止の原因そのものは未確認）。
// そこで、コアの送信バッファに残りがあるのに 100 ms 減らなければ、FIFO を flush して PC に受け取らせ、合図を作り直す。
// 合図をわざと消した試験では、これで動き出した。PC がポートを開いていないだけのときも同じに見えるが、害は無い。
static uint32_t usbStall1 = 0, usbStall2 = 0, usbStallMs = 0, usbSnap[4] = { 0, 0, 0, 0 };   // GET_DIAG に出す（手当て 1 回 / 2 回以上で動き出した回数）
static uint8_t  usbStage = 0;       // 今の停止で手当てした回数
static int      usbFree = 0, usbFreeMax = 0;
static unsigned long usbMoveMs = 0;
void writeSdLine(const char* str);
#if SERIAL_IS_HWCDC
void usbWatch() {
  static bool noted = false;
  const int fr = Serial.availableForWrite();
  const unsigned long now = millis();
  if (fr > usbFreeMax) usbFreeMax = fr;
  if (fr >= usbFreeMax || fr > usbFree) {   // 空、または減った
    if (usbStage) { usbStallMs = now - usbMoveMs; if (usbStage == 1) usbStall1++; else usbStall2++; usbStage = 0; }
    usbFree = fr;
    usbMoveMs = now;
    return;
  }
  if (now - usbMoveMs < 100 || now - serKickMs < 100) return;
  serKickMs = now;
  if (usbStage == 0) {
    usbSnap[0] = USB_SERIAL_JTAG.int_raw.val;
    usbSnap[1] = USB_SERIAL_JTAG.int_ena.val;
    usbSnap[2] = USB_SERIAL_JTAG.ep1_conf.val;
    usbSnap[3] = Serial.isPlugged();
  }
  if (usbStage < 255) usbStage++;
  usb_serial_jtag_ll_txfifo_flush();
  usb_serial_jtag_ll_ena_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY);
  // 直らないときは、止まったときの状態を SD に残す（起動ごとに 1 回。だれもポートを開いていないときも出る）
  if (!noted && now - usbMoveMs > 1500 && Serial.isPlugged()) {
    noted = true;
    char b[120];
    snprintf(b, sizeof(b), "### USB output is not being read: raw=%lx ena=%lx conf=%lx now raw=%lx conf=%lx", (unsigned long)usbSnap[0], (unsigned long)usbSnap[1],
             (unsigned long)usbSnap[2], (unsigned long)USB_SERIAL_JTAG.int_raw.val, (unsigned long)USB_SERIAL_JTAG.ep1_conf.val);
    writeSdLine(b);
  }
}
#endif
void serialService() {
#if SERIAL_IS_HWCDC
  usbWatch();
#endif
  if (serTx.used() == 0) { serLastOkMs = millis(); return; }
  size_t n = serTx.contiguous();
  const int space = Serial.availableForWrite();
  if (space <= 0) {   // 一杯。100 ms ごとに 1 バイトだけ試す（write() が USB の部品をつつく）
    const unsigned long now = millis();
    static unsigned long tryMs = 0;
    if (now - serLastOkMs < 100 || now - tryMs < 100) return;
    tryMs = now;
    n = 1;
  } else if (n > (size_t)space) n = (size_t)space;
  const size_t w = Serial.write((const uint8_t*)&serTx.buf[serTx.tail & serTx.mask], n);
  serTx.tail += w;
  if (w) {
    serLastOkMs = millis();
    usbFree = Serial.availableForWrite();
  } else if (millis() - serLastOkMs > 2000) { statTxDrop++; serTx.clear(); }   // だれも読んでいない。溜めておかない
}

void bleService() {
  if (!bleDeviceConnected || !pTxCharacteristic) { bleTx.clear(); return; }
  if (bleTx.used() == 0) return;
  const unsigned long now = millis();
  if ((long)(now - bleNextMs) < 0) return;
  const uint16_t mtu = pServer ? pServer->getPeerMTU(pServer->getConnId()) : 23;   // 相手と決めた 1 回分の大きさ
  bleMtuNow = mtu;
  size_t chunk = mtu > 23 ? (size_t)(mtu - 3) : 20;
  if (chunk > 244) chunk = 244;
  size_t n = bleTx.used();
  if (n > chunk) n = chunk;
  uint8_t tmp[244];
  for (size_t i = 0; i < n; i++) tmp[i] = (uint8_t)bleTx.buf[(bleTx.tail + i) & bleTx.mask];
  bleTxFailed = false;
  pTxCharacteristic->setValue(tmp, n);
  pTxCharacteristic->notify();
  if (bleTxFailed) { bleNextMs = now + 20; return; }   // 送信側が一杯。同じところから送り直す
  bleTx.tail += n;
  bleNextMs = now + 3;
}

void txService() { serialService(); bleService(); }

// USB の分を送り切るまで待つ（再起動の前、Serial へ直接書く前だけに使う）。
void txDrain(uint32_t ms) {
  const uint32_t t0 = millis();
  while ((serTx.used() || bleTx.used()) && millis() - t0 < ms) { txService(); delay(1); }
}

// delay() の代わり。待つ間も送信は進める。
void waitMs(uint32_t ms) {
  const uint32_t t0 = millis();
  while (millis() - t0 < ms) { txService(); delay(1); }
}

void dualPrintln(const char* str) {
  serPrintln(str);
  blePrintln(str);
  writeSdLine(str);
}

// SD は 1 秒分か 4 KB をまとめて書く。電源を抜いたときに失うのは最後の約 1 秒分。
static char   sdBuf[8192];
static size_t sdLen = 0;
static unsigned long sdFirstMs = 0;

void sdFail() {
  sdLen = 0;
  if (!sdWriteFailed) {
    sdWriteFailed = true;
    serPrintln("SD: write failed");
    blePrintln("SD: write failed");
  }
  sdLogFile.close();
  sdReady = false;
}

void sdFlushBuf() {
  if (!sdLen) return;
  if (!sdReady || !sdLogFile) { sdLen = 0; return; }
  const uint32_t t0 = millis();
  const size_t w = sdLogFile.write((const uint8_t*)sdBuf, sdLen);
  if (w != sdLen) { sdFail(); return; }
  sdLogFile.flush();
  statSdBytes += sdLen;
  sdLen = 0;
  sdWriteFailed = false;
  const uint32_t ms = millis() - t0;
  if (ms > statSdMaxMs) statSdMaxMs = ms;
}

void writeSdLine(const char* str) {
  if (!sdReady || !sdLogFile) return;
  const size_t n = strlen(str);
  if (n + 2 > sizeof(sdBuf)) return;
  if (sdLen + n + 2 > sizeof(sdBuf)) { sdFlushBuf(); if (!sdReady) return; }
  if (!sdLen) sdFirstMs = millis();
  memcpy(sdBuf + sdLen, str, n);
  sdBuf[sdLen + n] = '\r';
  sdBuf[sdLen + n + 1] = '\n';
  sdLen += n + 2;
}

void sdService() {
  if (sdLen >= 4096 || (sdLen && millis() - sdFirstMs >= 1000)) sdFlushBuf();
}

bool openNextSdLogFile() {
  for (unsigned int index = 1; index <= 9999; index++) {
    snprintf(sdLogPath, sizeof(sdLogPath), "/LOG%04u.TXT", index);
    if (!SD.exists(sdLogPath)) {
      sdLogFile = SD.open(sdLogPath, FILE_WRITE);
      return (bool)sdLogFile;
    }
  }

  sdLogPath[0] = '\0';
  return false;
}

void initSdLogging() {
  pinMode(SD_SPI_CS_PIN, OUTPUT);
  digitalWrite(SD_SPI_CS_PIN, HIGH);

  pinMode(SD_SPI_MISO_PIN, INPUT_PULLUP);
  delay(20);

  const uint32_t sdFrequencies[] = {
    SD_SPI_FREQ_HZ,
    1000000,
    400000
  };

  bool sdInitOk = false;
  for (size_t i = 0; i < (sizeof(sdFrequencies) / sizeof(sdFrequencies[0])); i++) {
    SPI.end();
    delay(5);
    SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
    delay(5);

    if (SD.begin(SD_SPI_CS_PIN, SPI, sdFrequencies[i])) {
      sdInitOk = true;
      char freqBuf[40];
      snprintf(freqBuf, sizeof(freqBuf), "SD: init OK at %lu Hz", (unsigned long)sdFrequencies[i]);
      dualPrintln(freqBuf);
      break;
    }
  }

  if (!sdInitOk) {
    char pinBuf[64];
    snprintf(pinBuf, sizeof(pinBuf),
             "SD: init failed (CS=%d MOSI=%d MISO=%d SCK=%d)",
             SD_SPI_CS_PIN, SD_SPI_MOSI_PIN, SD_SPI_MISO_PIN, SD_SPI_SCK_PIN);
    dualPrintln(pinBuf);
    dualPrintln("SD: check card insert, FAT32 format, and SPI wiring");
    return;
  }

  if (!openNextSdLogFile()) {
    dualPrintln("SD: log file create failed");
    return;
  }

  sdReady = true;
  dualPrintln("SD: ready");
  char pathBuf[40];
  snprintf(pathBuf, sizeof(pathBuf), "SD: logging to %s", sdLogPath);
  dualPrintln(pathBuf);
}

void printBootHeader() {
  const char* hdr1 = "##########################################################################################";
  dualPrintln(hdr1);
  dualPrintln("### Accel Kitchen");
  dualPrintln("### https://accel-kitchen.com/");
  dualPrintln("### info@accel-kitchen.com");
  {
    char verBuf[80];
    snprintf(verBuf, sizeof(verBuf), "### Firmware: FW=%s BOARD=%s BUILD=%s", FW_VERSION, FW_BOARD, FW_BUILD);
    dualPrintln(verBuf);
  }

  if (sdReady) {
    char sdBuf[48];
    snprintf(sdBuf, sizeof(sdBuf), "### SD log file: %s", sdLogPath);
    dualPrintln(sdBuf);
  }

  char buf[64];
  snprintf(buf, sizeof(buf), "### Signal threshold: %d (Duty %d)", SIGNAL_THRESHOLD, pwmDuty);
  dualPrintln(buf);
  printTriggerMode();
  printSdStatus();
  printExtStatus();
  printOledStatus();
  printFaceStatus();
  printVibStatus();
  printGpsEnabled();
  if (gpsEnabled) printGpsHeader();

  // printf を通らないので % は 1 つで書く（"%%" だとそのまま "%%" と出る）。
  dualPrintln("### Event Time[us] ADC[0-4095] Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 PPS_UTC[s] PPS_dt[us] PPS_period[us] Lat[deg] Lon[deg]");
  if (extEnabled) dualPrintln("### DT <Event> <dt1> <dt2> <dt3> : DIG_IN edge minus this event's time [us], nan = no edge within 500 us");
  dualPrintln(hdr1);
}

// ==========================================
//   計数エンジン（A0 を休まず取り続け、1 件を割り込みの中で完結させる）
// ==========================================
// 以前は loop() が analogRead で A0 を見に行き、1 件ごとに 待つ→読む→文字にする→USB・BLE・SD へ送る
// を続けて行っていた。その間（USB だけで約 0.8 ms、BLE 接続中は約 10 ms）は次の信号を数えられない。
//
// 今は ADC1 の連続変換（DMA、12 us 間隔）を止めずに回し、96 us ごとの割り込み engConvDone() で
// しきい値越えとピークを拾う。COIN_OUT・DIG_IN の読み取り・ピークホールドの放電は 1 MHz のタイマー
// engTimerCb() が決まった時刻に行う。loop() は出来上がったイベントを列から取り出して出力するだけなので、
// 出力が遅れても計数は止まらない。数えられないのは「トリガ → 放電が終わる」までの約 0.1〜0.2 ms だけ。
//
//   トリガ (T)   DIGITAL / DUAL: コンパレータの割り込み。ANALOG: 2 点続けてしきい値を越えた最初の標本の時刻
//   検出 + 50 us  DIG_IN 1〜3 の HIGH を読む（相手の COIN_OUT。以前と同じ時刻）
//   検出 + 60 us  TRIG_RESET を 20 us。相手も鳴っていたときは + 200 us まで待つ（相手が ANA_IN で波高を読むため）
//   検出 + 100 us COIN_OUT を下げ、次のトリガを受け付ける
//   波高 (ADC)    T から放電までの標本の最大値
//
// EXT が ON のときは A0 A1 A0 A2 の順に変換する（A0 は 24 us 間隔）。OFF なら A0 だけで 12 us 間隔。
// 外部 3 の A6 は ADC2 なので、専用のタスク ana3Task が analogRead で読む。
static constexpr uint32_t ENG_FS_HZ        = 83333;   // S3 の上限。実際は 2.5 MHz / 30 = 12 us ちょうど
static constexpr int      ENG_CONV_US      = 12;
static constexpr int      ENG_FRAME        = 8;       // 1 回の割り込みで受け取る変換の数（96 us）
static constexpr int64_t  ENG_GAP_NS       = 450000;  // 予定よりこれ以上遅れたら、取りこぼしがあったとみなす（DMA の控えは 5 回分 = 480 us）
static constexpr uint32_t ENG_DIG_AT_US    = COIN_SYNC_DELAY_US;
static constexpr uint32_t ENG_RESET_AT_US  = 60;
static constexpr uint32_t ENG_RESET_COIN_US = 200;
static constexpr uint32_t ENG_SETTLE_US    = 12;      // 放電が終わってから次を受け付けるまで
static constexpr uint32_t ENG_RING         = 4096;    // A0 の標本の列（EXT ON で 98 ms、OFF で 49 ms 分）
static constexpr uint32_t ENG_RING_MASK    = ENG_RING - 1;
static constexpr uint32_t ENG_EVQ          = 256;     // 出力待ちのイベント
static constexpr uint32_t ENG_G_NONE       = 0xFFFFFFFFUL;
static constexpr int32_t  DT_WINDOW_US     = 500;     // "### DT" に残す時刻の差の範囲
static constexpr int32_t  COIN_EDGE_WIN_US = 100;     // 立ち上がりの差がこれ以内なら Dig を 1 にする
static constexpr uint32_t EVENT_WAIT_US    = DT_WINDOW_US + 100;  // 相手の立ち上がりを待ってから出力する

static portMUX_TYPE engMux = portMUX_INITIALIZER_UNLOCKED;   // ここから engMux で守る
static adc_continuous_handle_t engAdc = nullptr;
static gptimer_handle_t engTimer = nullptr;
static TaskHandle_t ana3TaskH = nullptr;
static EngEv    engFly[4];                    // 進行中・標本待ち（最大でも 2〜3 件）
static volatile uint32_t engFlyHead = 0, engFlyTail = 0;
static EngEv    engQ[ENG_EVQ];
static volatile uint32_t engQHead = 0, engQTail = 0;
static uint16_t engRing[ENG_RING];
static volatile uint32_t engA0N = 0;          // 受け取った A0 の標本の数
static volatile int      engA0Us = ENG_CONV_US;  // A0 の間隔
static volatile bool     engBusy = false;     // トリガから放電が終わるまで
static volatile uint8_t  engStep = 0;
static volatile uint32_t engStepAt = 0;
static volatile bool     engPaused = true;    // 校正中など。トリガを受け付けない
static volatile bool     engSweep = false;    // AUTO_PWM の掃引中（端を数えるだけ）
static int64_t  engPauseT = 0;
static int64_t  engEndNs = 0;                 // 最後の変換の時刻（割り込みの遅れを除いた推定）
static bool     engTimeOk = false;
static volatile int64_t engReadyT = 0;        // この時刻より後の標本からトリガを見る
static bool     engArmed = false;
// ANALOG では、越えた標本の次も高いとき（ピークホールドなので本物なら残る）だけ数える。OLED の描き直しなどが
// A0 に 1 点だけ乗る雑音を落とすため（実機で、顔画面のときに毎秒約 10 件のにせのイベントになっていた）。
static int      engCandV = 0;
static int64_t  engCandT = 0;
static volatile uint32_t engGlitch = 0;
static bool     engClearing = false;          // 放電し直しの最中（イベントではない）
static uint8_t  engClears = 0;
static volatile int64_t engFullT = 0;         // 列が満杯で断り始めた時刻（0 = 満杯でない）
static volatile bool    engScopeOn = false;   // 計数しながら波形を出す
static volatile int64_t engScopeNextT = 0;
static uint16_t ana3Val[512];
static volatile uint32_t ana3Seq = 0;
// 校正用: 標本の最小と最大
static volatile int calMin = ADC_MAX, calMax = 0;
// 状態の記録（GET_DIAG）
static volatile int64_t  engLastFrameT = 0;   // 最後に標本を受け取った時刻
static uint32_t engRestarts = 0;
static volatile uint32_t engGaps = 0, engGapUs = 0, engReclears = 0, engStorms = 0, engRefused = 0;
static volatile uint32_t engIsrN = 0, engIsrMaxCy = 0;
static volatile uint64_t engIsrCy = 0;
static uint32_t engQMax = 0;

// DIG_IN（相手の COIN_OUT）の立ち上がりの時刻。入力ごとに直近 64 個。
static volatile int64_t  digEdgeT[3][64];
static volatile uint32_t digEdgeN[3] = { 0, 0, 0 };
static volatile int64_t  digWinT[3] = { 0, 0, 0 };
static volatile uint32_t digWinN[3] = { 0, 0, 0 };
static volatile uint8_t  digMuted = 0;        // 雑音が続いて割り込みを止めている入力
static bool digIsrAttached = false;
// コンパレータの端の嵐の保護。しきい値が雑音の中にあると割り込みだけで CPU が埋まる。
static constexpr uint32_t STORM_EDGES = 1000;   // 10 ms あたり
static volatile int64_t  stormWinT = 0, stormAtT = 0;
static volatile uint32_t stormN = 0;
static volatile bool     stormTripped = false;

// 検出からの時刻 at [us] にタイマーの割り込みを予約する。タイマーは止めも戻しもせず（呼ぶ関数を 1 つに
// 減らして割り込みを短くするため）、esp_timer との差 engTimerOff で時刻を合わせる。両方とも同じ水晶。
// すでに過ぎた時刻なら、タイマーはすぐに割り込む。
static int64_t engTimerOff = 0;
static volatile int64_t engBase = 0;          // 検出した時刻
static inline void IRAM_ATTR engAlarm(uint32_t at) {
  gptimer_alarm_config_t a = {};
  a.alarm_count = (uint64_t)(engBase + (int64_t)at + engTimerOff);
  engStepAt = at;
  gptimer_set_alarm_action(engTimer, &a);
}
static inline void IRAM_ATTR pinHigh(int pin) { GPIO.out_w1ts = 1UL << pin; }   // GPIO0〜31 用
static inline void IRAM_ATTR pinLow(int pin)  { GPIO.out_w1tc = 1UL << pin; }

// デッドタイムに足す。RESET より前の分は数えない。engMux の中で呼ぶ。
static inline void IRAM_ATTR engDead(int64_t from, int64_t to) {
  if (from < (int64_t)start_time_us) from = (int64_t)start_time_us;
  if (to > from) total_deadtime_us += (uint64_t)(to - from);
}

// 1 件を始める。engMux の中（割り込み）で呼ぶ。t0 = トリガの時刻、now = 今。
static EngEv* IRAM_ATTR engStart(int64_t t0, int64_t now) {
  engBase = now;
  if (engFullT) { engRefused = engRefused + 1; return nullptr; }
  if (engFlyHead - engFlyTail >= 4 || engQHead - engQTail >= ENG_EVQ - 4) {
    engFullT = t0;                       // 空きができるまでの時間は eventService() がデッドタイムに足す
    engRefused = engRefused + 1;
    return nullptr;
  }
  if (extEnabled) pinHigh(COIN_OUT_PIN);   // 相手に知らせるのを最優先にする
  EngEv& e = engFly[engFlyHead & 3];
  e.t0 = t0;
  e.tReset = INT64_MAX;
  e.deadBefore = total_deadtime_us;
  e.seq = engFlyHead;
  e.gTrig = ENG_G_NONE;
  e.adc = 0; e.ana[0] = 0; e.ana[1] = 0; e.dig = 0;
  e.scope = engScopeOn && !scopeFree && now >= engScopeNextT;
  if (e.scope) engScopeNextT = now + 1000000LL / (int64_t)(scopeRate ? scopeRate : 1);
  engFlyHead = engFlyHead + 1;
  engBusy = true;
  engClears = 0;
  engStep = 1;
  engAlarm(ENG_DIG_AT_US);
  return &e;
}

// 外部 3 (A6) を読ませる。ADC2 の analogRead は約 90 us 割り込みを止めるので、相手 3 も鳴っているときだけ
// すぐに読み（放電は + 200 us まで待つので間に合う）、そうでなければ自分の放電が終わってから読む。
static inline void IRAM_ATTR ana3Request(uint32_t seq) {
  if (!ana3TaskH) return;
  ana3Seq = seq;
  BaseType_t w = pdFALSE;
  vTaskNotifyGiveFromISR(ana3TaskH, &w);
  if (w) portYIELD_FROM_ISR();
}

// 検出からの時刻で進む手順。
static bool IRAM_ATTR engTimerCb(gptimer_handle_t t, const gptimer_alarm_event_data_t* d, void* u) {
  portENTER_CRITICAL_ISR(&engMux);
  const int64_t now = esp_timer_get_time();
  EngEv& e = engFly[(engFlyHead - 1) & 3];
  switch (engStep) {
    case 1: {   // DIG_IN を読む
      if (extEnabled) {
        for (int i = 0; i < 3; i++) if (gpio_get_level((gpio_num_t)DIG_IN_PINS[i])) e.dig |= (uint8_t)(1 << i);
        if (e.dig & 4) ana3Request(e.seq);
      }
      uint32_t at = e.dig ? ENG_RESET_COIN_US : ENG_RESET_AT_US;
      if (e.scope) {
        const uint32_t w = (uint32_t)(e.t0 - engBase + (int64_t)scopePostNow() * engA0Us + 2 * engA0Us);
        if (w > at) at = w;
      }
      if (at > COIN_OUT_PULSE_US) { engStep = 2; engAlarm(COIN_OUT_PULSE_US); engStepAt = at; }
      else                        { engStep = 3; engAlarm(at); }
      break;
    }
    case 2: {   // 放電が遅いとき: 先に COIN_OUT を下げる
      pinLow(COIN_OUT_PIN);
      const uint32_t at = engStepAt;
      engStep = 3;
      engAlarm(at);
      break;
    }
    case 3:     // 放電を始める
      pinHigh(TRIG_RESET);
      if (!engClearing) e.tReset = now;
      engStep = 4;
      engAlarm((uint32_t)(now - engBase) + TRIG_RESET_PULSE_US);
      break;
    case 4: {   // 放電を終える
      pinLow(TRIG_RESET);
      uint32_t at = (uint32_t)(now - engBase) + ENG_SETTLE_US;
      if (!engClearing && at < COIN_OUT_PULSE_US) at = COIN_OUT_PULSE_US;
      engStep = 5;
      engAlarm(at);
      break;
    }
    case 5:     // 次を受け付ける
      pinLow(COIN_OUT_PIN);
      engDead(engClearing ? engReadyT : e.t0, now);
      engReadyT = now;
      if (!engClearing && extEnabled && !(e.dig & 4)) ana3Request(e.seq);
      engClearing = false;
      engBusy = false;
      engArmed = false;
      engStep = 0;
      break;
    default: break;
  }
  portEXIT_CRITICAL_ISR(&engMux);
  return false;
}

// 放電のあともしきい値を下回らないとき（数えられない間に別の信号が来た）、イベントにせず放電し直す。
static inline void IRAM_ATTR engClearAgain(int64_t t) {
  engClears = engClears + 1;
  engReclears = engReclears + 1;
  engClearing = true;
  engReadyT = t;        // ここから放電が終わるまでをデッドタイムに足す
  engBusy = true;
  engBase = esp_timer_get_time();
  engStep = 3;
  engAlarm(0);
}

// 標本を受け取るたび（96 us ごと）の割り込み。
static bool IRAM_ATTR engConvDone(adc_continuous_handle_t h, const adc_continuous_evt_data_t* ed, void* u) {
  const uint32_t cy0 = esp_cpu_get_cycle_count();
  const int64_t now = esp_timer_get_time();
  engLastFrameT = now;
  const adc_digi_output_data_t* p = (const adc_digi_output_data_t*)ed->conv_frame_buffer;
  const int n = (int)(ed->size / SOC_ADC_DIGI_RESULT_BYTES);
  portENTER_CRITICAL_ISR(&engMux);

  // 最後の変換の時刻。割り込みは早くは来ないので、予定と今の早いほうを採る。
  const int64_t nowNs = now * 1000;
  if (!engTimeOk) { engEndNs = nowNs; engTimeOk = true; }
  else {
    engEndNs += (int64_t)n * ENG_CONV_US * 1000;
    const int64_t lag = nowNs - engEndNs;
    if (lag < 0) engEndNs = nowNs;
    else if (lag > ENG_GAP_NS) {          // 書き込みなどで割り込みが止まり、標本を取りこぼした
      const int64_t us = lag / 1000;
      engGaps = engGaps + 1;
      engGapUs = engGapUs + (uint32_t)us;
      if (!engBusy && !engPaused) { engDead(now - us, now); engReadyT = now; engArmed = false; engCandV = 0; }
      engEndNs = nowNs;
    } else engEndNs += lag >> 10;
  }
  int64_t ts = engEndNs / 1000 - (int64_t)(n - 1) * ENG_CONV_US;

  const bool sw = triggerMode == TRIGGER_MODE_ANALOG_ONLY;
  const int thr = SIGNAL_THRESHOLD;
  for (int i = 0; i < n; i++, ts += ENG_CONV_US) {
    if (p[i].type2.unit != 0) continue;
    const uint32_t ch = p[i].type2.channel;
    const int v = (int)p[i].type2.data;
    // 放電が始まったイベントは波高が決まった。出力待ちの列へ。
    while (engFlyTail != engFlyHead && ts >= engFly[engFlyTail & 3].tReset) {
      engQ[engQHead % ENG_EVQ] = engFly[engFlyTail & 3];
      engQHead = engQHead + 1;
      engFlyTail = engFlyTail + 1;
    }
    EngEv* e = (engFlyTail != engFlyHead) ? &engFly[engFlyTail & 3] : nullptr;
    if (e && ts < e->t0) e = nullptr;
    if (ch == 0) {
      const uint32_t g = engA0N;
      engRing[g & ENG_RING_MASK] = (uint16_t)v;
      engA0N = g + 1;
      if (v < calMin) calMin = v;
      if (v > calMax) calMax = v;
      if (!e && sw && !engBusy && !engPaused && ts > engReadyT) {
        if (engCandV) {          // 1 つ前の標本がしきい値を越えていた
          const int v1 = engCandV;
          engCandV = 0;
          if (v >= v1 - (v1 >> 2) && v >= thr - (thr >> 3)) {
            engArmed = false;
            e = engStart(engCandT, now);
            if (e) { e->adc = (int16_t)v1; e->gTrig = g - 1; }
          } else {
            engGlitch = engGlitch + 1;   // 1 点だけの雑音。armed のまま続ける
          }
        } else if (v < thr) {
          engClears = 0;
          engArmed = true;
        } else if (engArmed) {
          engCandV = v;
          engCandT = ts;
        } else if (engClears < 3) {
          engClearAgain(ts);
        }
      }
      if (e) {
        if (v > e->adc) e->adc = (int16_t)v;
        if (e->gTrig == ENG_G_NONE) e->gTrig = g;
      }
    } else if (e && (ch == 1 || ch == 2)) {
      if (v > e->ana[ch - 1]) e->ana[ch - 1] = (int16_t)v;
    }
  }
  const uint32_t cy = esp_cpu_get_cycle_count() - cy0;
  engIsrCy = engIsrCy + cy;
  engIsrN = engIsrN + 1;
  if (cy > engIsrMaxCy) engIsrMaxCy = cy;
  portEXIT_CRITICAL_ISR(&engMux);
  return false;
}

// コンパレータの立ち上がり（DIGITAL / DUAL）。
void IRAM_ATTR onTriggerISR() {
  const int64_t t = esp_timer_get_time();
  compEdgeCount = compEdgeCount + 1;
  if (engSweep) return;
  if (t - stormWinT > 10000) { stormWinT = t; stormN = 0; }
  stormN = stormN + 1;
  if (stormN > STORM_EDGES) {
    gpio_intr_disable((gpio_num_t)TRIGGER_IN);
    stormAtT = t;
    stormTripped = true;
    return;
  }
  portENTER_CRITICAL_ISR(&engMux);
  if (!engPaused && !engBusy && engAdc) engStart(t, t);
  portEXIT_CRITICAL_ISR(&engMux);
}

static inline void IRAM_ATTR digRecord(int k) {
  const int64_t t = esp_timer_get_time();
  const uint32_t n = digEdgeN[k];
  digEdgeT[k][n & 63] = t;
  digEdgeN[k] = n + 1;
  if (t - digWinT[k] > 10000) { digWinT[k] = t; digWinN[k] = 0; }
  digWinN[k] = digWinN[k] + 1;
  if (digWinN[k] > 200) { gpio_intr_disable((gpio_num_t)DIG_IN_PINS[k]); digMuted = digMuted | (uint8_t)(1 << k); }
}
void IRAM_ATTR digIsr0() { digRecord(0); }
void IRAM_ATTR digIsr1() { digRecord(1); }
void IRAM_ATTR digIsr2() { digRecord(2); }

// 外部 3 (A6 = ADC2)。DMA には混ぜられないので、このタスクが読む（時刻は ana3Request() が決める）。
static void ana3Task(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const uint32_t seq = ana3Seq;
    ana3Val[seq & 511] = (uint16_t)analogRead(ANA_IN_PINS[2]);
  }
}

void engTimerInit() {
  gptimer_config_t c = {};
  c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
  c.direction = GPTIMER_COUNT_UP;
  c.resolution_hz = 1000000;
  if (gptimer_new_timer(&c, &engTimer) != ESP_OK) { engTimer = nullptr; return; }
  gptimer_event_callbacks_t cbs = {};
  cbs.on_alarm = engTimerCb;
  gptimer_register_event_callbacks(engTimer, &cbs, nullptr);
  gptimer_enable(engTimer);
  gptimer_start(engTimer);
  uint64_t cnt = 0;
  gptimer_get_raw_count(engTimer, &cnt);
  cnt = 0;
  gptimer_get_raw_count(engTimer, &cnt);          // 2 回目は速い（関数がキャッシュに載っている）
  engTimerOff = (int64_t)cnt - esp_timer_get_time();
}

static bool engFail(const char* what, esp_err_t err) {
  char buf[128];
  snprintf(buf, sizeof(buf), "### ERROR: %s failed: %s (0x%x)", what, esp_err_to_name(err), (unsigned)err);
  dualPrintln(buf);
  if (engAdc) { adc_continuous_deinit(engAdc); engAdc = nullptr; }
  return false;
}

// 連続変換を始める。止まっていた間のデッドタイムは呼ぶ側（engPause / オシロ）が足す。
bool engDmaStart() {
  if (engAdc) return true;
  perimanClearPinBus(ANA_IN_PINS[0]);
  perimanClearPinBus(ANA_IN_PINS[1]);
  perimanClearPinBus(SELF_SIG_IN);
  adc_continuous_handle_cfg_t hc = {};
  hc.max_store_buf_size = 1024;           // ドライバの控えは使わない（割り込みの中で受け取る）
  hc.conv_frame_size = ENG_FRAME * SOC_ADC_DIGI_RESULT_BYTES;
  esp_err_t err = adc_continuous_new_handle(&hc, &engAdc);
  if (err != ESP_OK) { engAdc = nullptr; return engFail("adc_continuous_new_handle", err); }
  static const adc_channel_t chs[4] = { ADC_CHANNEL_0, ADC_CHANNEL_1, ADC_CHANNEL_0, ADC_CHANNEL_2 };
  const int np = extEnabled ? 4 : 1;
  adc_digi_pattern_config_t pat[4] = {};
  for (int i = 0; i < np; i++) {
    pat[i].atten = ADC_ATTEN_DB_12;
    pat[i].channel = (uint8_t)chs[i];
    pat[i].unit = ADC_UNIT_1;
    pat[i].bit_width = ADC_BITS;
  }
  adc_continuous_config_t cc = {};
  cc.pattern_num = (uint32_t)np;
  cc.adc_pattern = pat;
  cc.sample_freq_hz = ENG_FS_HZ;
  cc.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  cc.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  err = adc_continuous_config(engAdc, &cc);
  if (err != ESP_OK) return engFail("adc_continuous_config", err);
  adc_continuous_evt_cbs_t cbs = {};
  cbs.on_conv_done = engConvDone;
  err = adc_continuous_register_event_callbacks(engAdc, &cbs, nullptr);
  if (err != ESP_OK) return engFail("adc_continuous_register_event_callbacks", err);
  engA0Us = extEnabled ? 2 * ENG_CONV_US : ENG_CONV_US;
  engTimeOk = false;
  engArmed = false;
  engLastFrameT = esp_timer_get_time();
  err = adc_continuous_start(engAdc);
  if (err != ESP_OK) return engFail("adc_continuous_start", err);
  return true;
}

void engDmaStop() {
  if (!engAdc) return;
  adc_continuous_stop(engAdc);
  adc_continuous_deinit(engAdc);
  engAdc = nullptr;
}

// 計数を止める / 再開する。止めていた時間はデッドタイムに入る。
void engPause() {
  if (engPaused) return;
  portENTER_CRITICAL(&engMux);
  engPaused = true;
  engPauseT = esp_timer_get_time();
  portEXIT_CRITICAL(&engMux);
  const uint32_t t0 = millis();
  while (engBusy && millis() - t0 < 20) {}   // 進行中の 1 件を終わらせる
}

void engResume() {
  if (!engPaused) return;
  scopeHoldReset();
  portENTER_CRITICAL(&engMux);
  const int64_t now = esp_timer_get_time();
  engDead(engPauseT, now);
  engReadyT = now;
  engArmed = false;
  engCandV = 0;
  engClears = 0;
  engPaused = false;
  portEXIT_CRITICAL(&engMux);
}

// EXT の切り替えで変換の並びが変わったとき。
void engRestart() {
  if (!engAdc) return;       // 外部入力のオシロ中。閉じたときに新しい並びで始まる
  engPause();
  engDmaStop();
  engDmaStart();
  engResume();
}

void attachDigIsr(bool on) {
  static void (*const isrs[3])() = { digIsr0, digIsr1, digIsr2 };
  if (on == digIsrAttached) return;
  for (int i = 0; i < 3; i++) {
    if (on) attachInterrupt(digitalPinToInterrupt(DIG_IN_PINS[i]), isrs[i], RISING);
    else    detachInterrupt(digitalPinToInterrupt(DIG_IN_PINS[i]));
  }
  digIsrAttached = on;
  digMuted = 0;
}

// t に一番近い立ち上がりとの差（相手 - 自分）。DT_WINDOW_US の外なら false。
static bool digNearest(int k, int64_t t, int32_t* dt) {
  const uint32_t n = digEdgeN[k];
  int64_t best = INT64_MAX;
  for (uint32_t i = 0; i < 64 && i < n; i++) {
    const int64_t d = digEdgeT[k][(n - 1 - i) & 63] - t;
    if (llabs(d) < llabs(best)) best = d;
    if (d < -DT_WINDOW_US) break;
  }
  if (llabs(best) > DT_WINDOW_US) return false;
  *dt = (int32_t)best;
  return true;
}

// 割り込みを止めた入力と、止まった連続変換を戻す。
void engGuardService() {
  // 設定の保存（フラッシュへの書き込み）で割り込みが約 0.5 ms 以上止まると、DMA の受け皿が尽きて連続変換が
  // 止まったままになる。3 ms 標本が来なければ起こし直し、止まっていた時間はデッドタイムに入れる。
  if (engAdc && esp_timer_get_time() - engLastFrameT > 3000) {
    adc_continuous_stop(engAdc);
    scopeHoldReset();
    portENTER_CRITICAL(&engMux);
    const int64_t now = esp_timer_get_time();
    if (!engPaused) engDead(engLastFrameT, now);
    engTimeOk = false;
    engArmed = false;
    engCandV = 0;
    engClears = 0;
    engReadyT = now;
    engLastFrameT = now;
    engRestarts = engRestarts + 1;
    portEXIT_CRITICAL(&engMux);
    adc_continuous_start(engAdc);
  }
  static int64_t lastWarn = -60000000LL;
  static uint32_t digBackMs = 0;
  if (stormTripped && esp_timer_get_time() - stormAtT > 200000) {
    portENTER_CRITICAL(&engMux);
    const int64_t now = esp_timer_get_time();
    engDead(stormAtT, now);
    stormTripped = false;
    stormN = 0;
    engStorms = engStorms + 1;
    portEXIT_CRITICAL(&engMux);
    gpio_intr_enable((gpio_num_t)TRIGGER_IN);
    if (now - lastWarn > 10000000LL) {
      lastWarn = now;
      dualPrintln("### WARN: the comparator is triggering on noise. Raise SET_PWM or run AUTO_PWM.");
    }
  }
  if (digMuted && millis() - digBackMs > 1000) {
    digBackMs = millis();
    const uint8_t m = digMuted;
    digMuted = 0;
    if (digIsrAttached) for (int i = 0; i < 3; i++) if (m & (1 << i)) gpio_intr_enable((gpio_num_t)DIG_IN_PINS[i]);
  }
}

void printDiag() {
  char b[320];
  const uint32_t n = engIsrN ? engIsrN : 1;
  snprintf(b, sizeof(b), "### DIAG frames=%lu isr_avg_cy=%lu isr_max_cy=%lu gaps=%lu gap_us=%lu reclears=%lu refused=%lu restarts=%lu glitches=%lu storms=%lu qmax=%lu a0_us=%d",
           (unsigned long)engIsrN, (unsigned long)(engIsrCy / n), (unsigned long)engIsrMaxCy, (unsigned long)engGaps,
           (unsigned long)engGapUs, (unsigned long)engReclears, (unsigned long)engRefused, (unsigned long)engRestarts, (unsigned long)engGlitch, (unsigned long)engStorms,
           (unsigned long)engQMax, (int)engA0Us);
  dualPrintln(b);
  snprintf(b, sizeof(b), "### DIAG comp_edges=%lu dig_edges=%lu,%lu,%lu dig_level=%d%d%d a0_min=%d a0_max=%d tx_drop=%lu ble_drop=%lu sd_max_ms=%lu sd_bytes=%lu mtu=%u heap=%lu",
           (unsigned long)compEdgeCount, (unsigned long)digEdgeN[0], (unsigned long)digEdgeN[1], (unsigned long)digEdgeN[2],
           digitalRead(DIG_IN_PINS[0]), digitalRead(DIG_IN_PINS[1]), digitalRead(DIG_IN_PINS[2]), calMin, calMax,
           (unsigned long)statTxDrop, (unsigned long)statBleDrop, (unsigned long)statSdMaxMs, (unsigned long)statSdBytes,
           (unsigned)bleMtuNow, (unsigned long)ESP.getFreeHeap());
  dualPrintln(b);
  snprintf(b, sizeof(b), "### DIAG usb_stall1=%lu usb_stall2=%lu stage=%u last_ms=%lu raw=%lx ena=%lx conf=%lx plugged=%lu", (unsigned long)usbStall1, (unsigned long)usbStall2,
           (unsigned)usbStage, (unsigned long)usbStallMs, (unsigned long)usbSnap[0], (unsigned long)usbSnap[1], (unsigned long)usbSnap[2], (unsigned long)usbSnap[3]);
  dualPrintln(b);
  engIsrMaxCy = 0; engIsrCy = 0; engIsrN = 0; engQMax = 0; statSdMaxMs = 0;
  calMin = ADC_MAX; calMax = 0;
}

// ==========================================
// Command handling (Serial / BLE)
// ==========================================
// Serial / BLE のコマンドはすべてここを通す。
void runCommand(const char* cmd) {
  // どのコマンドもオシロの無操作タイマーを延長する（GET_SCOPE はその keepalive）。
  // 計数は割り込みの中で続くので、コマンドの時間はデッドタイムに入れない。計数を止めるコマンド
  // （AUTO_THRESH・AUTO_PWM・外部入力のオシロ・EXT の切り替え）は、それぞれが止めた分を足す。
  lastCommandMs = millis();
  executeCommand(cmd);
}

void executeCommand(const char* cmd) {
  if (strncmp(cmd, "SET_THRESH:", 11) == 0) {
    int sig;
    if (sscanf(cmd + 11, "%d", &sig) == 1) {
      if (sig >= 0 && sig <= ADC_MAX) {
        SIGNAL_THRESHOLD = sig;
        thrAuto = false;   // 自分で決めた値は、次の起動でもそのまま使う
        saveThresholds();
        applyThresholdPwm();
      }
    }
    printThresholds();
  } else if (strcmp(cmd, "GET_THRESH") == 0) {
    printThresholds();
  } else if (strncmp(cmd, "SET_PWM:", 8) == 0) {
    // コンパレータしきい値の duty を直接設定（0..255）
    int d;
    if (sscanf(cmd + 8, "%d", &d) == 1) {
      if (d < 0) d = 0;
      if (d > PWM_MAX) d = PWM_MAX;
      pwmDuty = d;
      applyThresholdPwm();
      saveThresholds();
    }
    printPwm();
  } else if (strcmp(cmd, "GET_PWM") == 0) {
    printPwm();
  } else if (strncmp(cmd, "AUTO_PWM", 8) == 0) {
    // コンパレータしきい値の自動較正。AUTO_PWM または AUTO_PWM:<target/s>
    uint32_t target = AUTO_PWM_TARGET_DEFAULT;
    if (cmd[8] == ':') { long t = atol(cmd + 9); if (t >= 0) target = (uint32_t)t; }
    autoPwm(target);
    saveThresholds();
    printPwm();
  } else if (strcmp(cmd, "AUTO_THRESH") == 0) {
    dualPrintln("### Auto-calibrating threshold...");
    thrAuto = true;
    calibrateThreshold(100, autoMargin);
    saveThresholds();
    applyThresholdPwm();
    printThresholds();
  } else if (strncmp(cmd, "AUTO_THRESH:", 12) == 0) {
    int m;
    if (sscanf(cmd + 12, "%d", &m) == 1) {
      if (m < 0) m = 0;
      if (m > ADC_MAX) m = ADC_MAX;
      autoMargin = m;
      saveThresholds();
    }
    dualPrintln("### Auto-calibrating threshold...");
    thrAuto = true;
    calibrateThreshold(100, autoMargin);
    saveThresholds();
    applyThresholdPwm();
    printThresholds();
    printAutoMargin();
  } else if (strcmp(cmd, "RESET") == 0) {
    count = 0;
    portENTER_CRITICAL(&engMux);
    start_time_us = micros64();
    total_deadtime_us = 0ULL;
    engQTail = engQHead;      // 前の起点のイベントは出さない
    portEXIT_CRITICAL(&engMux);
    gpsForceMark = true;   // 時計の起点が変わるので、新しい起点での PPS を早めに 1 本残す
    dualPrintln("RESET:OK");
    logPcTime();           // Time[us] の起点が変わったので、新しい起点で PC の時刻を残し直す
  } else if (strcmp(cmd, "GET_AUTO_MARGIN") == 0) {
    printAutoMargin();
  } else if (strncmp(cmd, "SET_AUTO_MARGIN:", 16) == 0) {
    int m;
    if (sscanf(cmd + 16, "%d", &m) == 1) {
      if (m < 0) m = 0;
      if (m > ADC_MAX) m = ADC_MAX;
      autoMargin = m;
      saveThresholds();
    }
    printAutoMargin();
  } else if (strncmp(cmd, "SET_MODE:", 9) == 0) {
    if (strcmp(cmd + 9, "DIGITAL") == 0) {
      triggerMode = TRIGGER_MODE_DIGITAL_ONLY;
    } else if (strcmp(cmd + 9, "DUAL") == 0) {
      triggerMode = TRIGGER_MODE_DUAL;
    } else if (strcmp(cmd + 9, "ANALOG") == 0) {
      triggerMode = TRIGGER_MODE_ANALOG_ONLY;
    }
    saveThresholds();
    applyTriggerMode();
    printTriggerMode();
    if (triggerMode != TRIGGER_MODE_ANALOG_ONLY) {
      dualPrintln("### Tip: run AUTO_PWM to calibrate the comparator threshold for digital triggering.");
    }
  } else if (strcmp(cmd, "GET_MODE") == 0) {
    printTriggerMode();
  } else if (strncmp(cmd, "SET_SD:", 7) == 0) {
    if (strcmp(cmd + 7, "ON") == 0) {
      sdEnabled = true;
    } else if (strcmp(cmd + 7, "OFF") == 0) {
      sdEnabled = false;
    }
    saveThresholds();
    applySdEnable();
    printSdStatus();
  } else if (strcmp(cmd, "GET_SD") == 0) {
    printSdStatus();
  } else if (strncmp(cmd, "SET_EXT:", 8) == 0) {
    if (strcmp(cmd + 8, "ON") == 0) {
      extEnabled = true;
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      extEnabled = false;
    }
    saveThresholds();
    attachDigIsr(extEnabled);
    engRestart();        // 変換の並び（外部入力を混ぜるか）が変わる
    printExtStatus();
  } else if (strcmp(cmd, "GET_EXT") == 0) {
    printExtStatus();
  } else if (strncmp(cmd, "SET_OLED:", 9) == 0) {
    if (strcmp(cmd + 9, "ON") == 0) {
      oledEnabled = true;
    } else if (strcmp(cmd + 9, "OFF") == 0) {
      oledEnabled = false;
    }
    saveThresholds();
    printOledStatus();   // 画面の消去・再表示は画面タスクが行う
  } else if (strcmp(cmd, "GET_OLED") == 0) {
    printOledStatus();
  } else if (strncmp(cmd, "SET_FACE:", 9) == 0) {
    if (strcmp(cmd + 9, "ON") == 0) {
      faceEnabled = true;
    } else if (strcmp(cmd + 9, "OFF") == 0) {
      faceEnabled = false;
    }
    saveThresholds();
    printFaceStatus();
  } else if (strcmp(cmd, "GET_FACE") == 0) {
    printFaceStatus();
  } else if (strncmp(cmd, "SET_FACE_COSMIC:", 16) == 0) {
    int v;
    if (sscanf(cmd + 16, "%d", &v) == 1 && v >= 0 && v <= ADC_MAX) {
      faceCosmicAdc = v;
      saveThresholds();
    }
    printFaceCosmic();
  } else if (strcmp(cmd, "GET_FACE_COSMIC") == 0) {
    printFaceCosmic();
  } else if (strncmp(cmd, "SET_LED:", 8) == 0) {
    // 検出表示 LED（D3）。OFF にしたら、点いている分もすぐ消す。
    if (strcmp(cmd + 8, "ON") == 0) {
      ledEnabled = true;
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      ledEnabled = false;
      digitalWrite(LED_PIN, LOW);
      ledOffMs = 0;
    }
    saveThresholds();
    printLedStatus();
  } else if (strcmp(cmd, "GET_LED") == 0) {
    printLedStatus();
  } else if (strncmp(cmd, "SET_BUZZER:", 11) == 0) {
    if (strcmp(cmd + 11, "ON") == 0) {
      buzzerEnabled = true;
    } else if (strcmp(cmd + 11, "OFF") == 0) {
      buzzerEnabled = false;
    }
    saveThresholds();
    printBuzzerStatus();
  } else if (strcmp(cmd, "GET_BUZZER") == 0) {
    printBuzzerStatus();
  } else if (strncmp(cmd, "SET_VIB:", 8) == 0) {
    // "SET_VIB:" と "SET_VIB_MS:" は 8 文字目が ':' と '_' で分かれるので
    // strncmp の判定順に依存しない。
    if (strcmp(cmd + 8, "ON") == 0) {
      vibEnabled = true;
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      vibEnabled = false;
      digitalWrite(VIB_PIN, LOW);  // 鳴動中に切られたら即止める
      vibOffMs = 0;
    }
    saveThresholds();
    printVibStatus();
  } else if (strcmp(cmd, "GET_VIB") == 0) {
    printVibStatus();
  } else if (strncmp(cmd, "SET_VIB_MS:", 11) == 0) {
    // SET_VIB_MS:<min_ms>,<max_ms>  波高→振動時間の対数レンジ
    int vmin = 0, vmax = 0;
    if (sscanf(cmd + 11, "%d,%d", &vmin, &vmax) == 2 &&
        vmin >= 1 && vmax > vmin && vmax <= (int)VIB_MS_LIMIT) {
      vibMinMs = (unsigned int)vmin;
      vibMaxMs = (unsigned int)vmax;
      saveThresholds();
    }
    printVibMs();
  } else if (strcmp(cmd, "GET_VIB_MS") == 0) {
    printVibMs();
  } else if (strcmp(cmd, "VIB_TEST") == 0) {
    // 短(min)→中(幾何中点)→長(max) を順に振動させて強弱を手で確認する。
    // BEEP_TEST と違い tone() のようなキューが無いので delay() で待つ。
    // 待った分のデッドタイムは runCommand() が計上する。
    unsigned int mid = (unsigned int)(sqrtf((float)vibMinMs * (float)vibMaxMs) + 0.5f);
    const unsigned int durs[3] = { vibMinMs, mid, vibMaxMs };
    for (int i = 0; i < 3; i++) {
      digitalWrite(VIB_PIN, HIGH);
      delay(durs[i]);
      digitalWrite(VIB_PIN, LOW);
      delay(200);  // 区切りが分かるよう間を空ける
    }
    vibOffMs = 0;
    printVibMs();
  } else if (strncmp(cmd, "SET_BEEP:", 9) == 0) {
    // SET_BEEP:<min_hz>,<max_hz>[,<ms>]  波高→音程の対数レンジと鳴動時間
    int fmin = 0, fmax = 0, ms = -1;
    int n = sscanf(cmd + 9, "%d,%d,%d", &fmin, &fmax, &ms);
    if (n >= 2 && fmin >= 50 && fmax > fmin && fmax <= (int)BEEP_FREQ_LIMIT_HZ) {
      beepFreqMinHz = (unsigned int)fmin;
      beepFreqMaxHz = (unsigned int)fmax;
      if (n == 3 && ms >= 1 && ms <= 500) beepMs = (unsigned long)ms;
      saveThresholds();
    }
    printBeep();
  } else if (strcmp(cmd, "GET_BEEP") == 0) {
    printBeep();
  } else if (strcmp(cmd, "BEEP_TEST") == 0) {
    // 低(min)→中(幾何中点)→高(max) を順に鳴らして音域を耳で確認する
    unsigned int mid = (unsigned int)(sqrtf((float)beepFreqMinHz * (float)beepFreqMaxHz) + 0.5f);
    tone(BUZZER_PIN, beepFreqMinHz, 200);
    tone(BUZZER_PIN, mid,           200);
    tone(BUZZER_PIN, beepFreqMaxHz, 200);
    printBeep();
  } else if (strncmp(cmd, "SET_SCOPE:", 10) == 0) {
    // オシロは永続化しない。次回起動時は必ず OFF。
    if (strcmp(cmd + 10, "ON") == 0)       scopeSetOn(true);
    else if (strcmp(cmd + 10, "OFF") == 0) scopeSetOn(false);
    else                                   printScope();
  } else if (strcmp(cmd, "GET_SCOPE") == 0) {
    printScope();
  } else if (strncmp(cmd, "SET_SCOPE_RATE:", 15) == 0) {
    int r = atoi(cmd + 15);
    if (r >= 1 && r <= (int)SCOPE_RATE_MAX) scopeRate = (uint32_t)r;
    printScopeRate();
  } else if (strcmp(cmd, "GET_SCOPE_RATE") == 0) {
    printScopeRate();
  } else if (strncmp(cmd, "SET_SCOPE_REARM:", 16) == 0) {
    // オフセット（しきい値より何下で再アームするか）0..ADC_MAX。範囲外・読めない値は無視して、いまの値を返す。
    int v;
    if (sscanf(cmd + 16, "%d", &v) == 1 && v >= 0 && v <= ADC_MAX) scopeRearmOffset = v;
    printScopeRearm();
  } else if (strcmp(cmd, "GET_SCOPE_REARM") == 0) {
    printScopeRearm();
  } else if (strncmp(cmd, "SET_SCOPE_TRIG:", 15) == 0) {
    const char* a = cmd + 15;
    if (strcmp(a, "FREE") == 0)        scopeFree = true;
    else if (strcmp(a, "NORMAL") == 0) scopeFree = false;
    printScopeTrig();
  } else if (strcmp(cmd, "GET_SCOPE_TRIG") == 0) {
    printScopeTrig();
  } else if (strncmp(cmd, "SET_SCOPE_CH:", 13) == 0) {
    // 0 = 自分の A0、1〜3 = 外部検出器 1〜3 の ANA_IN。カンマで区切って複数（例 0,1,2）。
    // 読めない値・範囲外は、全体を無視していまの値を返す。
    uint8_t m = 0;
    bool bad = false;
    for (const char* q = cmd + 13; *q; q++) {
      if (*q >= '0' && *q <= '3')          m |= (uint8_t)(1u << (*q - '0'));
      else if (*q != ',' && *q != ' ')     bad = true;
    }
    if (!bad && m) scopeSetCh(m);
    printScopeCh();
  } else if (strcmp(cmd, "GET_SCOPE_CH") == 0) {
    printScopeCh();
  } else if (strncmp(cmd, "SET_SCOPE_THR:", 14) == 0) {
    // 外部チャンネルのトリガー水準。SET_SCOPE_THR:<ch 1..3>,<水準 1..ADC_MAX>。範囲外・読めない値は無視していまの値を返す。
    int c, v;
    if (sscanf(cmd + 14, "%d,%d", &c, &v) == 2 && c >= 1 && c <= 3 && v >= 1 && v <= ADC_MAX) scopeExtThr[c - 1] = v;
    printScopeThr();
  } else if (strcmp(cmd, "GET_SCOPE_THR") == 0) {
    printScopeThr();
  } else if (strncmp(cmd, "SET_GPS:", 8) == 0) {
    if (strcmp(cmd + 8, "ON") == 0) {
      if (!gpsEnabled) { gpsEnabled = true; initGps(); gpsHeaderPending = true; }
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      if (gpsEnabled) { gpsEnabled = false; stopGps(); }
    }
    saveThresholds();
    printGpsEnabled();
    if (gpsHeaderPending) { printGpsHeader(); gpsHeaderPending = false; }
  } else if (strcmp(cmd, "GET_GPS") == 0) {
    printGpsEnabled();
    if (gpsEnabled) printGpsStatus();
  } else if (strcmp(cmd, "GET_BLENAME") == 0) {
    printBleName();
  } else if (strcmp(cmd, "GET_BTADDR") == 0) {
    printBtAddr();
  } else if (strcmp(cmd, "GET_VER") == 0) {
    printVersion();
  } else if (strncmp(cmd, "SET_TIME:", 9) == 0) {
    // SET_TIME:<UTC の unix ミリ秒>。コンソールが接続のたびに送る。受け取った瞬間を基準にする。
    const uint64_t tRecv = micros64();
    char* end = nullptr;
    const unsigned long long ms = strtoull(cmd + 9, &end, 10);
    // 2020-01-01 から 2100-01-01 の間だけ受け付ける（秒で送られた値・壊れた値を弾く）。
    if (end != cmd + 9 && *end == '\0' && ms >= 1577836800000ULL && ms < 4102444800000ULL) {
      pcTimeAnchorUs = tRecv;
      pcTimeAnchorMs = (uint64_t)ms;
      pcTimeSet = true;
      logPcTime();
    }
    printTime();
  } else if (strcmp(cmd, "GET_TIME") == 0) {
    printTime();
  } else if (strcmp(cmd, "GET_DIAG") == 0) {
    printDiag();
  } else if (strcmp(cmd, "SD_LIST") == 0) {
    sdList();
  } else if (strncmp(cmd, "SD_READ:", 8) == 0) {
    sdRead(cmd + 8);
  } else if (strncmp(cmd, "SET_BLENAME:", 12) == 0) {
    const char* newName = cmd + 12;
    size_t len = strlen(newName);
    bool valid = (len > 0 && len <= BLE_NAME_MAX);
    for (size_t i = 0; valid && i < len; i++) {
      char c = newName[i];
      if (c < 0x20 || c > 0x7E) valid = false;
    }
    if (valid) {
      strncpy(bleName, newName, BLE_NAME_MAX);
      bleName[BLE_NAME_MAX] = '\0';
      saveThresholds();
      printBleName();
      dualPrintln("### BLE name saved. Restarting in 1s...");
      sdFlushBuf();
      waitMs(1000);
      ESP.restart();
    } else {
      dualPrintln("### BLE name invalid (1-24 printable ASCII chars).");
      printBleName();
    }
  }
}

void printCmdTooLong() {
  char buf[64];
  snprintf(buf, sizeof(buf), "### ERROR: command too long (max %u chars), ignored.",
           (unsigned)(CMD_BUF_SIZE - 1));
  dualPrintln(buf);
}

// Serial command processing
void processSerialCommand() {
  static CmdLine line = {};

  while (Serial.available()) {
    switch (cmdFeed(line, (char)Serial.read())) {
      case CMD_READY:    runCommand(line.buf);     break;
      case CMD_TOO_LONG: printCmdTooLong();        break;
      default: break;
    }
  }
}

// BLE で届いたコマンドを loop() の文脈で実行する（MyRXCallbacks の説明を参照）。
static bool cmdFromBle = false;   // 実行中のコマンドが BLE から来たか（SD_LIST / SD_READ は USB だけ）
void processBleCommands() {
  if (!bleCmdQueue) return;
  char item[CMD_BUF_SIZE];
  while (xQueueReceive(bleCmdQueue, item, 0) == pdTRUE) {
    cmdFromBle = true;
    if (item[0] == '\0') printCmdTooLong();
    else runCommand(item);
    cmdFromBle = false;
  }
}

// ==========================================
// SD のログを USB で吸い出す (SD_LIST / SD_READ)
// ==========================================
// ケースに入れたままでも、microSD のログを PC に取り込めるようにする。USB だけで使う
// （BLE は 20 バイトごとに 3 ms 待つので約 6.7 kB/秒が上限。1 日分 10 MB 強に 30 分近くかかる）。
// 出力は Serial にだけ書く（BLE にも SD のログにも書かない）。
//   SD_LIST                 -> "SDFILE:<name> <bytes>" を 1 行ずつ、最後に "SDLIST:END <count> current=<書き込み中のファイル>"
//   SD_READ:<name>,<offset> -> "SDDATA:<name> <offset> <len> <crc32> <data を 16 進で>"
//                              len は最大 SD_CHUNK。0 ならファイルの終わり。crc32 は data の CRC-32（zlib と同じ）を 8 桁の 16 進で
//   失敗は "SDERR:<理由>"
// コンソールは 1 つ受け取ってから次を頼む。送っている間は検出ループが止まるので、その時間は
// runCommand がデッドタイムに入れる（1 回 2 KB で数 ms）。書き込み中のログは、読む間だけ閉じて
// 読んだあと追記モードで開き直す（同じファイルを読み書き両方で開くのを避ける）。
static constexpr size_t SD_CHUNK = 2048;

static uint32_t crc32Update(uint32_t crc, const uint8_t* p, size_t n) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

// ルートの普通のファイル名だけを受け付ける（パスの指定はさせない）。
static bool sdNameOk(const char* s) {
  const size_t n = strlen(s);
  if (n == 0 || n > 32 || s[0] == '.') return false;
  for (size_t i = 0; i < n; i++) {
    const char c = s[i];
    if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) return false;
  }
  return true;
}

// 長い行を途中で切らずに送るため、送る間だけ USB の送信待ちを許す（普段は 0。オシロ中は 50 ms）。
static void usbTxWait(bool on) {
#if ARDUINO_USB_CDC_ON_BOOT
  if (on) { txDrain(500); }   // 溜めてある行の途中に割り込まない
  Serial.setTxTimeoutMs(on ? 500 : 0);
#else
  (void)on;
#endif
}

void sdList() {
  if (cmdFromBle) { dualPrintln("SDERR:USB only"); return; }
  sdFlushBuf();
  txDrain(500);
  if (!sdReady) { Serial.println("SDERR:no card (SD is OFF or not mounted)"); return; }
  File root = SD.open("/");
  if (!root || !root.isDirectory()) { Serial.println("SDERR:cannot open /"); return; }
  usbTxWait(true);
  unsigned n = 0;
  char buf[96];
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    if (!f.isDirectory()) {
      const char* nm = f.name();
      if (nm[0] == '/') nm++;
      snprintf(buf, sizeof(buf), "SDFILE:%s %lu", nm, (unsigned long)f.size());
      Serial.println(buf);
      n++;
    }
    f.close();
  }
  root.close();
  snprintf(buf, sizeof(buf), "SDLIST:END %u current=%s", n, sdLogPath[0] ? sdLogPath + 1 : "-");
  Serial.println(buf);
  usbTxWait(false);
}

void sdRead(const char* arg) {
  if (cmdFromBle) { dualPrintln("SDERR:USB only"); return; }
  sdFlushBuf();
  txDrain(500);
  if (!sdReady) { Serial.println("SDERR:no card (SD is OFF or not mounted)"); return; }
  const char* comma = strrchr(arg, ',');
  char name[40];
  if (!comma || (size_t)(comma - arg) >= sizeof(name)) { Serial.println("SDERR:bad arguments"); return; }
  memcpy(name, arg, comma - arg);
  name[comma - arg] = '\0';
  char* end = nullptr;
  unsigned long off = strtoul(comma + 1, &end, 10);
  if (!sdNameOk(name) || end == comma + 1 || *end != '\0') { Serial.println("SDERR:bad arguments"); return; }
  char path[48];
  snprintf(path, sizeof(path), "/%s", name);

  const bool isLog = sdLogFile && strcmp(path, sdLogPath) == 0;
  if (isLog) sdLogFile.close();
  static uint8_t data[SD_CHUNK];
  size_t n = 0;
  bool opened = false;
  File f = SD.open(path, FILE_READ);
  if (f) {
    opened = true;
    const unsigned long size = (unsigned long)f.size();
    if (off > size) off = size;
    if (f.seek(off)) n = f.read(data, min((size_t)(size - off), SD_CHUNK));
    f.close();
  }
  if (isLog) {
    sdLogFile = SD.open(sdLogPath, FILE_APPEND);
    if (!sdLogFile) { sdReady = false; Serial.println("SD: write failed"); }
  }
  if (!opened) { Serial.println("SDERR:cannot open file"); return; }

  static char line[SD_CHUNK * 2 + 96];
  static const char HEX_DIGITS[] = "0123456789abcdef";
  int h = snprintf(line, 96, "SDDATA:%s %lu %u %08lx ", name, off, (unsigned)n, (unsigned long)crc32Update(0, data, n));
  for (size_t i = 0; i < n; i++) {
    line[h++] = HEX_DIGITS[data[i] >> 4];
    line[h++] = HEX_DIGITS[data[i] & 15];
  }
  line[h] = '\0';
  usbTxWait(true);
  Serial.println(line);
  usbTxWait(false);
}

// ==========================================
// Preferences
// ==========================================
void loadThresholds() {
  prefs.begin("cosmic", true);
  bool hasStoredThreshold = prefs.isKey("sig_thresh");
  SIGNAL_THRESHOLD = prefs.getInt("sig_thresh", 120);
  int storedAdcBits = prefs.getInt("sig_bits", hasStoredThreshold ? LEGACY_ADC_BITS : ADC_BITS);
  {   // 前回のトリガーモードで始める
    // 2026-12-23 までのファームは "trig_mode" に保存しながら、起動時は必ず ANALOG だった。その値を読むと、
    // 更新しただけで起動時のモードが変わる基板が出るので、別の名前にする。
    const uint8_t m = prefs.getUChar("boot_mode", TRIGGER_MODE_ANALOG_ONLY);
    triggerMode = m <= TRIGGER_MODE_ANALOG_ONLY ? (TriggerMode)m : TRIGGER_MODE_ANALOG_ONLY;
  }
  thrAuto     = prefs.getUChar("thr_auto", 1) != 0;
  sdEnabled   = prefs.getUChar("sd_en",   1) != 0;
  extEnabled  = prefs.getUChar("ext_en",  1) != 0;
  oledEnabled = prefs.getUChar("oled_en", 1) != 0;
  faceEnabled = prefs.getUChar("face_en", 0) != 0;
  faceCosmicAdc = prefs.getInt("face_cosmic", FACE_COSMIC_ADC_DEFAULT);
  if (faceCosmicAdc < 0 || faceCosmicAdc > ADC_MAX) faceCosmicAdc = FACE_COSMIC_ADC_DEFAULT;
  ledEnabled  = prefs.getUChar("led_en",  1) != 0;
  buzzerEnabled = prefs.getUChar("buzz_en", 0) != 0;   // 保存が無ければ OFF（2026-11-20b から）
  vibEnabled  = prefs.getUChar("vib_en",  1) != 0;
  gpsEnabled  = prefs.getUChar("gps_en",  0) != 0;
  pwmDuty = prefs.getInt("pwm_duty", PWM_DUTY_DEFAULT);
  if (pwmDuty < 0) pwmDuty = 0;
  if (pwmDuty > PWM_MAX) pwmDuty = PWM_MAX;
  beepFreqMinHz = prefs.getUInt("beep_fmin", beepFreqMinHz);
  beepFreqMaxHz = prefs.getUInt("beep_fmax", beepFreqMaxHz);
  beepMs        = prefs.getULong("beep_ms",  beepMs);
  // 壊れた値が保存されていた場合の健全化（min<max、範囲内、ms 1..500）
  if (beepFreqMinHz < 50 || beepFreqMinHz > BEEP_FREQ_LIMIT_HZ) beepFreqMinHz = 500;
  if (beepFreqMaxHz <= beepFreqMinHz || beepFreqMaxHz > BEEP_FREQ_LIMIT_HZ) beepFreqMaxHz = 4000;
  if (beepMs < 1 || beepMs > 500) beepMs = 25;
  vibMinMs = prefs.getUInt("vib_min", vibMinMs);
  vibMaxMs = prefs.getUInt("vib_max", vibMaxMs);
  if (vibMinMs < 1 || vibMinMs > VIB_MS_LIMIT) vibMinMs = 20;
  if (vibMaxMs <= vibMinMs || vibMaxMs > VIB_MS_LIMIT) vibMaxMs = 120;
  String storedBleName = prefs.getString("ble_name", "CosmicRay");
  strncpy(bleName, storedBleName.c_str(), BLE_NAME_MAX);
  bleName[BLE_NAME_MAX] = '\0';
  if (bleName[0] == '\0') {
    strncpy(bleName, "CosmicRay", BLE_NAME_MAX);
  }
  autoMargin = prefs.getInt("auto_margin", AUTO_MARGIN_DEFAULT);
  if (autoMargin < 0) autoMargin = 0;
  if (autoMargin > ADC_MAX) autoMargin = ADC_MAX;
  prefs.end();

  if (hasStoredThreshold && storedAdcBits > 0 && storedAdcBits != ADC_BITS) {
    SIGNAL_THRESHOLD = scaleAdcValue(SIGNAL_THRESHOLD, storedAdcBits, ADC_BITS);
  }
}

void saveThresholds() {
  prefs.begin("cosmic", false);
  prefs.putInt("sig_thresh", SIGNAL_THRESHOLD);
  prefs.putInt("sig_bits", ADC_BITS);
  prefs.putUChar("boot_mode", (uint8_t)triggerMode);
  prefs.putUChar("thr_auto", thrAuto ? 1 : 0);
  prefs.putUChar("sd_en",   sdEnabled   ? 1 : 0);
  prefs.putUChar("ext_en",  extEnabled  ? 1 : 0);
  prefs.putUChar("oled_en", oledEnabled ? 1 : 0);
  prefs.putUChar("face_en", faceEnabled ? 1 : 0);
  prefs.putInt("face_cosmic", faceCosmicAdc);
  prefs.putUChar("led_en",  ledEnabled  ? 1 : 0);
  prefs.putUChar("buzz_en", buzzerEnabled ? 1 : 0);
  prefs.putUChar("vib_en",  vibEnabled  ? 1 : 0);
  prefs.putUChar("gps_en",  gpsEnabled  ? 1 : 0);
  prefs.putInt("pwm_duty", pwmDuty);
  prefs.putUInt("beep_fmin", beepFreqMinHz);
  prefs.putUInt("beep_fmax", beepFreqMaxHz);
  prefs.putULong("beep_ms",  beepMs);
  prefs.putUInt("vib_min", vibMinMs);
  prefs.putUInt("vib_max", vibMaxMs);
  prefs.putString("ble_name", bleName);
  prefs.putInt("auto_margin", autoMargin);
  prefs.end();
}

void printThresholds() {
  char buf[48];
  snprintf(buf, sizeof(buf), "THRESH:%d DUTY:%d", SIGNAL_THRESHOLD, pwmDuty);
  dualPrintln(buf);
}

void printTriggerMode() {
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) {
    dualPrintln("MODE:ANALOG");
  } else if (triggerMode == TRIGGER_MODE_DUAL) {
    dualPrintln("MODE:DUAL");
  } else {
    dualPrintln("MODE:DIGITAL");
  }
}

void printSdStatus() {
  dualPrintln(sdEnabled ? "SD:ON" : "SD:OFF");
  // ON なのに記録できていないとき（カードが無い・読めない）は、それも知らせる。
  if (sdEnabled && !sdReady) dualPrintln("SD: not recording (no card, or init failed)");
}

void printExtStatus() {
  dualPrintln(extEnabled ? "EXT:ON" : "EXT:OFF");
}

void printOledStatus() {
  dualPrintln(oledEnabled ? "OLED:ON" : "OLED:OFF");
}

void printFaceStatus() {
  dualPrintln(faceEnabled ? "FACE:ON" : "FACE:OFF");
}

void printFaceCosmic() {
  char buf[32];
  snprintf(buf, sizeof(buf), "FACE_COSMIC:%d", faceCosmicAdc);
  dualPrintln(buf);
}

void printLedStatus() {
  dualPrintln(ledEnabled ? "LED:ON" : "LED:OFF");
}

void printBuzzerStatus() {
  dualPrintln(buzzerEnabled ? "BUZZER:ON" : "BUZZER:OFF");
}

void printVibStatus() {
  dualPrintln(vibEnabled ? "VIB:ON" : "VIB:OFF");
}

void printVibMs() {
  char buf[32];
  snprintf(buf, sizeof(buf), "VIBMS:%u,%u", vibMinMs, vibMaxMs);
  dualPrintln(buf);
}

void printBeep() {
  char buf[48];
  snprintf(buf, sizeof(buf), "BEEP:%u,%u,%lu",
           beepFreqMinHz, beepFreqMaxHz, beepMs);
  dualPrintln(buf);
}

void printBleName() {
  char buf[48];
  snprintf(buf, sizeof(buf), "BLENAME:%s", bleName);
  dualPrintln(buf);
}

// 自分の BLE アドレス（基板ごとに固有）を返す。BLE 接続時のアドレス表示に加え、
// USB 接続でも同じ値が返るので「どの基板に繋がっているか」の判別に使える。
// Web Serial は COM 番号を公開しないため、USB 側の識別子はこれが頼りになる。
void printBtAddr() {
  char buf[40];
  // BLEAddress::toString() の戻り値はコアの版で std::string / String と異なるが、
  // どちらも c_str() を持つのでこの書き方なら両対応できる。
  snprintf(buf, sizeof(buf), "BTADDR:%s", BLEDevice::getAddress().toString().c_str());
  dualPrintln(buf);
}

void printAutoMargin() {
  char buf[32];
  snprintf(buf, sizeof(buf), "AUTO_MARGIN:%d", autoMargin);
  dualPrintln(buf);
}

void applySdEnable() {
  if (!sdEnabled) {
    sdFlushBuf();
    if (sdLogFile) {
      sdLogFile.close();
    }
    sdReady = false;
  } else if (!sdReady) {
    initSdLogging();
    if (sdReady) logPcTime();   // 新しいログファイルにも時刻の手がかりを残す
  }
}

// ==========================================
// Threshold calibration and sensor helpers
// ==========================================
// 約 1 秒（10 ms の区間を samples 個）A0 を見て、雑音の上の端 + margin をしきい値にする。
// 以前は 100 点の最大値を使っていたので、その間に信号が 1 つ入るだけで高くなりすぎた（線源の近くで
// max=431 → 481 になった例がある）。区間ごとの最大値を並べ、下から 1/4 の値を使えば、
// 信号の入った区間は上のほうに集まるので影響しない（区間の半分以上に信号が入る高い計数率まで）。
void calibrateThreshold(int samples, int margin) {
  const bool legacy = scopeOn && scopeLegacy;
  const bool wasPaused = engPaused;   // オシロ中と起動時は、終わっても止めたままにする
  if (legacy) { scopeAdcStop(); engDmaStart(); }
  engPause();
  scopeHoldReset();
  waitMs(5);
  if (samples > 100) samples = 100;
  static uint16_t mx[100];
  int minValue = ADC_MAX;
  int n = 0;
  for (int i = 0; i < samples; i++) {
    portENTER_CRITICAL(&engMux);
    calMin = ADC_MAX; calMax = 0;
    portEXIT_CRITICAL(&engMux);
    waitMs(10);
    portENTER_CRITICAL(&engMux);
    const int lo = calMin, hi = calMax;
    portEXIT_CRITICAL(&engMux);
    if (lo > hi) continue;           // 標本が来ていない
    if (lo < minValue) minValue = lo;
    int k = n++;                     // 小さい順に入れる
    while (k > 0 && mx[k - 1] > hi) { mx[k] = mx[k - 1]; k--; }
    mx[k] = (uint16_t)hi;
  }
  char buf[112];
  if (n < samples / 2) {
    dualPrintln("### Auto-threshold calib: no ADC data, threshold kept.");
  } else {
    const int maxValue = mx[n / 4];
    SIGNAL_THRESHOLD = maxValue + margin;
    if (SIGNAL_THRESHOLD < 0) SIGNAL_THRESHOLD = 0;
    if (SIGNAL_THRESHOLD > ADC_MAX) SIGNAL_THRESHOLD = ADC_MAX;
    snprintf(buf, sizeof(buf), "### Auto-threshold calib: min=%d max=%d margin=%d -> thr=%d",
             minValue, maxValue, margin, SIGNAL_THRESHOLD);
    dualPrintln(buf);
  }
  if (!wasPaused) engResume();
  if (legacy) {
    engDmaStop();
    if (!scopeAdcStart()) {
      dualPrintln("### SCOPE: could not resume after calibration, scope is OFF.");
      scopeSetOn(false);
    }
  }
}

void applyThresholdPwm() {
  // コンパレータしきい値(D2 PWM)を現在の pwmDuty で出力する。
  // 以前は pwmDuty = SIGNAL_THRESHOLD*PWM_MAX*2/ADC_MAX と SIGNAL_THRESHOLD から
  // 導いていたが、コンパレータ(アンプ出力を見る)と A0(ピークホールド)はスケールが
  // 異なり、この換算はしきい値をノイズ帯へ落としていた（実測: ノイズ知は duty ~40、
  // 換算だと threshold 90 -> duty 11 でノイズの中）。duty は AUTO_PWM / SET_PWM で
  // SIGNAL_THRESHOLD とは独立に決める。
  if (pwmDuty < 0) pwmDuty = 0;
  if (pwmDuty > PWM_MAX) pwmDuty = PWM_MAX;
  analogWrite(PWM_THRESH, pwmDuty);
}

void applyTriggerMode() {
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) {
    if (triggerIsrAttached) {
      detachInterrupt(digitalPinToInterrupt(TRIGGER_IN));
      triggerIsrAttached = false;
    }
    portENTER_CRITICAL(&engMux);
    engArmed = false;
    engClears = 0;
    portEXIT_CRITICAL(&engMux);
  } else if (!triggerIsrAttached) {
    attachInterrupt(digitalPinToInterrupt(TRIGGER_IN), onTriggerISR, RISING);
    triggerIsrAttached = true;
  }
}

// ==========================================
// コンパレータしきい値(D2 PWM)の自動較正
// ==========================================
uint32_t measureCompRate(uint32_t windowMs) {
  const uint32_t e0 = compEdgeCount;
  waitMs(windowMs);
  const uint32_t e1 = compEdgeCount;
  return (uint32_t)(((uint64_t)(e1 - e0) * 1000ULL) / windowMs);
}

// duty を掃引してノイズ山を検出し、その上側で最初に comp_rate<=target になる点に
// マージンを足して採用する。DIGITAL/DUAL トリガを使う前に一度実行する
// （ANALOG_ONLY はコンパレータを使わないので影響なし）。
int autoPwm(uint32_t targetRate) {
  // 掃引の間は計数を止め（デッドタイムに入る）、端だけを数える。
  const bool wasPaused = engPaused;
  engPause();
  engSweep = true;
  // 掃引中はトリガモードに関わらずエッジを数えたいので一時的に ISR を張る。
  const bool wasAttached = triggerIsrAttached;
  if (!wasAttached) {
    attachInterrupt(digitalPinToInterrupt(TRIGGER_IN), onTriggerISR, RISING);
    triggerIsrAttached = true;
  }

  int      dutyArr[40];
  uint32_t rateArr[40];
  int      n = 0;
  uint32_t peakRate = 0;
  int      peakIdx  = 0;

  dualPrintln("### AUTO_PWM sweep: duty,comp_rate[/s]");
  for (int d = 0; d <= PWM_MAX && n < 40; d += AUTO_PWM_STEP) {
    pwmDuty = d;
    analogWrite(PWM_THRESH, pwmDuty);
    waitMs(AUTO_PWM_SETTLE_MS);
    const uint32_t rate = measureCompRate(AUTO_PWM_WINDOW_MS);
    dutyArr[n] = d;
    rateArr[n] = rate;
    if (rate > peakRate) { peakRate = rate; peakIdx = n; }
    char b[48];
    snprintf(b, sizeof(b), "### %3d,%lu", d, (unsigned long)rate);
    dualPrintln(b);
    n++;
  }

  int chosen = -1;
  if (peakRate < AUTO_PWM_NOISE_FLOOR) {
    // ノイズ山が立たない = コンパレータが一度もチャタらなかった。
    // 入力未接続 or D2->コンパレータのしきい値経路を疑う。既定値へ。
    dualPrintln("### AUTO_PWM: no noise ridge (comparator never chattered). "
                "check D2->comparator path or input; using default duty.");
    chosen = (PWM_DUTY_DEFAULT <= PWM_MAX) ? PWM_DUTY_DEFAULT : PWM_MAX;
  } else {
    for (int i = peakIdx; i < n; i++) {
      if (rateArr[i] <= targetRate) { chosen = dutyArr[i]; break; }
    }
    if (chosen < 0) {
      chosen = PWM_MAX;
      dualPrintln("### AUTO_PWM: never dropped below target; using PWM_MAX.");
    } else {
      chosen += AUTO_PWM_MARGIN_STEPS * AUTO_PWM_STEP;
      if (chosen > PWM_MAX) chosen = PWM_MAX;
    }
  }

  pwmDuty = chosen;
  analogWrite(PWM_THRESH, pwmDuty);
  waitMs(AUTO_PWM_SETTLE_MS);
  const uint32_t finalRate = measureCompRate(AUTO_PWM_WINDOW_MS);

  char b[128];
  snprintf(b, sizeof(b),
           "### AUTO_PWM done: duty=%d comp_rate=%lu/s (noise peak=%lu/s, target<=%lu/s)",
           chosen, (unsigned long)finalRate, (unsigned long)peakRate, (unsigned long)targetRate);
  dualPrintln(b);

  // トリガモードに応じた ISR 状態へ戻し、計数を再開する。
  applyTriggerMode();
  engSweep = false;
  if (!wasPaused) engResume();
  return chosen;
}

void printPwm() {
  char buf[24];
  snprintf(buf, sizeof(buf), "PWM:%d", pwmDuty);
  dualPrintln(buf);
}

void updateBme() {
  if (!bmeReady) return;

  float nextTemperature = bme.readTemperature();
  if (!isnan(nextTemperature)) {
    temperatureC = nextTemperature;
  }
  float nextHumidity = bme.readHumidity();
  if (!isnan(nextHumidity)) {
    humidityPct = nextHumidity;
  }
  pressureHPa = bme.readPressure() / 100.0f;
}

int scaleAdcValue(int value, int fromBits, int toBits) {
  if (fromBits == toBits) return value;
  if (fromBits < toBits) return value << (toBits - fromBits);
  return value >> (fromBits - toBits);
}

// ==========================================
// BLE initialization
// ==========================================
void initBLE() {
  // 受信コールバックが登録される前に作っておく。
  bleCmdQueue = xQueueCreate(BLE_CMD_QUEUE_LEN, CMD_BUF_SIZE);

  BLEDevice::init(bleName);
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  BLEService* pService = pServer->createService(SERVICE_UUID);

  pTxCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_UUID_TX,
    BLECharacteristic::PROPERTY_NOTIFY);
  pTxCharacteristic->addDescriptor(new BLE2902());
  pTxCharacteristic->setCallbacks(new MyTXCallbacks());

  BLECharacteristic* pRxCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_UUID_RX,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  pRxCharacteristic->setCallbacks(new MyRXCallbacks());

  pService->start();

  BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06);
  BLEDevice::startAdvertising();

  char buf[64];
  snprintf(buf, sizeof(buf), "BLE: Advertising as '%s'", bleName);
  serPrintln(buf);
}

// ==========================================
// 64-bit microsecond counter (Arduino micros() + software wrap tracking).
// Must be called at least once per ~71 minutes to catch the 32-bit wrap.
// In this sketch loop() calls it on every pass. Not safe to call from the screen task.
// ==========================================
uint64_t micros64() {
  static uint64_t extended = 0;
  uint32_t now = micros();
  uint32_t last_lo = (uint32_t)extended;
  if (now < last_lo) extended += (uint64_t)1 << 32;
  extended = (extended & 0xFFFFFFFF00000000ULL) | now;
  return extended;
}

// ==========================================
// GPS (NMEA 受信 + 1PPS)
// ==========================================
// micros() は esp_timer_get_time() の下位 32 ビットなので、ISR で取った 64 ビットの
// esp_timer 時刻から start_time_us を引けば、Event Time と同じ時計になる。
void IRAM_ATTR onPpsISR() {
  const uint64_t t = (uint64_t)esp_timer_get_time();
  portENTER_CRITICAL_ISR(&ppsMux);
  if (ppsCount && (t - ppsTimeUs < 900000ULL || t - ppsTimeUs > 1100000ULL)) ppsBreaks = ppsBreaks + 1;
  ppsPrevTimeUs = ppsTimeUs;
  ppsTimeUs = t;
  ppsCount = ppsCount + 1;
  portEXIT_CRITICAL_ISR(&ppsMux);
}

static void gpsResetState();

void initGps() {
  gpsResetState();
  // 受信バッファは 9600bps で約 1 秒分。AUTO_PWM などでループが止まっても 1 秒までは取りこぼさない。
  // 溢れた分は壊れた行になるが、チェックサムで捨てて次の '$' から読み直す。
  Serial1.setRxBufferSize(1024);
  Serial1.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, -1);
  pinMode(GPS_PPS_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(GPS_PPS_PIN), onPpsISR, GPS_PPS_EDGE);
  gpsLastServiceUs = (uint64_t)esp_timer_get_time();
}

// OFF にしたときと ON にしたときに、前回の受信結果を持ち越さない。
static void gpsResetState() {
  gpsSeen = false; gpsValid = false; gpsFixQuality = 0; gpsSats = 0;
  gpsLat = NAN; gpsLon = NAN; gpsAlt = NAN; gpsEpoch = 0;
  gpsLinesOk = 0; gpsLinesBad = 0; gpsSyncCount = 0;
  gpsMarkedPpsCount = 0; gpsPrevPpsCount = 0; gpsPrevPpsUs = 0; gpsPpsPeriodUs = 0;
  gpsForceMark = true; gpsInfoLogged = false; gpsBacklog = false;
  portENTER_CRITICAL(&ppsMux);
  ppsTimeUs = 0; ppsPrevTimeUs = 0; ppsCount = 0;
  gpsAnchored = false; gpsAnchorCount = 0; gpsAnchorEpoch = 0; gpsAnchorBreaks = 0; ppsBreaks = 0;
  portEXIT_CRITICAL(&ppsMux);
}

void stopGps() {
  detachInterrupt(digitalPinToInterrupt(GPS_PPS_PIN));
  Serial1.end();
}

void printGpsEnabled() {
  dualPrintln(gpsEnabled ? "GPS:ON" : "GPS:OFF");
}

// GPS が ON の間に SD / コンソールのログへ入る行の説明。ヘッダと、測定の途中で ON にしたときに出す。
void printGpsHeader() {
  char buf[96];
  snprintf(buf, sizeof(buf), "### GPS: UART1 RX=GPIO%d %lubps, PPS=GPIO%d", GPS_RX_PIN, (unsigned long)GPS_BAUD, GPS_PPS_PIN);
  dualPrintln(buf);
  dualPrintln("### PPS <Time[us] of a GPS 1PPS edge, same clock as Event Time> <UTC unix seconds>");
  dualPrintln("### GPS fix=<q> sats=<n> lat=<deg> lon=<deg> alt=<m>");
}

// イベント時刻 (esp_timer の µs) を、直前の PPS エッジに対する経過時間として表す。
//   utc      : その PPS エッジの UTC (unix 秒)。対応づけ前や GPS なしは 0
//   dtUs     : PPS エッジからイベントまでの経過 (µs)。同じ時計なので Time[us] の差と一致する。無効は -1
//   periodUs : その PPS の間隔 (µs)。水晶の誤差の補正に使う。UTC = utc + dtUs / periodUs [s]
// イベントがごく僅かに新しい PPS より前だった場合 (割り込みとの前後) は、1 つ前のエッジを基準にする。
static void gpsStampFor(uint64_t tEv, uint32_t& utc, int32_t& dtUs, uint32_t& periodUs) {
  utc = 0; dtUs = -1; periodUs = 0;
  if (!gpsEnabled || !gpsAnchored) return;
  uint64_t t1, t0;
  uint32_t c1;
  portENTER_CRITICAL(&ppsMux);
  t1 = ppsTimeUs;
  t0 = ppsPrevTimeUs;
  c1 = ppsCount;
  portEXIT_CRITICAL(&ppsMux);
  if (c1 < 2) return;
  uint64_t ref = t1;
  uint32_t cref = c1;
  if (tEv < t1) { ref = t0; cref = c1 - 1; }
  if (tEv < ref) return;
  const uint64_t dt = tEv - ref;
  const uint64_t period = t1 - t0;
  // PPS が止まっている (dt が大きい) / 間隔が 1 秒から外れている (取りこぼし・ノイズ) ときは無効にする。
  if (dt > 1500000ULL || period < 900000ULL || period > 1100000ULL) return;
  utc = gpsAnchorEpoch + (uint32_t)(int32_t)(cref - gpsAnchorCount);
  dtUs = (int32_t)dt;
  periodUs = (uint32_t)period;
}

// SD にも Serial にも書くが BLE には流さない (BLE の帯域はイベントのために空けておく)。
static void gpsLogLine(const char* str) {
  serPrintln(str);
  writeSdLine(str);
}

// ==========================================
// 版と時刻 (GET_VER / SET_TIME / GET_TIME)
// ==========================================
void printVersion() {
  char buf[64];
  snprintf(buf, sizeof(buf), "VER:FW=%s BOARD=%s BUILD=%s", FW_VERSION, FW_BOARD, FW_BUILD);
  dualPrintln(buf);
}

// GPS が今の時刻を持っていれば、その UTC (unix 秒) を返す。無ければ 0。
// PPS が止まった・間隔が 1 秒から外れたときも 0 (gpsStampFor と同じ判定)。
static uint32_t gpsUtcNow() {
  uint32_t utc = 0, per = 0;
  int32_t dt = -1;
  gpsStampFor((uint64_t)esp_timer_get_time(), utc, dt, per);
  if (utc == 0 || dt < 0) return 0;
  return utc + (uint32_t)(dt / 1000000);
}

// 応答: "TIME:<utc_epoch_s> SRC:GPS|PC|NONE"。GPS が時刻を持っていれば GPS を優先する。
void printTime() {
  char buf[48];
  const uint32_t g = gpsUtcNow();
  if (g != 0) {
    snprintf(buf, sizeof(buf), "TIME:%lu SRC:GPS", (unsigned long)g);
  } else if (pcTimeSet) {
    const uint64_t utcMs = pcTimeAnchorMs + (micros64() - pcTimeAnchorUs) / 1000ULL;
    snprintf(buf, sizeof(buf), "TIME:%lu SRC:PC", (unsigned long)(utcMs / 1000ULL));
  } else {
    snprintf(buf, sizeof(buf), "TIME:0 SRC:NONE");
  }
  dualPrintln(buf);
}

// "### TIME <t_us> <utc_epoch_s> src=PC" を出す (SD・USB・BLE)。t_us は Event Time と同じ時計
// (start_time_us 起点) で、その瞬間の UTC がちょうど utc_epoch_s 秒。GPS の PPS 行と同じ並び。
// 次の秒の境目を選ぶので t_us は今より最大 1 秒先になる (RESET の直後でも負にならない)。
// GPS が時刻を持っているときは PPS 行が同じ役目をするので出さない。
void logPcTime() {
  if (!pcTimeSet || gpsUtcNow() != 0) return;
  const uint64_t now = micros64();
  const uint64_t utcUsNow = pcTimeAnchorMs * 1000ULL + (now - pcTimeAnchorUs);
  const uint64_t nextSec = utcUsNow / 1000000ULL + 1ULL;
  const uint64_t tAt = now + (nextSec * 1000000ULL - utcUsNow);
  char buf[80];
  snprintf(buf, sizeof(buf), "### TIME %llu %lu src=PC",
           (unsigned long long)(tAt - start_time_us), (unsigned long)nextSec);
  dualPrintln(buf);
}

// 年月日時分秒 (UTC) -> unix 秒 (Howard Hinnant の days_from_civil)。
static uint32_t gpsToEpoch(int y, int mo, int d, int h, int mi, int s) {
  y -= (mo <= 2);
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (unsigned)((153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1);
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long days = (long)era * 146097L + (long)doe - 719468L;
  return (uint32_t)(days * 86400L + h * 3600L + mi * 60L + s);
}

static int gpsTwoDigits(const char* s) {
  if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') return -1;
  return (s[0] - '0') * 10 + (s[1] - '0');
}

// "ddmm.mmmm" / "dddmm.mmmm" -> 度。空欄なら NAN。
static double gpsDegrees(const char* v, const char* hemi) {
  if (!v[0]) return NAN;
  const double x = atof(v);
  const double deg = floor(x / 100.0);
  double r = deg + (x - deg * 100.0) / 60.0;
  if (hemi[0] == 'S' || hemi[0] == 'W') r = -r;
  return r;
}

// 文の UTC 秒を、直近の PPS エッジに対応づけて印を出す。
static void gpsSync(uint32_t sentenceEpoch, bool fresh) {
  const uint64_t nowUs = (uint64_t)esp_timer_get_time();
  uint64_t pt;
  uint32_t pc, br;
  portENTER_CRITICAL(&ppsMux);
  pt = ppsTimeUs;
  pc = ppsCount;
  br = ppsBreaks;
  portEXIT_CRITICAL(&ppsMux);

  const uint32_t utc = sentenceEpoch + (uint32_t)GPS_RMC_SEC_OFFSET;
  // 古いバイトを読んでいる最中 (fresh=false) や、PPS が無い / 使用済み / 止まっているときは対応づけない。
  if (!fresh || pc == 0 || pc == gpsMarkedPpsCount) return;
  if (nowUs < pt || nowUs - pt > GPS_ASSOC_MAX_US) return;
  // PPS が続いている間に、この PPS の秒が今の対応づけより前になる文は、次の PPS より後に届いた遅い文。
  if (gpsAnchored && br == gpsAnchorBreaks &&
      (int32_t)(utc - (gpsAnchorEpoch + (pc - gpsAnchorCount))) < 0) return;
  gpsMarkedPpsCount = pc;
  gpsSyncCount++;
  gpsAnchorCount = pc;
  gpsAnchorEpoch = utc;
  gpsAnchorBreaks = br;
  gpsAnchored = true;

  char buf[120];
  if (pt >= start_time_us && (gpsForceMark || (utc % GPS_MARK_INTERVAL_S) == 0)) {
    snprintf(buf, sizeof(buf), "### PPS %llu %lu",
             (unsigned long long)(pt - start_time_us), (unsigned long)utc);
    gpsLogLine(buf);
    gpsForceMark = false;
  }
  if (gpsValid && (!gpsInfoLogged || (utc % GPS_INFO_INTERVAL_S) == 0)) {
    snprintf(buf, sizeof(buf), "### GPS fix=%d sats=%d lat=%.6f lon=%.6f alt=%.1f",
             gpsFixQuality, gpsSats, gpsLat, gpsLon, (double)gpsAlt);
    gpsLogLine(buf);
    gpsInfoLogged = true;
  }
}

// 1 行 ("$....*hh" から改行まで) を検証して RMC / GGA だけ読む。
// talker (GP / GN / GL / BD ...) は見ず、末尾 3 文字の種別で判定する。
static void gpsHandleLine(char* line, bool fresh) {
  char* star = strchr(line, '*');
  if (line[0] != '$' || !star || strlen(star) < 3) { gpsLinesBad++; return; }
  uint8_t cs = 0;
  for (const char* p = line + 1; p < star; p++) cs ^= (uint8_t)*p;
  const char hex[3] = { star[1], star[2], '\0' };
  if (cs != (uint8_t)strtoul(hex, nullptr, 16)) { gpsLinesBad++; return; }
  *star = '\0';
  gpsLinesOk++;
  gpsSeen = true;

  char* f[20];
  int nf = 0;
  f[nf++] = line + 1;
  for (char* p = line + 1; *p && nf < 20; p++) {
    if (*p == ',') { *p = '\0'; f[nf++] = p + 1; }
  }
  if (strlen(f[0]) != 5) return;
  const char* type = f[0] + 2;

  if (strcmp(type, "RMC") == 0 && nf >= 10) {
    gpsValid = (f[2][0] == 'A');
    if (!gpsValid) return;
    gpsLat = gpsDegrees(f[3], f[4]);
    gpsLon = gpsDegrees(f[5], f[6]);
    const char* t = f[1];
    const char* d = f[9];
    if (strlen(t) < 6 || strlen(d) != 6) return;
    const int hh = gpsTwoDigits(t), mi = gpsTwoDigits(t + 2), ss = gpsTwoDigits(t + 4);
    const int dd = gpsTwoDigits(d), mo = gpsTwoDigits(d + 2), yy = gpsTwoDigits(d + 4);
    if (hh < 0 || mi < 0 || ss < 0 || dd < 1 || mo < 1 || mo > 12 || yy < 0) return;
    gpsEpoch = gpsToEpoch(2000 + yy, mo, dd, hh, mi, ss);
  } else if (strcmp(type, "GGA") == 0 && nf >= 10) {
    gpsFixQuality = atoi(f[6]);
    gpsSats = atoi(f[7]);
    gpsAlt = f[9][0] ? (float)atof(f[9]) : NAN;
    // GGA には日付が無いので、直前の RMC にいちばん近い日を選ぶ (0 時をまたいでもよい)。
    const char* t = f[1];
    if (!gpsValid || gpsFixQuality == 0 || gpsEpoch == 0 || strlen(t) < 6) return;
    const int hh = gpsTwoDigits(t), mi = gpsTwoDigits(t + 2), ss = gpsTwoDigits(t + 4);
    if (hh < 0 || mi < 0 || ss < 0) return;
    uint32_t utc = gpsEpoch - (gpsEpoch % 86400UL) + (uint32_t)(hh * 3600 + mi * 60 + ss);
    if ((int32_t)(utc - gpsEpoch) > 43200) utc -= 86400UL;
    if ((int32_t)(gpsEpoch - utc) > 43200) utc += 86400UL;
    gpsSync(utc, fresh);
  }
}

void gpsService() {
  if (!gpsEnabled) return;
  // PPS の間隔 (水晶の誤差の目安)。ループが止まって取りこぼしたときは更新しない。
  const uint32_t pc = ppsCount;
  if (pc != gpsPrevPpsCount) {
    uint64_t pt;
    portENTER_CRITICAL(&ppsMux);
    pt = ppsTimeUs;
    portEXIT_CRITICAL(&ppsMux);
    if (gpsPrevPpsCount != 0 && pc == gpsPrevPpsCount + 1) gpsPpsPeriodUs = (uint32_t)(pt - gpsPrevPpsUs);
    gpsPrevPpsCount = pc;
    gpsPrevPpsUs = pt;
  }

  // 前回から 200ms 以上空いたら、受信バッファの古いバイトを読み切るまでは PPS と対応づけない。
  const uint64_t nowUs = (uint64_t)esp_timer_get_time();
  if (nowUs - gpsLastServiceUs > 200000) gpsBacklog = true;
  gpsLastServiceUs = nowUs;

  // NMEA は 1 行が 82 文字以下。1 回に読む量を絞って、検出ループを遅らせない。
  static char line[100];
  static size_t len = 0;
  static bool overflow = false;
  for (int n = 0; n < 64 && Serial1.available(); n++) {
    const char c = (char)Serial1.read();
    if (c == '$') {
      len = 0;
      overflow = false;
      line[len++] = c;
    } else if (c == '\n' || c == '\r') {
      if (len > 0 && !overflow) {
        line[len] = '\0';
        gpsHandleLine(line, !gpsBacklog);
      }
      len = 0;
      overflow = false;
    } else if (len > 0) {
      if (len < sizeof(line) - 1) line[len++] = c;
      else overflow = true;
    }
  }
  if (!Serial1.available()) gpsBacklog = false;
}

void printGpsStatus() {
  uint64_t pt;
  uint32_t pc;
  portENTER_CRITICAL(&ppsMux);
  pt = ppsTimeUs;
  pc = ppsCount;
  portEXIT_CRITICAL(&ppsMux);
  const long ageMs = pc ? (long)(((uint64_t)esp_timer_get_time() - pt) / 1000ULL) : -1L;
  char buf[200];
  snprintf(buf, sizeof(buf),
           "### GPS status: nmea=%s valid=%d fix=%d sats=%d lat=%.6f lon=%.6f alt=%.1f utc=%lu",
           gpsSeen ? "ok" : "none", gpsValid ? 1 : 0, gpsFixQuality, gpsSats,
           gpsLat, gpsLon, (double)gpsAlt, (unsigned long)gpsEpoch);
  dualPrintln(buf);
  snprintf(buf, sizeof(buf),
           "### GPS status: pps_count=%lu pps_age_ms=%ld pps_period_us=%lu sync=%lu lines_ok=%lu lines_bad=%lu",
           (unsigned long)pc, ageMs, (unsigned long)gpsPpsPeriodUs, (unsigned long)gpsSyncCount,
           (unsigned long)gpsLinesOk, (unsigned long)gpsLinesBad);
  dualPrintln(buf);
}

// ==========================================
// Setup
// ==========================================
void setup() {
  analogReadResolution(ADC_BITS);
  analogWriteResolution(PWM_THRESH, PWM_BITS);
  analogWriteFrequency(PWM_THRESH, PWM_FREQ_HZ);

#if SERIAL_IS_HWCDC
  Serial.setTxBufferSize(2048);
#endif
  Serial.begin(9600);
  // USB CDC の既定 TX タイムアウトは 250ms。ポートを開いたままダッシュボードを
  // 閉じると Serial.print() が 1 回あたり最大 250ms ブロックし、
  // 検出器が壊れたように見える巨大なデッドタイムになる。0 にして非ブロッキングにする。
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);
#endif
  unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 1500)) { delay(10); }

  delay(200);
  serPrintln("\r\nBooting v2...");

  pinMode(TRIGGER_IN, INPUT);
  pinMode(TRIG_RESET, OUTPUT);
  digitalWrite(TRIG_RESET, LOW);
  pinMode(COIN_OUT_PIN, OUTPUT);
  digitalWrite(COIN_OUT_PIN, LOW);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(VIB_PIN, OUTPUT);
  digitalWrite(VIB_PIN, LOW);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  for (int i = 0; i < 3; i++) {
    pinMode(DIG_IN_PINS[i], INPUT);
  }

  loadThresholds();
  // ボタンで再起動したときは、保存してあるしきい値をそのまま使う。起動時の自動調整は信号が入ると
  // 高い値になって保存値を上書きするので、ボタンを押すたびに走らせない。
  const bool buttonReboot = esp_reset_reason() == ESP_RST_SW && buttonRebootMark == BUTTON_REBOOT_MAGIC;
  buttonRebootMark = 0;
  // 計数エンジンを起こす（この時点では engPaused = true。計数は setup() の最後で始める）。
  engTimerInit();
  if (xTaskCreatePinnedToCore(ana3Task, "ana3", 3072, nullptr, 10, &ana3TaskH, 1) != pdPASS) ana3TaskH = nullptr;
  if (!engTimer) dualPrintln("### ERROR: event timer failed to start.");
  engDmaStart();
  if (buttonReboot) {
    serPrintln("### Restarted by the RESET button (threshold kept)");
  } else if (!thrAuto) {
    serPrintln("### Using the saved threshold (set by SET_THRESH). AUTO_THRESH turns boot calibration back on.");
  } else {
    serPrintln("### Auto-calibrating threshold on boot...");
    calibrateThreshold(100, autoMargin);
    saveThresholds();
  }
  applyThresholdPwm();

  initBLE();
  if (sdEnabled) initSdLogging();   // SET_SD:OFF は再起動しても守る（ON に戻せば applySdEnable() が始める）
  if (gpsEnabled) initGps();
  Wire.begin(11, 12);

  if (OLED == 1) {
    if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
      oledReady = true;
      display.setRotation(2);  // 実機の取り付け向きに合わせる（旧 1 は 90 度回っていた）
      OpeningScreen();
      waitMs(2000);
      display.setTextSize(1);
    } else {
      serPrintln("OLED Error: display.begin failed.");
    }
  }

  if (bme.begin(0x76, &Wire) || bme.begin(0x77, &Wire)) {
    bmeReady = true;
    serPrintln("BME280: OK");
    updateBme();
  } else {
    bmeReady = false;
    serPrintln("BME280: not found");
  }

  applyTriggerMode();
  attachDigIsr(extEnabled);
  printBootHeader();

  waitMs(900);
  start_time_us = micros64();
  total_deadtime_us = 0ULL;
  engPauseT = (int64_t)start_time_us;
  engResume();

  // ここから先、I2C（OLED と BME280）を使うのは画面タスクだけ。一度閉じてタスク側で開き直すと、
  // I2C の割り込みもタスクのコアに付き、検出ループの邪魔をしない。
  publishScreen();
  Wire.end();
  if (xTaskCreatePinnedToCore(screenTask, "screen", 8192, nullptr, 1, nullptr, SCREEN_TASK_CORE) != pdPASS) {
    serPrintln("Screen task: failed to start");
  }
}

// ==========================================
// Main loop
// ==========================================
void loop() {
  unsigned long now = millis();
  // micros() の 32 ビットの桁上がり（約 71.6 分ごと）を取りこぼさないよう、毎周呼ぶ。
  // イベントも OLED 更新も無い状態（オシロ中で OLED OFF など）が続いても時刻が巻き戻らない。
  micros64();
  gpsService();

  if (ledOffMs && now >= ledOffMs) {
    digitalWrite(LED_PIN, LOW);
    ledOffMs = 0;
  }

  if (vibOffMs && (long)(now - vibOffMs) >= 0) {
    digitalWrite(VIB_PIN, LOW);
    vibOffMs = 0;
  }

  processSerialCommand();
  processBleCommands();

  // オシロの安全装置: 無操作が続いたら OFF に戻して計数を再開する。
  if (SCOPE_IDLE_TIMEOUT_MS > 0 && scopeOn && (millis() - lastCommandMs) >= SCOPE_IDLE_TIMEOUT_MS) {
    dualPrintln("### SCOPE: no command for 60 s, turning the scope OFF to resume counting.");
    scopeSetOn(false);
  }

  // 切断から 500 ms 置いて広告を再開する。以前は delay(500) で待っていたが、その間は
  // 検出ループが止まるのにデッドタイムに入っていなかった。待たずに時刻だけ覚えておく。
  static unsigned long bleAdvRestartAtMs = 0;
  if (!bleDeviceConnected && bleOldDeviceConnected) {
    bleAdvRestartAtMs = now + 500;
    if (bleAdvRestartAtMs == 0) bleAdvRestartAtMs = 1;  // 0 は「予定なし」の印
    bleOldDeviceConnected = false;
  }
  if (bleAdvRestartAtMs && (long)(now - bleAdvRestartAtMs) >= 0) {
    bleAdvRestartAtMs = 0;
    if (!bleDeviceConnected) BLEDevice::startAdvertising();
  }
  if (bleDeviceConnected && !bleOldDeviceConnected) {
    bleOldDeviceConnected = true;
  }

  if (scopeOn && scopeLegacy) scopeService();   // 外部入力のオシロ（計数は止まっている）
  else if (scopeOn && scopeFree) scopeFreeService();
  eventService();
  engGuardService();
  sdService();
  txService();

  static unsigned long lastPublishMs = 0;
  if (now - lastPublishMs >= SCREEN_PUBLISH_MS) {
    lastPublishMs = now;
    pollButton();
    publishScreen();
  }
}

// ==========================================
// Oscilloscope mode (DMA 専用・計数停止)
// ==========================================
// 状態変数の宣言はグローバル変数の節にある（loop() より前で使うため）。
// ここは実装のみ。

// --- 出力行の組み立て ---
// 161 点 x "4095," で約 800 バイト（4 チャンネル同時なら約 3.3 kB）。snprintf を点ごとに呼ぶと ms かかるので手書きで詰める。
static char   scopeLine[3600];
static size_t scopeLineLen = 0;

static inline void slChar(char c) {
  if (scopeLineLen < sizeof(scopeLine) - 1) scopeLine[scopeLineLen++] = c;
}
static void slStr(const char* s) { while (*s) slChar(*s++); }
static void slUInt(uint32_t v) {
  char t[12];
  int n = 0;
  do { t[n++] = (char)('0' + (v % 10)); v /= 10; } while (v);
  while (n) slChar(t[--n]);
}
static void slFlush() {
  if (!serTx.push(scopeLine, scopeLineLen, "\n", 1)) statTxDrop++;
  if (bleDeviceConnected && !bleTx.push(scopeLine, scopeLineLen, "\n", 1)) statBleDrop++;
  scopeLineLen = 0;
}

// 計数しながら出す波形の点数。A0 の間隔が 24 us（EXT ON）でも、窓の長さは 12 us のときと同じ約 1.9 ms にする。
int scopePostNow() { return extEnabled ? SCOPE_POST / 2 : SCOPE_POST; }

static void scopeEmitRing(uint32_t gTrig) {
  const uint32_t post = (uint32_t)scopePostNow();
  uint32_t npre = extEnabled ? SCOPE_PRE / 2 : SCOPE_PRE;
  if (gTrig < npre) npre = gTrig;
  const uint32_t g0 = gTrig - npre, ntot = npre + 1 + post;
  if (engA0N - g0 > ENG_RING - 64) return;          // もう上書きされた
  if ((int32_t)(engA0N - (g0 + ntot)) < 0) return;  // まだ来ていない
  scopeLineLen = 0;
  slStr("WF,");  slUInt(scopeEmitted);
  slChar(',');   slUInt((uint32_t)(millis() - scopeEnterMs));
  slStr(",U,");  slUInt(npre);
  slChar(',');   slUInt(ntot);
  slChar(',');   slUInt((uint32_t)engA0Us * 1000U);
  for (uint32_t i = 0; i < ntot; i++) { slChar(','); slUInt(engRing[(g0 + i) & ENG_RING_MASK]); }
  slFlush();
  scopeEmitted++;
}

// 連続撮影（SET_SCOPE_TRIG:FREE）: いちばん新しい窓を一定の間隔で出す。計数は続く。
void scopeFreeService() {
  const unsigned long now = millis();
  if (now - scopeLastEmitMs < 1000UL / (scopeRate ? scopeRate : 1)) return;
  const uint32_t need = (uint32_t)scopePostNow() + 1;
  if (engA0N < need) return;
  scopeLastEmitMs = now;
  scopeEmitRing(engA0N - need);
}

void scopeFail(const char* what, esp_err_t err) {
  char buf[128];
  snprintf(buf, sizeof(buf), "### ERROR: %s failed: %s (0x%x)",
           what, esp_err_to_name(err), (unsigned)err);
  dualPrintln(buf);
}

static bool IRAM_ATTR scopeOvfCb(adc_continuous_handle_t h,
                                 const adc_continuous_evt_data_t* edata,
                                 void* user_data) {
  (void)h; (void)edata; (void)user_data;
  scopeOvfFlag = true;
  return false;
}

// ピークホールドの放電。計数エンジン と同じ叩き方。
void scopeHoldReset() {
  digitalWrite(TRIG_RESET, HIGH);
  delayMicroseconds(TRIG_RESET_PULSE_US);
  digitalWrite(TRIG_RESET, LOW);
}

bool scopeAdcStart() {
  if (scopeAdc) return true;

  // 選んだチャンネルを昇順に並べてスロットにする。
  scopeSlots = 0;
  for (int c = 0; c < 4; c++) {
    if (scopeChMask & (1 << c)) scopeSlotCh[scopeSlots++] = (uint8_t)c;
  }
  if (scopeSlots == 0) { scopeChMask = 0x01; scopeSlotCh[0] = 0; scopeSlots = 1; }
  const bool useAdc1 = (scopeChMask & 0x07) != 0;
  const bool useAdc2 = (scopeChMask & 0x08) != 0;
  scopeMixed = useAdc1 && useAdc2;

  // --- ADC の所有権を oneshot から取り上げる ---
  // analogRead() が初回に作る oneshot ユニットは ADC1 を握りっぱなしにするので、
  // 剥がさないと adc_continuous_new_handle が必ず失敗する。
  // adcDetachBus は「ADC1 上の ADC_ONESHOT なピンが残り1本」になって初めて
  // ユニットを削除するため、ADC1 のピンを全部剥がす必要がある。
  // V2 では A0(GPIO1) に加えて A1(GPIO2)/A2(GPIO3) も ADC1（外部検出器入力）。
  // A6(GPIO13) は ADC2。外部 3 を撮るときは ADC2 側の oneshot ユニットも剥がす。
  if (useAdc1) {
    perimanClearPinBus(ANA_IN_PINS[0]);
    perimanClearPinBus(ANA_IN_PINS[1]);
    perimanClearPinBus(SELF_SIG_IN);
  }
  if (useAdc2) {
    perimanClearPinBus(ANA_IN_PINS[2]);
  }

  adc_continuous_handle_cfg_t hcfg = {};
  hcfg.max_store_buf_size = 16384;
  hcfg.conv_frame_size    = SCOPE_READ_BYTES;
  hcfg.flags.flush_pool   = 0;
  esp_err_t err = adc_continuous_new_handle(&hcfg, &scopeAdc);
  if (err != ESP_OK) { scopeFail("adc_continuous_new_handle", err); scopeAdc = nullptr; return false; }

  adc_digi_pattern_config_t pat[SCOPE_MAX_SLOTS] = {};
  for (int s = 0; s < scopeSlots; s++) {
    const int ch = scopeSlotCh[s];
    pat[s].atten     = ADC_ATTEN_DB_12;  // 旧 ADC_ATTEN_DB_11
    pat[s].channel   = (uint8_t)SCOPE_CH_ADC_CHANNEL[ch];
    pat[s].unit      = (uint8_t)SCOPE_CH_ADC_UNIT[ch];
    pat[s].bit_width = ADC_BITS;
  }

  adc_continuous_config_t ccfg = {};
  ccfg.pattern_num    = (uint32_t)scopeSlots;
  ccfg.adc_pattern    = pat;
  ccfg.sample_freq_hz = SCOPE_FS_HZ;
  ccfg.conv_mode      = scopeMixed ? ADC_CONV_BOTH_UNIT
                                   : (useAdc1 ? ADC_CONV_SINGLE_UNIT_1 : ADC_CONV_SINGLE_UNIT_2);
  ccfg.format         = ADC_DIGI_OUTPUT_FORMAT_TYPE2;  // S3 は type2（data 12bit）
  err = adc_continuous_config(scopeAdc, &ccfg);
  if (err != ESP_OK) {
    scopeFail("adc_continuous_config", err);
    adc_continuous_deinit(scopeAdc); scopeAdc = nullptr; return false;
  }

  adc_continuous_evt_cbs_t cbs = {};
  cbs.on_pool_ovf = scopeOvfCb;
  adc_continuous_register_event_callbacks(scopeAdc, &cbs, nullptr);

  err = adc_continuous_start(scopeAdc);
  if (err != ESP_OK) {
    scopeFail("adc_continuous_start", err);
    adc_continuous_deinit(scopeAdc); scopeAdc = nullptr; return false;
  }

  for (int s = 0; s < SCOPE_MAX_SLOTS; s++) { scopeCnt[s] = 0; scopeArmedS[s] = false; }
  scopeSync = false;
  scopePendValid = false;
  scopeOvfFlag = false;
  return true;
}

// 起こせなかったとき、ADC1 と ADC2 を混ぜているのが原因かもしれないので、外部 3 を外してもう一度試す。
bool scopeAdcStartOrDrop() {
  if (scopeAdcStart()) return true;
  if ((scopeChMask & 0x08) && (scopeChMask & 0x07)) {
    dualPrintln("### SCOPE: ADC1 and ADC2 cannot be sampled together here; dropping Ext 3.");
    scopeChMask &= 0x07;
    return scopeAdcStart();
  }
  return false;
}

void scopeAdcStop() {
  if (!scopeAdc) return;
  // stop で ADC1 のロックが解放され、deinit でユニットが解放される。
  // この後の analogRead は __analogRead が oneshot を作り直してくれる。
  adc_continuous_stop(scopeAdc);
  adc_continuous_deinit(scopeAdc);
  scopeAdc = nullptr;
}

// 全スロットがそろっている点数（これ未満の番号の組は、すべてのチャンネルにある）。
uint64_t scopeMinCnt() {
  uint64_t m = scopeCnt[0];
  for (int s = 1; s < scopeSlots; s++) if (scopeCnt[s] < m) m = scopeCnt[s];
  return m;
}

// 1 チャンネルの点の間隔 [ns]。複数のチャンネルを撮るときは、同期してからの経過時間と点数から実測する
// （ESP32-S3 の DMA がチャンネル数で割った間隔になるかを、実機で確かめるまでは仮定に頼らない）。
// 実測できるまでの 0.5 秒間は、公称値（12 us × スロット数）を使う。
uint32_t scopePeriodNs() {
  const uint32_t nominal = (uint32_t)((1000000000ULL * (uint64_t)scopeSlots + SCOPE_FS_HZ / 2) / SCOPE_FS_HZ);
  if (scopeSlots <= 1 || !scopeSync) return nominal;
  const uint64_t el = micros64() - scopeSyncUs;
  const uint64_t fr = scopeMinCnt();
  if (el < 500000ULL || fr < 1000ULL) return nominal;
  return (uint32_t)((el * 1000ULL) / fr);
}

// 1 本の窓を出す。1 チャンネルなら従来どおり
//   WF,<n>,<ms>,U,<npre>,<ntot>,<period_ns>,<v...>
// 複数チャンネルなら
//   WF,<n>,<ms>,M,<npre>,<ntot>,<period_ns>,<mask>,<trig_ch>,<ch の若い順に v... を ntot 点ずつ>
// mask は選んだチャンネルのビット（bit0 = 自分、bit1〜3 = 外部 1〜3）、trig_ch はトリガーを引いたチャンネル（連続撮影は 9）。
void scopeEmit(uint64_t gTrig, int trigSlot) {
  int npre = SCOPE_PRE;
  if (gTrig < (uint64_t)npre) npre = (int)gTrig;
  const uint64_t gFirst = gTrig - (uint64_t)npre;
  const int ntot = npre + 1 + SCOPE_POST;
  if (scopeMinCnt() - gFirst > SCOPE_RING) return;

  const uint32_t periodNs = scopePeriodNs();

  scopeLineLen = 0;
  slStr("WF,");  slUInt(scopeEmitted);
  slChar(',');   slUInt((uint32_t)(millis() - scopeEnterMs));
  slStr(scopeSlots == 1 ? ",U," : ",M,");  slUInt((uint32_t)npre);
  slChar(',');   slUInt((uint32_t)ntot);
  slChar(',');   slUInt(periodNs);
  if (scopeSlots > 1) {
    slChar(',');   slUInt((uint32_t)scopeChMask);
    slChar(',');   slUInt(trigSlot >= 0 ? (uint32_t)scopeSlotCh[trigSlot] : 9U);
  }
  for (int s = 0; s < scopeSlots; s++) {
    for (int i = 0; i < ntot; i++) {
      slChar(',');
      slUInt(scopeRing[s][(size_t)(gFirst + (uint64_t)i) & SCOPE_RING_MASK]);
    }
  }
  slFlush();
  scopeEmitted++;
}

// この点がどのスロット（チャンネル）か（-1: 撮っていないチャンネル）。ADC1 と ADC2 を混ぜているときは、
// チャンネル番号が重なる（A2 = ADC1_CH2 と A6 = ADC2_CH2）ので、ユニットのビットも見る。
static int scopeSlotOf(const adc_digi_output_data_t* p) {
  for (int s = 0; s < scopeSlots; s++) {
    const int ch = scopeSlotCh[s];
    if (p->type2.channel != (uint32_t)SCOPE_CH_ADC_CHANNEL[ch]) continue;
    if (scopeMixed && p->type2.unit != (SCOPE_CH_ADC_UNIT[ch] == ADC_UNIT_1 ? 0U : 1U)) continue;
    return s;
  }
  return -1;
}

void scopeService() {
  if (!scopeAdc) return;

  if (scopeOvfFlag) {
    scopeOvfFlag = false;
    scopeOvfCount++;
    scopePendValid = false;
    for (int s = 0; s < SCOPE_MAX_SLOTS; s++) scopeArmedS[s] = false;
    if (scopeSlots > 1) {
      // 取りこぼしでバイトが欠けると、チャンネルどうしの組がずれるかもしれない。最初から位置合わせし直す。
      scopeSync = false;
      for (int s = 0; s < SCOPE_MAX_SLOTS; s++) scopeCnt[s] = 0;
    }
  }

  for (int iter = 0; iter < 8; iter++) {
    uint32_t outLen = 0;
    esp_err_t err = adc_continuous_read(scopeAdc, scopeReadBuf, SCOPE_READ_BYTES, &outLen, 0);
    if (err != ESP_OK || outLen == 0) break;

    for (uint32_t off = 0; off + SOC_ADC_DIGI_RESULT_BYTES <= outLen;
         off += SOC_ADC_DIGI_RESULT_BYTES) {
      adc_digi_output_data_t* p = (adc_digi_output_data_t*)&scopeReadBuf[off];

      const int slot = scopeSlotOf(p);
      if (slot < 0) continue;
      if (!scopeSync) {
        // 先頭のスロットから数え始める（組がそろう）。ただし、すぐ後ろに 2 番目のスロットの点が来る
        // 先頭スロットの点だけを組の始まりとみなす。4ch 基板（同じ ESP32-S3、同じ adc_continuous）では、
        // 開始のたびに DMA の先頭に先頭スロットの点が 1 つ余分に入り（"0 0 1 2 3 0 1 ..."）、最初の
        // 先頭スロットの点で数え始めると、先頭スロットだけが 1 周ぶん遅れて並んだ（2026-12-19 に TEST
        // パルスで確認）。v2 の実機で同じことが起きるかは未確認。余分な点がなければ、この規則でも結果は同じ。
        // ADC1 と ADC2 を混ぜるとき（scopeMixed）は DMA の並び順を確かめていないので、この規則を使わず
        // 従来どおり最初の先頭スロットの点で数え始める（並びが違うと、いつまでも同期しなくなるため）。
        if (slot != 0) continue;
        if (scopeSlots > 1 && !scopeMixed) {
          int nextSlot = -1;
          for (uint32_t o2 = off + SOC_ADC_DIGI_RESULT_BYTES; o2 + SOC_ADC_DIGI_RESULT_BYTES <= outLen;
               o2 += SOC_ADC_DIGI_RESULT_BYTES) {
            nextSlot = scopeSlotOf((adc_digi_output_data_t*)&scopeReadBuf[o2]);
            if (nextSlot >= 0) break;
          }
          if (nextSlot != 1) continue;   // バッファの最後の点なら次の読み出しで判断する
        }
        scopeSync = true;
        scopeSyncUs = micros64();
      }

      const uint16_t v = (uint16_t)p->type2.data;
      const uint64_t g = scopeCnt[slot];
      scopeRing[slot][g & SCOPE_RING_MASK] = v;
      scopeCnt[slot] = g + 1;

      if (scopeFree) continue;   // 連続撮影はトリガーを使わない
      if (scopePendValid) continue;
      const int ch = scopeSlotCh[slot];
      if (!scopeArmedS[slot]) {
        if ((int)v <= scopeRearmLevel(ch)) scopeArmedS[slot] = true;
        continue;
      }
      if ((int)v <= scopeTrigLevel(ch)) continue;
      // どれかのチャンネルがトリガー水準を超えた。全チャンネルを同じ時刻の窓で撮る。
      // 取り終えたあと、全チャンネルが再アーム水準以下に戻るまで待つ（同じパルスで二重に撮らない）。
      for (int s = 0; s < SCOPE_MAX_SLOTS; s++) scopeArmedS[s] = false;
      scopePendTrigG = g;
      scopePendSlot = slot;
      scopePendValid = true;
    }
  }

  if (scopeFree) {
    // 連続撮影: いちばん新しい窓（SCOPE_PRE + 1 + SCOPE_POST 点）を一定間隔で出す。
    // A0 はピークホールドなので、出すたびに放電しないと、最後の波高が張り付いたままになる。
    const unsigned long now = millis();
    const unsigned long minMs = (scopeRate > 0) ? (1000UL / scopeRate) : 0UL;
    const uint64_t have = scopeSync ? scopeMinCnt() : 0ULL;
    if (have >= (uint64_t)(SCOPE_PRE + 1 + SCOPE_POST) &&
        (minMs == 0 || (now - scopeLastEmitMs) >= minMs)) {
      scopeEmit(have - 1 - (uint64_t)SCOPE_POST, -1);
      scopeLastEmitMs = now;
      scopeHoldResetOwn();
    }
    return;
  }

  if (scopePendValid && scopeMinCnt() >= scopePendTrigG + (uint64_t)SCOPE_POST + 1) {
    const unsigned long now = millis();
    const unsigned long minMs = (scopeRate > 0) ? (1000UL / scopeRate) : 0UL;
    if (minMs == 0 || (now - scopeLastEmitMs) >= minMs) {
      scopeEmit(scopePendTrigG, scopePendSlot);
      scopeLastEmitMs = now;
    }
    scopePendValid = false;
    // 窓を取り終えたら必ず放電する。しないとホールドが張り付いて次が来ない。
    // （外部チャンネルのホールドは相手の検出器が自分で放電する。こちらからは触らない。）
    scopeHoldResetOwn();
  }
}

void printScope()     { dualPrintln(scopeOn ? "SCOPE:ON" : "SCOPE:OFF"); }
void printScopeRate() {
  char buf[32];
  snprintf(buf, sizeof(buf), "SCOPE_RATE:%lu", (unsigned long)scopeRate);
  dualPrintln(buf);
}

// チャンネル ch(0..3) のトリガー水準。自分は SIGNAL_THRESHOLD（コンパレータと同じ値）、外部は scopeExtThr[ch - 1]。
int scopeTrigLevel(int ch) {
  return ch == 0 ? SIGNAL_THRESHOLD : scopeExtThr[ch - 1];
}

// 再アームの水準 = トリガー水準 − オフセット（0 未満にはしない）。
int scopeRearmLevel(int ch) {
  const int lvl = scopeTrigLevel(ch) - scopeRearmOffset;
  return lvl < 0 ? 0 : lvl;
}

// 自分のピークホールドだけ放電する（外部チャンネルだけを見ているときは TRIG_RESET を叩かない）。
void scopeHoldResetOwn() {
  if (scopeChMask & 0x01) scopeHoldReset();
}

void printScopeRearm() {
  char buf[32];
  snprintf(buf, sizeof(buf), "SCOPE_REARM:%d", scopeRearmOffset);
  dualPrintln(buf);
}
void printScopeTrig() { dualPrintln(scopeFree ? "SCOPE_TRIG:FREE" : "SCOPE_TRIG:NORMAL"); }
// SCOPE_CH:0,1,2（選んでいるチャンネルを昇順に。1 つなら SCOPE_CH:2 のように従来と同じ形）
void printScopeCh() {
  char buf[24];
  int n = snprintf(buf, sizeof(buf), "SCOPE_CH:");
  bool first = true;
  for (int c = 0; c < 4; c++) {
    if (!(scopeChMask & (1 << c))) continue;
    if (!first) buf[n++] = ',';
    buf[n++] = (char)('0' + c);
    first = false;
  }
  buf[n] = '\0';
  dualPrintln(buf);
}
// SCOPE_THR:<外部 1>,<外部 2>,<外部 3>
void printScopeThr() {
  char buf[40];
  snprintf(buf, sizeof(buf), "SCOPE_THR:%d,%d,%d", scopeExtThr[0], scopeExtThr[1], scopeExtThr[2]);
  dualPrintln(buf);
}

// 撮るチャンネル（ビットマスク）を切り替える。オシロ中なら DMA を止めて、新しい組み合わせで起こし直す。
// 起こせなかったら元の組み合わせに戻し、それも駄目ならオシロを閉じて計数に戻る。
// ADC1 と ADC2 を混ぜた組み合わせが受け付けられないときは、外部 3 を外して撮る（そのときは外れたことが
// SCOPE_CH: の応答に出る）。
bool scopeSetCh(int mask) {
  mask &= 0x0F;
  if (mask == 0) return false;
  if (mask == (int)scopeChMask) return true;
  if (!scopeOn) { scopeChMask = (uint8_t)mask; return true; }
  if (!scopeLegacy || mask == 0x01) {   // 計数しながらのオシロと専用モードを行き来する
    scopeLeave();
    scopeChMask = (uint8_t)mask;
    return scopeEnter();
  }
  const uint8_t prev = scopeChMask;
  scopeAdcStop();
  scopeChMask = (uint8_t)mask;
  if (!scopeAdcStartOrDrop()) {
    dualPrintln("### SCOPE: could not start the DMA on that input, going back.");
    scopeChMask = prev;
    if (!scopeAdcStart()) {
      scopeSetOn(false);
    }
    return false;
  }
  scopeLastEmitMs = 0;
  return true;
}

// オシロを始める / 終える（画面への知らせは出さない）。
bool scopeEnter() {
  scopeLegacy = scopeChMask != 0x01;
  if (scopeLegacy) {
    engPause();
    engDmaStop();
    if (!scopeAdcStartOrDrop()) {
      engDmaStart();
      engResume();
      scopeLegacy = false;
      scopeOn = false;
      return false;
    }
    scopeHoldReset();  // ラッチしていた値を捨ててから始める
  } else {
    engScopeNextT = 0;
    engScopeOn = true;
  }
  scopeOn = true;
  scopeEnterMs = millis();
  scopeEmitted = 0;
  scopeOvfCount = 0;
  scopeLastEmitMs = 0;
  return true;
}

void scopeLeave() {
  engScopeOn = false;
  if (scopeLegacy) {
    scopeAdcStop();
    engDmaStart();
    engResume();       // 止めていた時間はここでデッドタイムに入る
    scopeLegacy = false;
  }
  scopeOn = false;
}

bool scopeSetOn(bool on) {
  if (on == scopeOn) return true;

  if (on) {
    if (!scopeEnter()) {
      dualPrintln("### SCOPE: failed to start DMA, staying in counting mode.");
      return false;
    }
    dualPrintln(scopeLegacy ? "### SCOPE: ON - counting is PAUSED while the scope shows external inputs."
                            : "### SCOPE: ON - counting continues.");
    if (scopeChMask & 0x01) {
      dualPrintln("###        A0 is the PEAK-HOLD output, not the raw amplifier pulse.");
    }
    if (scopeChMask & 0x0E) {
      dualPrintln("###        EXTERNAL inputs (ANA_IN) show the other detector's PEAK-HOLD output;");
      dualPrintln("###        that detector resets its own hold, so the trace is cut where it does.");
    }
    if (scopeSlots > 1) {
      char multi[96];
      snprintf(multi, sizeof(multi), "###        %d inputs at once: one point per input every about %lu us.",
               scopeSlots, (unsigned long)(scopePeriodNs() / 1000UL));
      dualPrintln(multi);
    }
    {
      // 波形が出ないときの手がかり: どの水準で取っているかを毎回ログに残す
      char info[160];
      if (scopeFree) {
        snprintf(info, sizeof(info), "###        FREE-RUN: no trigger, one window every %lu ms.",
                 (unsigned long)(scopeRate > 0 ? 1000UL / scopeRate : 0UL));
      } else {
        // 選んだ入力ごとのトリガー水準。どれかが超えたら、全入力を同じ時刻の窓で撮る。
        int n = snprintf(info, sizeof(info), "###        trigger above");
        if (!scopeLegacy) n += snprintf(info + n, sizeof(info) - n, " own=%d (the counted events)", SIGNAL_THRESHOLD);
        for (int s = 0; s < scopeSlots && n < (int)sizeof(info) - 24; s++) {
          const int ch = scopeSlotCh[s];
          static const char* const nm[4] = { "own", "ext1", "ext2", "ext3" };
          n += snprintf(info + n, sizeof(info) - n, " %s=%d", nm[ch], scopeTrigLevel(ch));
        }
        if (scopeLegacy) snprintf(info + n, sizeof(info) - n, ", re-arm at or below level - %d.", scopeRearmOffset);
      }
      dualPrintln(info);
    }
    if (bleDeviceConnected) {
      dualPrintln("### WARN: scope over BLE is slow (one waveform = several notifications).");
    }
    printScope();
    return true;
  }

  const bool was = scopeLegacy;
  scopeLeave();
  dualPrintln(was ? "### SCOPE: OFF - counting resumed." : "### SCOPE: OFF");
  printScope();
  return true;
}

// ==========================================
// Trigger event handling
// ==========================================
// 計数エンジンが仕上げた 1 件を出力する（loop()）。ここに時間がかかっても計数は止まらない。
void outputEvent(const EngEv& ev) {
  if (ev.t0 < (int64_t)start_time_us) return;     // RESET より前
  if (ev.gTrig == ENG_G_NONE) return;             // 連続変換が止まっていて波高が無い（その時間はデッドタイムに入る）
  adc = ev.adc;
  if (triggerMode == TRIGGER_MODE_DUAL && adc < SIGNAL_THRESHOLD) return;   // 使った時間はデッドタイムに入っている

  int dig[3] = {0, 0, 0};
  int ana[3] = {0, 0, 0};
  int32_t dt[3];
  bool hasDt[3] = {false, false, false};
  if (extEnabled) {
    for (int i = 0; i < 3; i++) {
      hasDt[i] = digNearest(i, ev.t0, &dt[i]);
      dig[i] = ((ev.dig >> i) & 1) || (hasDt[i] && abs(dt[i]) <= COIN_EDGE_WIN_US) ? 1 : 0;
    }
    ana[0] = ev.ana[0];
    ana[1] = ev.ana[1];
    ana[2] = ana3Val[ev.seq & 511];
  }

  // 宇宙線イベント毎に、波高(ADC=エネルギー)に応じた音程で短くビープ。
  // 音の高さ ∝ log(エネルギー) の対数マッピング:
  //   x = (ln adc - ln thr) / (ln ADC_MAX - ln thr)   … 0(しきい値)〜1(最大)
  //   f = fmin * (fmax/fmin)^x                          … 幾何補間
  // これで「エネルギーが r 倍 = 常に同じ音程差」になり、線形マップのように
  // 大多数の低エネ事象が最低音域へ潰れることがない。
  // 正規化した対数エネルギー x はブザー(音程)と振動モーター(時間)で共用する。
  // logf() はイベント経路上にいるので二度計算しない。
  int thr = (SIGNAL_THRESHOLD > 1) ? SIGNAL_THRESHOLD : 1;
  float x = 0.0f;                                     // 0=しきい値, 1=ADC最大
  if (adc > thr && ADC_MAX > thr) {
    x = (logf((float)adc) - logf((float)thr)) /
        (logf((float)ADC_MAX) - logf((float)thr));
    if (x < 0.0f) x = 0.0f; else if (x > 1.0f) x = 1.0f;
  }

  unsigned int beepFreq = beepFreqMinHz;              // 退避値(しきい値時)
  if (beepFreqMaxHz > beepFreqMinHz) {
    beepFreq = (unsigned int)(beepFreqMinHz *
               expf(x * logf((float)beepFreqMaxHz / (float)beepFreqMinHz)) + 0.5f);
  }
  if (buzzerEnabled) {
    tone(BUZZER_PIN, beepFreq, beepMs);
  }

  // 振動モーター: 同じ x を振動「時間」へ幾何補間する。ON にするだけで
  // 停止は loop() に任せるノンブロッキング方式(LED 点滅と同型)なので、
  // ブザーと同様に測定デッドタイムを増やさない。
  if (vibEnabled) {
    unsigned int vibDur = vibMinMs;
    if (vibMaxMs > vibMinMs) {
      vibDur = (unsigned int)(vibMinMs *
               expf(x * logf((float)vibMaxMs / (float)vibMinMs)) + 0.5f);
    }
    digitalWrite(VIB_PIN, HIGH);
    // 連発時は先に入っている停止予定を「縮めない」。短い事象が直前の
    // 長い振動を途中で切ってしまうのを防ぐ。
    unsigned long vibOff = millis() + vibDur;
    if (!vibOffMs || (long)(vibOff - vibOffMs) > 0) vibOffMs = vibOff;
  }

  count++;

  // 顔画面へ何が来たかを知らせる（ビットを立てるだけなので、検出は待たない）。
  uint32_t faceBits = adc >= faceCosmicAdc ? face::EV_COSMIC : face::EV_GAMMA;
  if (dig[0] || dig[1] || dig[2]) faceBits |= face::EV_COIN;
  if (count % face::PARTY_EVERY == 0) faceBits |= face::EV_PARTY;
  __atomic_fetch_or(&faceEvents, faceBits, __ATOMIC_RELAXED);

  if (ledEnabled) {
    digitalWrite(LED_PIN, HIGH);
    ledOffMs = millis() + LED_BLINK_MS;
  }

  const uint64_t tEv = (uint64_t)ev.t0;
  uint32_t ppsUtc, ppsPeriodUs;
  int32_t  ppsDtUs;
  gpsStampFor(tEv, ppsUtc, ppsDtUs, ppsPeriodUs);
  const bool hasPos = gpsEnabled && gpsValid;

  char eventBuf[256];
  snprintf(eventBuf, sizeof(eventBuf),
           "%lu %llu %d %llu %.1f %.1f %.1f %d %d %d %d %d %d %lu %ld %lu %.5f %.5f",
           count,
           (unsigned long long)(tEv > start_time_us ? tEv - start_time_us : 0ULL), adc,
           (unsigned long long)ev.deadBefore,
           temperatureC, humidityPct, pressureHPa,
           dig[0], dig[1], dig[2], ana[0], ana[1], ana[2],
           (unsigned long)ppsUtc, (long)ppsDtUs, (unsigned long)ppsPeriodUs,
           hasPos ? gpsLat : (double)NAN, hasPos ? gpsLon : (double)NAN);
  dualPrintln(eventBuf);

  // 同時計測の時刻の差。イベント行の列は増やさず（古いコンソールが読めなくなるため）、別の行で残す。
  if (hasDt[0] || hasDt[1] || hasDt[2]) {
    char d[3][12];
    for (int i = 0; i < 3; i++) {
      if (hasDt[i]) snprintf(d[i], sizeof(d[i]), "%ld", (long)dt[i]);
      else          strcpy(d[i], "nan");
    }
    snprintf(eventBuf, sizeof(eventBuf), "### DT %lu %s %s %s", count, d[0], d[1], d[2]);
    dualPrintln(eventBuf);
  }
  if (ev.scope && scopeOn) scopeEmitRing(ev.gTrig);
}

void eventService() {
  for (int n = 0; n < 16 && engQTail != engQHead; n++) {
    const uint32_t depth = engQHead - engQTail;
    if (depth > engQMax) engQMax = depth;
    const EngEv ev = engQ[engQTail % ENG_EVQ];
    if (extEnabled && esp_timer_get_time() - ev.t0 < (int64_t)EVENT_WAIT_US) break;   // 遅れて来る相手の立ち上がりを待つ
    engQTail = engQTail + 1;
    outputEvent(ev);
  }
  if (engFullT && engQHead - engQTail < ENG_EVQ / 2) {   // 列に空きができた。断っていた間は数えていない
    portENTER_CRITICAL(&engMux);
    engDead(engFullT, esp_timer_get_time());
    engFullT = 0;
    portEXIT_CRITICAL(&engMux);
  }
}

// ==========================================
// 画面タスク (core 0)
// ==========================================
// OLED の全面転送は 400 kHz の I2C で約 24 ms かかる。以前は loop() の中で描いていて、その間は
// 検出が止まっていた。今は core 0 のタスクが描くので、画面を書き換えても検出ループは止まらない。
// loop() は測定の値を 20 ms ごとに screenSnap へ写し、タスクはその写しだけを読む。
// タスクから dualPrint・micros64()・total_deadtime_us を使ってはいけない（loop() 専用）。
static portMUX_TYPE screenMux = portMUX_INITIALIZER_UNLOCKED;
static ScreenSnap screenSnap = {};

void publishScreen() {
  portENTER_CRITICAL(&engMux);
  const uint64_t dead = total_deadtime_us;
  portEXIT_CRITICAL(&engMux);
  const ScreenSnap s = { count, start_time_us, dead, SIGNAL_THRESHOLD, pwmDuty,
                         oledEnabled, faceEnabled };
  portENTER_CRITICAL(&screenMux);
  screenSnap = s;
  portEXIT_CRITICAL(&screenMux);
}

static ScreenSnap readScreenSnap() {
  portENTER_CRITICAL(&screenMux);
  const ScreenSnap s = screenSnap;
  portEXIT_CRITICAL(&screenMux);
  return s;
}

// ボタン: 20 ms 間隔で 2 回続けて同じ値なら確定する。押して「離した」ときに再起動する
// （押したままの再起動を避ける。GPIO0 は起動モードを決めるピンでもある）。
void pollButton() {
  static bool prevRaw = digitalRead(BUTTON_PIN);
  static bool stable = prevRaw;
  static bool pressed = false;   // このプログラムが動いている間に押されたか
  const bool raw = digitalRead(BUTTON_PIN);
  if (raw == prevRaw && raw != stable) {
    stable = raw;
    if (stable == LOW) {
      pressed = true;
    } else if (pressed) {
      dualPrintln("### RESET button: restarting");
      sdFlushBuf();
      txDrain(300);
      waitMs(100);
      buttonRebootMark = BUTTON_REBOOT_MAGIC;
      ESP.restart();
    }
  }
  prevRaw = raw;
}

// データ画面
static void drawDataScreen(const ScreenSnap& s) {
  const uint64_t elapsed_us = (uint64_t)esp_timer_get_time() - s.startUs;
  const uint64_t total_time_us = elapsed_us > s.deadUs ? elapsed_us - s.deadUs : 0ULL;

  float count_average = 0.0f;
  float count_std = 0.0f;
  if (s.count > 0 && total_time_us >= 1000ULL) {
    float total_time_s = (float)(total_time_us / 1000ULL) / 1000.0f;
    count_average = s.count / total_time_s;
    count_std = sqrt((float)s.count) / total_time_s;
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println(F("Accel Kitchen v2"));

  display.print(F("Cnt:"));
  display.print(s.count);
  display.print(F(" T:"));

  uint32_t hours = (uint32_t)(elapsed_us / 3600000000ULL);
  int minutes = (int)((elapsed_us / 60000000ULL) % 60ULL);
  int seconds = (int)((elapsed_us / 1000000ULL) % 60ULL);

  char time_str[16];
  snprintf(time_str, sizeof(time_str), "%lu:%02d:%02d",
           (unsigned long)hours, minutes, seconds);
  display.println(time_str);

  display.print(F("Rate: "));
  display.print(count_average, 2);
  display.print(F("+/-"));
  display.println(count_std, 2);

  display.print(F("Thr:"));
  display.print(s.threshold);
  display.print(F(" Duty:"));
  display.println(s.duty);

  if (!isnan(temperatureC)) {
    display.print(F("T:"));
    display.print(temperatureC, 1);
    display.print(F("C "));
    display.print(humidityPct, 0);
    display.println(F("%"));
    display.print(pressureHPa, 1);
    display.print(F("hPa"));
  }
  display.display();
}

void screenTask(void*) {
  Wire.begin(11, 12);

  enum Screen : uint8_t { SCREEN_NONE, SCREEN_BLANK, SCREEN_DATA, SCREEN_FACE };
  Screen shown = SCREEN_NONE;
  face::Mood mood;
  mood.reset(millis(), readScreenSnap().count);
  uint32_t lastBmeMs = millis();
  uint32_t lastDataMs = 0;
  uint32_t lastFaceMs = 0;
  face::Kind drawnKind = face::NORMAL;
  unsigned long drawnCount = 0;
  uint32_t drawnSec = 0;

  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(SCREEN_TASK_PERIOD_MS));
    const uint32_t now = millis();
    if (bmeReady && now - lastBmeMs >= TEMP_READ_INTERVAL_MS) {
      lastBmeMs = now;
      updateBme();
    }

    const ScreenSnap s = readScreenSnap();
    const uint32_t events = __atomic_exchange_n(&faceEvents, 0u, __ATOMIC_RELAXED);
    face::Kind kind = mood.update(now, s.count, events, esp_random());
    if (!oledReady) continue;

    const Screen want = !s.oled ? SCREEN_BLANK : (s.face ? SCREEN_FACE : SCREEN_DATA);
    const bool switched = want != shown;
    shown = want;

#if SCREEN_STRESS_TEST
    if (want != SCREEN_BLANK) {
      static uint32_t frame = 0;
      display.clearDisplay();
      face::draw(display, (++frame & 1) ? face::COSMIC : face::NORMAL, s.count, frame);
      display.display();
      continue;
    }
#endif

    if (want == SCREEN_BLANK) {
      if (switched) {
        display.clearDisplay();
        display.display();
      }
    } else if (want == SCREEN_DATA) {
      if (switched || now - lastDataMs >= DISPLAY_INTERVAL_MS) {
        lastDataMs = now;
        drawDataScreen(s);
      }
    } else {
      const uint32_t sec = (uint32_t)(((uint64_t)esp_timer_get_time() - s.startUs) / 1000000ULL);
      const bool numbersChanged = s.count != drawnCount || sec != drawnSec;
      if (switched || kind != drawnKind || (numbersChanged && now - lastFaceMs >= FACE_MIN_REDRAW_MS)) {
        lastFaceMs = now;
        drawnKind = kind;
        drawnCount = s.count;
        drawnSec = sec;
        display.clearDisplay();
        face::draw(display, kind, s.count, sec);
        display.display();
      }
    }
  }
}

// ==========================================
// Opening screen
// ==========================================
void OpeningScreen() {
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(8, 0);
  display.clearDisplay();
  display.println(F("Accel Kitchen v2"));
  display.print(F("Signal threshold: "));
  display.println(SIGNAL_THRESHOLD);
  display.print(F("PWM Duty: "));
  display.println(pwmDuty);
  display.print(F("BLE: "));
  display.println(bleName);
  display.display();
  display.clearDisplay();
}
