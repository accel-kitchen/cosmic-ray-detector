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

  ==== LED リング版 (このファイルは COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.ino のコピーにリングを足したもの) ====
    本体ファーム (COSMICRAY_DETECTOR_ESP32-S3-Nano-v2, FW 2.0.0 / BUILD 2026-11-20b) に合わせて 2026-11-24 に作り直した。
    違いは「リング」の部分だけ。本体を更新したら、本体をもう一度コピーしてリングの部分を載せ直す。
    WS2812 16 連リングを J4-4 (GPIO21 / D10) に 330Ω 経由で繋ぐ。リングの 5V-GND 間、リングのすぐ近くに 100µF 以上の電解コンデンサ。
      J4-1 GND, J4-2 5V, J4-4 → 330Ω → DIN (J4-3/5/6 は繋がない)
    宇宙線 1 個ごとに、リング全体が波高の色 (青→赤, 対数) でふわっと立ち上がり、ふわーっと消える。
    待機中は暗い白点が周回する。オシロ中はリングを消して書き出しも止める (ADC のノイズ源にしないため)。
    - GPIO21 は GPS の受信ピンと同じ。リングと GPS は同時に使えない。
        SET_RING:ON / SET_RING:OFF / GET_RING (→ RING:ON / RING:OFF)
        切り替えは保存して再起動で反映する (GPIO21 を出力と UART 入力に動的に切り替えないため)。
        GPS が ON の間は SET_RING:ON を断る。リングが ON の間は SET_GPS:ON を断る。
        既定は ON (GPS は既定 OFF なので衝突しない)。リング未接続でも害は無い。
        GPS を配線した基板には書かないこと (GPS が OFF で保存されていると、起動直後から GPIO21 を出力にする)。
    - リングの書き出し (20 ms ごとに約 0.5 ms) の扱い:
        ANALOG (起動時の既定) では書き出し中は数えられないので、その時間をデッドタイムに足す。
        DIGITAL / DUAL では書き出し中のエッジも割り込みで数えるので、足さない。
    - 版の名乗りは BUILD の後ろに "-ring" を付ける (保存ファイルの先頭に残る)。BOARD は v2 のまま (コンソールが v2 として扱う)。
    - ライブラリに Adafruit NeoPixel が増える。
    - 2026-11-29: リングの設定 (明るさ・光り方・色の割り当て・待機表示・大きな信号の 2 回光り) を、コマンドで変えられる。
        コマンドと応答は RING-PROTOCOL.md。設定は保存され、すぐ反映される (再起動は要らない)。
        待機の点は、これまで書いた値 (5) が NeoPixel の明るさ 48 で 0 に切り捨てられて見えなかったので、
        全体の明るさをかけたあとの値で決めるようにした。

  Library requirements:
    1. Adafruit SSD1306
    2. Adafruit GFX Library
    3. Adafruit BME280 Library  (+ Adafruit Unified Sensor)
    4. Adafruit NeoPixel (LED リング)
    5. ESP32 Arduino Core (BLE, Preferences)
*/

#include <Arduino.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_GFX.h>
#include <Adafruit_BME280.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>
#include <math.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include "esp_adc/adc_continuous.h"  // オシロスコープモードの DMA 連続サンプリング
#include "esp_err.h"
#include "esp_timer.h"               // GPS の PPS エッジを割り込み内で 64 ビット µs で刻む
#include "esp32-hal-periman.h"       // ADC1 の所有権を oneshot から DMA へ渡すため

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
// リング版は BUILD の日付に "-ring" を付ける。コンソールは日付だけではない BUILD には更新を勧めない
// (書き込みページの bin は本体ファームで、書くとリングが消える)。
static constexpr const char* FW_BUILD   = "2026-12-23-ring";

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
// PPS から RMC 受信までがこの時間を超えたら対応づけない (次の PPS と取り違えて 1 秒ずれるのを防ぐ)。
static constexpr uint64_t GPS_ASSOC_MAX_US = 800000;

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


// センサ読み出し間隔 (ms) とトリガーリセットパルス幅 (us)
static constexpr unsigned long TEMP_READ_INTERVAL_MS = 2000;
static constexpr unsigned int TRIG_RESET_PULSE_US = 20;
static constexpr unsigned int ADC_SAMPLE_DELAY_US = 5;
// 注意: この 5us は「トリガから ADC を読むまで」ではない。
// handleTriggerEvent() は extEnabled(既定 true) のとき先に
// COIN_SYNC_DELAY_US(50us) + digitalRead x3 を通るので、
// 実際のサンプル点はトリガから約 55〜60us 後になる。
// ピークホールドの整定・ドループに対して妥当かは未測定。
// 測定用: v2/COSMICRAY_WAVEFORM_ESP32-S3-Nano-v2
// COIN_OUT パルス幅 (us, 非ブロッキング / micros() で管理)
static constexpr unsigned int COIN_OUT_PULSE_US = 100;
// 自ボードが COIN_OUT HIGH を出してから DIG_IN を読むまでの同期待ち時間 (us)
// 相手ボードが自身の ISR を処理して COIN_OUT HIGH を立てるまでのマージン。
static constexpr unsigned int COIN_SYNC_DELAY_US = 50;
// ブザートーン (Hz) と鳴動時間 (ms)
// ブザー: 宇宙線イベント毎に波高(ADC=エネルギー)で音程を変える ("ピっ")
// 音の高さ ∝ log(エネルギー) の対数マッピング（後述 handleTriggerEvent 内）。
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
unsigned long lastDisplayMs = 0;

float temperatureC = NAN;
float humidityPct = NAN;
float pressureHPa = NAN;
int adc = 0;
int pwmDuty = 0;
TriggerMode triggerMode = TRIGGER_MODE_ANALOG_ONLY;
bool analogArmed = true;
bool sdEnabled   = true;
bool extEnabled  = true;
bool oledEnabled = true;
bool ledEnabled  = true;   // 検出表示 LED（D3）。SET_LED:OFF で光らせない。保存する
bool buzzerEnabled = false;   // 初期値は OFF（音は鳴らさない）。SET_BUZZER:ON で鳴らす。保存した値があればそちらを使う
bool vibEnabled = true;
bool gpsHeaderPending = false;
uint8_t ringBright  = 48;   // 全体の明るさ 4-120 (SET_RING_BR)
uint8_t ringStyle   = 0;    // 光り方 0 soft / 1 twinkle / 2 ripple (SET_RING_STYLE)
uint8_t ringPalette = 0;    // 色の割り当て 0 虹 / 1 色覚に優しい (SET_RING_PAL)
uint8_t ringIdle    = 1;    // 待機表示 0 消灯 / 1 周回する点 / 2 呼吸 (SET_RING_IDLE)
bool    ringRare    = true; // 大きな信号は 2 回光る (SET_RING_RARE)
bool ringEnabled = true;   // LED リング (GPIO21)。GPS と排他。切り替えは保存して再起動で反映 (SET_RING)
bool gpsEnabled = false;   // GPS モジュール (UART1 + 1PPS)。既定は OFF、Console のスイッチ / SET_GPS:ON で有効にする
unsigned long lastTempReadMs = 0;
unsigned long ledOffMs = 0;
unsigned long vibOffMs = 0;
unsigned long coinOffUs = 0;

