/*
  MUON BREAD 1 チャンネル用スケッチ（バージョン 1・2・3 共通）

  ボード   : ESP32-S3-Nano（ESP32-S3）
  開発環境 : Arduino IDE + esp32 コア 3.x。追加のライブラリは要らない
             ボード「ESP32S3 Dev Module」、USB CDC On Boot「Enabled」（初期値は Disabled）。ほかは初期値のまま
             （「Arduino Nano ESP32」を選んでも動く。ピンの番号は自動で合わせる）
  画面     : https://accel-kitchen.com/app/cosmicray-monitor/muon-bread/（Chrome か Edge）。シリアルモニタでも使える（115200、HELP で一覧）

  回路の違い
    バージョン 1・2 : 昇圧（MC34063A）+ MCP6004。回路は同じで、部品の置き場所だけが違う。しきい値は 36 mV
    バージョン 3    : 9 V 電池 3 本 + MCP6022。A3 で電池の電圧を読み、しきい値を合わせる
    どの版かは SET_BOARD:V1 / V2 / V3 で 1 回だけ教える（電源を切っても覚えている）

  使うピン : A0（GPIO1）= SIG（増幅の出力。配線の点検と波形の表示に使う）、A1（GPIO2）= PEAK（波高を保つ点）、
             D2（GPIO5）= RST（PEAK を空にする）、D3（GPIO6）= TEST（試験パルス）、A3（GPIO4）= 電池の電圧（V3 だけ）

  イベント 1 件につき 1 行（空白区切り）
    番号 時刻[us] ADC[mV] 不感時間の合計[us] 波高[mV] ベース[mV] しきい値[mV] 電池[V]
    ADC は波高を整数にしたもの（v2 の解析ページ plotter.html が読む列）。電池は V3 以外は nan

  オシロスコープ（SET_SCOPE:ON の間。数えるのは止まり、止まった時間は不感時間に足す）
    命令と行の形は v2 のスケッチと同じ。値は mV。入力は 0 = SIG（A0）、1 = PEAK（A1）
      WF,番号,ms,U,トリガー前の点数,全点数,点の間隔[ns],値…
      WF,番号,ms,M,トリガー前の点数,全点数,点の間隔[ns],入力のビット,トリガーした入力（連続は 9）,SIG の値…,PEAK の値…
    「トリガー」は、基線からの高さがしきい値を超えたときに 1 本。PEAK はいまのしきい値、SIG は SET_SCOPE_THR:0,<mV>
*/
#include <Arduino.h>
#include <Preferences.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp32-hal-periman.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_timer.h"

#if !CONFIG_IDF_TARGET_ESP32S3
#error "ESP32-S3 用のスケッチです。ボードは「ESP32S3 Dev Module」を選んでください。"
#endif
#if !ARDUINO_USB_CDC_ON_BOOT
#error "ツール → USB CDC On Boot を Enabled にしてください（Disabled だと USB に何も出ません）。"
#endif

static const char *FW_VERSION = "1.2.0";
static const char *FW_BUILD = "2026-12-29";

// 「ESP32S3 Dev Module」では GPIO の番号、「Arduino Nano ESP32」では Arduino 式の番号（D2 = 2）になる
#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
const uint8_t PIN_SIG = A0, PIN_PEAK = A1, PIN_VBAT = A3, PIN_RST = D2, PIN_TEST = D3;
#else
const uint8_t PIN_SIG = 1, PIN_PEAK = 2, PIN_VBAT = 4, PIN_RST = 5, PIN_TEST = 6;
#endif

// ---------------------------------------------------------------- 決めごと
const float THRESH_V12 = 36.0f;            // V1・V2 のしきい値 [mV]（約 25 光電子）
const float VBAT_DIV = 11.0f;              // V3 の分圧 R21 1M、R22 100k
const uint32_t RESET_EVERY_US = 1000;      // 雑音の山が溜まらないよう、この間隔で PEAK を空にする
const uint32_t RESET_PULSE_US = 20;
const uint32_t BAT_EVERY_MS = 10000;
const int NOISE_BINS = 160;                // 雑音の分布。1 mV 刻み、最後の 1 本は「それ以上」

// V3 のしきい値 [mV]: 27.0 V で 25 mV（約 20 光電子）、28.5 V で 49 mV（約 25 光電子）。tools/sim_v3.py の計算
float thresholdForBattery(float v) { return 25.0f + 16.0f * (constrain(v, 27.0f, 29.2f) - 27.0f); }

// ---------------------------------------------------------------- 状態
Preferences prefs;
uint8_t board = 0;                         // 0 = まだ教わっていない、1〜3 = バージョン
bool a3HasCap = false;                     // A3 に C21（100 nF）が付いている = V3 らしい
float thrSetMv = -1;                       // 手で決めたしきい値。負なら自動
float vbatCal = 1.0f;                      // テスターの値 ÷ 読みの値

float baseMv = 0, thrMv = THRESH_V12, vbat = NAN;
uint32_t count = 0;
int64_t startUs = 0, deadUs = 0, lastResetUs = 0;
uint32_t readUs = 50;                      // PEAK を 1 回読むのにかかる時間（実測）
uint32_t lastBatMs = 0;
const char *batState = "NONE";

