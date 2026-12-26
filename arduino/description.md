# Cosmic Ray Detector v2.1 — Web アプリ向け仕様書

Web アプリ（ブラウザ側の受信・可視化ツール）を v2.1 ファームウェアに合わせるための
引き継ぎドキュメントです。ログ形式は **FMT:3** です。v2 基板（v2 ファーム）との違いは 6 章にまとめました。

- 対象ハードウェア: Arduino Nano ESP32 + cosmic-ray-detector v2.1 基板
- 対象ファーム: `arduino/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.1/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.1.ino`（FW 2.1.0）
- 対象の Web アプリ: `arduino/index.html`（v2 基板は v2 のフォルダの `cosmic-ray-detector-v2/arduino/v2/index.html`）
- 通信: USB シリアル（Web Serial）／ BLE Nordic UART Service（NUS）
- デバイス名: `CosmicRay`（`SET_BLENAME` で変更できる）

> 不一致があった場合は `.ino` の実装 > `description.md` > `MANUAL.html` の順で正とします。
> 時刻とデッドタイムの単位は **µs** です（旧版のこの文書は ms と書いていましたが誤りです。v2 も µs です）。

---

## 1. 接続プロトコル

### 1.1 BLE（Nordic UART Service）

| 項目 | 値 |
|---|---|
| デバイス名（広告名） | `CosmicRay`（初期値。v2 で付けた名前があれば引き継ぐ） |
| Service UUID | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` |
| RX Characteristic（アプリ→デバイス, Write / Write-No-Response）| `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` |
| TX Characteristic（デバイス→アプリ, Notify）| `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` |

- デバイスは出力を送信用のリングバッファ（BLE 用 8 KB）に 1 行ずつ積み、`loop()` で少しずつ送ります。
- 1 回の Notify は **MTU − 3 バイト（最大 244 バイト）**です。MTU を交渉しない場合は 20 バイトです。
  1 回の Notify が 1 行とは限らず、行の途中で切れることも、複数行が入ることもあります。
  **改行（`\n`）が来るまでバッファに溜め、行単位に分けて**ください。
- 送信が詰まったとき、デバイスは 20 ms 待って送り直します。バッファがあふれた行は丸ごと捨てます
  （行の途中で切れた行は出しません。捨てた数は `GET_STAT` の `bledrop`）。
- 接続した時点でデバイスの BLE 用バッファは空にします。接続前の行（起動ヘッダなど）は届かないので、
  接続後に `GET_CFG` などで状態を問い合わせてください。
- 広告は、起動と切断の後 60 秒は 30〜60 ms ごと、その後は約 1 秒ごとです。`SET_BLE:OFF` の間は広告を出さないので、新しい接続はできません。
- RX（コマンド）は **改行（`\n` または `\r`）で確定**します。1 行 **64 文字まで**。
  受けたコマンドはキューに積み、`loop()` で実行します。連結して送っても順に実行されます。

### 1.2 Web Serial API（USB 直結）

- `navigator.serial.requestPort()` → `open({ baudRate: 9600 })`。USB CDC なので速度の値は実際には関係ありません。
- **行末は `\n` だけ**です（v2 は `\r\n`）。`\n` / `\r\n` / `\r` のどれでも分けられるパーサにしてください。
- 出力の内容は BLE と同じです。コマンドと応答も同じなので、伝送層だけ差し替えられる設計にします。
- ポートを開いていない間の出力は、1 秒たつと捨てます（接続前の行は届かない）。

---

## 2. デバイスからの受信ストリーム

起動直後に単発の起動メッセージと「起動ヘッダ」が来ます。以後は「イベント行」「コマンド応答行」「情報行（`###`）」
「波形行（`WF,`）」が混ざります。**行単位のテキストプロトコル**で、区切りはすべて **半角スペース 1 つ**です
（波形行と一部の応答はカンマ区切り）。

### 2.1 起動メッセージ（起動ヘッダより前）

順番はおおむね次のとおりです。初回の起動（較正していない基板）では、ここに `CALIBRATE` のログ（十数秒）が入ります。

