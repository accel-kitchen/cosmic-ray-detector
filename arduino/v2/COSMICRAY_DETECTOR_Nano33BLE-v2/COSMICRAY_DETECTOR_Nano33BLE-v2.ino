/*
  Accel Kitchen Cosmic Detector - Arduino Nano 33 BLE (nRF52840) version, v2 board (OHASHI)
  - https://accel-kitchen.com/

  Target board  : Arduino Nano 33 BLE  (arduino:mbed_nano:nano33ble)。Sense ではない普通の Nano 33 BLE を想定。
  Target circuit: cosmic-ray-detector-v2 (cosmic-ray-detector.kicad_sch)。ESP32-S3 Nano と同じ Nano の足なので、
                  基板はそのままで Nano 33 BLE に差し替えられる。ピンは ESP32 の GPIO 番号ではなく D0..D13 / A0..A7 で書いてある。

  元: ../COSMICRAY_DETECTOR_ESP32-S3-Nano-v2 (FW 2.0.0)。コンソールと同じ行の形式・同じコマンドで話す。

  ---- ESP32 版との違い --------------------------------------------------------------------------
  * 入っている: トリガ (ANALOG / DIGITAL / DUAL)、ピークホールドの A0 読み取り、しきい値の自動校正、AUTO_PWM、
                COIN_OUT と DIG_IN / ANA_IN (外部検出器 3 台)、OLED、BME280、ブザー、LED、振動、microSD、
                USB / Bluetooth (Nordic UART) のコマンド、設定の保存 (フラッシュ最終セクタ)。
  * 入っていない: オシロスコープモード (ESP32 の ADC DMA に相当する物をまだ作っていない)。SET_SCOPE:ON は
                "SCOPE:OFF" と理由の行を返す。GPS / PPS (D0・D1 が Serial1 の足で、GPS の UART に別の足を割り当てる
                作業が要る)。SET_GPS:ON は "GPS:OFF" を返す。SD_LIST / SD_READ は入れてある。
  * BLE は ArduinoBLE ライブラリが要る (ライブラリマネージャで "ArduinoBLE")。入っていないとビルドできない。
  * しきい値の PWM (D2) は mbed::PwmOut で 25 us 周期 (40 kHz)。分解能は 8 ビット (0..255) のまま。
  * ブザーは D1 に PwmOut (50% duty)。鳴らして loop() が止める。tone() は使わない。
  * ADC は 12 ビット (0..4095)、基準は電源 (3.3 V)。ESP32 の 0..~3.1 V (11 dB) とは満点が違うので、
    しきい値・波高の絶対値は ESP32 版と一致しない。AUTO_THRESH で取り直すこと。
  * 設定は Preferences の代わりに FlashIAP でフラッシュの最終セクタ (4 KB) に 1 つの構造体として保存する。
  * Time[us] は micros() (32 ビット) を micros64() で 64 ビットに伸ばしたもの。loop() が毎周呼ぶ。

  ---- 実機に付ける前に -------------------------------------------------------------------------
  * 基板の Nano の 27 番ピン (5V) は 5 V のレール (HV の昇圧・ブザー・振動) につながっている。Nano 33 BLE の
    5V ピンは、基板裏の VUSB のジャンパ (半田ブリッジ) を閉じない限り何も出さない。閉じないと 5V が来ない。
    (閉じると USB を挿した時だけ 5V が出る。VIN 給電時は出ない)。
  * I/O は 3.3 V。5 V を D / A ピンに入れない。
  * コンパイルは通るが、ADC の取り込み間隔・ピークホールドの整定・PWM しきい値の効きは実機で測っていない。

  Library requirements:
    1. Adafruit SSD1306 / Adafruit GFX Library
    2. Adafruit BME280 Library (+ Adafruit Unified Sensor)
    3. SD (標準)
    4. ArduinoBLE
  Core: Arduino Mbed OS Nano Boards (arduino:mbed_nano) 4.x
*/

#include <Arduino.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_GFX.h>
#include <Adafruit_BME280.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <math.h>
#include <mbed.h>
#include <FlashIAP.h>

// ArduinoBLE が要る。__has_include で有無を見分けようとしても、ライブラリの自動検出が先に走って効かないので、必須にしてある。
#include <ArduinoBLE.h>
#define USE_BLE 1

// ==========================================
//   ファームの版
// ==========================================
// コンソールは BOARD=v2 の BUILD を console/firmware/manifest-v2.json の version と文字列で比べ、
// 基板のほうが古いと「ファームを更新してください」と出す。ESP32 の bin を書き込む案内になるので、
// この版の BUILD は manifest より後の文字列にしてある (ESP32 版を更新したら、これも日付を進めること)。
static constexpr const char* FW_VERSION = "2.0.0-n33ble";
static constexpr const char* FW_BOARD   = "v2";
static constexpr const char* FW_BUILD   = "2026-12-15n";

// ==========================================
//   設定
// ==========================================
const byte OLED = 1;

// Pin assignments (Nano の足の名前)
const int SELF_SIG_IN  = A0;   // ピークホールド出力
const int TRIGGER_IN   = D0;   // コンパレータ出力
const int PWM_THRESH   = D2;   // コンパレータしきい値 (PWM)
const int TRIG_RESET   = D8;   // ピークホールドの放電
const int BUZZER_PIN   = D1;
const int COIN_OUT_PIN = D7;
const int DIG_IN_PINS[3] = { D6, D5, D4 };
const int ANA_IN_PINS[3] = { A1, A2, A6 };
const int LED_PIN      = D3;   // 検出表示 LED
const int VIB_PIN      = A7;   // 振動モーター (トランジスタ / MOSFET 経由で駆動すること)
static constexpr int SD_SPI_CS_PIN = D9;   // microSD (J8, CS2)。MOSI/MISO/SCK は D11/D12/D13 (SPI の既定)
// I2C は A4 (SDA) / A5 (SCL) = Wire の既定。

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
const int OLED_RESET = -1;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

Adafruit_BME280 bme;
bool bmeReady = false;

int SIGNAL_THRESHOLD = 120;