uint32_t noiseHist[NOISE_BINS];
int64_t noiseT0 = 0, noiseDead0 = 0;

bool scopeOn = false;                      // オシロを開いている間は数えない
int64_t scopeFromUs = 0, scopeStoppedUs = 0;
// 不感時間の合計。オシロを開いている間の分も、開いている最中から入れる
int64_t deadNow() { return deadUs + (scopeOn ? esp_timer_get_time() - scopeFromUs : 0); }

bool isV3() { return board == 3; }

// ---------------------------------------------------------------- ADC
// PEAK は 6 dB（満点 約 1.75 V）、電池は 11 dB で読む。Arduino の analogReadMilliVolts は換算を ADC ごとに
// 1 つしか持たず、2 つを混ぜると値がずれるので、PEAK の換算表はここで別に作る。
float mvTable[33];                         // PEAK（6 dB）: ADC の値 0, 128, …, 4096 に対する mV
float scSigTable[33], scPeakTable[33];     // オシロで使う SIG と PEAK（どちらも 11 dB。連続変換は、入力ごとに減衰を変えられない）
bool adcCalibrated = false;

bool buildTable(float *tab, adc_channel_t chan, adc_atten_t atten, float fullMv) {
  adc_cali_handle_t h = nullptr;
  adc_cali_curve_fitting_config_t cfg = {};
  cfg.unit_id = ADC_UNIT_1;
  cfg.chan = chan;
  cfg.atten = atten;
  cfg.bitwidth = ADC_BITWIDTH_12;
  const bool ok = adc_cali_create_scheme_curve_fitting(&cfg, &h) == ESP_OK;
  for (int i = 0; i <= 32; i++) {
    int mv = 0;
    if (ok && adc_cali_raw_to_voltage(h, min(i * 128, 4095), &mv) == ESP_OK) tab[i] = mv;
    else tab[i] = i * 128 * (fullMv / 4095.0f);           // 換算の値が無いボード: 公称値
  }
  if (h) adc_cali_delete_scheme_curve_fitting(h);
  return ok;
}

float tableMv(const float *tab, float raw) {
  int i = constrain((int)(raw / 128.0f), 0, 31);
  return tab[i] + (tab[i + 1] - tab[i]) * (raw / 128.0f - i);
}

float rawToMv(float raw) { return tableMv(mvTable, raw); }

float readPeak(int n = 1) {
  uint32_t s = 0;
  for (int i = 0; i < n; i++) s += analogRead(PIN_PEAK);
  return rawToMv((float)s / n);
}

// ---------------------------------------------------------------- PEAK を空にする
// D2 はオープンドレイン。LOW で R13 を通して C8 を放電し、HIGH で離す
void resetPeak() {
  digitalWrite(PIN_RST, LOW);
  delayMicroseconds(RESET_PULSE_US);
  digitalWrite(PIN_RST, HIGH);
  lastResetUs = esp_timer_get_time();
}

void measureBase() {                       // ベースを測り直す（約 50 ms）
  float s = 0;
  for (int i = 0; i < 200; i++) {
    resetPeak();
    s += readPeak();                       // 離してすぐ読む。待つほど雑音の山が溜まって高く出る
    delayMicroseconds(150);
  }
  baseMv = s / 200;
}

// イベントのあと、PEAK がしきい値の半分より下に戻るまで空にし続ける（1 つの山を 2 回数えないため）
void rearm() {
  for (int i = 0; i < 60; i++) {
    resetPeak();
    if (readPeak() - baseMv < thrMv * 0.5f) return;
  }
  // 戻らない = ベースそのものが動いた。測り直さないと、いつまでもイベントが出続ける
  float old = baseMv;
  measureBase();
  Serial.printf("### WARN: baseline moved %.1f -> %.1f mV\n", old, baseMv);
}

// ---------------------------------------------------------------- しきい値と電池
void updateThreshold() {
  if (thrSetMv >= 0) thrMv = thrSetMv;
  else thrMv = isV3() ? thresholdForBattery(vbat) : THRESH_V12;
}

float readBatteryUncal() {
  digitalWrite(PIN_RST, LOW);              // ADC が別のピンを読んだ直後は PEAK が少し動くので、空にしたまま読む
  float s = 0;
  for (int i = 0; i < 16; i++) s += analogReadMilliVolts(PIN_VBAT);
  readPeak(2);
  resetPeak();
  return s / 16 / 1000 * VBAT_DIV;
}

void printBattery() {
  if (!isV3()) { Serial.println("BAT:NONE"); return; }
  Serial.printf("BAT:%.2f CAL=%.4f STATE=%s\n", vbat, vbatCal, batState);
}

void updateBattery() {
  lastBatMs = millis();
  if (!isV3()) { vbat = NAN; batState = "NONE"; updateThreshold(); return; }
  vbat = readBatteryUncal() * vbatCal;
  updateThreshold();
  const char *s = vbat < 5 ? "OFF" : vbat < 27.0f ? "LOW" : vbat > 29.5f ? "HIGH" : "OK";
  if (strcmp(s, batState) != 0) {
    batState = s;
    printBattery();
    if (*s == 'L') Serial.println("### 電池が 27.0 V より低い。3 本とも替える");
    if (*s == 'H') Serial.println("### 電池の電圧が高すぎる。電池を外して種類を確かめる");
    if (vbat < 5) Serial.println("### 電池スイッチが「切」か、電池がつながっていない");
  }
}