```
Booting v2.1...
### MCP4728: found. EEPROM ch A 112.5 mV, ch C 1591.0 mV
BLE: Advertising as 'CosmicRay'
SD: init OK at 4000000 Hz
SD: ready
SD: logging to /LOG0001.TXT (card detect D10 = LOW when inserted)
BME280: OK
### HV: 29.02 V (HV_MON 2638.4 mV x 11.000)
BASE:57.9 RAW:72.0 SLOPE:0.03150 GAIN:21.0 OFS:1591.0
```

- `Booting v2.1...` を見たら、Web は状態を問い合わせ直してください（設定は起動ヘッダの `#CFG` 行にもある）。
- 失敗時の例: `### ERROR: MCP4728 (0x60) not found. ...`、`SD: init failed (CS=18 ...)`、`SD: disabled (SD:OFF)`、
  `OLED: not found`、`BME280: not found`、`### WARN: HV ... is outside 27-31 V. ...`。
- 2 回目以降の起動では、A0 の静止値を確かめた `BASE:...` の行が出ます。初回は `### First boot on this board ...` の後に
  `CALIBRATE` のログ（6 章の `AUTO_BASE` / `AUTO_VTH` / `AUTO_THRESH` の出力）が続きます。

### 2.2 起動ヘッダ

```
##########################################################################################
### Accel Kitchen
### https://accel-kitchen.com/
### info@accel-kitchen.com
### FMT:3 FW:2.1.0 BOARD:v2.1
### SD log file: /LOG0001.TXT              ← SD が使えないときは出ない
### Signal threshold: 12 (VTH 112.5 mV)
#CFG FW=2.1.0 BOARD=v2.1 FMT=3 MODE=DIGITAL VTH_mV=112.5 OFS_mV=1591.0 BASE_mV=57.9 TP2_mV=58.1 GAIN=21.0 HV_V=29.02 TAU_us=47 THRESH=12 EXT=1 EXT_ANA=0 COIN_WIN_us=100 DAC=1
MODE:DIGITAL                               ← ここから 5 行は `###` が付かない応答行
SD:ON
EXT:ON
OLED:ON
VIB:ON
### Event Time[us] ADC Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 Base[ADC] Peak[mV] PeakT[us] Flags Dt1[us] Dt2[us] Dt3[us]
##########################################################################################
```

- `### FMT:3` があれば v2.1 の形式です。v2 にはこの行がありません（6 章）。
- **`### Event ...`** の行を「ヘッダ完了」の合図に使えます。列名はこの行から取ってください。
- `#CFG` は `KEY=VALUE` を空白で並べた 1 行です（`GET_CFG` でも返る）。

| キー | 意味 |
|---|---|
| `FW` / `BOARD` / `FMT` | ファームの版 / 基板の版 / ログ形式 |
| `MODE` | `DIGITAL` / `DUAL` / `ANALOG` |
| `VTH_mV` | コンパレータのしきい値（MCP4728 ch A、アンプ出力の絶対電圧） |
| `OFS_mV` | ベースラインの持ち上げ（MCP4728 ch C） |
| `BASE_mV` | 最後に測った A0 の静止値。55 未満なら警告対象 |
| `TP2_mV` | `AUTO_VTH` から推定したアンプ出力の静止電圧。未測定なら `nan` |
| `GAIN` | ch C の傾きから推定したゲイン。未測定なら 0.0 |
| `HV_V` | HV_MON から求めた HV [V] |
| `TAU_us` | 整形の時定数（47） |
| `THRESH` | SIGNAL_THRESHOLD（ADC カウント） |
| `EXT` / `EXT_ANA` / `COIN_WIN_us` | 外部入出力の ON/OFF / ANA_IN を取る本数 / 同時計数の窓 [µs] |
| `DAC` | MCP4728 が見つかれば 1 |

### 2.3 イベント行（毎イベント 1 行、20 列）

```
<count> <time_us> <adc> <deadtime_us> <temp_c> <hum_pct> <press_hPa> <d1> <d2> <d3> <a1> <a2> <a3> <base_adc> <peak_mv> <peakt_us> <flags> <dt1_us> <dt2_us> <dt3_us>
```

例：
```
12 3456789 41 3600 23.4 45.0 1013.2 0 0 0 0 0 0 72 32.6 48 0 0 0 0
```