static constexpr int ADC_BITS = 12;
static constexpr int ADC_MAX  = (1 << ADC_BITS) - 1;   // 4095
static constexpr int PWM_BITS = 8;
static constexpr int PWM_MAX  = (1 << PWM_BITS) - 1;   // 255
static constexpr uint32_t PWM_PERIOD_US = 25;          // 40 kHz
static constexpr uint32_t AUTO_PWM_TARGET_DEFAULT = 50;
static constexpr int      AUTO_PWM_STEP           = 8;
static constexpr uint32_t AUTO_PWM_SETTLE_MS      = 80;
static constexpr uint32_t AUTO_PWM_WINDOW_MS      = 120;
static constexpr int      AUTO_PWM_MARGIN_STEPS   = 2;
static constexpr uint32_t AUTO_PWM_NOISE_FLOOR    = 500;
static constexpr int      PWM_DUTY_DEFAULT        = 96;
static constexpr unsigned long DISPLAY_INTERVAL_MS = 2000;

static constexpr unsigned long TEMP_READ_INTERVAL_MS = 2000;
static constexpr unsigned int TRIG_RESET_PULSE_US = 20;
static constexpr unsigned int ADC_SAMPLE_DELAY_US = 5;
static constexpr unsigned int COIN_OUT_PULSE_US = 100;
static constexpr unsigned int COIN_SYNC_DELAY_US = 50;
// 注意: ADC を読むまでの実際の遅れは ESP32 版と同じく ADC_SAMPLE_DELAY_US だけではない
// (COIN の待ち 50 us + digitalRead x3 が先に入る)。mbed の analogRead 自体の所要時間も未測定。

// ブザー: 波高の対数で音程を変える (ESP32 版と同じ)
unsigned int  beepFreqMinHz = 500;
unsigned int  beepFreqMaxHz = 4000;
unsigned long beepMs = 25;
static constexpr unsigned int BEEP_FREQ_LIMIT_HZ = 20000;
static constexpr unsigned long LED_BLINK_MS = 20;

// 振動モーター: 波高の対数で振動時間を変える
unsigned int vibMinMs = 20;
unsigned int vibMaxMs = 120;
static constexpr unsigned int VIB_MS_LIMIT = 500;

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

static constexpr size_t BLE_NAME_MAX = 24;
char bleName[BLE_NAME_MAX + 1] = "CosmicRay";
bool bleReady = false;
bool bleDeviceConnected = false;

#if USE_BLE
BLEService nusService(SERVICE_UUID);
BLECharacteristic nusRx(CHARACTERISTIC_UUID_RX, BLEWrite | BLEWriteWithoutResponse, 20, false);
BLECharacteristic nusTx(CHARACTERISTIC_UUID_TX, BLENotify, 20, false);
#endif

static constexpr int AUTO_MARGIN_DEFAULT = 50;
int autoMargin = AUTO_MARGIN_DEFAULT;

// ==========================================
//   SD
// ==========================================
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

static bool     pcTimeSet = false;
static uint64_t pcTimeAnchorUs = 0;
static uint64_t pcTimeAnchorMs = 0;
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
bool ledEnabled  = true;
bool buzzerEnabled = false;
bool vibEnabled = true;
unsigned long lastTempReadMs = 0;
unsigned long ledOffMs = 0;
unsigned long vibOffMs = 0;
unsigned long buzzOffMs = 0;
uint32_t coinOffUs = 0;
bool coinActive = false;

static mbed::PwmOut* pwmThr = nullptr;
static mbed::PwmOut* pwmBuzz = nullptr;

static volatile bool     triggerFlag = false;
static volatile uint32_t trigEdgeUs32 = 0;
static volatile uint32_t compEdgeCount = 0;
static bool triggerIsrAttached = false;
static bool cmdFromBle = false;

// ==========================================
//   コマンド行の組み立て (Serial / BLE 共通)
// ==========================================
static constexpr size_t CMD_BUF_SIZE = 48;
enum CmdFeedResult : uint8_t { CMD_NONE, CMD_READY, CMD_TOO_LONG };
struct CmdLine {
  char   buf[CMD_BUF_SIZE];
  size_t len;
  bool   overflow;
};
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
static CmdLine bleCmdLine = {};
static CmdLine serialCmdLine = {};

// ==========================================
//   Prototypes
// ==========================================
void runCommand(const char* cmd);
void executeCommand(const char* cmd);
void dualPrintln(const char* str);
void bleSend(const char* data, size_t len);
void writeSdLine(const char* str);
void initSdLogging();
void printBootHeader();
void loadThresholds();
void saveThresholds();
void printThresholds();
void printTriggerMode();
void printVersion();
void printTime();
void logPcTime();
void calibrateThreshold(int samples, int margin);
void applyThresholdPwm();
void applyTriggerMode();
int  autoPwm(uint32_t targetRate);
void updateBme();
void updateDisplay();
void OpeningScreen();
void initBLE();
void onTriggerISR();
void handleTriggerEvent(bool fromDigitalTrigger, uint64_t tEdgeUs);
uint64_t micros64();

// ==========================================
//   64 ビット µs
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
//   出力 (USB + BLE + SD)
// ==========================================
void bleSend(const char* data, size_t len) {
#if USE_BLE
  if (!bleReady || !bleDeviceConnected || !nusTx.subscribed()) return;
  size_t offset = 0;
  while (offset < len) {
    size_t chunk = len - offset;
    if (chunk > 20) chunk = 20;
    nusTx.writeValue((const uint8_t*)(data + offset), (int)chunk);
    offset += chunk;
    if (offset < len) delay(3);
  }
#else
  (void)data; (void)len;
#endif
}