// A3 に 100 nF（V3 の C21）が付いているかを見る。弱い力で空にしてからプルアップすると、
// コンデンサがあれば 20 us では上がらず、何もつながっていなければすぐ上がる
bool checkA3Cap() {
  gpio_num_t g = (gpio_num_t)digitalPinToGPIONumber(PIN_VBAT);
  pinMode(PIN_VBAT, OUTPUT);
  gpio_set_drive_capability(g, GPIO_DRIVE_CAP_0);
  digitalWrite(PIN_VBAT, LOW);
  delay(2);
  pinMode(PIN_VBAT, INPUT_PULLUP);
  delayMicroseconds(20);
  bool cap = digitalRead(PIN_VBAT) == LOW;
  pinMode(PIN_VBAT, INPUT);
  delay(50);                               // V3 では C21 が元の電圧に戻るのを待つ
  return cap;
}

// ---------------------------------------------------------------- 出力
int64_t nowUs() { return esp_timer_get_time() - startUs; }

const char *boardName() { return board == 1 ? "V1" : board == 2 ? "V2" : board == 3 ? "V3" : "NONE"; }

void printVersion() {
  Serial.printf("VER:FW=%s BOARD=%s A3=%s ADCCAL=%d BUILD=%s\n", FW_VERSION, boardName(), a3HasCap ? "CAP" : "OPEN",
                adcCalibrated, FW_BUILD);
}

void printThreshold() { Serial.printf("THRESH:%.1f MODE=%s\n", thrMv, thrSetMv >= 0 ? "MANUAL" : "AUTO"); }

void printStat() {
  Serial.printf("STAT:T=%lld N=%lu DEAD=%lld BASE=%.1f THR=%.1f VBAT=%.2f READ=%lu\n", (long long)nowUs(), (unsigned long)count,
                (long long)deadNow(), baseMv, thrMv, vbat, (unsigned long)readUs);
}

// 1 ms ごとの PEAK の最大の分布。「しきい値をここに置いたら毎秒いくつ鳴るか」が分かる
void printNoise() {
  int last = NOISE_BINS - 1;
  while (last > 0 && noiseHist[last] == 0) last--;
  int64_t live = (nowUs() - noiseT0) - (deadNow() - noiseDead0);
  Serial.printf("NOISE:LIVE=%lld N=", (long long)live);
  for (int i = 0; i <= last; i++) Serial.printf(i ? ",%lu" : "%lu", (unsigned long)noiseHist[i]);
  Serial.println();
}

void clearNoise() {
  memset(noiseHist, 0, sizeof(noiseHist));
  noiseT0 = nowUs();
  noiseDead0 = deadNow();
}

void addNoise(float mv) { noiseHist[constrain((int)mv, 0, NOISE_BINS - 1)]++; }

void printHeader() {
  Serial.println("### MUON BREAD 1ch");
  Serial.printf("### Firmware: FW=%s BOARD=%s BUILD=%s\n", FW_VERSION, boardName(), FW_BUILD);
  if (!board) Serial.println("### どのバージョンか未設定。SET_BOARD:V1 / SET_BOARD:V2 / SET_BOARD:V3 のどれかを送る");
  if (board && isV3() != a3HasCap) Serial.printf("### WARN: BOARD=%s だが、A3 の様子は %s に見える\n", boardName(), a3HasCap ? "V3" : "V1 か V2");
  if (!adcCalibrated) Serial.println("### WARN: ADC の換算の値がこのボードに無い。mV は目安");
  Serial.println("### Event Time[us] ADC[mV] Deadtime[us] Height[mV] Base[mV] Thr[mV] Vbat[V]");
}

void resetCounters() {
  count = 0;
  deadUs = 0;
  startUs = esp_timer_get_time();
  if (scopeOn) scopeFromUs = startUs;
  clearNoise();
}

// ---------------------------------------------------------------- 試験パルス
// D3 を LOW → HIGH にすると C3（4.7 pF）を通して 15.5 pC が入る。計数には入れない
void testPulses(int n) {
  const uint32_t waitUs = isV3() ? 10 : 20;
  float s = 0, s2 = 0, lo = 1e9f, hi = -1e9f, z = 0;
  for (int i = 0; i < n; i++) {
    digitalWrite(PIN_TEST, LOW);
    delay(5);                              // 下げたときの逆向きの山が収まるのを待つ
    resetPeak();
    delayMicroseconds(waitUs);
    z += readPeak(4) - baseMv;             // パルスなし（比べるため）
    resetPeak();
    delayMicroseconds(5);
    digitalWrite(PIN_TEST, HIGH);
    delayMicroseconds(waitUs);
    float h = readPeak(4) - baseMv;
    Serial.printf("TP:%d %.1f\n", i + 1, h);
    s += h;
    s2 += h * h;
    lo = min(lo, h);
    hi = max(hi, h);
    delay(5);
  }
  digitalWrite(PIN_TEST, LOW);
  delay(5);
  rearm();
  float m = s / n;
  Serial.printf("TEST:N=%d MEAN=%.1f SD=%.1f MIN=%.1f MAX=%.1f OFF=%.1f\n", n, m, sqrtf(max(0.0f, s2 / n - m * m)), lo, hi, z / n);
}