| 列 | 名前 | 型 | 意味 |
|---|---|---|---|
| 1 | `count` | uint32 | 累積イベント番号 |
| 2 | `time_us` | uint64 | 計測開始（起動または `RESET`）からの時刻 [µs]。トリガの割り込みの時刻 |
| 3 | `adc` | int 0–4095 | 整形パルスの高さ = ピーク − 直前のベースライン [ADC カウント] |
| 4 | `deadtime_us` | uint64 | 累積デッドタイム [µs] |
| 5 | `temp_c` | float (1 桁) | BME280 温度 [°C]。無ければ `nan` |
| 6 | `hum_pct` | float (1 桁) | BME280 相対湿度 [%]。無ければ `nan` |
| 7 | `press_hPa` | float (1 桁) | BME280 気圧 [hPa]。無ければ `nan` |
| 8–10 | `d1`〜`d3` | 0 / 1 | DIG_IN の立ち上がりが自分のトリガの ±COIN_WIN 以内にあれば 1 |
| 11–13 | `a1`〜`a3` | int | 外部 ANA_IN の高さ [ADC カウント]。`EXT_ANA` で取っていない入力は 0 |
| 14 | `base_adc` | int | そのイベントのベースライン [ADC カウント] |
| 15 | `peak_mv` | float (1 桁) | 高さを ADC の較正で mV にしたもの |
| 16 | `peakt_us` | int | ピークのトリガからの時刻 [µs]。12 µs 刻み、36〜60 付近 |
| 17 | `flags` | int | 1=前後のパルスと重なり、2=ADC 飽和、4=窓の端でピーク、8=ANALOG（ソフト）トリガ、16=ベースライン 55 mV 未満 |
| 18–20 | `dt1`〜`dt3` | int | 同時と判定した DIG_IN の時刻差 [µs]（相手 − 自分）。同時でなければ 0 |

- **先頭 13 列の並びは v2 と同じ**です。13 列だけを読むパーサもそのまま動きますが、3 列目の意味が違います（6 章）。
- 計数率 = 件数 ÷（`time_us` − `deadtime_us`）。デッドタイムは 1 イベント 300 µs と、較正・HV の読み取り・DMA のあふれで止めた時間の和です。
- `nan` を数値に変換するときは `NaN` として扱ってください。

### 2.4 コマンド応答行

`SET_*` は、成功しても失敗しても、対応する `GET_*` と同じ応答行を返します（状態は push で届く）。
Web は送信後すぐに UI を変えず、**応答行が来てから UI を更新**してください。

| 応答 | 形式 | 例 |
|---|---|---|
| しきい値 | `THRESH:<adc> VTH:<mV>` | `THRESH:12 VTH:112.5` |
| VTH | `VTH:<mV>` | `VTH:112.5` |
| OFS | `OFS:<mV>` | `OFS:1591.0` |
| ベースライン | `BASE:<A0 mV> RAW:<adc> SLOPE:<s> GAIN:<推定> OFS:<mV>` | `BASE:57.9 RAW:72.0 SLOPE:0.03150 GAIN:21.0 OFS:1591.0` |
| DAC | `DAC:VTH=<mV>,OFS=<mV>,EE_VTH=<mV>,EE_OFS=<mV>,PRESENT=<0\|1>` | `DAC:VTH=112.5,OFS=1591.0,EE_VTH=112.5,EE_OFS=1591.0,PRESENT=1` |
| HV | `HV:<V> MON:<mV> K:<係数>` | `HV:29.02 MON:2638.4 K:11.0000` |
| ノイズ | `NOISE:n=.. mean=.. rms=.. p2=.. p50=.. p98=.. min=.. max=.. zero=.. raw_p50=.. trim=..` | 単位は mV（`n`・`zero`・`raw_p50` を除く） |
| 統計 | `STAT:count=.. trig=.. rejected=.. merged=.. lost=.. discarded=.. overflow=.. restarts=.. edges=.. txdrop=.. bledrop=.. live_s=.. dead_s=..` | |
| 版 | `VER:FW=<版> BOARD=<基板> FMT=<形式>` | `VER:FW=2.1.0 BOARD=v2.1 FMT=3` |
| 設定 | `#CFG ...` | 2.2 節 |
| モード | `MODE:<DIGITAL\|DUAL\|ANALOG>` | `MODE:DUAL` |
| ON/OFF | `SD:` `EXT:` `OLED:` `BUZZER:` `VIB:` `SCOPE:` `BLE:` + `ON\|OFF` | `SD:ON` |
| 数値 | `AUTO_MARGIN:<n>` `EXT_ANA:<0-3>` `COIN_WIN:<µs>` `PILEUP_MIN:<µs>` `SCOPE_RATE:<n>` | `COIN_WIN:100` |
| ブザー・振動 | `BEEP:<min>,<max>,<ms>` / `VIBMS:<min>,<max>` | `BEEP:500,4000,25` |
| BLE | `BLENAME:<name>` / `BTADDR:<addr>` | |
| リセット | `RESET:OK` | |
| エラー | `### ERROR: command too long (max 64 chars), ignored.` / `### Unknown command: <cmd> (HELP for the list)` | |
| SD | `SD: write failed` / `SD: logging stopped (<理由>)` / `SD: card detect changed, trying to mount...` | 通知として扱う |
| 警告 | `### WARN: ...` | HV・ベースライン・SD など |