// ==========================================
//   オシロスコープモード（DMA 専用・計数停止）の状態
// ==========================================
// 「測定を止めて信号そのものを見る」ための独立モード。計数経路とは排他。
//
// なぜ計数を止めるのか:
//   ESP32-S3 の ADC1 は oneshot(analogRead) と continuous(DMA) のどちらか一方しか
//   持てない（adc_oneshot_new_unit のエラーに ESP_ERR_NOT_FOUND "already in use" がある）。
//   A0 を 12us 間隔で見るには DMA が要るが、そうすると analogRead が使えず
//   handleTriggerEvent() が動かせない。「見ている間は測っていない」と割り切ることで、
//   計数経路にもコインシデンスにも一切手を入れずに済む。
//
// 滞在時間はデッドタイムに計上するので、オシロを見たあとも計数率は正しいままになる。
//
// V2 固有の注意: A0 はアンプの生出力ではなく【ピークホールドの出力】。
// ホールドはラッチするので、窓を切り出したら必ず TRIG_RESET を叩いて放電すること。
// 叩かないと 2 発目以降が永久に来ない。
bool     scopeOn   = false;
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
uint64_t      scopeEnterUs    = 0;
unsigned long scopeLastEmitMs = 0;

// ISR フラグ
volatile bool triggerFlag = false;
volatile uint64_t trigEdgeUs = 0;   // onTriggerISR が最初のエッジで取った esp_timer の µs (DIGITAL / DUAL)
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
// リセットパルスの分は含めない。ANALOG_ONLY はループで拾うので、OLED / SD / BLE で
// ループが止まった分の遅れは残る。
static portMUX_TYPE ppsMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint64_t ppsTimeUs = 0;   // 直近の PPS エッジ (esp_timer の µs)
static volatile uint64_t ppsPrevTimeUs = 0; // その 1 つ前のエッジ (イベントより後に PPS が来た場合と、PPS 間隔の算出に使う)
static volatile uint32_t ppsCount  = 0;   // PPS エッジの総数

static bool     gpsSeen = false;          // チェックサムの合う NMEA を 1 行でも受けた
static bool     gpsValid = false;         // 直近の RMC のステータスが A (有効)
static int      gpsFixQuality = 0;
static int      gpsSats = 0;
static double   gpsLat = NAN, gpsLon = NAN;
static float    gpsAlt = NAN;
static bool     gpsAnchored = false;      // PPS の通し番号と UTC 秒を結びつけられた
static uint32_t gpsAnchorCount = 0;       // 結びつけに使った PPS の通し番号
static uint32_t gpsAnchorEpoch = 0;       // その PPS の UTC (unix 秒)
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
void dualPrint(const char* str);
void dualPrintln(const char* str);
void bleSend(const char* data, size_t len);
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
void printLedStatus();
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
void applyOledEnable();
void calibrateThreshold(int samples, int sigOffset);
void applyThresholdPwm();
void applyTriggerMode();
uint32_t measureCompRate(uint32_t windowMs);
int autoPwm(uint32_t targetRate);
void printPwm();
void updateBme();
void updateDisplay();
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
void handleTriggerEvent(bool fromDigitalTrigger, uint64_t tEdgeUs);
int scaleAdcValue(int value, int fromBits, int toBits);
bool scopeSetOn(bool on);
void scopeService();
void scopeHoldReset();
bool scopeAdcStart();
void scopeAdcStop();
void printScope();
void printScopeRate();
uint64_t micros64();

// ==========================================
//   LED リング (WS2812 x16, GPIO21 / J4-4)
// ==========================================
// 明るさ・光り方・色の割り当て・待機表示・大きな信号の 2 回光りは、コンソールから変えられる (RING-PROTOCOL.md)。
// 設定は ringBright / ringStyle / ringPalette / ringIdle / ringRare (宣言は上の ringEnabled の隣)。
static constexpr int      RING_PIN   = 21;   // D10 / GPIO21。GPS_RX_PIN と同じピン (排他)
static constexpr int      RING_COUNT = 16;
// 全体の明るさ (NeoPixel の setBrightness) の範囲。16 個を一斉に白で光らせると 60 mA × 16 × (明るさ/255):
//   48 で約 180 mA、120 で約 450 mA。USB 2.0 の 500 mA に基板の分が乗らないよう、上限は 120。
// 上げるほど電流変化の電源ノイズが SiPM アンプに乗りやすい。
static constexpr uint8_t  RING_BR_MIN     = 4;
static constexpr uint8_t  RING_BR_MAX     = 120;
static constexpr uint8_t  RING_BR_DEFAULT = 48;

// 光り方 (STYLE)。立ち上がり attackS 秒 (smoothstep) で最大へ、その後は指数減衰 (時定数 tauS)。
// 明るさは level^2 で描くので、消える (level が RING_LEVEL_CUTOFF を割る) までは約 2.1 × tauS。
// stepS > 0 は「さざ波」: ランダムな 1 点から両回りに、隣へ stepS 秒ずつ遅れて立ち上がる (見た目の演出で、方向の情報ではない)。
struct RingStyle { float attackS; float tauS; float stepS; };
static const RingStyle RING_STYLES[3] = {
  {0.16f, 0.9f, 0.0f},     // 0 soft    : ふわっと明るくなり、約 1.9 秒で消える
  {0.04f, 1.1f, 0.0f},     // 1 twinkle : ぱっと光って、約 2.3 秒の余韻
  {0.06f, 1.0f, 0.014f},   // 2 ripple  : 1 点から広がる (最大 8 つ隣まで約 0.11 秒)
};
// 大きな信号 (波高 x がこれ以上) は、RING_RARE_GAP_MS 後にもう一度光る (ringRare が ON のとき)
static constexpr float         RING_RARE_X      = 0.8f;
static constexpr unsigned long RING_RARE_GAP_MS = 350;
static constexpr uint32_t RING_FRAME_MS   = 20;     // アニメーション更新間隔
// これ以下の level は消す (brightness を絞ると 8bit の段差が見えるので、目立つ前に切る)
static constexpr float    RING_LEVEL_CUTOFF = 0.12f;
// 待機表示の明るさは、全体の明るさをかけたあとの値 (0-255) で決める。
// (NeoPixel は書いた値に (明るさ+1)/256 をかけて切り捨てるので、5 や 10 のような小さな値は、
//  既定の明るさ 48 では 0 になって見えない。元の値を逆算して、明るさを変えても同じ暗さで出す)
static constexpr uint8_t  RING_IDLE_DOT         = 3;      // 周回する点
static constexpr uint8_t  RING_IDLE_BREATHE_MAX = 6;      // 呼吸の一番明るいところ
static constexpr float    RING_BREATHE_PERIOD_S = 6.0f;

Adafruit_NeoPixel ringPix(RING_COUNT, RING_PIN, NEO_GRB + NEO_KHZ800);
float    ringLevel[RING_COUNT];     // 明るさ。立ち上がりで 1 へ、その後指数的に減衰
float    ringLevel0[RING_COUNT];    // 立ち上がり開始時の明るさ (連発のとき、今の明るさから上げ直す)
float    ringAttackT[RING_COUNT];   // 立ち上がりの経過秒 (負なら、さざ波の順番待ち)。attackS に達したら減衰へ
float    ringMix[RING_COUNT];       // 色の混ざり具合 0..1 (立ち上がりと一緒に進む)
uint32_t ringCol0[RING_COUNT];      // 立ち上がり前の色 (0xRRGGBB, 明るさ最大のとき)
uint32_t ringCol1[RING_COUNT];      // 新しい色
bool     ringAnimActive = false;
bool     ringWasScope = false;
int      ringLastIdleKey = -2;      // 待機表示の「前に書いた状態」。変わったときだけ書く
unsigned long ringLastFrameMs = 0;
bool     ringRarePending = false;   // 2 回目の光の予約
unsigned long ringRareAt = 0;
float    ringRareX = 0.0f;

