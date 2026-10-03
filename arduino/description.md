# Cosmic Ray Detector v2 — Web アプリ向け仕様書

Web アプリ（ブラウザ側の受信・可視化ツール）を v2 ファームウェア
（`COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.ino`）に合わせて更新するための
引き継ぎドキュメント。

- 対象ハードウェア: Arduino Nano ESP32 + cosmic-ray-detector v2 基板
- 対象ファーム: `COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.ino`
- 通信: USB シリアル（**9600 bps**）／ BLE Nordic UART Service（NUS）
- デバイス名: `CosmicRay`

> ⚠️ 既存の `MANUAL.html` は旧仕様が残っている箇所があります（10bit ADC、
> SiPM[mV] 列など）。**本ドキュメントが最新仕様**です。不一致があった場合は
> `.ino` 実装 > `description.md` > `MANUAL.html` の優先順で正とする。

---

## 1. 接続プロトコル

### 1.1 BLE（Nordic UART Service）

| 項目 | 値 |
|---|---|
| デバイス名（広告名） | `CosmicRay` |
| Service UUID | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` |
| RX Characteristic（アプリ→デバイス, Write / Write-No-Response）| `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` |
| TX Characteristic（デバイス→アプリ, Notify）| `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` |

- デバイス側の TX は **20 バイト単位にチャンク分割して Notify** する。
  アプリ側は 1 フレーム＝1 行とは限らないので、**改行 (`\n`) 到来まで
  バッファリングして行単位に結合**すること。
- 1 回の Notify 間隔は最短 3 ms（連続チャンク時）。受信バッファは
  余裕を持って確保する。
- RX（コマンド送信）は **改行（`\n` または `\r`）で確定**。連結送信も可だが、
  1 コマンドは 31 文字以内に収めること。

### 1.2 Web Serial API（USB 直結）

- ブラウザから `navigator.serial.requestPort()` → `open({ baudRate: 9600 })`。
- 行区切り（`\n` / `\r\n` / `\r`）を自前で分割する（ESP32 側は `Serial.println` = `\r\n`）。
- 出力フォーマットは BLE と完全に同じ。**コマンド応答もまったく同じ**なので、
  伝送層だけ差し替え可能な設計にする。

---

## 2. デバイスからの受信ストリーム

起動直後に「Boot ヘッダー」、以後は「イベント行」と「コマンド応答行」が混在する。
**行単位のテキストプロトコル**、区切りはすべて **半角スペース 1 つ**。

### 2.1 Boot ヘッダー（起動時に 1 回送出）

```
##########################################################################################
### Accel Kitchen
### https://accel-kitchen.com/
### info@accel-kitchen.com
### SD log file: /LOG0001.TXT              ← SD 無効時はこの行が出ない
### Signal threshold: 120 (Duty 30)
MODE:DIGITAL                                ← ※ `###` が付かない点に注意
### Event Time[ms] ADC[0-4095] Deadtime[ms] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3
##########################################################################################
```

Boot ヘッダーより **前** に以下の単発行も来る（順番固定ではないが概ねこの順）：

```
Booting v2...
BLE: Advertising as 'CosmicRay'
SD: init OK at 4000000 Hz    (失敗時は "SD: init failed (CS=... )")
SD: ready
SD: logging to /LOG0001.TXT
BME280: OK                   (失敗時は "BME280: not found")
```

Web アプリは **`### Event ...`** の行を「ヘッダ完了」のトリガーとして使えば、
以後はイベント行のパースに切り替えられる。

### 2.2 イベント行（毎イベント 1 行）

```
<count> <time_ms> <adc> <deadtime_ms> <temp_c> <hum_pct> <press_hPa> <d1> <d2> <d3> <a1> <a2> <a3>
```

例：
```
42 18732 1938 732 24.3 48.2 1013.1 1 0 1 612 28 701
```

| 列 | 型 | 意味 | 備考（v1 → v2 変更点） |
|---|---|---|---|
| `count` | uint32 | 累積イベント番号 | 変更なし |
| `time_ms` | uint32 | 起動からの経過時間 [ms] | 変更なし |
| `adc` | int (**0-4095**) | 自検出器 ピークホールド ADC 値 | **12bit 化**（旧 10bit / 0-1023）|
| `deadtime_ms` | uint32 | 累積デッドタイム [ms] | 変更なし |
| `temp_c` | float (1桁) | BME280 温度 [°C] | NTC → BME280 |
| `hum_pct` | float (1桁) | **BME280 相対湿度 [%]** | **新規列** |
| `press_hPa` | float (1桁) | **BME280 気圧 [hPa]** | **新規列** |
| `d1`〜`d3` | 0 / 1 | 外部検出器 1〜3 のデジタル値 | v1 後期で追加済み |
| `a1`〜`a3` | int (**0-4095**) | 外部検出器 1〜3 のアナログ値 | **12bit 化**（旧 0-1023）|