// ---------------------------------------------------------------- 配線の点検
// SIG と D2 は 11 dB（初期値、約 3.1 V まで）のまま analogReadMilliVolts で読む。電池と同じ換算なので混ざらない
float readMv(uint8_t pin, int n, float *pp = nullptr) {
  float s = 0, lo = 1e9f, hi = -1e9f;
  for (int i = 0; i < n; i++) {
    const float v = analogReadMilliVolts(pin);
    s += v;
    lo = min(lo, v);
    hi = max(hi, v);
  }
  if (pp) *pp = hi - lo;
  return s / n;
}

// マイコンの中の弱い抵抗（約 45 kΩ）で GND へ引く。何かが電圧を作っていれば変わらず、どこにもつながっていなければ 0 V になる
void weakPull(uint8_t pin, bool on) {
  const gpio_num_t g = (gpio_num_t)digitalPinToGPIONumber(pin);
  if (on) {                                // ピンがどちらの切り替え（デジタル / RTC）になっていても効くように、両方かける
    gpio_pulldown_en(g);
    rtc_gpio_pulldown_en(g);
  } else {
    gpio_pulldown_dis(g);
    rtc_gpio_pulldown_dis(g);
  }
}

float readPeakFresh() {                    // 空にした直後の PEAK
  resetPeak();
  delayMicroseconds(100);
  return readPeak(16);
}

void printVolt() {
  const float sig = readMv(PIN_SIG, 16);
  Serial.printf("VOLT:SIG=%.0f PEAK=%.0f\n", sig, readPeakFresh());
}

// 測った値だけを返す。判定はコンソールがする
void wiringCheck() {
  float pp = 0;
  const float sig = readMv(PIN_SIG, 64, &pp);
  weakPull(PIN_SIG, true);
  delay(2);
  const float sigPull = readMv(PIN_SIG, 16);
  weakPull(PIN_SIG, false);

  delay(2);
  const float peak = readPeakFresh();
  weakPull(PIN_PEAK, true);
  delay(2);
  const float peakPull = readPeak(16);
  weakPull(PIN_PEAK, false);

  // D2 を弱い力で HIGH にする。D2 → R13 → PEAK → A1 がつながっていれば、PEAK が上がる
  const gpio_num_t rst = (gpio_num_t)digitalPinToGPIONumber(PIN_RST);
  pinMode(PIN_RST, OUTPUT);
  gpio_set_drive_capability(rst, GPIO_DRIVE_CAP_0);
  digitalWrite(PIN_RST, HIGH);
  delayMicroseconds(200);
  const float d2High = readPeak(4);
  pinMode(PIN_RST, OUTPUT_OPEN_DRAIN);
  gpio_set_drive_capability(rst, GPIO_DRIVE_CAP_DEFAULT);
  const float d2Low = readPeakFresh();

  // D2 を離して電圧を読む。つながっていれば、弱く引いても PEAK の電圧が見える
  pinMode(PIN_RST, INPUT);
  analogReadMilliVolts(PIN_RST);
  weakPull(PIN_RST, true);
  delay(2);
  const float d2Pin = readMv(PIN_RST, 16);
  weakPull(PIN_RST, false);
  pinMode(PIN_RST, OUTPUT_OPEN_DRAIN);
  digitalWrite(PIN_RST, HIGH);

  delay(5);
  measureBase();
  Serial.printf("CHECK:SIG=%.0f PP=%.0f SIGPD=%.0f PEAK=%.0f PEAKPD=%.0f D2HI=%.0f D2LO=%.0f D2PIN=%.0f\n",
                sig, pp, sigPull, peak, peakPull, d2High, d2Low, d2Pin);
}

// ---------------------------------------------------------------- オシロスコープ
// ADC を連続変換にして 2 つの入力を順に読み、リングに溜めて、条件がそろった所の窓を 1 本の行で送る
const int SC_PRE = 32, SC_POST = 128, SC_N = SC_PRE + 1 + SC_POST;
const uint32_t SC_FS_HZ = 83333;           // 全部の入力の合計。1 入力なら 12 us ごと、2 入力なら 24 us ごと
const size_t SC_RING = 2048;
const int SC_SETTLE = 512;                 // 開き始めに基線を測る点数。この間は PEAK を空にしたままにする
const uint32_t SC_PEAK_RESET_US = 10000;   // 何も取り込んでいないとき、この間隔で PEAK を空にする

adc_continuous_handle_t scAdc = nullptr;
uint8_t scMask = 3, scSlots = 2, scSlotCh[2];   // 入力のビット（1 = SIG、2 = PEAK）
bool scFree = false, scSync = false;
uint32_t scRate = 3;                       // 1 秒に送る本数の上限
float scRearm = 10, scSigLevel = 36;       // 再アーム（しきい値からいくつ下か）と、SIG のトリガー水準 [mV]
uint16_t scRing[2][SC_RING];
uint64_t scCnt[2];
float scBase[2], scBaseSum[2];             // [0] = SIG、[1] = PEAK [mV]
bool scArmed[2];
uint32_t scArmedMs, scEmitted, scLastEmitMs, scEnterMs, scDataMs, scBaseMs;
int scPendSlot = -1;                       // トリガーして、後ろの点がそろうのを待っている入力
uint64_t scPendG;
int64_t scSyncUs, scTestOffUs;