void dualPrintln(const char* str) {
  if (Serial) Serial.println(str);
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
      if (Serial) Serial.println(F("SD: write failed"));
      bleSend("SD: write failed\n", 17);
    }
    sdLogFile.close();
    sdReady = false;
    return;
  }
  sdWriteFailed = false;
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
  SPI.begin();
  delay(5);
  if (!SD.begin(SD_SPI_CS_PIN)) {
    char pinBuf[64];
    snprintf(pinBuf, sizeof(pinBuf), "SD: init failed (CS=D%d, SPI D11/D12/D13)", SD_SPI_CS_PIN);
    dualPrintln(pinBuf);
    dualPrintln("SD: check card insert, FAT32 format, and SPI wiring");
    return;
  }
  dualPrintln("SD: init OK");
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
    char verBuf[96];
    snprintf(verBuf, sizeof(verBuf), "### Firmware: FW=%s BOARD=%s BUILD=%s MCU=nRF52840", FW_VERSION, FW_BOARD, FW_BUILD);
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
  dualPrintln(sdEnabled ? "SD:ON" : "SD:OFF");
  dualPrintln(extEnabled ? "EXT:ON" : "EXT:OFF");
  dualPrintln(oledEnabled ? "OLED:ON" : "OLED:OFF");
  dualPrintln(vibEnabled ? "VIB:ON" : "VIB:OFF");
  dualPrintln("GPS:OFF");
  dualPrintln("### Event Time[us] ADC[0-4095] Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 PPS_UTC[s] PPS_dt[us] PPS_period[us] Lat[deg] Lon[deg]");
  dualPrintln(hdr1);
}

// ==========================================
// Command handling
// ==========================================
void runCommand(const char* cmd) {
  const uint64_t t0 = micros64();
  executeCommand(cmd);
  if (strcmp(cmd, "RESET") != 0) total_deadtime_us += micros64() - t0;
}

static void printOnOff(const char* name, bool v) {
  char b[24];
  snprintf(b, sizeof(b), "%s:%s", name, v ? "ON" : "OFF");
  dualPrintln(b);
}
static void printPwm() { char b[24]; snprintf(b, sizeof(b), "PWM:%d", pwmDuty); dualPrintln(b); }
static void printAutoMargin() { char b[32]; snprintf(b, sizeof(b), "AUTO_MARGIN:%d", autoMargin); dualPrintln(b); }
static void printVibMs() { char b[32]; snprintf(b, sizeof(b), "VIBMS:%u,%u", vibMinMs, vibMaxMs); dualPrintln(b); }
static void printBeep() { char b[48]; snprintf(b, sizeof(b), "BEEP:%u,%u,%lu", beepFreqMinHz, beepFreqMaxHz, beepMs); dualPrintln(b); }
static void printBleName() { char b[48]; snprintf(b, sizeof(b), "BLENAME:%s", bleName); dualPrintln(b); }

static void printBtAddr() {
  char b[40];
#if USE_BLE
  String a = BLE.address();
  snprintf(b, sizeof(b), "BTADDR:%s", a.c_str());
#else
  snprintf(b, sizeof(b), "BTADDR:");
#endif
  dualPrintln(b);
}

static void buzzStop() {
  if (pwmBuzz) pwmBuzz->write(0.0f);
  buzzOffMs = 0;
}
static void buzzStart(unsigned int freq, unsigned long ms) {
  if (!pwmBuzz || freq < 20) return;
  pwmBuzz->period_us(1000000UL / freq);
  pwmBuzz->write(0.5f);
  buzzOffMs = millis() + ms;
  if (buzzOffMs == 0) buzzOffMs = 1;
}

static void applyOledEnable() {
  if (OLED != 1) return;
  if (!oledEnabled) {
    display.clearDisplay();
    display.display();
  }
}

static void applySdEnable() {
  if (!sdEnabled) {
    if (sdLogFile) sdLogFile.close();
    sdReady = false;
  } else if (!sdReady) {
    initSdLogging();
    if (sdReady) logPcTime();
  }
}

static void sdList();
static void sdRead(const char* arg);