> 🗑 **廃止**: 旧版にあった `SiPM[mV]` 列（11 次多項式で電圧換算していたもの）
> は **削除**。アプリ側が mV 表示を必要とするなら、ADC 値からアプリ内で換算する。
>
> 🗑 **廃止**: Master/Slave ペアモードに関連する列 / コマンドは v2 で削除。

### 2.3 コマンド応答行

| 応答 | 形式 | 例 |
|---|---|---|
| 閾値クエリ応答 | `THRESH:<sig> DUTY:<duty>` | `THRESH:120 DUTY:30` |
| モードクエリ応答 | `MODE:<DIGITAL\|DUAL\|ANALOG>` | `MODE:DUAL` |
| 自動校正時の中間ログ | `### Auto-threshold calib: min=.. avg=.. max=.. -> thr=..` | 情報表示用 |
| 起動時のモード行 | `MODE:<..>` | Boot ヘッダー内 |
| SD 書き込み失敗時 | `SD: write failed` | 通知として扱う |

`SET_THRESH:` / `SET_MODE:` は、成功時に **現在値のクエリ応答と同じ行** を返す
（`THRESH:... DUTY:...` もしくは `MODE:...`）。すなわち状態変更は
**応答行を pull ではなく push**される設計。アプリは送信後に即座に状態を
更新するのではなく、**応答行の到来を待って UI を更新**するのが正。

### 2.4 どの行が何か、を見分けるヒント

パーサは次の順で判定すれば良い：

1. `###` で始まる → ヘッダ／情報ログ（UI の status バーに流す等）
2. `THRESH:` で始まる → 閾値応答
3. `MODE:` で始まる → モード応答
4. `SD:` / `BLE:` / `BME280:` / `Booting` / `OLED` で始まる → システムメッセージ
5. 最初のトークンが純粋な数字で 13 個のトークンがある → イベント行

---

## 3. アプリ → デバイスのコマンド

すべて ASCII、**大文字小文字区別あり**、末尾に `\n` を付けて送る。