float scopeMv(int ch, uint16_t raw) { return tableMv(ch ? scPeakTable : scSigTable, raw); }

bool scopeAdcStart() {
  // analogRead が作った 1 回読みの ADC を手放す（握ったままだと、連続変換を作れない）
  for (uint8_t gpio = 1; gpio <= 10; gpio++)
    if (perimanGetPinBusType(gpio) == ESP32_BUS_TYPE_ADC_ONESHOT) perimanClearPinBus(gpio);
  scSlots = 0;
  for (int ch = 0; ch < 2; ch++)
    if (scMask & (1 << ch)) scSlotCh[scSlots++] = ch;
  adc_continuous_handle_cfg_t hcfg = {};
  hcfg.max_store_buf_size = 16384;
  hcfg.conv_frame_size = 256;
  esp_err_t err = adc_continuous_new_handle(&hcfg, &scAdc);
  if (err != ESP_OK) {
    Serial.printf("### SCOPE: new_handle %s\n", esp_err_to_name(err));
    scAdc = nullptr;
    return false;
  }
  adc_digi_pattern_config_t pat[2] = {};
  for (int s = 0; s < scSlots; s++) {
    pat[s].atten = ADC_ATTEN_DB_12;
    pat[s].channel = scSlotCh[s];          // SIG = A0 = ADC1_CH0、PEAK = A1 = ADC1_CH1
    pat[s].unit = ADC_UNIT_1;
    pat[s].bit_width = 12;
  }
  adc_continuous_config_t cfg = {};
  cfg.pattern_num = scSlots;
  cfg.adc_pattern = pat;
  cfg.sample_freq_hz = SC_FS_HZ;
  cfg.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  cfg.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  const char *step = "config";
  err = adc_continuous_config(scAdc, &cfg);
  if (err == ESP_OK) {
    step = "start";
    err = adc_continuous_start(scAdc);
  }
  if (err != ESP_OK) {
    Serial.printf("### SCOPE: %s %s\n", step, esp_err_to_name(err));
    adc_continuous_deinit(scAdc);
    scAdc = nullptr;
    return false;
  }
  for (int i = 0; i < 2; i++) {
    scCnt[i] = 0;
    scBaseSum[i] = 0;
    scArmed[i] = false;
  }
  scSync = false;
  scPendSlot = -1;
  scArmedMs = scDataMs = millis();
  digitalWrite(PIN_RST, LOW);              // 基線を測り終えたら離す
  return true;
}

void scopeAdcStop() {
  if (!scAdc) return;
  adc_continuous_stop(scAdc);
  adc_continuous_deinit(scAdc);
  scAdc = nullptr;
}

void restoreAdc() {                        // 1 回読みに戻す。作り直すと減衰が初期値になるので、かけ直す
  digitalWrite(PIN_TEST, LOW);
  scTestOffUs = 0;
  analogRead(PIN_PEAK);
  analogSetPinAttenuation(PIN_PEAK, ADC_6db);
  resetPeak();
}

void printScope() { Serial.println(scopeOn ? "SCOPE:ON" : "SCOPE:OFF"); }

void scopeSet(bool on) {
  if (on && !scopeOn) {
    scopeFromUs = esp_timer_get_time();
    if (!scopeAdcStart()) {
      restoreAdc();
      Serial.println("### ERROR: オシロを始められなかった");
      printScope();
      return;
    }
    scopeOn = true;
    scEmitted = scLastEmitMs = scBaseMs = 0;
    scEnterMs = millis();
  } else if (!on && scopeOn) {
    scopeAdcStop();
    restoreAdc();
    measureBase();
    scopeStoppedUs = esp_timer_get_time();
    deadUs += scopeStoppedUs - scopeFromUs;
    scopeOn = false;
  }
  printScope();
}

void scopeRestart() {                      // 入力の組み合わせを変えたとき
  if (!scopeOn) return;
  scopeAdcStop();
  if (!scopeAdcStart()) scopeSet(false);
}

uint64_t scopeMinCnt() { return scSlots == 2 ? min(scCnt[0], scCnt[1]) : scCnt[0]; }

void scopeEmit(uint64_t gTrig, int trigSlot) {
  static char line[2 * SC_N * 6 + 96];
  const uint64_t first = gTrig - SC_PRE;
  if (scopeMinCnt() - first > SC_RING) return;               // 古くて上書きされた
  uint32_t period = (uint32_t)((1000000000ULL * scSlots + SC_FS_HZ / 2) / SC_FS_HZ);
  const int64_t el = esp_timer_get_time() - scSyncUs;
  if (scSlots > 1 && el > 500000 && scopeMinCnt() > 1000) period = (uint32_t)(el * 1000 / (int64_t)scopeMinCnt());   // 実測の間隔
  size_t n = snprintf(line, sizeof(line), "WF,%lu,%lu,%c,%d,%d,%lu", (unsigned long)scEmitted, (unsigned long)(millis() - scEnterMs),
                      scSlots == 1 ? 'U' : 'M', SC_PRE, SC_N, (unsigned long)period);
  if (scSlots == 2) n += snprintf(line + n, sizeof(line) - n, ",%u,%u", scMask, trigSlot >= 0 ? scSlotCh[trigSlot] : 9);
  for (int s = 0; s < scSlots; s++)
    for (int i = 0; i < SC_N; i++)
      n += snprintf(line + n, sizeof(line) - n, ",%d", (int)lroundf(scopeMv(scSlotCh[s], scRing[s][(first + i) % SC_RING])));
  Serial.setTxTimeoutMs(50);
  Serial.println(line);
  Serial.setTxTimeoutMs(0);
  scEmitted++;
}