void printRingStatus() {
  dualPrintln(ringEnabled ? "RING:ON" : "RING:OFF");
  char buf[64];
  snprintf(buf, sizeof(buf), "RINGCFG: BR:%u STYLE:%u PAL:%u IDLE:%u RARE:%u",
           (unsigned)ringBright, (unsigned)ringStyle, (unsigned)ringPalette, (unsigned)ringIdle, ringRare ? 1u : 0u);
  dualPrintln(buf);
}

static uint32_t ringLerp(uint32_t a, uint32_t b, float t) {
  if (t <= 0.0f) return a;
  if (t >= 1.0f) return b;
  uint32_t out = 0;
  for (int sh = 16; sh >= 0; sh -= 8) {
    const float ca = (float)((a >> sh) & 0xFF), cb = (float)((b >> sh) & 0xFF);
    out |= (uint32_t)(ca + (cb - ca) * t + 0.5f) << sh;
  }
  return out;
}

// 波高 x (0=しきい値 … 1=ADC 最大) → 色 (明るさ最大のとき)。
//   PAL 0: 虹。色相 = (1-x) × 240° (x = 0 が青 43690、x = 1 が赤 0)
//   PAL 1: 色覚に優しい。青 (30,70,255) → 白 (255,255,255) → 橙 (255,110,0) を RGB で直線補間 (明るさも変わる)
static uint32_t ringColorFromX(float x) {
  if (x < 0.0f) x = 0.0f;
  if (x > 1.0f) x = 1.0f;
  if (ringPalette == 1) {
    const uint32_t A = 0x1E46FF, B = 0xFFFFFF, C = 0xFF6E00;
    return (x < 0.5f) ? ringLerp(A, B, x * 2.0f) : ringLerp(B, C, (x - 0.5f) * 2.0f);
  }
  return ringPix.ColorHSV((uint16_t)((1.0f - x) * 43690.0f), 255, 255);
}

// 全体の明るさをかけたあとに target (0-255) になるような、書き込む元の値
static uint8_t ringRawForTarget(uint8_t target) {
  if (target == 0) return 0;
  const uint16_t raw = ((uint16_t)target * 256u) / ((uint16_t)ringBright + 1u) + 1u;
  return raw > 255 ? 255 : (uint8_t)raw;
}

// 状態を空にする。待機表示から始まる。
void ringResume() {
  for (int i = 0; i < RING_COUNT; i++) {
    ringLevel[i] = 0.0f; ringLevel0[i] = 0.0f; ringAttackT[i] = 1e9f; ringMix[i] = 1.0f;
    ringCol0[i] = 0; ringCol1[i] = 0;
  }
  ringRarePending = false;
  ringAnimActive = true;
  ringLastIdleKey = -2;
  ringLastFrameMs = 0;
}

// 明るさを変えたあと、次のコマで全部書き直す
static void ringApplyBrightness() {
  ringPix.setBrightness(ringBright);
  ringAnimActive = true;
  ringLastIdleKey = -2;
  ringLastFrameMs = 0;
}

void ringBegin() {
  if (!ringEnabled) return;
  ringPix.begin();
  ringPix.setBrightness(ringBright);
  ringResume();
  for (int i = 0; i < RING_COUNT; i++) ringPix.setPixelColor(i, ringPix.Color(0, 0, 40));   // 起動表示 (青)
  ringPix.show();
}

// 較正が終わった合図 (緑)。測定の時計を始める前に呼ぶ。
void ringReadyFlash() {
  if (!ringEnabled) return;
  for (int i = 0; i < RING_COUNT; i++) ringPix.setPixelColor(i, ringPix.Color(0, 60, 0));
  ringPix.show();
}

// リングを書き出す。LED の電流変化はアンプ側へノイズとして乗りうるので、終わったらピークホールドを
// 放電して捨てる (イベント待ちの DIGITAL では残す)。オシロ中は呼ばない (滞在時間全体が計上されるため)。
static void ringShow() {
  const uint64_t t0 = micros64();
  ringPix.show();
  if (!triggerFlag) scopeHoldReset();
  // ANALOG: 書き出し中は ADC を読めず、終わったらホールドも捨てるので、その間は数えていない → デッドタイム。
  // DIGITAL / DUAL: コンパレータの割り込みは書き出し中のエッジも拾い、そのイベントは数える (ホールドも残す)。
  //   数えている時間を引くと計数率が高く出るので、足さない。(NeoPixel 1.15 の書き出しは RMT で、割り込みを止めない)
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) total_deadtime_us += micros64() - t0;
}

// 1 回光らせる。状態を立てるだけで書き出さない (書き出しは ringTick())。
static void ringTrigger(float x) {
  const RingStyle& st = RING_STYLES[ringStyle];
  const uint32_t col = ringColorFromX(x);
  const int origin = (st.stepS > 0.0f) ? (int)(esp_random() % RING_COUNT) : 0;
  for (int i = 0; i < RING_COUNT; i++) {
    int d = i - origin; if (d < 0) d = -d;
    if (d > RING_COUNT / 2) d = RING_COUNT - d;
    // 光っている途中なら、今の色から新しい色へ混ぜる。ほぼ消えているなら、混ぜずに新しい色から始める。
    const uint32_t cur = ringLerp(ringCol0[i], ringCol1[i], ringMix[i]);
    ringCol0[i]    = (ringLevel[i] > 0.3f) ? cur : col;
    ringCol1[i]    = col;
    ringMix[i]     = 0.0f;
    ringLevel0[i]  = ringLevel[i];
    ringAttackT[i] = -(float)d * st.stepS;
  }
  ringAnimActive = true;
  ringLastFrameMs = 0;   // すぐ描く
}

// イベント 1 個。x は波高 (0..1, 対数)。大きな信号は、少しあとにもう一度光る。
void ringHit(float x) {
  ringTrigger(x);
  if (ringRare && x >= RING_RARE_X) {
    ringRarePending = true;
    ringRareAt = millis() + RING_RARE_GAP_MS;
    ringRareX = x;
  }
}

static void ringRender(int idleKey) {
  for (int i = 0; i < RING_COUNT; i++) {
    if (ringLevel[i] > 0.0f) {
      // 明るさは 2 乗で知覚に合わせる。gamma32 は暗い側を早く切って余韻が消えるので使わない。
      const float v = ringLevel[i] * ringLevel[i];
      const uint32_t c = ringLerp(ringCol0[i], ringCol1[i], ringMix[i]);
      ringPix.setPixelColor(i, (uint8_t)(((c >> 16) & 0xFF) * v + 0.5f),
                               (uint8_t)(((c >> 8) & 0xFF) * v + 0.5f),
                               (uint8_t)((c & 0xFF) * v + 0.5f));
    } else if (ringIdle == 1 && idleKey == i) {
      const uint8_t r = ringRawForTarget(RING_IDLE_DOT);
      ringPix.setPixelColor(i, r, r, r);
    } else if (ringIdle == 2 && idleKey > 0) {
      const uint8_t r = ringRawForTarget((uint8_t)idleKey);
      ringPix.setPixelColor(i, r, r, r);
    } else {
      ringPix.setPixelColor(i, 0);
    }
  }
  ringShow();
}