### 2.5 波形行（`SET_SCOPE:ON` のとき）

```
WF,<n>,<t_ms>,U,<npre>,<ntot>,<period_ns>,<v0>,<v1>,...
```

- トリガの掛かったイベントごとに 1 行（`SCOPE_RATE` 回/秒 が上限）。計数は止まりません。
- 値は A0 の ADC カウント。トリガの前 `npre` 点（32）、合計 `ntot` 点（161 前後）。`period_ns` は点の間隔（12000、`EXT_ANA` ≥ 1 なら 24000）。
- `t_ms` は SCOPE を ON にしてからの時間 [ms]。WF 行は SD には書きません。

### 2.6 どの行が何か、を見分けるヒント

パーサは次の順で判定すれば十分です。

1. `WF,` で始まる → 波形行
2. `#CFG` で始まる → 設定行（`KEY=VALUE` に分ける）
3. `#` で始まる（`###` を含む）→ 情報・警告・ヘッダ（status バーに流す等）。`### Event` はヘッダ完了の合図
4. `KEY:` で始まり、`KEY` が 2.4 節の表にある → 応答行。
   `SD:ON` / `SD:OFF`（応答）と `SD: init ...`（コロンの後に空白がある通知）は区別する。`OLED:` も同じ
5. `BLE:` / `BME280:` / `Booting` / `OLED: not found` → システムメッセージ
6. 最初のトークンが数字だけで、トークンが 20 個（v2 なら 13 個）→ イベント行

---

## 3. アプリ → デバイスのコマンド

すべて ASCII、**大文字小文字を区別**、末尾に `\n` を付けて送ります。1 行 64 文字まで。

### 3.1 しきい値・モード

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_THRESH` / `SET_THRESH:<adc>` | SIGNAL_THRESHOLD（1–4095、ベースラインからの高さ）。DUAL の棄却・ANALOG のトリガ・ブザーの音程の下限 | `THRESH:<n> VTH:<mV>` |
| `AUTO_THRESH[:<margin>]` | A0 を 1 秒集めて (p98 − 中央値) + margin。計数は止めない | `### Auto-...` → `THRESH:...` → `AUTO_MARGIN:<n>` |
| `GET_AUTO_MARGIN` / `SET_AUTO_MARGIN:<n>` | `AUTO_THRESH` のマージン（既定 10） | `AUTO_MARGIN:<n>` |
| `GET_MODE` / `SET_MODE:DIGITAL\|DUAL\|ANALOG` | トリガモード。保存され、次の起動もそのモード（既定 DIGITAL） | `MODE:<..>` |

### 3.2 コンパレータのしきい値（VTH、MCP4728 ch A）

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_VTH` / `SET_VTH:<mV>` | 0–2047.5 mV、0.5 mV 刻み | `VTH:<mV>`（SET は続けて `THRESH:...`） |
| `AUTO_VTH[:<target/s>[,<margin mV>]]` | 解放点とニーを探して VTH = ニー + margin（既定 50/s、4 mV）。数秒、計数は止まる。別名 `AUTO_PWM` | `### AUTO_VTH sweep...`、`### <mV>,<rate>` の行 → `### AUTO_VTH: release ...` → `VTH:...` → `THRESH:...` |
| `GET_PWM` / `SET_PWM:<n>` | v2 用。v2.1 では案内を出して VTH を返すだけ | `### SET_PWM/GET_PWM are for the v2 board...` → `VTH:...` |