void executeCommand(const char* cmd) {
  if (strncmp(cmd, "SET_THRESH:", 11) == 0) {
    int sig;
    if (sscanf(cmd + 11, "%d", &sig) == 1 && sig >= 0 && sig <= ADC_MAX) {
      SIGNAL_THRESHOLD = sig;
      saveThresholds();
      applyThresholdPwm();
    }
    printThresholds();
  } else if (strcmp(cmd, "GET_THRESH") == 0) {
    printThresholds();
  } else if (strncmp(cmd, "SET_PWM:", 8) == 0) {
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
    dualPrintln("RESET:OK");
    logPcTime();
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
    if (strcmp(cmd + 9, "DIGITAL") == 0) triggerMode = TRIGGER_MODE_DIGITAL_ONLY;
    else if (strcmp(cmd + 9, "DUAL") == 0) triggerMode = TRIGGER_MODE_DUAL;
    else if (strcmp(cmd + 9, "ANALOG") == 0) triggerMode = TRIGGER_MODE_ANALOG_ONLY;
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
    if (strcmp(cmd + 7, "ON") == 0) sdEnabled = true;
    else if (strcmp(cmd + 7, "OFF") == 0) sdEnabled = false;
    saveThresholds();
    applySdEnable();
    printOnOff("SD", sdEnabled);
  } else if (strcmp(cmd, "GET_SD") == 0) {
    printOnOff("SD", sdEnabled);
  } else if (strncmp(cmd, "SET_EXT:", 8) == 0) {
    if (strcmp(cmd + 8, "ON") == 0) extEnabled = true;
    else if (strcmp(cmd + 8, "OFF") == 0) extEnabled = false;
    saveThresholds();
    printOnOff("EXT", extEnabled);
  } else if (strcmp(cmd, "GET_EXT") == 0) {
    printOnOff("EXT", extEnabled);
  } else if (strncmp(cmd, "SET_OLED:", 9) == 0) {
    if (strcmp(cmd + 9, "ON") == 0) oledEnabled = true;
    else if (strcmp(cmd + 9, "OFF") == 0) oledEnabled = false;
    saveThresholds();
    applyOledEnable();
    printOnOff("OLED", oledEnabled);
  } else if (strcmp(cmd, "GET_OLED") == 0) {
    printOnOff("OLED", oledEnabled);
  } else if (strncmp(cmd, "SET_LED:", 8) == 0) {
    if (strcmp(cmd + 8, "ON") == 0) {
      ledEnabled = true;
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      ledEnabled = false;
      digitalWrite(LED_PIN, LOW);
      ledOffMs = 0;
    }
    saveThresholds();
    printOnOff("LED", ledEnabled);
  } else if (strcmp(cmd, "GET_LED") == 0) {
    printOnOff("LED", ledEnabled);
  } else if (strncmp(cmd, "SET_BUZZER:", 11) == 0) {
    if (strcmp(cmd + 11, "ON") == 0) {
      buzzerEnabled = true;
    } else if (strcmp(cmd + 11, "OFF") == 0) {
      buzzerEnabled = false;
      buzzStop();
    }
    saveThresholds();
    printOnOff("BUZZER", buzzerEnabled);
  } else if (strcmp(cmd, "GET_BUZZER") == 0) {
    printOnOff("BUZZER", buzzerEnabled);
  } else if (strncmp(cmd, "SET_VIB:", 8) == 0) {
    if (strcmp(cmd + 8, "ON") == 0) {
      vibEnabled = true;
    } else if (strcmp(cmd + 8, "OFF") == 0) {
      vibEnabled = false;
      digitalWrite(VIB_PIN, LOW);
      vibOffMs = 0;
    }
    saveThresholds();
    printOnOff("VIB", vibEnabled);
  } else if (strcmp(cmd, "GET_VIB") == 0) {
    printOnOff("VIB", vibEnabled);
  } else if (strncmp(cmd, "SET_VIB_MS:", 11) == 0) {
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
    unsigned int mid = (unsigned int)(sqrtf((float)vibMinMs * (float)vibMaxMs) + 0.5f);
    const unsigned int durs[3] = { vibMinMs, mid, vibMaxMs };
    for (int i = 0; i < 3; i++) {
      digitalWrite(VIB_PIN, HIGH);
      delay(durs[i]);
      digitalWrite(VIB_PIN, LOW);
      delay(200);
    }
    vibOffMs = 0;
    printVibMs();
  } else if (strncmp(cmd, "SET_BEEP:", 9) == 0) {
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
    unsigned int mid = (unsigned int)(sqrtf((float)beepFreqMinHz * (float)beepFreqMaxHz) + 0.5f);
    const unsigned int fr[3] = { beepFreqMinHz, mid, beepFreqMaxHz };
    for (int i = 0; i < 3; i++) {
      buzzStart(fr[i], 200);
      delay(200);
      buzzStop();
    }
    printBeep();
  } else if (strncmp(cmd, "SET_SCOPE:", 10) == 0) {
    // オシロスコープモードはこのファームには無い。
    dualPrintln("SCOPE:OFF");
    if (strcmp(cmd + 10, "ON") == 0) {
      dualPrintln("### SCOPE: not supported on the Nano 33 BLE firmware.");
    }
  } else if (strcmp(cmd, "GET_SCOPE") == 0) {
    dualPrintln("SCOPE:OFF");
  } else if (strncmp(cmd, "SET_GPS:", 8) == 0) {
    dualPrintln("GPS:OFF");
    if (strcmp(cmd + 8, "ON") == 0) {
      dualPrintln("### GPS: not supported on the Nano 33 BLE firmware.");
    }
  } else if (strcmp(cmd, "GET_GPS") == 0) {
    dualPrintln("GPS:OFF");
  } else if (strcmp(cmd, "GET_BLENAME") == 0) {
    printBleName();
  } else if (strcmp(cmd, "GET_BTADDR") == 0) {
    printBtAddr();
  } else if (strcmp(cmd, "GET_VER") == 0) {
    printVersion();
  } else if (strncmp(cmd, "SET_TIME:", 9) == 0) {
    const uint64_t tRecv = micros64();
    char* end = nullptr;
    const unsigned long long ms = strtoull(cmd + 9, &end, 10);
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
      NVIC_SystemReset();
    } else {
      dualPrintln("### BLE name invalid (1-24 printable ASCII chars).");
      printBleName();
    }
  }
}

static void printCmdTooLong() {
  char buf[64];
  snprintf(buf, sizeof(buf), "### ERROR: command too long (max %u chars), ignored.", (unsigned)(CMD_BUF_SIZE - 1));
  dualPrintln(buf);
}

static void processSerialCommand() {
  while (Serial.available()) {
    switch (cmdFeed(serialCmdLine, (char)Serial.read())) {
      case CMD_READY:    runCommand(serialCmdLine.buf); break;
      case CMD_TOO_LONG: printCmdTooLong();             break;
      default: break;
    }
  }
}

// ==========================================
// BLE (ArduinoBLE)
// ==========================================
// BLE.poll() は ESP32 のように別タスクでは走らない。loop() から呼ぶ。数 ms かかることがあるので、
// 5 ms 以上あけて呼び、かかった時間はデッドタイムに入れる (コマンドの実行は runCommand が数える)。
void initBLE() {
#if USE_BLE
  if (!BLE.begin()) {
    dualPrintln("### BLE: begin failed");
    return;
  }
  BLE.setLocalName(bleName);
  BLE.setDeviceName(bleName);
  nusService.addCharacteristic(nusRx);
  nusService.addCharacteristic(nusTx);
  BLE.addService(nusService);
  BLE.setAdvertisedService(nusService);
  BLE.advertise();
  bleReady = true;
#else
  dualPrintln("### BLE: ArduinoBLE library not installed (USB only)");
#endif
}

static void bleService() {
#if USE_BLE
  if (!bleReady) return;
  static uint32_t lastPollMs = 0;
  static unsigned long advRestartAtMs = 0;
  static bool wasConnected = false;
  const uint32_t nowMs = millis();
  if ((uint32_t)(nowMs - lastPollMs) < 5) return;
  lastPollMs = nowMs;

  const uint64_t t0 = micros64();
  BLE.poll();
  const bool connected = BLE.connected();
  total_deadtime_us += micros64() - t0;

  if (connected && !wasConnected) {
    bleCmdLine.len = 0;
    bleCmdLine.overflow = false;
  }
  if (!connected && wasConnected) {
    bleCmdLine.len = 0;
    bleCmdLine.overflow = false;
    advRestartAtMs = nowMs + 500;
    if (advRestartAtMs == 0) advRestartAtMs = 1;
  }
  wasConnected = connected;
  bleDeviceConnected = connected;

  if (advRestartAtMs && (long)(nowMs - advRestartAtMs) >= 0) {
    advRestartAtMs = 0;
    if (!connected) BLE.advertise();
  }

  if (connected && nusRx.written()) {
    uint8_t rx[20];
    int n = nusRx.valueLength();
    if (n > (int)sizeof(rx)) n = sizeof(rx);
    n = nusRx.readValue(rx, n);
    for (int i = 0; i < n; i++) {
      const CmdFeedResult r = cmdFeed(bleCmdLine, (char)rx[i]);
      if (r == CMD_NONE) continue;
      cmdFromBle = true;
      if (r == CMD_READY) {
        char item[CMD_BUF_SIZE];
        memcpy(item, bleCmdLine.buf, CMD_BUF_SIZE);
        runCommand(item);
      } else {
        printCmdTooLong();
      }
      cmdFromBle = false;
    }
  }
#endif
}