void scopeSample(int slot, uint16_t raw) {
  const int ch = scSlotCh[slot];
  const uint64_t g = scCnt[slot]++;
  scRing[slot][g % SC_RING] = raw;
  const float v = scopeMv(ch, raw);
  if (g < SC_SETTLE) {
    scBaseSum[ch] += v;
    if (g == SC_SETTLE - 1) {
      scBase[ch] = scBaseSum[ch] / SC_SETTLE;
      if (slot == scSlots - 1) {
        digitalWrite(PIN_RST, HIGH);
        lastResetUs = esp_timer_get_time();
      }
    }
    return;
  }
  if (ch == 0) scBase[0] += v > scBase[0] ? 0.02f : -0.02f;   // SIG の基線はゆっくり追いかける
  if (scFree || scPendSlot >= 0) return;
  const float dev = v - scBase[ch], level = ch ? thrMv : scSigLevel;
  if (!scArmed[ch]) {
    if (dev <= level - scRearm) {
      scArmed[ch] = true;
      scArmedMs = millis();
    } else if (ch == 1 && millis() - scArmedMs > 500) scBase[1] = v;   // 戻らない = 基線が動いた
    return;
  }
  if (dev <= level) return;
  scArmed[0] = scArmed[1] = false;
  scArmedMs = millis();
  scPendSlot = slot;
  scPendG = g;
}

void scopeService() {
  static uint8_t buf[256];
  uint32_t len = 0;
  for (int it = 0; it < 16; it++) {
    if (adc_continuous_read(scAdc, buf, sizeof(buf), &len, 0) != ESP_OK || !len) break;
    scDataMs = millis();
    for (uint32_t off = 0; off + SOC_ADC_DIGI_RESULT_BYTES <= len; off += SOC_ADC_DIGI_RESULT_BYTES) {
      const adc_digi_output_data_t *p = (const adc_digi_output_data_t *)&buf[off];
      int slot = -1;
      for (int s = 0; s < scSlots; s++)
        if (p->type2.channel == scSlotCh[s]) slot = s;
      if (slot < 0) continue;
      if (!scSync) {
        if (slot) continue;                // 先頭の入力から数え始める（組がそろう）
        scSync = true;
        scSyncUs = esp_timer_get_time();
      }
      scopeSample(slot, p->type2.data);
    }
  }
  const uint32_t ms = millis();
  if (ms - scDataMs > 200) {               // 何も届かなくなったら作り直す
    scopeRestart();
    return;
  }
  const int64_t now = esp_timer_get_time();
  if (scTestOffUs && now >= scTestOffUs) {
    digitalWrite(PIN_TEST, LOW);
    scTestOffUs = 0;
  }
  const uint64_t have = scSync ? scopeMinCnt() : 0;
  if (have < (uint64_t)SC_SETTLE) return;
  if (ms - scBaseMs >= 1000) {             // 画面がしきい値の線を引くための基線
    scBaseMs = ms;
    Serial.printf("SCOPE_BASE:%.0f,%.0f\n", scBase[0], scBase[1]);
  }
  const uint32_t gap = 1000 / scRate;
  if (scFree) {
    if (ms - scLastEmitMs >= gap) {
      scopeEmit(have - 1 - SC_POST, -1);
      scLastEmitMs = ms;
      resetPeak();
    }
  } else if (scPendSlot >= 0) {
    if (have < scPendG + SC_POST + 1) return;                // 後ろの点がそろうまで PEAK は空にしない
    if (ms - scLastEmitMs >= gap) {
      scopeEmit(scPendG, scPendSlot);
      scLastEmitMs = ms;
    }
    scPendSlot = -1;
    resetPeak();
    return;
  }
  if (now - lastResetUs >= SC_PEAK_RESET_US) resetPeak();
}

void scopePulse() {                        // オシロで見るための試験パルスを 1 回。下げるのは 5 ms 後
  resetPeak();
  delayMicroseconds(5);
  scLastEmitMs = millis() - 1000;          // この 1 本は、本数の上限にかからないようにする
  digitalWrite(PIN_TEST, HIGH);
  scTestOffUs = esp_timer_get_time() + 5000;
  lastResetUs = esp_timer_get_time();
}