### 3.3 ベースライン（MCP4728 ch C）と較正

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_OFS` / `SET_OFS:<mV>` | ch C を直接（0–2047.5 mV）。変えたら AUTO_VTH し直す。約 0.3 秒計数が止まる | `OFS:<mV>` |
| `AUTO_BASE[:<lift mV>]` | ch C の傾きを測り、ベースラインを lift（既定 90、10–300）持ち上げる。別名 `SET_BASE`。計数は止まる | `### AUTO_BASE: ...` → `BASE:...` → `OFS:<mV>` |
| `GET_BASE` | A0 の静止値を 0.2 秒測る。計数は止めない | `BASE:...` |
| `CALIBRATE` | AUTO_BASE → AUTO_VTH → AUTO_THRESH → EEPROM。十数秒 | 各ログ → `#CFG ...` → `THRESH:...` |
| `SAVE_DAC` / `GET_DAC` | ch A・ch C を MCP4728 の EEPROM へ / 現在値と EEPROM の値 | `DAC:...` |

### 3.4 HV・診断

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_HV` | HV_MON を読む（約 10 ms 計数が止まる） | `HV:<V> MON:<mV> K:<係数>` |
| `SET_HV_CAL:<V>` | テスタで測った C18 の電圧で係数を合わせて保存 | `HV:...` |
| `NOISE[:<ms>]` | A0 の静止値の分布（100–60000 ms、既定 1000）。計数は止めない。**指定時間の後に**応答が来る | `### NOISE: collecting...` → `NOISE:...` |
| `GET_STAT` | 内部統計。2 行目は USB の送信が止まって手当てした回数（調査用） | `STAT:...` → `### USB: kicks=...` |
| `GET_CFG` | 設定一式 | `#CFG ...` |
| `GET_VER` | 版 | `VER:FW=2.1.0 BOARD=v2.1 FMT=3` |
| `HELP` | コマンド一覧 | `###` の行 |
| `RESET` | 件数・時刻・デッドタイムを 0 に | `RESET:OK` |