// ==========================================
// SD のログを USB で吸い出す (SD_LIST / SD_READ)  形式は ESP32 版と同じ
// ==========================================
static constexpr size_t SD_CHUNK = 2048;

static uint32_t crc32Update(uint32_t crc, const uint8_t* p, size_t n) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

static bool sdNameOk(const char* s) {
  const size_t n = strlen(s);
  if (n == 0 || n > 32 || s[0] == '.') return false;
  for (size_t i = 0; i < n; i++) {
    const char c = s[i];
    if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) return false;
  }
  return true;
}

static void sdList() {
  if (cmdFromBle) { dualPrintln("SDERR:USB only"); return; }
  if (!sdReady) { Serial.println("SDERR:no card (SD is OFF or not mounted)"); return; }
  File root = SD.open("/");
  if (!root || !root.isDirectory()) { Serial.println("SDERR:cannot open /"); return; }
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
}

static void sdRead(const char* arg) {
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
    if (f.seek(off)) {
      size_t want = (size_t)(size - off);
      if (want > SD_CHUNK) want = SD_CHUNK;
      n = f.read(data, want);
    }
    f.close();
  }
  if (isLog) {
    sdLogFile = SD.open(sdLogPath, FILE_WRITE);   // Arduino SD の FILE_WRITE は追記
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
  Serial.println(line);
}

// ==========================================
// 設定の保存 (フラッシュの最終セクタ)
// ==========================================
// nRF52840 のフラッシュは 1 MB。最後の 4 KB を設定専用に使う (スケッチはその手前で終わる)。
// 内容が変わらないときは消去も書き込みもしない。消去 (約 85 ms) の間 CPU が止まるので、
// 設定コマンドのときだけ呼ぶ (runCommand がデッドタイムに入れる)。
struct StoredSettings {
  uint32_t magic;
  uint32_t version;
  int32_t  sigThresh;
  int32_t  pwmDuty;
  int32_t  autoMargin;
  uint32_t beepMin, beepMax, beepMs;
  uint32_t vibMin, vibMax;
  uint8_t  sd, ext, oled, led, buzz, vib, trigMode, pad;
  char     bleName[BLE_NAME_MAX + 1];
  uint8_t  pad2[3];
  uint32_t crc;
};
static constexpr uint32_t SETTINGS_MAGIC = 0x434F5352;  // "COSR"
static constexpr uint32_t SETTINGS_VERSION = 1;
static mbed::FlashIAP flashIap;

static uint32_t settingsAddr(uint32_t* sectorSize) {
  const uint32_t end = flashIap.get_flash_start() + flashIap.get_flash_size();
  const uint32_t sect = flashIap.get_sector_size(end - 1);
  if (sectorSize) *sectorSize = sect;
  return end - sect;
}

// 構造体を引数の型に書くと、Arduino が自動で作るプロトタイプが構造体の定義より前に入ってしまうので void* で受ける。
static uint32_t settingsCrc(const void* sp) {
  return crc32Update(0, (const uint8_t*)sp, sizeof(StoredSettings) - sizeof(uint32_t));
}

void loadThresholds() {
  StoredSettings s;
  bool ok = false;
  if (flashIap.init() == 0) {
    flashIap.read(&s, settingsAddr(nullptr), sizeof(s));
    flashIap.deinit();
    ok = (s.magic == SETTINGS_MAGIC && s.version == SETTINGS_VERSION && s.crc == settingsCrc(&s));
  }
  triggerMode = TRIGGER_MODE_ANALOG_ONLY;  // いつも ANALOG で起動する
  if (!ok) { pwmDuty = PWM_DUTY_DEFAULT; return; }

  SIGNAL_THRESHOLD = s.sigThresh;
  if (SIGNAL_THRESHOLD < 0) SIGNAL_THRESHOLD = 0;
  if (SIGNAL_THRESHOLD > ADC_MAX) SIGNAL_THRESHOLD = ADC_MAX;
  pwmDuty = s.pwmDuty;
  if (pwmDuty < 0) pwmDuty = 0;
  if (pwmDuty > PWM_MAX) pwmDuty = PWM_MAX;
  autoMargin = s.autoMargin;
  if (autoMargin < 0) autoMargin = 0;
  if (autoMargin > ADC_MAX) autoMargin = ADC_MAX;
  sdEnabled = s.sd != 0;  extEnabled = s.ext != 0;  oledEnabled = s.oled != 0;
  ledEnabled = s.led != 0;  buzzerEnabled = s.buzz != 0;  vibEnabled = s.vib != 0;
  beepFreqMinHz = s.beepMin;  beepFreqMaxHz = s.beepMax;  beepMs = s.beepMs;
  if (beepFreqMinHz < 50 || beepFreqMinHz > BEEP_FREQ_LIMIT_HZ) beepFreqMinHz = 500;
  if (beepFreqMaxHz <= beepFreqMinHz || beepFreqMaxHz > BEEP_FREQ_LIMIT_HZ) beepFreqMaxHz = 4000;
  if (beepMs < 1 || beepMs > 500) beepMs = 25;
  vibMinMs = s.vibMin;  vibMaxMs = s.vibMax;
  if (vibMinMs < 1 || vibMinMs > VIB_MS_LIMIT) vibMinMs = 20;
  if (vibMaxMs <= vibMinMs || vibMaxMs > VIB_MS_LIMIT) vibMaxMs = 120;
  s.bleName[BLE_NAME_MAX] = '\0';
  if (s.bleName[0] >= 0x20 && s.bleName[0] <= 0x7E) strncpy(bleName, s.bleName, BLE_NAME_MAX);
  bleName[BLE_NAME_MAX] = '\0';
}