// アニメーションを 1 コマ進める。変化がないコマは書き出さない (ノイズと不感時間を減らす)。
static void ringService(unsigned long now) {
  if (ringRarePending && (int32_t)(now - ringRareAt) >= 0) {
    ringRarePending = false;
    ringTrigger(ringRareX);
  }
  if (ringLastFrameMs != 0 && now - ringLastFrameMs < RING_FRAME_MS) return;
  const float dt = (ringLastFrameMs == 0) ? (RING_FRAME_MS / 1000.0f) : (now - ringLastFrameMs) / 1000.0f;
  ringLastFrameMs = now ? now : 1;

  const RingStyle& st = RING_STYLES[ringStyle];
  bool any = false;
  const float k = expf(-dt / st.tauS);
  for (int i = 0; i < RING_COUNT; i++) {
    if (ringAttackT[i] < st.attackS) {
      // 立ち上がり: smoothstep (最初と最後が緩やか) で level0 → 1。負の間は順番待ち (さざ波)
      ringAttackT[i] += dt;
      float t = ringAttackT[i] / st.attackS;
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;
      const float s = t * t * (3.0f - 2.0f * t);
      ringLevel[i] = ringLevel0[i] + (1.0f - ringLevel0[i]) * s;
      ringMix[i] = s;
      any = true;
    } else if (ringLevel[i] > 0.0f) {
      ringLevel[i] *= k;
      if (ringLevel[i] > RING_LEVEL_CUTOFF) any = true; else ringLevel[i] = 0.0f;
    }
  }

  // 待機表示の「今の状態」。変わったときだけ書く (呼吸は明るさの整数が変わるときだけ)。
  int idleKey = -1;
  if (!any) {
    if (ringIdle == 1) {
      idleKey = (int)((now / 250UL) % RING_COUNT);
    } else if (ringIdle == 2) {
      const float ph = fmodf((now / 1000.0f) / RING_BREATHE_PERIOD_S, 1.0f);
      const float v = 0.5f * (1.0f - cosf(6.2831853f * ph));
      idleKey = (int)(v * RING_IDLE_BREATHE_MAX + 0.5f);
    }
  }
  if (any || ringAnimActive || idleKey != ringLastIdleKey) {
    ringRender(idleKey);
    ringLastIdleKey = idleKey;
    ringAnimActive = any;
  }
}

// loop() から毎周呼ぶ。オシロ中は消灯して何も書かない (ADC DMA にノイズを乗せない)。
void ringTick(unsigned long now) {
  if (!ringEnabled) return;
  if (scopeOn) {
    if (!ringWasScope) {
      ringWasScope = true;
      ringRarePending = false;
      ringPix.clear();
      ringPix.show();       // 滞在時間はオシロが丸ごと計上するので、ここでは足さない
      scopeHoldReset();
    }
    return;
  }
  if (ringWasScope) {
    ringWasScope = false;
    ringResume();
  }
  ringService(now);
}

// 整数の引数 (空・文字つき・範囲外は false)
static bool ringParseInt(const char* s, long lo, long hi, long& out) {
  if (!*s) return false;
  char* e = nullptr;
  const long v = strtol(s, &e, 10);
  if (*e || v < lo || v > hi) return false;
  out = v;
  return true;
}