### 3.1 閾値関連（v1 から概ね踏襲）

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_THRESH` | 現在の閾値と PWM Duty を取得 | `THRESH:<sig> DUTY:<duty>` |
| `SET_THRESH:<n>` | 閾値を `n` (0-4095) に設定、Preferences に保存、PWM に反映 | `THRESH:<sig> DUTY:<duty>` |
| `AUTO_THRESH` | ノイズフロアを 100 サンプル測定し自動校正 | 校正ログ → `THRESH:... DUTY:...` |

> ⚠️ **範囲が v1 と異なる**：v1 は `0-1023` だったが、v2 は **`0-4095`**（12bit）。
> 旧 UI のスライダ / 入力バリデーションを更新する必要がある。

> ⚠️ v1 の `SET_THRESH:sig,rst`（カンマ区切り 2 引数）は **廃止**。
> リセットはハードウェアコンパレータ側で処理するため不要。

### 3.2 トリガーモード（**v2 新規**）

| コマンド | 説明 | 応答 |
|---|---|---|
| `GET_MODE` | 現在のトリガーモードを取得 | `MODE:<DIGITAL\|DUAL\|ANALOG>` |
| `SET_MODE:DIGITAL` | デジタル専用（D0 立ち上がりで ISR 起動）| `MODE:DIGITAL` |
| `SET_MODE:DUAL` | デジタル + アナログ再確認（ISR で ADC を読み、閾値未満なら棄却） | `MODE:DUAL` |
| `SET_MODE:ANALOG` | アナログ専用（ループ内で A0 をポーリング）| `MODE:ANALOG` |

モードは Preferences に保存され、次回起動時も維持される。

**UI での推奨表現**（セグメントボタン or プルダウン）：

- **Digital**: 高速。外部コンパレータの立ち上がりで即カウント。
  誤トリガー耐性は校正精度依存。
- **Dual**: コンパレータでトリガーした後、ソフト側で ADC 再サンプルし、
  閾値未満のイベントを捨てる。多少重いが誤検出が減る。
- **Analog**: ISR を使わず、メインループで A0 をポーリング。
  コンパレータ無し基板／デバッグ用の互換モード。**レート上限低**。

> Web アプリで表示するときは「Digital / Dual / Analog」のラジオ選択 UI にして、
> 切替直後に `GET_MODE` で実値を確認する実装を推奨。

---

## 4. 既存 Web アプリの更新チェックリスト

v1 ベースの Web アプリがある前提で、最低限の修正ポイント：

- [ ] **ADC 範囲 `0-1023` → `0-4095`** に拡張（ヒストグラムの bin、スライダ、
      軸スケール、CSV エクスポートの数値範囲チェック）
- [ ] **イベント行のパーサを 13 列に更新**（`time, adc, deadtime, temp, hum, press, d1..3, a1..3`）。
      count が先頭に来ている点に注意（v1 の旧形式では count が抜けていた版もある）。
- [ ] **SiPM[mV] 列を削除**。必要なら ADC から任意換算式でアプリ側算出へ。
- [ ] **温度だけでなく `湿度 [%]` `気圧 [hPa]` の表示／ロギング領域**を追加。
- [ ] **MODE 切替 UI**（3 択）を追加、`SET_MODE:*` 送信と `MODE:*` 応答で
      双方向同期。初回接続時は `GET_MODE` / `GET_THRESH` を自動送信して UI を初期化。
- [ ] Master/Slave 連動 UI が残っていたら削除。
- [ ] 起動メッセージ（`Booting v2...`、`SD: ...`、`BME280: ...`）を
      **接続ステータスパネル** に表示すると、ユーザーが故障時に状況を把握しやすい。
- [ ] BLE では **20 バイト単位でチャンクが届く** 点。行バッファは改行で確定。
- [ ] 返答が同期応答ではなく **push 型**（`SET_* → MODE:/THRESH:` が後追いで来る）
      なので、送信 Promise を応答行到来で解決する設計にする。

---

## 5. 検証用フィクスチャ（アプリ側 単体テストに使えるサンプル）

### 5.1 Boot ヘッダ例

```
Booting v2...
BLE: Advertising as 'CosmicRay'
SD: init OK at 4000000 Hz
SD: ready
SD: logging to /LOG0003.TXT
BME280: OK
##########################################################################################
### Accel Kitchen
### https://accel-kitchen.com/
### info@accel-kitchen.com
### SD log file: /LOG0003.TXT
### Signal threshold: 480 (Duty 120)
MODE:DUAL
### Event Time[ms] ADC[0-4095] Deadtime[ms] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3
##########################################################################################
```

### 5.2 イベント行例（10 件）

```
1 523 2104 12 24.3 47.9 1013.2 0 0 0 128 512 304
2 1189 1872 18 24.3 47.9 1013.2 1 0 0 141 498 312
3 2044 3901 25 24.4 48.0 1013.1 0 1 0 132 602 295
4 3712 2255 33 24.4 48.0 1013.1 0 0 0 119 487 308
5 5120 2088 40 24.4 48.1 1013.1 1 1 0 144 533 317
6 7305 4005 48 24.5 48.1 1013.0 0 0 1 125 521 301
7 9021 2341 55 24.5 48.2 1013.0 0 0 0 137 505 296
8 10832 1966 62 24.5 48.2 1013.0 1 0 0 140 488 310
9 12544 3488 70 24.6 48.3 1012.9 0 0 0 122 517 308
10 14801 2109 77 24.6 48.3 1012.9 0 1 0 138 524 313
```

### 5.3 コマンド応答例

```
→ GET_THRESH\n
← THRESH:480 DUTY:120\n

→ SET_MODE:ANALOG\n
← MODE:ANALOG\n

→ AUTO_THRESH\n
← ### Auto-calibrating threshold...\n
← ### Auto-threshold calib: min=112 avg=178 max=244 -> thr=640\n
← THRESH:640 DUTY:160\n
```

---

## 6. 参考ファイル

- ファーム実体: `arduino/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2/COSMICRAY_DETECTOR_ESP32-S3-Nano-v2.ino`
- 回路図: `cosmic-ray-detector.kicad_sch`（Web アプリ更新には不要だがピン配置確認用）
- 既存マニュアル（一部旧仕様が残る）: `arduino/MANUAL.html`