void saveThresholds() {
  StoredSettings s;
  memset(&s, 0, sizeof(s));
  s.magic = SETTINGS_MAGIC;  s.version = SETTINGS_VERSION;
  s.sigThresh = SIGNAL_THRESHOLD;  s.pwmDuty = pwmDuty;  s.autoMargin = autoMargin;
  s.beepMin = beepFreqMinHz;  s.beepMax = beepFreqMaxHz;  s.beepMs = (uint32_t)beepMs;
  s.vibMin = vibMinMs;  s.vibMax = vibMaxMs;
  s.sd = sdEnabled;  s.ext = extEnabled;  s.oled = oledEnabled;
  s.led = ledEnabled;  s.buzz = buzzerEnabled;  s.vib = vibEnabled;
  s.trigMode = (uint8_t)triggerMode;
  strncpy(s.bleName, bleName, BLE_NAME_MAX);
  s.crc = settingsCrc(&s);

  if (flashIap.init() != 0) { dualPrintln("### SETTINGS: flash init failed"); return; }
  uint32_t sect = 0;
  const uint32_t addr = settingsAddr(&sect);
  StoredSettings cur;
  flashIap.read(&cur, addr, sizeof(cur));
  if (memcmp(&cur, &s, sizeof(s)) != 0) {
    const uint32_t page = flashIap.get_page_size();
    static uint8_t buf[256];
    uint32_t len = ((uint32_t)sizeof(s) + page - 1) / page * page;
    if (len > sizeof(buf)) len = sizeof(buf);
    memset(buf, 0xFF, sizeof(buf));
    memcpy(buf, &s, sizeof(s));
    if (flashIap.erase(addr, sect) != 0 || flashIap.program(buf, addr, len) != 0) {
      dualPrintln("### SETTINGS: flash write failed");
    }
  }
  flashIap.deinit();
}

void printThresholds() {
  char buf[48];
  snprintf(buf, sizeof(buf), "THRESH:%d DUTY:%d", SIGNAL_THRESHOLD, pwmDuty);
  dualPrintln(buf);
}

void printTriggerMode() {
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) dualPrintln("MODE:ANALOG");
  else if (triggerMode == TRIGGER_MODE_DUAL)   dualPrintln("MODE:DUAL");
  else                                         dualPrintln("MODE:DIGITAL");
}

// ==========================================
// Threshold calibration
// ==========================================
void scopeHoldReset() {
  digitalWrite(TRIG_RESET, HIGH);
  delayMicroseconds(TRIG_RESET_PULSE_US);
  digitalWrite(TRIG_RESET, LOW);
}

void calibrateThreshold(int samples, int margin) {
  // A0 はピークホールド出力。ラッチしたままだと前回の波高を測ってしまうので、放電してから測る。
  scopeHoldReset();
  delay(5);

  int minValue = ADC_MAX;
  int maxValue = 0;
  for (int i = 0; i < samples; i++) {
    int v = analogRead(SELF_SIG_IN);
    if (v < minValue) minValue = v;
    if (v > maxValue) maxValue = v;
    delay(10);
  }
  SIGNAL_THRESHOLD = maxValue + margin;
  if (SIGNAL_THRESHOLD < 0) SIGNAL_THRESHOLD = 0;
  if (SIGNAL_THRESHOLD > ADC_MAX) SIGNAL_THRESHOLD = ADC_MAX;

  char buf[96];
  snprintf(buf, sizeof(buf), "### Auto-threshold calib: min=%d max=%d margin=%d -> thr=%d",
           minValue, maxValue, margin, SIGNAL_THRESHOLD);
  dualPrintln(buf);
}

void applyThresholdPwm() {
  if (pwmDuty < 0) pwmDuty = 0;
  if (pwmDuty > PWM_MAX) pwmDuty = PWM_MAX;
  if (pwmThr) pwmThr->write((float)pwmDuty / (float)PWM_MAX);
}

void applyTriggerMode() {
  triggerFlag = false;
  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) {
    if (triggerIsrAttached) {
      detachInterrupt(digitalPinToInterrupt(TRIGGER_IN));
      triggerIsrAttached = false;
    }
  } else if (!triggerIsrAttached) {
    attachInterrupt(digitalPinToInterrupt(TRIGGER_IN), onTriggerISR, RISING);
    triggerIsrAttached = true;
  }
}

static uint32_t measureCompRate(uint32_t windowMs) {
  const uint32_t e0 = compEdgeCount;
  delay(windowMs);
  const uint32_t e1 = compEdgeCount;
  return (uint32_t)(((uint64_t)(e1 - e0) * 1000ULL) / windowMs);
}

int autoPwm(uint32_t targetRate) {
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
    applyThresholdPwm();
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
    dualPrintln("### AUTO_PWM: no noise ridge (comparator never chattered). "
                "check D2->comparator path or input; using default duty.");
    chosen = PWM_DUTY_DEFAULT;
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
  applyThresholdPwm();
  delay(AUTO_PWM_SETTLE_MS);
  const uint32_t finalRate = measureCompRate(AUTO_PWM_WINDOW_MS);

  char b[128];
  snprintf(b, sizeof(b), "### AUTO_PWM done: duty=%d comp_rate=%lu/s (noise peak=%lu/s, target<=%lu/s)",
           chosen, (unsigned long)finalRate, (unsigned long)peakRate, (unsigned long)targetRate);
  dualPrintln(b);

  applyTriggerMode();
  triggerFlag = false;
  return chosen;
}

void updateBme() {
  if (!bmeReady) return;
  float t = bme.readTemperature();
  if (!isnan(t)) temperatureC = t;
  float h = bme.readHumidity();
  if (!isnan(h)) humidityPct = h;
  pressureHPa = bme.readPressure() / 100.0f;
}

// ==========================================
// Trigger ISR
// ==========================================
// 最初のエッジの時刻だけ残す。32 ビットの micros() を loop 側で 64 ビットに直す。
void onTriggerISR() {
  if (!triggerFlag) trigEdgeUs32 = micros();
  triggerFlag = true;
  compEdgeCount++;
}