// オシロの命令。扱ったら true
bool scopeCommand(const char *c) {
  float f;
  int a, b;
  if (!strcmp(c, "SET_SCOPE:ON")) scopeSet(true);
  else if (!strcmp(c, "SET_SCOPE:OFF")) scopeSet(false);
  else if (!strcmp(c, "GET_SCOPE")) printScope();
  else if (!strncmp(c, "SET_SCOPE_CH:", 13)) {
    const char *s = c + 13;
    const uint8_t m = !strcmp(s, "0") ? 1 : !strcmp(s, "1") ? 2 : !strcmp(s, "0,1") ? 3 : 0;
    if (m && m != scMask) {
      scMask = m;
      scopeRestart();
    }
    Serial.printf("SCOPE_CH:%s\n", scMask == 1 ? "0" : scMask == 2 ? "1" : "0,1");
  } else if (!strncmp(c, "SET_SCOPE_TRIG:", 15)) {
    scFree = !strcmp(c + 15, "FREE");
    scPendSlot = -1;
    Serial.println(scFree ? "SCOPE_TRIG:FREE" : "SCOPE_TRIG:NORMAL");
  } else if (sscanf(c, "SET_SCOPE_RATE:%d", &a) == 1) {
    if (a >= 1 && a <= 20) scRate = a;
    Serial.printf("SCOPE_RATE:%lu\n", (unsigned long)scRate);
  } else if (sscanf(c, "SET_SCOPE_REARM:%f", &f) == 1) {
    if (f >= 0 && f <= 1000) scRearm = f;
    Serial.printf("SCOPE_REARM:%.0f\n", scRearm);
  } else if (sscanf(c, "SET_SCOPE_THR:%d,%d", &a, &b) == 2) {
    if (a == 0 && b >= 5 && b <= 3000) scSigLevel = b;
    Serial.printf("SCOPE_THR:%.0f\n", scSigLevel);
  } else return false;
  return true;
}

// ---------------------------------------------------------------- 命令
void setBoard(int v) {
  board = v;
  prefs.putUChar("board", board);
  batState = "NONE";
  updateBattery();
  measureBase();
  resetCounters();
  printVersion();
  printThreshold();
  printBattery();
}

void execute(const char *c) {
  float f;
  if (scopeCommand(c)) return;
  if (scopeOn) {
    // オシロ中の TEST は、波形で見るための 1 回だけ。ADC を 1 回読みする命令は、先にオシロを閉じる
    if (!strcmp(c, "p") || !strncmp(c, "TEST", 4)) { scopePulse(); return; }
    if (!strcmp(c, "GET_VOLT") || !strcmp(c, "CHECK") || !strcmp(c, "REBASE") || !strcmp(c, "GET_BAT") || !strcmp(c, "v") ||
        !strncmp(c, "SET_VBAT:", 9) || !strncmp(c, "SET_BOARD:", 10))
      scopeSet(false);
  }
  if (!strcmp(c, "GET_VER")) printVersion();
  else if (!strcmp(c, "SET_BOARD:V1")) setBoard(1);
  else if (!strcmp(c, "SET_BOARD:V2")) setBoard(2);
  else if (!strcmp(c, "SET_BOARD:V3")) setBoard(3);
  else if (!strcmp(c, "GET_STAT")) printStat();
  else if (!strcmp(c, "GET_THRESH")) printThreshold();
  else if (!strcmp(c, "SET_THRESH:AUTO")) {
    thrSetMv = -1;
    prefs.putFloat("thr", thrSetMv);
    updateThreshold();
    printThreshold();
  } else if (sscanf(c, "SET_THRESH:%f", &f) == 1) {
    if (f >= 5 && f <= 1300) {
      thrSetMv = f;
      prefs.putFloat("thr", thrSetMv);
      updateThreshold();
    } else Serial.println("### ERROR: しきい値は 5〜1300 mV");
    printThreshold();
  } else if (!strcmp(c, "GET_VOLT")) printVolt();
  else if (!strcmp(c, "CHECK")) wiringCheck();
  else if (!strcmp(c, "GET_NOISE")) printNoise();
  else if (!strcmp(c, "CLEAR_NOISE")) { clearNoise(); Serial.println("NOISE:CLEARED"); }
  else if (!strcmp(c, "GET_BAT") || !strcmp(c, "v")) { updateBattery(); printBattery(); printThreshold(); }
  else if (sscanf(c, "SET_VBAT:%f", &f) == 1) {      // テスターで測った電池の電圧に、読みを合わせる
    float raw = isV3() ? readBatteryUncal() : 0;
    if (raw > 15 && f / raw > 0.8f && f / raw < 1.25f) {
      vbatCal = f / raw;
      prefs.putFloat("vcal", vbatCal);
      updateBattery();
    } else Serial.println("### ERROR: 合わせられない（V3 でスイッチが「入」か、値は 22j の電圧かを見る）");
    printBattery();
    printThreshold();
  } else if (!strcmp(c, "TEST") || !strcmp(c, "p")) testPulses(20);
  else if (sscanf(c, "TEST:%f", &f) == 1) testPulses(constrain((int)f, 1, 200));
  else if (!strcmp(c, "REBASE")) { measureBase(); printStat(); }
  else if (!strcmp(c, "RESET")) { resetCounters(); Serial.println("RESET:OK"); }
  else if (!strcmp(c, "HELP")) {
    Serial.println("### SET_BOARD:V1|V2|V3  GET_VER  GET_STAT  RESET  REBASE");
    Serial.println("### SET_THRESH:<mV>|AUTO  GET_THRESH  GET_NOISE  CLEAR_NOISE");
    Serial.println("### TEST:<回数> (p = 20 回)  GET_BAT (v)  SET_VBAT:<テスターの V>");
    Serial.println("### GET_VOLT（SIG と PEAK の電圧 [mV]）  CHECK（配線の点検）");
    Serial.println("### SET_SCOPE:ON|OFF  SET_SCOPE_CH:0|1|0,1  SET_SCOPE_TRIG:NORMAL|FREE");
    Serial.println("### SET_SCOPE_RATE:<本/秒>  SET_SCOPE_REARM:<mV>  SET_SCOPE_THR:0,<mV>");
  } else Serial.printf("### ERROR: unknown command: %s (HELP で一覧)\n", c);
}