### 3.5 外部入出力・機能・表示

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_EXT` / `SET_EXT:ON\|OFF` | 外部入出力（COIN_OUT・DIG_IN・ANA_IN） | `EXT:ON` |
| `GET_EXT_ANA` / `SET_EXT_ANA:<0-3>` | 外部 ANA_IN を DMA で取る本数（既定 0）。1 以上で A0 の間隔が 24 µs | `EXT_ANA:<n>` |
| `GET_COIN_WIN` / `SET_COIN_WIN:<µs>` | 同時計数の窓 ±1–10000 µs（既定 100）。相手が v1/v2 なら 5000 程度 | `COIN_WIN:<µs>` |
| `GET_PILEUP_MIN` / `SET_PILEUP_MIN:<µs>` | トリガからこの時間までの再エッジには Flags の 1 を付けない（0–149、既定 3。CsI は 50） | `PILEUP_MIN:<µs>` |
| `GET_SD` / `SET_SD:ON\|OFF` | microSD への記録。ON でも記録できていなければ 2 行目が付く | `SD:ON`（→ `SD: not recording (...)`） |
| `GET_OLED` / `SET_OLED:ON\|OFF` | OLED | `OLED:ON` |
| `GET_BUZZER` / `SET_BUZZER:ON\|OFF` | ブザー（既定 OFF） | `BUZZER:OFF` |
| `GET_VIB` / `SET_VIB:ON\|OFF` | 振動モーター | `VIB:ON` |
| `GET_BEEP` / `SET_BEEP:<min>,<max>[,<ms>]` / `BEEP_TEST` | ブザーの音程の範囲（既定 500,4000,25） | `BEEP:<min>,<max>,<ms>` |
| `GET_VIB_MS` / `SET_VIB_MS:<min>,<max>` / `VIB_TEST` | 振動の長さの範囲（既定 20,120） | `VIBMS:<min>,<max>` |
| `GET_SCOPE` / `SET_SCOPE:ON\|OFF` | 波形行（2.5 節）。保存しない | `SCOPE:ON` |
| `GET_SCOPE_RATE` / `SET_SCOPE_RATE:<1-20>` | 波形行の上限 [/s]（既定 3）。保存しない | `SCOPE_RATE:<n>` |
| `GET_BLENAME` / `SET_BLENAME:<1-24 文字>` | BLE 名。変更すると 1 秒後に再起動 | `BLENAME:<name>` |
| `GET_BTADDR` | BLE アドレス | `BTADDR:<addr>` |
| `GET_BLE` / `SET_BLE:ON\|OFF` | BLE の広告を出すか（既定 ON）。OFF でも今の接続は切れるまで続く | `BLE:ON` |

計数を止める（デッドタイムに入る）コマンド: `AUTO_BASE`、`AUTO_VTH`、`CALIBRATE`、`SET_OFS`、`SET_EXT`、`SET_EXT_ANA`、`GET_HV`、`SET_HV_CAL`。
それ以外（`AUTO_THRESH`、`NOISE`、`GET_BASE`、`VIB_TEST`、`SET_SCOPE` など）は計数を止めません。

### 3.6 トリガモードの UI 表現（推奨）

- **Digital**（既定）: コンパレータの立ち上がりで数え、波高は DMA の A0 から読む。
- **Dual**: Digital と同じだが、高さが SIGNAL_THRESHOLD 未満のトリガを捨てる。ノイズの多い環境向け。
- **Analog**: コンパレータを使わず、A0 の DMA の流れにソフトのしきい値を掛ける予備のモード。MCP4728 が無い基板ではこれになる。

切り替えた後は `MODE:*` の応答で UI を合わせてください。

---

## 4. v2.1 対応のための Web アプリ更新チェックリスト

- [ ] 起動ヘッダの `### FMT:3`、または `GET_VER` の応答で v2.1 を見分ける（6 章）。
- [ ] **イベント行のパーサを 20 列に対応**させる。列名は `### Event` の行から取る。13 列の行（v2）も受け付ける。
- [ ] 3 列目（ADC）は「ピーク − ベースライン」になった。ヒストグラムの範囲・ビンを見直す（MIP は計算で ×21 なら約 40 カウント、×105 なら約 200 カウント）。
- [ ] Time・Deadtime は **µs**。計数率 = Δcount ÷（ΔTime − ΔDeadtime）。受け取った行数ではなく Event 列の差を使う（途中から接続したとき・取りこぼしたときもずれない）。Event か Time が巻き戻ったら（再起動・`RESET`）区間を分けて合計する。区間の最初の Event が 1 なら、時刻 0 から数えている。
- [ ] Base・Peak[mV]・PeakT・Flags・Dt1〜3 の表示と保存。Flags 16（ベースライン不足）は警告として目立たせる。
- [ ] しきい値の UI を PWM Duty から **VTH [mV]**（`SET_VTH` / `AUTO_VTH`）に替える。応答 `THRESH:<n> VTH:<mV>` を読む（`DUTY:` は無い）。
- [ ] ベースライン（`OFS`、`AUTO_BASE`、`GET_BASE`）、`CALIBRATE`、`GET_DAC` の UI。
- [ ] HV（`#CFG` の `HV_V`、`GET_HV`、`### WARN: HV`）の表示。HV は変えられないので表示だけ。
- [ ] 同時計数の窓（`SET_COIN_WIN`）と外部アナログ（`SET_EXT_ANA`）の設定。
- [ ] `NOISE` と `GET_STAT` の表示（診断パネル）。
- [ ] BLE の受信は MTU 単位で届く。改行まで溜めて行に分ける。接続後に `GET_CFG` などを送って状態を取り直す。
- [ ] BLE の書き込みは 1 つずつ順に行う（GATT の操作が重なると Chrome は失敗にする）。RX は応答なし書き込み（Write Without Response）も受ける。
- [ ] BLE で探すときはサービス UUID（NUS、`6E400001-…`）で探す。名前の完全一致だと、名前を変えたあとに見つからない。
- [ ] 接続したら `GET_SCOPE` を聞く。前の接続でオシロを止められなかったときは `SCOPE:ON` のまま残っているので、オシロを開いていなければ `SET_SCOPE:OFF` を送る。
- [ ] `Booting v2.1...` を受けたら状態を問い合わせ直す（`BLENAME` 変更後の再起動など）。
- [ ] オシロ中も計数が続く前提にする（v2 は止まっていた）。
- [ ] 送信するコマンドは 64 文字以内。