// ==========================================
// 時刻 / 版
// ==========================================
void printVersion() {
  char buf[64];
  snprintf(buf, sizeof(buf), "VER:FW=%s BOARD=%s BUILD=%s", FW_VERSION, FW_BOARD, FW_BUILD);
  dualPrintln(buf);
}

// "TIME:<utc_epoch_s> SRC:PC|NONE"（GPS は無い）
void printTime() {
  char buf[48];
  if (pcTimeSet) {
    const uint64_t utcMs = pcTimeAnchorMs + (micros64() - pcTimeAnchorUs) / 1000ULL;
    snprintf(buf, sizeof(buf), "TIME:%lu SRC:PC", (unsigned long)(utcMs / 1000ULL));
  } else {
    snprintf(buf, sizeof(buf), "TIME:0 SRC:NONE");
  }
  dualPrintln(buf);
}

void logPcTime() {
  if (!pcTimeSet) return;
  const uint64_t now = micros64();
  const uint64_t utcUsNow = pcTimeAnchorMs * 1000ULL + (now - pcTimeAnchorUs);
  const uint64_t nextSec = utcUsNow / 1000000ULL + 1ULL;
  const uint64_t tAt = now + (nextSec * 1000000ULL - utcUsNow);
  char buf[80];
  // %llu に頼らず手で組む (newlib-nano の printf は long long を扱えないことがある)
  char num[24];
  uint64_t v = tAt - start_time_us;
  int k = 0;
  char tmp[24];
  do { tmp[k++] = (char)('0' + (v % 10)); v /= 10; } while (v);
  int j = 0;
  while (k) num[j++] = tmp[--k];
  num[j] = '\0';
  snprintf(buf, sizeof(buf), "### TIME %s %lu src=PC", num, (unsigned long)nextSec);
  dualPrintln(buf);
}

// ==========================================
// イベント行の組み立て (float / 64 ビットの printf を使わない)
// ==========================================
static size_t putU64(char* b, size_t i, uint64_t v) {
  char t[24];
  int n = 0;
  do { t[n++] = (char)('0' + (v % 10)); v /= 10; } while (v);
  while (n) b[i++] = t[--n];
  return i;
}
static size_t putInt(char* b, size_t i, long v) {
  if (v < 0) { b[i++] = '-'; v = -v; }
  return putU64(b, i, (uint64_t)v);
}
static size_t putF1(char* b, size_t i, float v) {
  if (isnan(v)) { b[i++] = 'n'; b[i++] = 'a'; b[i++] = 'n'; return i; }
  if (v < 0) { b[i++] = '-'; v = -v; }
  long x = (long)(v * 10.0f + 0.5f);
  i = putU64(b, i, (uint64_t)(x / 10));
  b[i++] = '.';
  b[i++] = (char)('0' + (x % 10));
  return i;
}
static size_t putNan(char* b, size_t i) { b[i++] = 'n'; b[i++] = 'a'; b[i++] = 'n'; return i; }
static size_t putSp(char* b, size_t i) { b[i++] = ' '; return i; }

// ==========================================
// イベント処理
// ==========================================
void handleTriggerEvent(bool fromDigitalTrigger, uint64_t tEdgeUs) {
  const uint64_t measurement_t1 = micros64();

  int dig[3] = {0, 0, 0};
  int ana[3] = {0, 0, 0};

  if (extEnabled) {
    digitalWrite(COIN_OUT_PIN, HIGH);
    coinOffUs = micros() + COIN_OUT_PULSE_US;
    coinActive = true;
    delayMicroseconds(COIN_SYNC_DELAY_US);
    for (int i = 0; i < 3; i++) dig[i] = digitalRead(DIG_IN_PINS[i]);
  }

  delayMicroseconds(ADC_SAMPLE_DELAY_US);
  adc = analogRead(SELF_SIG_IN);
  if (fromDigitalTrigger && adc < SIGNAL_THRESHOLD) {
    scopeHoldReset();
    total_deadtime_us += micros64() - measurement_t1;
    return;
  }

  if (extEnabled) {
    for (int i = 0; i < 3; i++) ana[i] = analogRead(ANA_IN_PINS[i]);
  }

  // 波高の対数 x (0 = しきい値, 1 = ADC 最大) をブザー(音程)と振動(時間)で共用する。
  int thr = (SIGNAL_THRESHOLD > 1) ? SIGNAL_THRESHOLD : 1;
  float x = 0.0f;
  if (adc > thr && ADC_MAX > thr) {
    x = (logf((float)adc) - logf((float)thr)) / (logf((float)ADC_MAX) - logf((float)thr));
    if (x < 0.0f) x = 0.0f; else if (x > 1.0f) x = 1.0f;
  }

  if (buzzerEnabled) {
    unsigned int f = beepFreqMinHz;
    if (beepFreqMaxHz > beepFreqMinHz) {
      f = (unsigned int)(beepFreqMinHz * expf(x * logf((float)beepFreqMaxHz / (float)beepFreqMinHz)) + 0.5f);
    }
    buzzStart(f, beepMs);
  }

  if (vibEnabled) {
    unsigned int vibDur = vibMinMs;
    if (vibMaxMs > vibMinMs) {
      vibDur = (unsigned int)(vibMinMs * expf(x * logf((float)vibMaxMs / (float)vibMinMs)) + 0.5f);
    }
    digitalWrite(VIB_PIN, HIGH);
    unsigned long vibOff = millis() + vibDur;
    if (!vibOffMs || (long)(vibOff - vibOffMs) > 0) vibOffMs = vibOff;
  }

  scopeHoldReset();
  count++;

  if (ledEnabled) {
    digitalWrite(LED_PIN, HIGH);
    ledOffMs = millis() + LED_BLINK_MS;
  }

  const uint64_t tEv = tEdgeUs ? tEdgeUs : micros64();
  const uint64_t evTime = tEv > start_time_us ? tEv - start_time_us : 0ULL;

  // "count Time adc deadtime T H P dig1..3 ana1..3 PPS_UTC PPS_dt PPS_period Lat Lon"
  // GPS は無いので PPS 3 列は 0 0 0、Lat / Lon は nan。
  char eb[256];
  size_t i = 0;
  i = putU64(eb, i, count);           i = putSp(eb, i);
  i = putU64(eb, i, evTime);          i = putSp(eb, i);
  i = putInt(eb, i, adc);             i = putSp(eb, i);
  i = putU64(eb, i, total_deadtime_us); i = putSp(eb, i);
  i = putF1(eb, i, temperatureC);     i = putSp(eb, i);
  i = putF1(eb, i, humidityPct);      i = putSp(eb, i);
  i = putF1(eb, i, pressureHPa);      i = putSp(eb, i);
  for (int k = 0; k < 3; k++) { i = putInt(eb, i, dig[k]); i = putSp(eb, i); }
  for (int k = 0; k < 3; k++) { i = putInt(eb, i, ana[k]); i = putSp(eb, i); }
  i = putInt(eb, i, 0); i = putSp(eb, i);
  i = putInt(eb, i, 0); i = putSp(eb, i);
  i = putInt(eb, i, 0); i = putSp(eb, i);
  i = putNan(eb, i);    i = putSp(eb, i);
  i = putNan(eb, i);
  eb[i] = '\0';
  dualPrintln(eb);

  total_deadtime_us += micros64() - measurement_t1;
}