// 命令の実行中は数えていないので、かかった時間を不感時間に足す（オシロの間の分は、閉じるときにまとめて足す）
void runCommand(const char *c) {
  int64_t t0 = esp_timer_get_time();
  int64_t s0 = startUs;
  const bool wasScope = scopeOn;
  Serial.setTxTimeoutMs(50);               // 長い行が途中で切れないように、命令の返事だけ送信を待つ
  execute(c);
  Serial.setTxTimeoutMs(0);
  if (startUs == s0 && !scopeOn) deadUs += esp_timer_get_time() - (wasScope ? scopeStoppedUs : t0);
}

void pollCommands() {
  static char buf[48];
  static size_t n = 0;
  static uint32_t lastMs = 0;
  bool end = false;
  while (Serial.available() && !end) {
    char ch = Serial.read();
    lastMs = millis();
    if (ch == '\n' || ch == '\r') end = n > 0;
    else if (n < sizeof(buf) - 1) buf[n++] = ch;
  }
  if (n > 0 && millis() - lastMs > 300) end = true;   // 改行を付けないシリアルモニタの設定でも動くように
  if (!end) return;
  buf[n] = 0;
  n = 0;
  runCommand(buf);
}

// ---------------------------------------------------------------- 計数
void handleEvent() {
  const int64_t t = esp_timer_get_time();
  delayMicroseconds(isV3() ? 10 : 20);     // 山の頂点を過ぎてから読み直す
  float h = readPeak(4) - baseMv;
  if (h < thrMv) {                         // 読み直すと届いていなかった（ADC の揺れ）
    addNoise(h);
    rearm();
    deadUs += esp_timer_get_time() - t;
    return;
  }
  addNoise(h);
  count++;
  Serial.printf("%lu %lld %d %lld %.1f %.1f %.1f %.2f\n", (unsigned long)count, (long long)(t - startUs),
                constrain((int)lroundf(h), 0, 4095), (long long)deadUs, h, baseMv, thrMv, vbat);
  rearm();
  deadUs += esp_timer_get_time() - t;
}

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);                // PC が読んでいなくても、送信待ちで計数が止まらないように
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);

  prefs.begin("muonbread", false);
  board = prefs.getUChar("board", 0);
  if (board > 3) board = 0;
  thrSetMv = prefs.getFloat("thr", -1);
  vbatCal = prefs.getFloat("vcal", 1.0f);

  pinMode(PIN_TEST, OUTPUT);
  digitalWrite(PIN_TEST, LOW);
  pinMode(PIN_RST, OUTPUT_OPEN_DRAIN);
  digitalWrite(PIN_RST, HIGH);
  a3HasCap = checkA3Cap();

  analogReadResolution(12);
  analogRead(PIN_PEAK);                    // 一度読んでからでないと、次の行の減衰の設定が効かない（コア 3.x）
  analogSetPinAttenuation(PIN_PEAK, ADC_6db);
  adcCalibrated = buildTable(mvTable, ADC_CHANNEL_1, ADC_ATTEN_DB_6, 1750);
  buildTable(scSigTable, ADC_CHANNEL_0, ADC_ATTEN_DB_12, 3100);
  buildTable(scPeakTable, ADC_CHANNEL_1, ADC_ATTEN_DB_12, 3100);

  int64_t r0 = esp_timer_get_time();
  readPeak(100);
  readUs = (esp_timer_get_time() - r0) / 100;

  measureBase();
  printHeader();
  updateBattery();
  resetCounters();
}

void loop() {
  if (scopeOn) {                           // オシロの間は数えない
    scopeService();
    pollCommands();
    return;
  }
  float h = readPeak() - baseMv;
  if (h >= thrMv) {
    handleEvent();
  } else if (esp_timer_get_time() - lastResetUs >= RESET_EVERY_US) {
    const int64_t t = esp_timer_get_time() - readUs / 2;   // 直前の読みの途中から、離すまでが数えられない時間
    resetPeak();
    deadUs += lastResetUs - t;
    addNoise(h);
    float b = readPeak() - baseMv;
    if (b < thrMv) baseMv += 0.01f * b;    // ベースはゆっくり追いかける（約 0.1 秒）
  }

  if (isV3() && millis() - lastBatMs >= BAT_EVERY_MS) {
    int64_t t = esp_timer_get_time();
    updateBattery();
    deadUs += esp_timer_get_time() - t;
  }
  pollCommands();
}