---

## 5. 検証用フィクスチャ（アプリ側の単体テストに使えるサンプル）

値は形式を示すための例で、実測ではありません（×21 を想定）。

### 5.1 起動ヘッダ例

```
Booting v2.1...
### MCP4728: found. EEPROM ch A 112.5 mV, ch C 1591.0 mV
BLE: Advertising as 'CosmicRay'
SD: init OK at 4000000 Hz
SD: ready
SD: logging to /LOG0003.TXT (card detect D10 = LOW when inserted)
BME280: OK
### HV: 29.02 V (HV_MON 2638.4 mV x 11.000)
BASE:57.9 RAW:72.0 SLOPE:0.03150 GAIN:21.0 OFS:1591.0
##########################################################################################
### Accel Kitchen
### https://accel-kitchen.com/
### info@accel-kitchen.com
### FMT:3 FW:2.1.0 BOARD:v2.1
### SD log file: /LOG0003.TXT
### Signal threshold: 12 (VTH 112.5 mV)
#CFG FW=2.1.0 BOARD=v2.1 FMT=3 MODE=DUAL VTH_mV=112.5 OFS_mV=1591.0 BASE_mV=57.9 TP2_mV=58.1 GAIN=21.0 HV_V=29.02 TAU_us=47 THRESH=12 EXT=1 EXT_ANA=0 COIN_WIN_us=100 DAC=1
MODE:DUAL
SD:ON
EXT:ON
OLED:ON
VIB:ON
### Event Time[us] ADC Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 Base[ADC] Peak[mV] PeakT[us] Flags Dt1[us] Dt2[us] Dt3[us]
##########################################################################################
```

### 5.2 イベント行例（8 件）

```
1 523114 41 300 24.3 47.9 1013.2 0 0 0 0 0 0 72 32.6 48 0 0 0 0
2 1189402 38 600 24.3 47.9 1013.2 1 0 0 0 0 0 72 30.2 48 0 -12 0 0
3 2044871 214 900 24.4 48.0 1013.1 0 0 0 0 0 0 73 170.4 48 0 0 0 0
4 3712035 44 1200 24.4 48.0 1013.1 0 0 0 0 0 0 71 35.1 36 0 0 0 0
5 5120760 52 1500 24.4 48.1 1013.1 1 1 0 0 0 0 72 41.5 48 0 8 -20 0
6 5121110 17 1800 24.4 48.1 1013.1 0 0 0 0 0 0 71 13.6 36 1 0 0 0
7 9021447 39 2100 24.5 48.2 1013.0 0 0 0 0 0 0 66 31.1 48 16 0 0 0
8 10832120 47 2400 24.5 48.2 1013.0 0 0 1 0 0 0 72 37.5 48 0 0 0 31
```

（6 は前のイベントから 400 µs 以内に来た重なりの例（Flags 1）、7 はベースラインが 55 mV を下回った例（Flags 16）。300 µs 以内の次のトリガは同じパルスとして数えないので、行にはなりません。）

### 5.3 コマンド応答例

```
→ GET_VER\n
← VER:FW=2.1.0 BOARD=v2.1 FMT=3\n

→ GET_THRESH\n
← THRESH:12 VTH:112.5\n

→ SET_MODE:ANALOG\n
← MODE:ANALOG\n

→ AUTO_THRESH\n
← ### Auto-calibrating threshold...\n
← ### Auto-threshold calib: n=83333 p2=68 p50=72 p98=76 max=131 rms=2.41 mV margin=10 -> thr=14\n
← THRESH:14 VTH:112.5\n
← AUTO_MARGIN:10\n

→ SET_VTH:120\n
← VTH:120.0\n
← THRESH:14 VTH:120.0\n

→ GET_HV\n
← HV:29.02 MON:2638.4 K:11.0000\n

→ SET_PWM:96\n
← ### SET_PWM/GET_PWM are for the v2 board. On v2.1 use SET_VTH:<mV> (MCP4728 ch A).\n
← VTH:120.0\n
```

---

## 6. v2 基板（v2 ファーム）との違い