// リング設定のコマンド。処理したら true (RING-PROTOCOL.md)。SET_RING:ON|OFF と GET_RING は別の場所。
bool ringHandleCmd(const char* cmd) {
  long v = 0;
  if (strncmp(cmd, "SET_RING_BR:", 12) == 0) {
    if (!ringParseInt(cmd + 12, RING_BR_MIN, RING_BR_MAX, v)) { dualPrintln("### RING: bad value (BR 4-120)"); return true; }
    ringBright = (uint8_t)v;
    if (ringEnabled) ringApplyBrightness();
  } else if (strncmp(cmd, "SET_RING_STYLE:", 15) == 0) {
    if (!ringParseInt(cmd + 15, 0, 2, v)) { dualPrintln("### RING: bad value (STYLE 0-2)"); return true; }
    ringStyle = (uint8_t)v;
  } else if (strncmp(cmd, "SET_RING_PAL:", 13) == 0) {
    if (!ringParseInt(cmd + 13, 0, 1, v)) { dualPrintln("### RING: bad value (PAL 0-1)"); return true; }
    ringPalette = (uint8_t)v;
  } else if (strncmp(cmd, "SET_RING_IDLE:", 14) == 0) {
    if (!ringParseInt(cmd + 14, 0, 2, v)) { dualPrintln("### RING: bad value (IDLE 0-2)"); return true; }
    ringIdle = (uint8_t)v;
    ringAnimActive = true; ringLastIdleKey = -2; ringLastFrameMs = 0;
  } else if (strncmp(cmd, "SET_RING_RARE:", 14) == 0) {
    if (!ringParseInt(cmd + 14, 0, 1, v)) { dualPrintln("### RING: bad value (RARE 0-1)"); return true; }
    ringRare = (v != 0);
    if (!ringRare) ringRarePending = false;
  } else if (strncmp(cmd, "RING_PREVIEW:", 13) == 0) {
    if (!ringParseInt(cmd + 13, 0, 100, v)) { dualPrintln("### RING: bad value (PREVIEW 0-100)"); return true; }
    if (!ringEnabled)   { dualPrintln("### RING: preview skipped (ring off)"); return true; }
    if (scopeOn)        { dualPrintln("### RING: preview skipped (scope on)"); return true; }
    ringHit((float)v / 100.0f);   // 計数・保存・統計には入らない (handleTriggerEvent を通らない)
    char buf[40];
    snprintf(buf, sizeof(buf), "### RING: preview x=%.2f", (double)v / 100.0);
    dualPrintln(buf);
    return true;
  } else if (strcmp(cmd, "RING_TEST") == 0) {
    // 配線テスト: 1 個ずつ赤 → 緑 → 青、最後に全部を暗い白。約 5 秒止まる (runCommand がデッドタイムに数える)。
    if (!ringEnabled)   { dualPrintln("### RING: test skipped (ring off)"); return true; }
    if (scopeOn)        { dualPrintln("### RING: test skipped (scope on)"); return true; }
    ringRarePending = false;
    static const uint8_t RGB[3][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
    for (int c = 0; c < 3; c++) {
      for (int i = 0; i < RING_COUNT; i++) {
        ringPix.clear();
        ringPix.setPixelColor(i, ringRawForTarget(RGB[c][0] ? 40 : 0), ringRawForTarget(RGB[c][1] ? 40 : 0), ringRawForTarget(RGB[c][2] ? 40 : 0));
        ringPix.show();
        delay(100);
      }
    }
    for (int i = 0; i < RING_COUNT; i++) { const uint8_t r = ringRawForTarget(8); ringPix.setPixelColor(i, r, r, r); }
    ringPix.show();
    delay(800);
    ringResume();   // 待機表示に戻す
    dualPrintln("### RING: wiring test done");
    return true;
  } else {
    return false;
  }
  saveThresholds();
  printRingStatus();
  return true;
}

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
//   BLE送信ヘルパー
// ==========================================
void bleSend(const char* data, size_t len) {
  if (!bleDeviceConnected || !pTxCharacteristic) return;
  size_t offset = 0;
  while (offset < len) {
    size_t chunkSize = min((size_t)20, len - offset);
    pTxCharacteristic->setValue((uint8_t*)(data + offset), chunkSize);
    pTxCharacteristic->notify();
    offset += chunkSize;
    if (offset < len) delay(3);
  }
}

void dualPrint(const char* str) {
  Serial.print(str);
  bleSend(str, strlen(str));
}

void dualPrintln(const char* str) {
  Serial.println(str);
  size_t len = strlen(str);
  char buf[160];
  if (len + 1 < sizeof(buf)) {
    memcpy(buf, str, len);
    buf[len] = '\n';
    bleSend(buf, len + 1);
  } else {
    bleSend(str, len);
    bleSend("\n", 1);
  }
  writeSdLine(str);
}

void writeSdLine(const char* str) {
  if (!sdReady || !sdLogFile) return;

  if (!sdLogFile.println(str)) {
    if (!sdWriteFailed) {
      sdWriteFailed = true;
      Serial.println(F("SD: write failed"));
      bleSend("SD: write failed\n", 17);
    }
    sdLogFile.close();
    sdReady = false;
    return;
  }

  if (sdWriteFailed) {
    sdWriteFailed = false;
  }

  sdLogFile.flush();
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
  printVibStatus();
  printGpsEnabled();
  if (gpsEnabled) printGpsHeader();
  printRingStatus();

  // printf を通らないので % は 1 つで書く（"%%" だとそのまま "%%" と出る）。
  dualPrintln("### Event Time[us] ADC[0-4095] Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 PPS_UTC[s] PPS_dt[us] PPS_period[us] Lat[deg] Lon[deg]");
  dualPrintln(hdr1);
}

// ==========================================
// Command handling (Serial / BLE)
// ==========================================
// Serial / BLE のコマンドはすべてここを通す。
// コマンドを実行している間は検出ループが回らない（BLE の応答は 20 バイトごとに
// 3 ms 待つので数 ms、AUTO_THRESH は約 1 秒、AUTO_PWM は約 7 秒）。その時間を
// まとめてデッドタイムに計上する。個々のコマンドの中では計上しない。
// 例外: オシロ中（前後どちらか）は滞在時間ごと scopeSetOn() が計上するので足さない。
//       RESET は計上の起点そのものを作り直すので足さない。
void runCommand(const char* cmd) {
  // どのコマンドもオシロの無操作タイマーを延長する（GET_SCOPE はその keepalive）。
  lastCommandMs = millis();
  const bool scopeBefore = scopeOn;
  const uint64_t t0 = micros64();
  executeCommand(cmd);
  if (!scopeBefore && !scopeOn && strcmp(cmd, "RESET") != 0) {
    total_deadtime_us += micros64() - t0;
  }
}

void executeCommand(const char* cmd) {
  if (strncmp(cmd, "SET_THRESH:", 11) == 0) {
    int sig;
    if (sscanf(cmd + 11, "%d", &sig) == 1) {
      if (sig >= 0 && sig <= ADC_MAX) {
        SIGNAL_THRESHOLD = sig;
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
    calibrateThreshold(100, autoMargin);
    saveThresholds();
    applyThresholdPwm();
    printThresholds();
    printAutoMargin();
  } else if (strcmp(cmd, "RESET") == 0) {
    count = 0;
    start_time_us = micros64();
    total_deadtime_us = 0ULL;
    gpsForceMark = true;   // 時計の起点が変わるので、新しい起点での PPS を早めに 1 本残す
    // オシロ中の RESET: 閉じたときに計上する滞在時間を RESET 以降の分にする。
    // そのままだと RESET 前の滞在まで足され、デッドタイムが経過時間を超える。
    if (scopeOn) scopeEnterUs = start_time_us;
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
    analogArmed = true;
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
    applyOledEnable();
    printOledStatus();
  } else if (strcmp(cmd, "GET_OLED") == 0) {
    printOledStatus();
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
      if (ringEnabled) {
        // GPIO21 をリングが出力に使っている。GPS の受信と同時には使えない。
        dualPrintln("### GPS: GPIO21 drives the LED ring. Send SET_RING:OFF first (restarts), then SET_GPS:ON.");
      } else if (!gpsEnabled) { gpsEnabled = true; initGps(); gpsHeaderPending = true; }
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      if (gpsEnabled) { gpsEnabled = false; stopGps(); }
    }
    saveThresholds();
    printGpsEnabled();
    if (gpsHeaderPending) { printGpsHeader(); gpsHeaderPending = false; }
  } else if (strcmp(cmd, "GET_GPS") == 0) {
    printGpsEnabled();
    if (gpsEnabled) printGpsStatus();
  } else if (ringHandleCmd(cmd)) {
    // SET_RING_BR / _STYLE / _PAL / _IDLE / _RARE と RING_TEST (RING-PROTOCOL.md)
  } else if (strncmp(cmd, "SET_RING:", 9) == 0) {
    const bool on  = strcmp(cmd + 9, "ON") == 0;
    const bool off = strcmp(cmd + 9, "OFF") == 0;
    if (on && gpsEnabled) {
      dualPrintln("### RING: GPIO21 is used by the GPS. Send SET_GPS:OFF first.");
      printRingStatus();
    } else if ((on && !ringEnabled) || (off && ringEnabled)) {
      // GPIO21 をリング (出力) と GPS (UART 入力) に動的に切り替えると不安定なので、
      // 保存して再起動で反映する (SET_BLENAME と同じ作法)。
      ringEnabled = on;
      saveThresholds();
      printRingStatus();
      dualPrintln("### RING: setting saved. Restarting in 1s...");
      delay(1000);
      ESP.restart();
    } else {
      printRingStatus();
    }
  } else if (strcmp(cmd, "GET_RING") == 0) {
    printRingStatus();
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
      delay(1000);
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
  Serial.setTxTimeoutMs(on ? 500 : (scopeOn ? 50 : 0));
#else
  (void)on;
#endif
}

void sdList() {
  if (cmdFromBle) { dualPrintln("SDERR:USB only"); return; }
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
  triggerMode = TRIGGER_MODE_ANALOG_ONLY;  // always boot in Analog mode (ignore saved mode)
  sdEnabled   = prefs.getUChar("sd_en",   1) != 0;
  extEnabled  = prefs.getUChar("ext_en",  1) != 0;
  oledEnabled = prefs.getUChar("oled_en", 1) != 0;
  ledEnabled  = prefs.getUChar("led_en",  1) != 0;
  buzzerEnabled = prefs.getUChar("buzz_en", 0) != 0;   // 保存が無ければ OFF（2026-11-20b から）
  vibEnabled  = prefs.getUChar("vib_en",  1) != 0;
  gpsEnabled  = prefs.getUChar("gps_en",  0) != 0;
  ringEnabled = prefs.getUChar("ring_en", 1) != 0;
  ringBright  = constrain(prefs.getUChar("ring_br", RING_BR_DEFAULT), RING_BR_MIN, RING_BR_MAX);
  ringStyle   = prefs.getUChar("ring_sty", 0); if (ringStyle > 2) ringStyle = 0;
  ringPalette = prefs.getUChar("ring_pal", 0); if (ringPalette > 1) ringPalette = 0;
  ringIdle    = prefs.getUChar("ring_idl", 1); if (ringIdle > 2) ringIdle = 1;
  ringRare    = prefs.getUChar("ring_rare", 1) != 0;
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
  // GPIO21 は GPS とリングで取り合いになる。両方 ON で保存されていたら GPS を優先する。
  if (gpsEnabled) ringEnabled = false;

  if (hasStoredThreshold && storedAdcBits > 0 && storedAdcBits != ADC_BITS) {
    SIGNAL_THRESHOLD = scaleAdcValue(SIGNAL_THRESHOLD, storedAdcBits, ADC_BITS);
  }
}

void saveThresholds() {
  prefs.begin("cosmic", false);
  prefs.putInt("sig_thresh", SIGNAL_THRESHOLD);
  prefs.putInt("sig_bits", ADC_BITS);
  prefs.putUChar("trig_mode", (uint8_t)triggerMode);
  prefs.putUChar("sd_en",   sdEnabled   ? 1 : 0);
  prefs.putUChar("ext_en",  extEnabled  ? 1 : 0);
  prefs.putUChar("oled_en", oledEnabled ? 1 : 0);
  prefs.putUChar("led_en",  ledEnabled  ? 1 : 0);
  prefs.putUChar("buzz_en", buzzerEnabled ? 1 : 0);
  prefs.putUChar("vib_en",  vibEnabled  ? 1 : 0);
  prefs.putUChar("gps_en",  gpsEnabled  ? 1 : 0);
  prefs.putUChar("ring_en", ringEnabled ? 1 : 0);
  prefs.putUChar("ring_br", ringBright);
  prefs.putUChar("ring_sty", ringStyle);
  prefs.putUChar("ring_pal", ringPalette);
  prefs.putUChar("ring_idl", ringIdle);
  prefs.putUChar("ring_rare", ringRare ? 1 : 0);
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
}

void printExtStatus() {
  dualPrintln(extEnabled ? "EXT:ON" : "EXT:OFF");
}

void printOledStatus() {
  dualPrintln(oledEnabled ? "OLED:ON" : "OLED:OFF");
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
    if (sdLogFile) {
      sdLogFile.close();
    }
    sdReady = false;
  } else if (!sdReady) {
    initSdLogging();
    if (sdReady) logPcTime();   // 新しいログファイルにも時刻の手がかりを残す
  }
}

void applyOledEnable() {
  if (OLED != 1) return;
  if (!oledEnabled) {
    display.clearDisplay();
    display.display();
  }
}

// ==========================================
// Threshold calibration and sensor helpers
// ==========================================
void calibrateThreshold(int samples, int margin) {
  // オシロ中は ADC1 が DMA に取られていて analogRead が通らない。
  // 一時的に DMA を降ろして校正し、終わったら戻す。
  const bool resumeScope = scopeOn;
  if (resumeScope) {
    scopeAdcStop();
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);
#endif
  }

  // A0 はピークホールド出力。ラッチしたままだとベースラインではなく
  // 前回の波高を測ってしまうので、必ず放電してから校正する。
  scopeHoldReset();
  delay(5);

  int minValue = ADC_MAX;
  int maxValue = 0;
  for (int i = 0; i < samples; i++) {
    int currentValue = analogRead(SELF_SIG_IN);
    if (currentValue < minValue) {
      minValue = currentValue;
    }
    if (currentValue > maxValue) {
      maxValue = currentValue;
    }
    delay(10);
  }

  SIGNAL_THRESHOLD = maxValue + margin;
  if (SIGNAL_THRESHOLD < 0) SIGNAL_THRESHOLD = 0;
  if (SIGNAL_THRESHOLD > ADC_MAX) SIGNAL_THRESHOLD = ADC_MAX;

  char buf[96];
  snprintf(buf, sizeof(buf),
           "### Auto-threshold calib: min=%d max=%d margin=%d -> thr=%d",
           minValue, maxValue, margin, SIGNAL_THRESHOLD);
  dualPrintln(buf);

  if (resumeScope) {
    if (scopeAdcStart()) {
#if ARDUINO_USB_CDC_ON_BOOT
      Serial.setTxTimeoutMs(50);
#endif
    } else {
      // 戻せなかったら黙ってオシロを畳む（analogRead は生きているので計数は続く）
      scopeOn = false;
      total_deadtime_us += micros64() - scopeEnterUs;
      dualPrintln("### SCOPE: could not resume after calibration, scope is OFF.");
      printScope();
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
  triggerFlag = false;
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) {
    if (triggerIsrAttached) {
      detachInterrupt(digitalPinToInterrupt(TRIGGER_IN));
      triggerIsrAttached = false;
    }
  } else {
    attachInterrupt(digitalPinToInterrupt(TRIGGER_IN), onTriggerISR, RISING);
    triggerIsrAttached = true;
  }
}

// ==========================================
// コンパレータしきい値(D2 PWM)の自動較正
// ==========================================
uint32_t measureCompRate(uint32_t windowMs) {
  const uint32_t e0 = compEdgeCount;
  delay(windowMs);
  const uint32_t e1 = compEdgeCount;
  return (uint32_t)(((uint64_t)(e1 - e0) * 1000ULL) / windowMs);
}

// duty を掃引してノイズ山を検出し、その上側で最初に comp_rate<=target になる点に
// マージンを足して採用する。DIGITAL/DUAL トリガを使う前に一度実行する
// （ANALOG_ONLY はコンパレータを使わないので影響なし）。
int autoPwm(uint32_t targetRate) {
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
    delay(AUTO_PWM_SETTLE_MS);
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
  delay(AUTO_PWM_SETTLE_MS);
  const uint32_t finalRate = measureCompRate(AUTO_PWM_WINDOW_MS);

  char b[128];
  snprintf(b, sizeof(b),
           "### AUTO_PWM done: duty=%d comp_rate=%lu/s (noise peak=%lu/s, target<=%lu/s)",
           chosen, (unsigned long)finalRate, (unsigned long)peakRate, (unsigned long)targetRate);
  dualPrintln(b);

  // トリガモードに応じた ISR 状態へ戻す（掃引で溜まった triggerFlag も落とす）
  applyTriggerMode();
  triggerFlag = false;
  // 較正の所要時間（約 7 秒）のデッドタイムは runCommand() が計上する。
  // オシロ中に実行された場合は滞在時間に含まれるので二重には足さない。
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
// Trigger ISR
// ==========================================
void IRAM_ATTR onTriggerISR() {
  // 最初のエッジの時刻だけ残す (フラグが立っている間は上書きしない)。ループが OLED / SD / BLE で遅れても、
  // イベント時刻は検出器が反応した瞬間に近い値になる。
  if (!triggerFlag) trigEdgeUs = (uint64_t)esp_timer_get_time();
  triggerFlag = true;
  compEdgeCount++;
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
  Serial.println(buf);
}

// ==========================================
// 64-bit microsecond counter (Arduino micros() + software wrap tracking).
// Must be called at least once per ~71 minutes to catch the 32-bit wrap.
// In this sketch it is called from handleTriggerEvent() and updateDisplay().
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
  gpsAnchored = false; gpsAnchorCount = 0; gpsAnchorEpoch = 0;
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

// SD にも Serial にも書くが BLE には流さない (BLE は 20 バイトごとに 3ms 待つので検出を止める)。
// 書いた時間は測定を止めた時間なのでデッドタイムに足す。オシロ中は滞在時間全体が
// 閉じるときに計上されるので、ここで足すと二重になる。
static void gpsLogLine(const char* str) {
  const uint64_t t0 = micros64();
  Serial.println(str);
  writeSdLine(str);
  if (!scopeOn) total_deadtime_us += micros64() - t0;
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

// RMC の UTC 秒を、直近の PPS エッジに対応づけて印を出す。
static void gpsSync(uint32_t sentenceEpoch, bool fresh) {
  const uint64_t nowUs = (uint64_t)esp_timer_get_time();
  uint64_t pt;
  uint32_t pc;
  portENTER_CRITICAL(&ppsMux);
  pt = ppsTimeUs;
  pc = ppsCount;
  portEXIT_CRITICAL(&ppsMux);

  const uint32_t utc = sentenceEpoch + (uint32_t)GPS_RMC_SEC_OFFSET;
  gpsEpoch = utc;
  // 古いバイトを読んでいる最中 (fresh=false) や、PPS が無い / 使用済み / 遠すぎるときは
  // 対応づけない。誤って 1 秒ずらすより、印を 1 本飛ばすほうが安全。
  if (!fresh || pc == 0 || pc == gpsMarkedPpsCount) return;
  if (nowUs < pt || nowUs - pt > GPS_ASSOC_MAX_US) return;
  gpsMarkedPpsCount = pc;
  gpsSyncCount++;
  gpsAnchorCount = pc;
  gpsAnchorEpoch = utc;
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
    gpsSync(gpsToEpoch(2000 + yy, mo, dd, hh, mi, ss), fresh);
  } else if (strcmp(type, "GGA") == 0 && nf >= 10) {
    gpsFixQuality = atoi(f[6]);
    gpsSats = atoi(f[7]);
    gpsAlt = f[9][0] ? (float)atof(f[9]) : NAN;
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

  Serial.begin(9600);
  // USB CDC の既定 TX タイムアウトは 250ms。ポートを開いたままダッシュボードを
  // 閉じると Serial.print() が 1 回あたり最大 250ms ブロックし、
  // 検出器が壊れたように見える巨大なデッドタイムになる。0 にして非ブロッキングにする。
  // オシロ中だけは行が途中で切れないよう scopeSetOn() が 50ms に戻す。
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);
#endif
  unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 1500)) { delay(10); }

  delay(200);
  Serial.println(F("\nBooting v2..."));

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

  for (int i = 0; i < 3; i++) {
    pinMode(DIG_IN_PINS[i], INPUT);
  }

  loadThresholds();
  ringBegin();   // ring_en が ON のときだけ (GPS が ON なら loadThresholds() が OFF にしている)
  Serial.println(F("### Auto-calibrating threshold on boot..."));
  calibrateThreshold(100, autoMargin);
  saveThresholds();
  applyThresholdPwm();

  initBLE();
  if (sdEnabled) initSdLogging();   // SET_SD:OFF は再起動しても守る（ON に戻せば applySdEnable() が始める）
  if (gpsEnabled) initGps();
  Wire.begin(11, 12);

  if (OLED == 1) {
    if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
      display.setRotation(2);  // 実機の取り付け向きに合わせる（旧 1 は 90 度回っていた）
      OpeningScreen();
      delay(2000);
      display.setTextSize(1);
    } else {
      Serial.println(F("OLED Error: display.begin failed."));
    }
  }

  if (bme.begin(0x76, &Wire) || bme.begin(0x77, &Wire)) {
    bmeReady = true;
    Serial.println(F("BME280: OK"));
    updateBme();
  } else {
    bmeReady = false;
    Serial.println(F("BME280: not found"));
  }

  applyTriggerMode();
  printBootHeader();

  if (OLED == 1) updateDisplay();
  ringReadyFlash();
  delay(900);
  start_time_us = micros64();
  lastDisplayMs = millis();
  ringResume();   // ここから待機表示 (周回点)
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

  if (coinOffUs && (int32_t)(micros() - coinOffUs) >= 0) {
    digitalWrite(COIN_OUT_PIN, LOW);
    coinOffUs = 0;
  }

  processSerialCommand();
  processBleCommands();

  // オシロの安全装置: 無操作が続いたら OFF に戻して計数を再開する。
  if (SCOPE_IDLE_TIMEOUT_MS > 0 && scopeOn && (millis() - lastCommandMs) >= SCOPE_IDLE_TIMEOUT_MS) {
    dualPrintln("### SCOPE: no command for 60 s, turning the scope OFF to resume counting.");
    scopeSetOn(false);
  }

  if (bmeReady && (lastTempReadMs == 0 || now - lastTempReadMs >= TEMP_READ_INTERVAL_MS)) {
    lastTempReadMs = now;
    updateBme();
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

  // 検出 / オシロは排他。ADC1 は oneshot と DMA のどちらか一方しか持てない。
  if (scopeOn) {
    scopeService();
  } else if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) {
    int analogNow = analogRead(SELF_SIG_IN);
    if (analogNow >= SIGNAL_THRESHOLD) {
      if (analogArmed) {
        // しきい値を超えたと分かった直後の時刻。COIN の待ちや追加の ADC 読み取りより前に取る。
        const uint64_t tDetect = (uint64_t)esp_timer_get_time();
        handleTriggerEvent(false, tDetect);
        analogArmed = false;
      }
    } else {
      analogArmed = true;
    }
  } else if (triggerFlag) {
    const uint64_t tEdge = trigEdgeUs;
    handleTriggerEvent(triggerMode == TRIGGER_MODE_DUAL, tEdge);
    triggerFlag = false;
  }

  ringTick(now);

  if (OLED == 1 && oledEnabled) {
    if (now - lastDisplayMs >= DISPLAY_INTERVAL_MS) {
      lastDisplayMs = now;
      updateDisplay();
    }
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
  slChar('\n');
  Serial.write((const uint8_t*)scopeLine, scopeLineLen);
  bleSend(scopeLine, scopeLineLen);
  scopeLineLen = 0;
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

// ピークホールドの放電。handleTriggerEvent() と同じ叩き方。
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

      // この点がどのスロット（チャンネル）か。ADC1 と ADC2 を混ぜているときは、チャンネル番号が重なる
      // （A2 = ADC1_CH2 と A6 = ADC2_CH2）ので、ユニットのビットも見る。
      int slot = -1;
      for (int s = 0; s < scopeSlots; s++) {
        const int ch = scopeSlotCh[s];
        if (p->type2.channel != (uint32_t)SCOPE_CH_ADC_CHANNEL[ch]) continue;
        if (scopeMixed && p->type2.unit != (SCOPE_CH_ADC_UNIT[ch] == ADC_UNIT_1 ? 0U : 1U)) continue;
        slot = s;
        break;
      }
      if (slot < 0) continue;
      if (!scopeSync) {
        if (slot != 0) continue;       // 先頭のスロットから数え始める（組がそろう）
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

bool scopeSetOn(bool on) {
  if (on == scopeOn) return true;

  if (on) {
    if (!scopeAdcStartOrDrop()) {
      dualPrintln("### SCOPE: failed to start DMA, staying in counting mode.");
      return false;
    }
    scopeOn = true;
    scopeEnterMs = millis();
    scopeEnterUs = micros64();
    scopeEmitted = 0;
    scopeOvfCount = 0;
    scopeLastEmitMs = 0;
    scopeHoldReset();  // ラッチしていた値を捨ててから始める
#if ARDUINO_USB_CDC_ON_BOOT
    // 検出ループが止まっている間だけ、行が途中で切れないよう送信待ちを許す。
    Serial.setTxTimeoutMs(50);
#endif
    dualPrintln("### SCOPE: ON - counting is PAUSED while the scope is open.");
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
        for (int s = 0; s < scopeSlots && n < (int)sizeof(info) - 24; s++) {
          const int ch = scopeSlotCh[s];
          static const char* const nm[4] = { "own", "ext1", "ext2", "ext3" };
          n += snprintf(info + n, sizeof(info) - n, " %s=%d", nm[ch], scopeTrigLevel(ch));
        }
        snprintf(info + n, sizeof(info) - n, ", re-arm at or below level - %d.", scopeRearmOffset);
      }
      dualPrintln(info);
    }
    if (bleDeviceConnected) {
      dualPrintln("### WARN: scope over BLE is slow (one waveform = several notifications).");
    }
    printScope();
    return true;
  }

  scopeAdcStop();
  scopeOn = false;
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);
#endif
  scopeHoldReset();
  // 見ていた時間は測定していない時間なので、正直にデッドタイムへ計上する。
  // これをやらないとオシロを開いた回数だけ計数率が下がって見える。
  total_deadtime_us += micros64() - scopeEnterUs;
  // DIGITAL / DUAL ではオシロ中もコンパレータの割り込みが triggerFlag を立てている。
  // 残したままだと、次の loop() がホールドを放電した直後のベースラインを
  // 1 件のイベントとして数えてしまう（DIGITAL はしきい値の再確認をしない）。
  triggerFlag = false;
  dualPrintln("### SCOPE: OFF - counting resumed.");
  printScope();
  return true;
}