// ==========================================
// Display
// ==========================================
void updateDisplay() {
  const uint64_t OLED_t1 = micros64();
  if (bmeReady) updateBme();

  uint64_t total_time_us = (micros64() - start_time_us) - total_deadtime_us;
  float count_average = 0.0f;
  float count_std = 0.0f;
  if (count > 0 && total_time_us > 0) {
    float total_time_s = (float)(total_time_us / 1000ULL) / 1000.0f;
    count_average = count / total_time_s;
    count_std = sqrtf((float)count) / total_time_s;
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
  snprintf(time_str, sizeof(time_str), "%lu:%02d:%02d", (unsigned long)hours, minutes, seconds);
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

  total_deadtime_us += micros64() - OLED_t1 + 73UL;
}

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

// ==========================================
// setup / loop
// ==========================================
void setup() {
  analogReadResolution(ADC_BITS);

  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 1500)) { delay(10); }
  delay(200);
  if (Serial) Serial.println(F("\nBooting v2 (Nano 33 BLE)..."));

  pinMode(TRIGGER_IN, INPUT);
  pinMode(TRIG_RESET, OUTPUT);
  digitalWrite(TRIG_RESET, LOW);
  pinMode(COIN_OUT_PIN, OUTPUT);
  digitalWrite(COIN_OUT_PIN, LOW);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(VIB_PIN, OUTPUT);
  digitalWrite(VIB_PIN, LOW);
  for (int i = 0; i < 3; i++) pinMode(DIG_IN_PINS[i], INPUT);

  // D2: しきい値 PWM (40 kHz)。D1: ブザー (鳴らすときだけ周波数を変えて 50% duty)。
  pwmThr = new mbed::PwmOut(digitalPinToPinName(PWM_THRESH));
  pwmThr->period_us(PWM_PERIOD_US);
  pwmThr->write(0.0f);
  pwmBuzz = new mbed::PwmOut(digitalPinToPinName(BUZZER_PIN));
  pwmBuzz->period_us(250);
  pwmBuzz->write(0.0f);

  loadThresholds();
  applyThresholdPwm();
  if (Serial) Serial.println(F("### Auto-calibrating threshold on boot..."));
  calibrateThreshold(100, autoMargin);
  saveThresholds();
  applyThresholdPwm();

  initBLE();
  if (sdEnabled) initSdLogging();
  Wire.begin();
  Wire.setClock(400000);

  if (OLED == 1) {
    if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
      display.setRotation(2);
      OpeningScreen();
      delay(2000);
      display.setTextSize(1);
    } else if (Serial) {
      Serial.println(F("OLED Error: display.begin failed."));
    }
  }

  if (bme.begin(0x76, &Wire) || bme.begin(0x77, &Wire)) {
    bmeReady = true;
    if (Serial) Serial.println(F("BME280: OK"));
    updateBme();
  } else {
    bmeReady = false;
    if (Serial) Serial.println(F("BME280: not found"));
  }

  applyTriggerMode();
  printBootHeader();

  if (OLED == 1 && oledEnabled) updateDisplay();
  delay(900);
  start_time_us = micros64();
  lastDisplayMs = millis();
}

void loop() {
  unsigned long now = millis();
  micros64();   // 32 ビットの桁上がり (約 71.6 分) を取りこぼさない

  if (ledOffMs && (long)(now - ledOffMs) >= 0) {
    digitalWrite(LED_PIN, LOW);
    ledOffMs = 0;
  }
  if (vibOffMs && (long)(now - vibOffMs) >= 0) {
    digitalWrite(VIB_PIN, LOW);
    vibOffMs = 0;
  }
  if (buzzOffMs && (long)(now - buzzOffMs) >= 0) {
    buzzStop();
  }
  if (coinActive && (int32_t)(micros() - coinOffUs) >= 0) {
    digitalWrite(COIN_OUT_PIN, LOW);
    coinActive = false;
  }

  processSerialCommand();
  bleService();

  if (bmeReady && (lastTempReadMs == 0 || now - lastTempReadMs >= TEMP_READ_INTERVAL_MS)) {
    lastTempReadMs = now;
    updateBme();
  }

  if (triggerMode == TRIGGER_MODE_ANALOG_ONLY) {
    int analogNow = analogRead(SELF_SIG_IN);
    if (analogNow >= SIGNAL_THRESHOLD) {
      if (analogArmed) {
        const uint64_t tDetect = micros64();
        handleTriggerEvent(false, tDetect);
        analogArmed = false;
      }
    } else {
      analogArmed = true;
    }
  } else if (triggerFlag) {
    // ISR が残した 32 ビットの時刻を 64 ビットに直す (遅れは 71 分未満)。
    const uint32_t edge32 = trigEdgeUs32;
    const uint64_t tEdge = micros64() - (uint32_t)(micros() - edge32);
    handleTriggerEvent(triggerMode == TRIGGER_MODE_DUAL, tEdge);
    triggerFlag = false;
  }

  if (OLED == 1 && oledEnabled) {
    if (now - lastDisplayMs >= DISPLAY_INTERVAL_MS) {
      lastDisplayMs = now;
      updateDisplay();
    }
  }
}