v2 基板では、これまでどおり v2 のフォルダ（`cosmic-ray-detector-v2/arduino/v2/`）にある `COSMICRAY_DETECTOR_ESP32-S3-Nano-v2/` のファームと `index.html` を使います。
Web アプリを両方に対応させる場合は、次の違いを見分けてください。

| 項目 | v2 ファーム | v2.1 ファーム（FMT:3） |
|---|---|---|
| 見分け方 | `Booting v2...`。ヘッダに `### FMT:` が無い。`GET_VER` に応答しない（知らないコマンドは無視） | `Booting v2.1...`、`### FMT:3`、`VER:FW=2.1.0 BOARD=v2.1 FMT=3` |
| ヘッダの列名 | `### Event Time[us] ADC[0-4095] Deadtime[us] ... Ana3`（13 列） | `### Event Time[us] ADC Deadtime[us] ... Dt3[us]`（20 列） |
| しきい値の行 | `### Signal threshold: <n> (Duty <d>)` | `### Signal threshold: <n> (VTH <mV> mV)` |
| 時刻・デッドタイム | µs | µs（同じ） |
| ADC 列 | ピークホールドの値そのもの（0–4095 の絶対値） | ピーク − 直前のベースライン（高さ） |
| Ana1〜3 | トリガ後に 1 回 analogRead した値 | DMA で取った高さ（`EXT_ANA` で取ったものだけ。ほかは 0） |
| Dig1〜3 | トリガ後の DIG_IN のレベル | ±COIN_WIN 以内に立ち上がりがあれば 1。時刻差は Dt 列 |
| しきい値の応答 | `THRESH:<n> DUTY:<d>`、`PWM:<d>` | `THRESH:<n> VTH:<mV>`、`VTH:<mV>` |
| コンパレータのしきい値 | `SET_PWM:<0-255>` / `GET_PWM` / `AUTO_PWM[:<target>]`（D2 の PWM） | `SET_VTH:<mV>` / `GET_VTH` / `AUTO_VTH`（`AUTO_PWM` は別名） |
| 起動時の較正 | 毎回 `AUTO_THRESH`（最大値 + マージン、既定 50） | 初回と `CALIBRATE` のときだけ。マージン既定 10、p98 方式。ゲインは毎回測り直す（`### Gain check: ...`） |
| 起動時のモード | 必ず ANALOG（保存したモードは無視） | 保存したモード（既定 DIGITAL） |
| オシロ | ON の間は計数を止める | 計数を止めない |
| BLE の送信 | 20 バイトずつ、3 ms おき | MTU − 3 バイトずつ（最大 244） |
| 行末 | Serial は `\r\n`、BLE は `\n` | どちらも `\n` |
| コマンド | 31 文字まで（超えた分を切って実行）。BLE のコマンドは受信処理の中で実行 | 64 文字まで（超えた行は実行しない）。`loop()` で実行 |
| 知らないコマンド | 応答なし | `### Unknown command: ...` |
| v2.1 だけのコマンド | — | `SET_OFS` `AUTO_BASE` `GET_BASE` `CALIBRATE` `SAVE_DAC` `GET_DAC` `GET_HV` `SET_HV_CAL` `NOISE` `GET_STAT` `GET_CFG` `GET_VER` `HELP` `SET_EXT_ANA` `SET_COIN_WIN` `SET_PILEUP_MIN` `SET_BLE` |

v2 の BLE 名は v2.1 でも引き継ぎます（Preferences の名前空間は v2 が `cosmic`、v2.1 が `cosmic21`）。

---

## 7. 参考ファイル

- ファーム（v2.1）: `arduino/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.1/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.1.ino`
- 波形プローブ（v2.1、計数しない）: `arduino/COSMICRAY_WAVEFORM_ESP32-S3-Nano-v2.1/`（`wave_plotter.html` から使う）
- ファーム（v2 基板）: `cosmic-ray-detector-v2/arduino/v2/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.ino`
- ダッシュボード: `arduino/index.html`（v2.1）、`cosmic-ray-detector-v2/arduino/v2/index.html`（v2）
- ユーザーマニュアル: `arduino/MANUAL.html`
- 回路図: `cosmic-ray-detector.kicad_sch`（Web アプリの更新には不要。ピン配置の確認用）、設計レビュー: `review.html`