// ==========================================
// Trigger event handling
// ==========================================
// COIN_OUT を下げる。記録の出力（SD の flush・BLE の分割送信）は 1 件で十数 ms かかることがあるので、
// その前に必ず呼ぶ。loop() 任せにすると出力が終わるまで HIGH が続き、相手の基板が
// 無関係なイベントを「同時」と数える。幅は COIN_OUT_PULSE_US 以上（出力の前までの処理が長ければその分）。
static inline void coinOutEnd() {
  if (!coinOffUs) return;
  while ((int32_t)(micros() - coinOffUs) < 0) {}
  digitalWrite(COIN_OUT_PIN, LOW);
  coinOffUs = 0;
}

void handleTriggerEvent(bool fromDigitalTrigger, uint64_t tEdgeUs) {
  unsigned long measurement_t1 = micros();

  int dig[3] = {0, 0, 0};
  int ana[3] = {0, 0, 0};

  if (extEnabled) {
    // まず COIN_OUT を HIGH に立てる (相手ボードに自トリガを通知)。
    // 相手も対称に動作するので、両者が「相手の COIN_OUT HIGH」を観測できる。
    // LOW に戻すのは記録を出力する直前（下の coinOutEnd()）。
    digitalWrite(COIN_OUT_PIN, HIGH);
    coinOffUs = micros() + COIN_OUT_PULSE_US;

    // 相手側が ISR → COIN_OUT HIGH に到達するのを待つ。
    delayMicroseconds(COIN_SYNC_DELAY_US);

    // 相手の COIN_OUT (= 自ボードの DIG_IN) を読む。
    for (int i = 0; i < 3; i++) {
      dig[i] = digitalRead(DIG_IN_PINS[i]);
    }
  }

  delayMicroseconds(ADC_SAMPLE_DELAY_US);
  adc = analogRead(SELF_SIG_IN);
  if (fromDigitalTrigger && adc < SIGNAL_THRESHOLD) {
    digitalWrite(TRIG_RESET, HIGH);
    delayMicroseconds(TRIG_RESET_PULSE_US);
    digitalWrite(TRIG_RESET, LOW);
    total_deadtime_us += micros() - measurement_t1;
    return;
  }

  if (extEnabled) {
    for (int i = 0; i < 3; i++) {
      ana[i] = analogRead(ANA_IN_PINS[i]);
    }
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

  digitalWrite(TRIG_RESET, HIGH);
  delayMicroseconds(TRIG_RESET_PULSE_US);
  digitalWrite(TRIG_RESET, LOW);

  count++;

  if (ledEnabled) {
    digitalWrite(LED_PIN, HIGH);
    ledOffMs = millis() + LED_BLINK_MS;
  }
  if (ringEnabled) ringHit(x);   // 色は波高 x (対数)。書き出しは loop() の ringTick()

  // イベント時刻は検出の瞬間 (tEdgeUs)。ここまでの待ち・ブザー計算・リセットパルスの分は含めない。
  const uint64_t tEv = tEdgeUs ? tEdgeUs : (uint64_t)esp_timer_get_time();
  uint32_t ppsUtc, ppsPeriodUs;
  int32_t  ppsDtUs;
  gpsStampFor(tEv, ppsUtc, ppsDtUs, ppsPeriodUs);
  const bool hasPos = gpsEnabled && gpsValid;

  char eventBuf[256];
  snprintf(eventBuf, sizeof(eventBuf),
           "%lu %llu %d %llu %.1f %.1f %.1f %d %d %d %d %d %d %lu %ld %lu %.5f %.5f",
           count,
           (unsigned long long)(tEv > start_time_us ? tEv - start_time_us : 0ULL), adc,
           (unsigned long long)total_deadtime_us,
           temperatureC, humidityPct, pressureHPa,
           dig[0], dig[1], dig[2], ana[0], ana[1], ana[2],
           (unsigned long)ppsUtc, (long)ppsDtUs, (unsigned long)ppsPeriodUs,
           hasPos ? gpsLat : (double)NAN, hasPos ? gpsLon : (double)NAN);
  coinOutEnd();
  dualPrintln(eventBuf);

  total_deadtime_us += micros() - measurement_t1;
}

// ==========================================
// Display update
// ==========================================
void updateDisplay() {
  unsigned long OLED_t1 = micros();

  if (bmeReady) {
    updateBme();
  }

  uint64_t total_time_us = (micros64() - start_time_us) - total_deadtime_us;

  float count_average = 0.0f;
  float count_std = 0.0f;
  if (count > 0 && total_time_us > 0) {
    float total_time_s = (float)(total_time_us / 1000ULL) / 1000.0f;
    count_average = count / total_time_s;
    count_std = sqrt((float)count) / total_time_s;
  }

  display.setCursor(0, 0);
  display.clearDisplay();
  display.println(F("Accel Kitchen v2"));

  display.print(F("Cnt:"));
  display.print(count);
  display.print(F(" T:"));

  uint64_t elapsed_us = micros64() - start_time_us;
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
  display.print(SIGNAL_THRESHOLD);
  display.print(F(" Duty:"));
  display.println(pwmDuty);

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

  // オシロ中は滞在時間ごとデッドタイムに入るので、ここで足すと二重になる。
  if (!scopeOn) total_deadtime_us += micros() - OLED_t1 + 73UL;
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
