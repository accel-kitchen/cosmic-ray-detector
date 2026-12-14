# OTAMA（LED リング版）のリング設定コマンド

ファーム `COSMICRAY_DETECTOR_ESP32-S3-Nano-v2-ringLED-full`（BUILD `2026-11-29-ring` 以降）が話すコマンド。
USB シリアルと BLE のどちらでも同じ。行末は改行。大文字小文字は区別する。
設定は NVS に保存し、すぐ画面（リング）に反映する（再起動は要らない。`SET_RING:ON|OFF` だけは従来どおり保存して再起動）。

## 設定の値

| キー | 範囲 | 既定 | 意味 |
|---|---|---|---|
| BR | 4〜120 | 48 | 明るさ（NeoPixel の全体の明るさ。120 は白の全点灯で約 0.45 A なので、USB 5V の上限に近い） |
| STYLE | 0 / 1 / 2 | 0 | 光り方。0 soft（約 0.16 秒で明るくなり、約 1.8 秒で消える）／1 twinkle（約 0.04 秒で明るくなり、約 2.2 秒の長い余韻）／2 ripple（ランダムな 1 点から両回りに約 0.1 秒で広がる。方向の情報ではなく、見た目の演出） |
| PAL | 0 / 1 | 0 | 色の割り当て。0 虹（x=0 が青、x=1 が赤。色相 = (1−x)×240°、彩度・明度は最大）／1 色覚に優しい（x=0 青 (30,70,255) → x=0.5 白 (255,255,255) → x=1 橙 (255,110,0)、各区間は RGB の直線補間） |
| IDLE | 0 / 1 / 2 | 1 | 待機中の表示。0 消灯／1 暗い白点が周回（250 ms ごと）／2 ゆっくり呼吸（周期約 6 秒、明るさ 0〜6/255 の整数が変わるときだけ書く） |
| RARE | 0 / 1 | 1 | 1 のとき、波高 x が 0.8 以上の大きな信号は、最初の光の 0.35 秒後にもう一度光る（2 回光る） |

x は波高の対数での位置（0 = しきい値、1 = ADC 最大）。ファームの `ringHueFromX()` と同じ。

## コマンドと応答

| 送る | 応答 | 備考 |
|---|---|---|
| `GET_RING` | `RING:ON`（または `RING:OFF`）に続けて `RINGCFG: BR:48 STYLE:0 PAL:0 IDLE:1 RARE:1` | リングが OFF のときも RINGCFG を返す（値は保存されている） |
| `SET_RING:ON` / `SET_RING:OFF` | `RING:…`、`RINGCFG: …`、`### RING: setting saved. Restarting in 1s...` | 保存して再起動（従来どおり）。GPS が ON のとき `SET_RING:ON` は断る |
| `SET_RING_BR:<n>` | `RINGCFG: …` | 範囲外は `### RING: bad value (BR 4-120)` |
| `SET_RING_STYLE:<n>` | `RINGCFG: …` | 範囲外は `### RING: bad value (STYLE 0-2)` |
| `SET_RING_PAL:<n>` | `RINGCFG: …` | 範囲外は `### RING: bad value (PAL 0-1)` |
| `SET_RING_IDLE:<n>` | `RINGCFG: …` | 範囲外は `### RING: bad value (IDLE 0-2)` |
| `SET_RING_RARE:<0\|1>` | `RINGCFG: …` | 範囲外は `### RING: bad value (RARE 0-1)` |
| `RING_PREVIEW:<p>` | `### RING: preview x=0.50` | p は 0〜100（%）。x = p/100 の波高が来たものとして今の設定で 1 回光らせる（RARE が ON で p ≥ 80 なら 2 回）。計数・保存・統計には入らない。リングが OFF かオシロ中は `### RING: preview skipped (ring off)` / `(scope on)`。範囲外は `### RING: bad value (PREVIEW 0-100)` |
| `RING_TEST` | `### RING: wiring test done` | 配線テスト。1 個ずつ赤 → 緑 → 青、最後に全部を暗い白（約 5.6 秒、その間は数えない。コマンドとしてデッドタイムに入る）。リングが OFF / オシロ中は `### RING: test skipped (ring off)` / `(scope on)` |

起動時のヘッダーには、従来の `RING:ON|OFF` の次の行に `RINGCFG: …` も出す。
`RINGCFG:` の値は空白区切りの `KEY:value`。パーサーは未知のキーを読み飛ばすこと（あとからキーを足せるように）。

## ファームの版の見分け

`GET_VER` の BUILD の末尾が `-ring`（例 `2026-11-29-ring`）。BOARD は `v2` のまま。
リング設定に未対応の古いリング版（BUILD `2026-11-20b-ring`）は `SET_RING_*` に何も返さない（知らないコマンドは無視される）。
