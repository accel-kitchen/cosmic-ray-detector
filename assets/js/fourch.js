// 4ch console (fourch.html), four tabs:
//   計測 (measure): event lines (FMT:4), RUN4 live/dead time -> counts, rates, pulse-height histograms, light curve,
//        multiplicity, latest events, log saving (download / File System Access auto-save), PC beep.
//   位置 (map): live position map of a detector read from four sides; same run and events as the 計測 tab.
//   調整 (tune): scope over CH1-4 and per-channel VTH / OFS / software trigger level (unchanged).
//   設定 (settings): trigger source, COIN window, channel mask, dead time, switches, beep / vibration, devices,
//        TEST pulse, SD card list + download, time.
// Firmware: cosmic-ray-detector-4ch firmware/fourch (measuring; its header comment is the protocol) or the older
// firmware/fourch_console (tuning only: no MEAS4 after GET_CFG -> the measuring view says so).
// Self-contained: does not load core.js (the counting console), only its CSS.
'use strict';

const CH_COLORS = ['#2E8BA0', '#C8654E', '#5E7F1F', '#7A5BA6'];
const $ = id => document.getElementById(id);

// ---------------------------------------------------------------- text (ja / en)
const TEXT = {
  ja: {
    tagTest: '試験用', connectUsb: 'USB でつなぐ', demo: 'デモ', disconnect: '切断', backMain: 'ほかの機種',
    intro: '4ch 基板のファーム（4ch リポジトリの <b>firmware/fourch</b>）と話すページです。<b>計測</b>でイベントを数え、<b>位置</b>で 4 面から読む検出器の分布図を見て、<b>調整</b>でオシロを見ながら VTH・OFS・しきい値を決め、<b>設定</b>でトリガーや SD・表示を切り替えます。調整だけの旧ファーム（firmware/fourch_console）でも「調整」は使えます。v2 / v2.1 のファームはこの基板に書き込まないでください。',
    notConnected: '未接続', connected: '接続中（USB）', demoOn: 'デモ（模擬の基板）', connecting: '接続中…',
    scopeRun: 'オシロを動かす', trigMode: '撮り方', normal: 'トリガー', free: '連続', src: 'トリガー元', rate: '最大', perSec: '本/秒',
    persist: '残像', yAxis: '縦軸', yAuto: '自動', yFull: '0〜4095', showVth: 'VTH の線', freeze: '止める', resume: '再開', clear: 'クリア', save: '波形を保存',
    frames: '波形', period: '1 点', bad: '壊れた行',
    srcAny: '表示中のどれか（ADC）', srcAdc: 'CH{n} の ADC', srcCmp: 'CH{n} の比較器（TRIG）',
    srcLblAdc: 'ADC', srcLblCmp: '比較器', logicOr: 'OR（どれか）', logicAnd: 'AND（すべて）', win: '同時とみなす幅',
    srcHintAny: 'トリガー元を選んでいないので、表示中の CH の ADC のどれかが超えたら撮ります。ADC / 比較器は何個でも選べます（OR は 1 つでも反応したら、AND は選んだ全部が揃ったら撮ります）。',
    srcHintOr: '{list} のどれか 1 つでも反応したら撮ります。',
    srcHintAnd: '{list} のすべてが {w} µs 以内に揃ったら撮ります（波形は最初に反応したところが 0 µs）。',
    srcHintWide: ' ただし画面に出るのは最初の反応から {s} µs 先までなので、それより遅れて揃った分は画面の外になります。',
    srcHintAnd1: 'AND は 2 つ以上選んだときだけ働きます（1 つだけなら OR と同じ）。',
    srcHintOld: 'この基板のファームはトリガー元を 1 つしか選べません（複数選択・AND/OR は firmware/fourch の 2026-12-19j 以降）。',
    srcName: { adc: 'CH{n} の ADC', cmp: 'CH{n} の比較器' }, srcJoinOr: ' / ', srcJoinAnd: ' と ',
    scopeNote: '縦軸は ESP32 の ADC の生の値（0〜4095、右は較正した mV）。波形は整形後（ANA_OUT）。破線はソフトトリガーの水準で、つまんで上下に動かせます。点線の VTH はアンプ出力（整形前）と比べる値なので、パルスの高さは波形と同じではありません（ベースラインとの位置関係だけ見てください）。比較器をトリガー元にしたときの位置は、1 点の間隔（12 µs × CH 数）と、比較器の時刻を最も近い標本に置く分だけ不確かです（TEST パルスの実測では ADC のしきい値超えが比較器より 20〜50 µs 遅れた。実パルスは要確認）。複数 CH を表示すると、点は CH ごとに 12 µs ずつずれた時刻にあり、横軸は単一の ADC ソースならそのトリガー CH の点を 0 に、それ以外（AND・比較器・フリーラン）は周回の先頭を 0 にしています。表示する CH を減らすと 1 点の間隔が縮みます（12 µs × CH 数。ADC 全体の限界が 12 µs / 点なので、1 CH のときが最速）。比較器と ADC を AND にするときは、ADC のほうが整形で遅れて超える（見積もり: 数十 µs）ので幅を広めに。',
    baseline: 'ベースライン', cmpRate: '比較器（TRIG）', swRate: 'ソフトトリガー', duty: 'TRIG が High の割合', cmpInWf: '波形で比較器が反応',
    gnTitle: 'ゲイン調整の見張り（トリマを回すとき）', gnNoise: '雑音', gnRate: '件/秒（THR 超え）', gnKeep: '今の値を覚える', gnDrop: '覚えた値を消す', gnWas: '前 {v}', gnKept: '覚えた時刻 {t}',
    gnNote: '単位は ADC の値です。ベースラインは下端に近いと低く出るので、ゲインには比例しません。何分の 1 になったかは、波高分布を「基準にする」で重ねて比べてください。',
    notSampled: '—（オシロに出していない）', perS: '/s', show: 'オシロに出す',
    vthHint: 'VTH はアンプ出力（整形前）と比べる。比較器が切り替わる点は ADC のベースライン（{b} mV）とずれるので、VTH スキャンで確かめてから決めてください。',
    vthBelow: 'VTH がベースライン（約 {b} mV）より下です。比較器は出しっぱなしになるはずです。',
    storm: '比較器が 10 ms に 300 回を超えて切り替わっています（VTH がノイズの中。SiPM をつないだチャンネルでは暗パルスでも起こる）。ファームはこのチャンネルの割り込みを止めているので、比較器の数はこの間数えていません。VTH を上げてください。',
    vthScanTip: '直前の VTH スキャンで、比較器がノイズで反応していた範囲（High が 2 % 以上、毎秒 200 回超、または割り込み停止）の上端 +20 mV にします。先にスキャンしてください。',
    paused: '止めている（多すぎ）',
    vscanQuiet: 'ノイズで反応する範囲の上端: {v} mV（「静かな点+20」で {w} mV）', vscanNoisyTop: 'スキャンの上端までノイズで反応しています。終了をもっと上にしてください。',
    thrBelow: 'しきい値がベースラインのゆらぎ（3σ）の中にあります。ノイズでトリガーがかかり続けます。',
    thrAuto: 'ベースライン+{k}σ', thrAutoTip: '直近 10 秒のノイズの幅 σ の {k} 倍上（少なくとも +150）にします: 今なら {v}（ベースライン {b}、σ {s}）。押したあと数秒かけて測り直し、値を整えます。線源を離し、光が入っていない状態で押してください。', thrAutoWait: 'ノイズの幅を測っています（表示していないチャンネルでは測れません）。', vscan: 'VTH を掃引', vscanRun: '掃引する', vscanStop: '中止', from: '開始', to: '終了', step: '刻み', dwell: '1 点の時間',
    vscanLead: 'VTH を少しずつ変え、比較器の出力が High の割合と立ち上がりの数を測ります。比較器が動いていれば、ベースライン付近で割合が 1 から 0 に落ちます。',
    vscanHalf: '50 % を横切る VTH: {v} mV', vscanNoCross: '割合が 0.5 を横切りませんでした（ずっと {s}）。', always0: '0', always1: '1',
    toolsTitle: '基板の設定', toolsLead: '変えた値は基板の電源を切ると消えます。「設定を基板に保存」で、次の起動からその値を使います。',
    dead: 'デッドタイム', deadSet: '設定', rawShort: '生',
    deadLead: 'あるチャンネルが 1 回トリガーしたら、この時間のあいだそのチャンネルの次のトリガーは数えません（1 個のパルスのバタつきを 1 回にまとめる）。0 で無効。比較器の立ち上がり（「調整」のカードの数・比較器トリガー・掃引）に効き、計測ファームでは ADC トリガーにも効きます。カードのかっこ内の「生」はまとめる前の回数です。',
    deadMoved: 'デッドタイムの設定は「設定」タブに移りました。',
    avBanner: 'VTH が 2000 mV のままです（比較器はまだ働いていません）。ノイズの上に自動で合わせられます。',
    avGo: '自動調整する', avLater: 'あとで', avBtn: 'VTH を自動調整（4 CH）',
    avNote: 'CH ごとに VTH を掃引し、ノイズで反応する範囲の上端 + 20 mV に設定します（各 CH の「VTH を掃引」の「静かな点 + 20」と同じ規則）。結果は HV・温度・待ち時間で動くので、条件が変わったらやり直してください。基板には書き込みません — 気に入ったら「設定を基板に保存」を押してください（保存しないと次の起動は 2000 mV）。',
    avNeedScope: 'オシロを動かしているときだけ自動調整できます（計測を止めて掃引するため）。',
    avRunning: 'CH{c} を掃引中…（{n} / 4）', avStopped: '中止しました。', avAllFail: 'どの CH も調整できませんでした。VTH は元のまま（2000 mV なら比較器は何も数えません）。', avDone: '終わりました: {list}。',
    avOne: 'CH{c} {v} mV', avFail: 'CH{c} 決まらず（2000 のまま）',
    avSaveHint: ' 基板に保存するには「設定を基板に保存」を押してください。',
    avResets: '自動調整のあと、基板は計数を最初からやり直します（RESET と同じ）。続けますか？',
    avFwRunning: '基板が全 CH の VTH を合わせています（約 15 秒。この間、計数は止まります）…',
    avCancelled: '自動調整は始まらなかった（{why}）。', avPartial: '一部の CH は調整できなかった（{list}）。その CH は元の VTH のまま。',
    stCount: '計数中', stSrcEff: '実効トリガー {e}', stSrcReq: '（要求 {r}。比較器は全 CH の VTH が揃うまで使われず ADC で数えている）', stCh: 'CH {m}',
    stAuto: '自動調整中 {c} / 4・計数対象外', stAutoPend: '自動調整の待機中（HV / 条件待ち）・計数対象外', stScope: 'スコープ中・計数停止', stStop: '計数停止中', stIdle: '未接続', stStale: '最終受信 {t}（{s} 秒前）', stFail: '調整失敗 CH {m}', stDemo: 'デモ',
    scopeVthTag: '整形前', thrDiff: '基線から',
    ledTitle: 'LED の明るさ・光らせ方', ledLevel: '明るさ', ledMs: '点灯時間', ledMode: '光り方', ledFlat: '一定', ledHeight: '波高で変える', ledMin: '光る条件',
    ledMin1: 'すべてのイベント', ledMin2: '2 CH 以上', ledMin3: '3 CH 以上', ledMin4: '4 CH 全部', ledTest: '試しに光らせる',
    ledCur: '基板: 明るさ {l} / 64、{ms} ms、{m}、{n} CH 以上', ledModeFlat: '一定', ledModeHeight: '波高で明るさが変わる（暗 1/4 〜 全開）',
    ledOld: 'このファームには LED の設定がありません（firmware/fourch の 2026-12-19k 以降）。',
    ledNote: '明るさは 64 までに制限しています。それでも 4 個を同時に長く点けると、計画の目標（4 個で 20 mA 以内）を超えるかもしれません（1 色あたりの電流が未確認のため）。光るのは一瞬なので平均は小さいはずですが、電流計で確かめるまでは上げすぎないでください。',
    dacRead: 'DAC を読み返す', saveCfg: '設定を基板に保存', resetCfg: '初期値に戻す', safeVth: 'VTH を全部 2000 mV に',
    resetConfirm: '基板に保存した設定を消し、全チャンネルを VTH 2000 mV・OFS 1591 mV・しきい値 400 に戻します。よいですか？',
    logTitle: 'シリアルの記録', logAll: 'ST4・WF4・RUN4・イベント・SD の行も出す', send: '送る',
    dacCol: ['出力', 'コード', 'mV', '設定', '基準', 'PD', 'ゲイン'],
    noSerial: 'このブラウザは Web Serial に対応していません。Chrome か Edge で開いてください。',
    openFail: 'ポートを開けませんでした（ほかのプログラムが使っているかもしれません）: {m}',
    wrongFw: '基板が 4ch のコンソール用ファームの返事をしません。v2 / v2.1 のファームや別のスケッチが入っていないか確かめてください（4ch 基板に v2 / v2.1 のファームは書き込まないでください）。',
    dacWarn: 'DAC が返事をしません（0x60: {a}、0x61: {b}）。',
    dacSwapped: 'この基板は 2 個の DAC（MCP4728）が設計と逆に付いています（0x60 が CH3/CH4、0x61 が CH1/CH2）。ファームが起動時に比較器で確かめて、入れ替えて扱っています。画面の CH 番号は基板の CH 番号のままで正しいです。',
    dacUnknown: 'ファームが起動時に DAC の向きを確かめられませんでした（比較器が反応しない）。設計どおり（0x60 = CH1/CH2）として扱っています。VTH や OFS が別のチャンネルに効くときは「DAC の向きを調べ直す」を押してください。',
    dacProbe: 'DAC の向きを調べ直す', dacMapSwapped: '入れ替え', dacMapDesign: '設計どおり',
    savedWf: '{n} 本の波形を保存しました。',
    cmdHint: 'HELP でコマンドの一覧',
    // ---- tabs / measuring view
    tabMeas: '計測', tabMap: '位置', tabTune: '調整', tabSet: '設定',
    scopeStop: 'オシロを止める', goTune: '調整へ',
    pausedScope: 'オシロが動いているあいだ、基板はイベントを数えません（その時間はデッドタイムになります）。「調整」タブを離れると自動で止めます。',
    pausedRun: '基板がイベントを数えていません（RUN4 の measuring が 0）。',
    oldFw: 'この基板のファームは調整用（fourch_console）で、イベントを数えません。計測には firmware/fourch を書き込んでください。「調整」はこのまま使えます。',
    oldFwSet: 'このファームは調整用（fourch_console）です。ここで使えるのはデッドタイムだけです。',
    noTest: 'TEST パルスを除く', resetRun: 'RESET（数え直す）', pcBeep: 'PC で音を鳴らす', saveLog: 'ログを保存',
    autoSave: '長時間記録を始める…', autoStop: '記録を止める',
    demoBar: 'デモ：画面の数字は模擬データです。本物の検出器の測定ではありません', demoEnd: 'デモを終える', demoSave: 'これはデモの模擬データです。本物の測定ではありません。\n\n保存しますか？（{f}）',
    hcLight: '多くのチャンネルで、同時にベースラインか雑音が上がっています。光が入っているかもしれません。検出器の覆いを確かめてください',
    hcLow: '多くのチャンネルで、しきい値が雑音の中に入っています。光が入っているか、しきい値が低すぎます',
    hcNoisy: 'CH{m} のベースラインか雑音が高くなっています。覆いとケーブルを確かめてください', hcStuck: 'CH{m} の値が上限に張り付いています。ケーブルの向き（HV と SIG の入れ替わり）を確かめてください',
    hcQuiet: 'CH{m} の雑音が急に小さくなりました。ヘッドのケーブルが抜けたかもしれません', hcSilent: 'CH{m} が急に反応しなくなりました。ケーブルとしきい値を確かめてください',
    hcHv: 'バイアス電圧が {v} V です（いつもは {r} V）。電源とケーブルを確かめてください', hcRate: '計数が 1 秒 {r} 件から {v} 件に急に増えました。線源を近づけたのなら問題ありません',
    hcSince: '{t} から', hcNow: '計数 {v} 件/秒', hcAccept: 'いまを普段の状態にする',
    recTitle: '長時間記録を始める', recLead: '測定のようすを確かめてから、選んだフォルダーに自動で保存し続けます。1 時間ごと（または 20 MB ごと）に新しいファイルに分けます。',
    recC1: '実機につながっている', recC1Demo: 'いまはデモです。模擬データは記録できません', recC1No: 'つながっていません。先に「USB でつなぐ」を押してください',
    recC2: '基板が数えている', recC2No: '基板が数えていません（オシロの表示中か、自動調整中です）', recC3: 'ようすは普段どおり（{v} 件/秒）', recC3Wait: 'ようすを確認中です（約 20 秒）', recC3No: '警告が出ています：{m}',
    recSrc: '線源は近くにありますか？', recSrcNo: 'ない', recSrcYes: 'ある', recSrcUnk: 'わからない', recSrcName: '線源の名前や距離', recNote: 'メモ（置き方など）',
    recReset: '数えた値を 0 に戻してから始める', recPc: '記録中は、このページを開いたままにし、PC を電源につないでおいてください。', recGo: '保存先を選んで始める', recGoWarn: '警告があるまま始める', recCancel: 'やめる',
    recOn: '記録中 {t}', recSt: '{f}（{p} 個目）· {n} 行 · 最後の保存 {a} 秒前', recErr: '保存できていません（{n} 回失敗。自動でやり直しています）: {m}',
    recLost: '基板との接続が切れ、記録はそこで止まりました。USB を確かめて、つなぎ直してから記録を始めてください', recNoData: '基板から {s} 秒データが来ていません', recNoReset: '0 に戻す指示に基板が答えませんでした。続きから記録します', recStopAsk: '記録中です。記録を止めて切断しますか？', recDone: '記録を止めました：ファイル {p} 個、{n} 行', autoSt: '{f} に {n} 行', autoErr: '自動保存に失敗したので止めました: {m}',
    stEvents: 'イベント', stElapsed: '経過', stLive: '有効時間', stRate: '全体の計数率', stM2: '2ch 以上', stEnv: '気温・湿度', stTrig: 'トリガー',
    boardN: '基板の通し番号 {n}', lost: '基板の取りこぼし {n}', deadPct: 'デッド {p} %', perSecU: '/s',
    discardConfirm: 'まだ保存していないイベントが {n} 件あります（「ログを保存」も長時間の記録もしていません）。つなぎ直すとこのページの記録は消えます。消してつなぎますか？',
    scopeStopsRun: 'オシロを動かしているあいだ、基板は計数を止めます（止めた時間はデッドタイムに入ります）。オシロを動かしますか？「キャンセル」なら止めたまま調整の画面を開きます。',
    unloadUnsaved: 'まだ保存していないイベントがあります。',
    resetConfirm2: '基板の計数・時刻・デッドタイムを 0 に戻し、このページの集計（波高分布・計数率の移り変わり・最近のイベント）も消します。受け取ったログの行は消さず、新しい見出しの行が続きます（SD のファイルも同じ）。よいですか？',
    chCount: '数', chRate: '計数率', chMean: '平均の波高', chOff: 'トリガーに使っていない',
    fmLay: 'SiPM の置き方', fmLaySide: '4 面（向かい合わせ）', fmLayC1: '下の四隅：CH1 が左上', fmLayC2: '下の四隅：CH2 が左上', fmRL: '右 − 左', fmTB: '上 − 下',
    fmNoteCorner: '下の四隅から読む検出器用。上から見て、「CH1 が左上」は 左上 CH1・右上 CH2・左下 CH3・右下 CH4、「CH2 が左上」は 左上 CH2・右上 CH1・左下 CH3・右下 CH4。横は (右の 2 つ − 左の 2 つ) / 4 つの合計、縦は (上の 2 つ − 下の 2 つ) / 合計で、下限は 4 つの合計にかかる。飽和・重なりのあるイベントは入れない。向き（回転・裏返し）は、位置の分かる線源で確かめる。',
    fmTitle: '位置の分布図', fmShown: '図に入れた件数', fmMode: '座標', fmModeSum: '4 つの合計で割る', fmModePair: '向かい合う組ごとに割る', fmMin: '波高の下限', fmWin: '範囲', fmWinAll: '始めから全部', fmWin1: '直近 1 分', fmWin5: '直近 5 分', fmBins: '細かさ', fmLogC: '色を対数に', fmClear: '分布図だけ消す',
    fmNote: '4 面から読む検出器用（CH1 の向かいが CH3、CH2 の向かいが CH4）。1 イベントが 1 点で、明るい側のチャンネルへ寄る。「4 つの合計で割る」は (CH1 − CH3) / 合計 と (CH2 − CH4) / 合計 で、下限は 4 つの合計にかかる。「組ごとに割る」は (CH1 − CH3) / (CH1 + CH3) と (CH2 − CH4) / (CH2 + CH4) で、下限は両方の組の和にかかる（光が 4 面に届くようになってから使う）。飽和・重なりのあるイベントは入れない。上下左右はチャンネルの並びで、実物とは裏返しのことがある。',
    fmInfo: '{n} 件を表示（除外: 飽和・重なり {b}、下限以下 {l}）', fmAt: ' · 横 {x}、縦 {y}: {c} 件', fmWait: 'イベントを待っています', fmCap: ' · 新しい {k} 件だけを保持',
    histTitle: '波高分布', binW: 'ビン幅', hMult: '対象', multAll: 'すべて', multM2: '2ch 以上のイベント', logY: '縦軸を対数に',
    histNote: '横軸はベースラインからの高さ（ADC のカウント、0〜4095）。そのチャンネルがトリガーしたイベントだけを入れます。',
    histNote2: 'ドラッグでその範囲を拡大、ダブルクリックで全体に戻ります（4 つの CH で共通）。「ピーク」を押してから（または Shift を押しながら）ドラッグすると、その範囲の重心・半値幅・正味の件数を下に出します。バックグラウンドは範囲の両端のビンを結んだ直線で、ピーク中にクリックすると消えます。基準の分布は有効時間の比 s で合わせて重ねたり引いたりします。引くときの誤差棒は √(n + s²·r)（n いまの件数、r 基準の件数）で、縦軸は線形にします。「分布だけ消す」のあとは、計数率と基準の比を消したときからの有効時間で計算します。',
    hY: '縦軸', hYn: '件数 / ビン', hYr: '計数率 / ビン', hRange: '横軸', hCounts: 'counts', hXAll: '全体', hPeak: 'ピーク',
    hClear: '分布だけ消す', hCsv: 'CSV を保存', hPng: 'PNG を保存',
    hRefT: '基準の分布', hRefHold: 'いまの分布を基準にする', hRefLoad: '基準を読み込む', hRefDrop: '基準を外す', hRefShow: '表示', hRefNone: 'なし', hRefOver: '重ねる', hRefSub: '引く',
    hClearConfirm: '波高分布だけを消します（件数・計数率・計数率の移り変わり・ログはそのまま、基準の分布も残ります）。よいですか？',
    clsNoTest: 'TEST 除く', clsTest: 'TEST 含む',
    refDemo: '基準はデモ（模擬）の分布です。測定ではありません', refNone: '基準なし', refInfo: '基準: 有効 {s} s、{d}、{src}', refFromHold: 'いまの分布から', refRatio: 's = {s}',
    refClassDiff: '基準の対象（{a}）がいまの表示（{b}）と違います',
    refHeld: 'いまの分布を基準にしました（有効 {s} s）。', refLoaded: '{f} を基準にしました（有効 {s} s）。',
    refBad: '基準として読めませんでした: {m}', refEmpty: 'まだ基準にする分布がありません（有効時間が 0 か、件数が 0）。',
    refErrLive: '「# live_s=」の行がないか、0 以下です', refErrBin: 'ビン幅が 4 counts ではありません（このページが書いた CSV を使ってください）', refErrRows: 'データの行がありません', refErrRow: '読めない行: {l}',
    yUnitN: '件 / {b} counts', yUnitR: '/s / {b} counts', unitN: '件', unitR: '/s', refShort: '基準',
    histHlive: '有効 {s} s', noLive: '有効時間がまだありません',
    est: '見積もり', peakRes: '重心 {c} counts、半値幅 {w} counts（{p} %）、正味 {n} 件{r}', peakRate: '（{x} /s）',
    peakRange: '範囲 {a}–{b}', peakNarrow: '範囲が狭すぎます（いまのビン幅で 3 ビン以上にしてください）', peakNoFwhm: '範囲の中で半分の高さまで下がらない', peakNone: '直線より上の正味が 0 以下です',
    peakSub: '（基準を引いたあと）', savedCsv: '波高分布を CSV に保存しました（有効 {s} s）。',
    lcTitle: '計数率の移り変わり', lcWin: '1 点の幅', min10: '10 分', total: '合計', m2: '2ch 以上', lcWait: 'データを待っています', lcLive: '有効 {s} s',
    multTitle: '何チャンネル同時か', pairNote: '表は CH a と CH b が同じイベントでトリガーした回数です。',
    recentTitle: '最近のイベント', colT: '時刻 s', colFlag: '印',
    flagNote: '時刻は RESET（または起動）からの秒。印: 重 = 前後のパルスと重なり、飽 = ADC が振り切れ、一 = もう一方のトリガー（ADC なら比較器、CMP なら ADC）も反応、TEST = TEST パルスの直後。数字は CH。',
    flagOv: '重', flagSat: '飽', flagAgree: '一', flagTest: 'TEST',
    logCapNote: 'このページが覚えておくログは最新の 50 万行までです（それより古い行は「ログを保存」に入りません）。長い計測は「長時間記録を始める…」でフォルダーを選んでください（約 10 秒ごとに追記）。',
    savedLog: '{n} 行を保存しました。', nothingToSave: 'まだ保存する行がありません。', reboot: '基板が再起動したようです（時刻が戻った）。集計は続けます。',
    // ---- settings view
    rawTitle: '4ch 生波形の保存（RAW4・診断）', rawLead: '通常の計数・同時計数はそのまま、イベントごとに CH1〜CH4 すべての生の ADC 値（グループ先頭の周回を 0 として −12〜+11 の 24 周回）を一緒に送ります。同じイベントに別の波高推定法をあとで当てるための診断機能です（既定 OFF、電源を切ると OFF に戻ります）。表示 CH の選択や ADC の取得対象とは無関係で、4ch の同時取得は変わりません。', rawOff: 'OFF', rawAll: '全件', rawEvery: '間引き', rawEveryN: '{n} 件に 1 件', rawNoise: '無トリガーの波形（雑音・基線用）', rawNoiseSet: '設定', rawNoiseUnit: '秒ごと（0 = なし）', rawNow: '状態: {m}。対象のグループ {seen}、波形 {q}（送出 {sent}）、キュー満杯で省略 {dq}、ホスト低速で省略 {dh}、無トリガー窓 {nz}（省略 {nd}）。', rawCap: '容量の目安: 1 件あたり約 {b} バイト（実測 {mb} バイト）、いまのイベント率 {r}/s で約 {kb} kB/s、150 分で約 {mb150} MB（見積もり）。', rawNote: '波形を省いても基板はイベントを数え続けます（省いた理由は RAW4X 行）。ただし PC が読まない・読み遅れると、イベント行そのものが PC の記録から欠けることがあります（R8 では受信を 60 秒止めて 613 件が欠番、RAW4 行 1 本が途中で切れた）。このページは受信側の欠番と壊れた行を数えて「計測」タブに出し、欠番・再起動・設定変更をまたぐ区間では計数率と基準の重ね合わせ・差引きを出しません（件数のみ）。保存したログの検算は tools/raw4.py（起動 ID・RESET 回数・イベント番号と基板時刻で結合し、欠番・壊れた行を数える）。',
    rxMiss: '受信欠番 {m} 件（{g} か所）', rxBad: '壊れた行 {n}', rxDup: '重複行 {n}', rxBack: '番号の巻き戻り {n}',
    brkGap: '受信欠番（イベント {a} → {b}、{m} 件）', brkBack: '再起動か番号の巻き戻り（{a} → {b}、RESET:OK なし）', brkSet: '設定の変更（{w}）', brkFit: 'FIT4 の記録不足（{m} / {n} 件）',
    noRateHist: 'この分布は件数のみ: {r}。この区間の有効時間は数えた行と対応しないので、率・基準の重ね合わせ / 差引き・基準にすることはしません（「分布だけ消す」から先は新しい区間）。',
    noRateRun: '率なし（{r}）。RESET で数え直すと出ます', noRateMore: ' ほか {n} 件',
    covFit: 'FIT4 あり {m} / {n} 件（イベント {a}〜{b}）', covRaw: 'このページで受け取った RAW4: {m} / {n} 件のイベント（イベント {a}〜{b}、RAW4X で省略 {x}、壊れた行 {bad}）。',
    refErrInvalid: 'この CSV は有効時間を復元できない区間のものです（{w}）。件数だけの分布なので、有効時間の比で合わせる基準には使えません', rawNoBoard: 'このファームは RAW4 に対応していません（build o 以降）。',
    setTrigTitle: 'トリガー', trigSrc: 'トリガー元', set: '設定', boardNow: '基板: {v}',
    trigSrcNote: 'ADC = 標本化した波形がしきい値 THR を超えたとき（ソフトトリガー）。CMP = 比較器の出力 TRIG が立ち上がったとき。CMP にする前に「調整」で VTH をノイズより上に決めてください。',
    coinWin: '同時とみなす幅', coinNote: '最初のトリガーからこの時間内にトリガーしたチャンネルを 1 つのイベント（1 行）にまとめます（10〜20000 µs）。',
    chMask: 'トリガーに使う CH',
    swAUTOTHR: '起動時に THR を自動で決める（u 版から。PC なしでも）',
    athTitle: 'しきい値（THR）の自動決定', athK: '雑音の何倍か', athGo: 'いま合わせる', athAsk: 'THR を 4 CH とも測り直して決めます（2 秒ほど）。いまの THR は置き換わります。', athNote: 'THR = ベースライン＋（雑音の幅 × この倍率）。雑音がごく小さいときは、ベースライン＋150 にします。手で決めた THR を「設定を基板に保存」で保存すると、起動時の自動は OFF になり、保存した値を使います。「いま合わせる」は 2 秒ほどで終わり、件数は 0 に戻ります。',
    athDone: '基板が THR を自動で決めました：{list}', athKept: '元のまま：{list}', athStop: 'THR の自動決定は終わりませんでした（{why}）。THR は元のままです。', athOff: '手で決めた THR を保存したので、起動時の THR の自動決定は OFF になりました（設定タブで戻せます）。',
    athWhy: { SAT: '入力が上限', HAND: '手で決めた値', FAIL: '測れない' }, athHigh: 'CH{m} は雑音がとても大きいままです。光が入っていないか確かめてください。',
    hdSat: 'CH{m}：ケーブルの HV と信号が逆かもしれません', hdSatSub: '入力が上限に張り付いています。ショートや強い光漏れでも同じようになります。電源を切ってから、ケーブルの両端が 1 番どうし・2 番どうし・3 番どうしになっているか確かめてください。', hdNone: 'CH{m}：ヘッドがつながっていないようです', hdNoneSub: 'TEST パルスには反応しますが、SiPM の雑音が見えません。ケーブルを確かめてください。使わないチャンネルなら、設定タブの「トリガーに使う CH」から外すと、この表示は出なくなります。', hdHide: '閉じる',
    bdTitle: '基板の記録', bdLead: '基板が自分で調べて残しているものです。PC をつないでいない間のことも、ここで分かります。', hdTitle: 'ヘッドのつなぎ方', hdCols: ['CH', '判定', 'ベースライン', '雑音', 'TEST の波高', '雑音 ÷ TEST'], hdSt: { OK: 'ヘッドあり', NOHEAD: 'ヘッドなし？', SAT: '上限に張り付き（逆差し？）', UNKNOWN: 'まだ（起動の約 1 分後の自己診断で決まります）' },
    stTitle: '自己診断', stGo: 'いま診断する', stRun: '診断中（20 秒ほど）', stNone: 'まだ', stOk: '異常なし', stNoRef: '比べる基準がまだありません（反応はあります）', stWarn: '確かめてください：{w}', stBoard: '基板', stOffNow: '自動の自己診断は OFF です',
    alTitle: '警報の記録', alGet: '読み直す', alClr: '記録を消す', alClrAsk: '基板に残っている警報の記録をすべて消します。元に戻せません。消しますか？', alNo: '記録はありません', alCols: ['いつ', '内容', 'CH', '続いた時間', '最高の計数'], alBoot: '日時は不明（起動から {s}）', alOpen: '（途中）',
    alKind: { LIGHT: '光漏れの疑い', LOW: 'THR が雑音の中', NOISY: '雑音が大きい', STUCK: '上限に張り付き', QUIET: '雑音が消えた（抜け？）', SILENT: '反応しない', HV: 'HV の異常', RATE: '計数の急増' },
    sdStop: 'SD カードに記録できていません。{s} 秒後にもう一度試します。続くときは、カードの空きと差し込みを確かめてください。',
    setOutTitle: '表示・音・振動・SD', swSD: 'SD に記録', swOLED: 'OLED 表示', swLED: 'LED', swBUZZER: 'ブザー', swVIB: '振動', swFIT: '波高の当てはめ（FIT4、h 版から）', swAUTOVTH: '起動時に VTH を自動で合わせる（m 版から。PC なしでも）',
    hSrc: '波高', hSrcMax: '最大値法', hSrcFit: '当てはめ（FIT4）', hFitPartial: 'FIT の値があるのは、このヒストグラムの {n} 件中 {m} 件だけです。FIT の率は出さず、件数だけ表示します。', hSrcNoFit: '当てはめの値がありません。設定タブの「波高の当てはめ」を ON にしてください（ファーム h 版から）。',
    beepTitle: 'ブザーの音の高さ', low: '低い', high: '高い', length: '長さ', beepTest: '試しに鳴らす', beepCur: '基板: {a}〜{b} Hz、{c} ms',
    vibTitle: '振動の長さ', short: '短い', long: '長い', vibTest: '試しに振動', vibCur: '基板: {a}〜{b} ms',
    memoTitle: '測定メモ', memoNote: '保存する CSV・波形・ログの先頭に付きます（このブラウザーに残ります）。空欄は「不明」と書きます。次の自動欄は基板の応答から作ります。', memoClear: 'メモを空にする',
    memo_head: 'ヘッド ID（CH ごと）', memo_crystal: '結晶・シンチレーター', memo_dist: '設置距離・向き', memo_cable: 'ケーブル', memo_trim: 'トリマの位置', memo_src: '線源・配置', memo_note: 'その他',
    outNote: 'パルスが高いほど音は高く、振動は長くなります（波高 30〜4000 カウントを対数で割り当て）。ここの設定は基板にすぐ保存されます。',
    badBeep: '低い音は 50 Hz 以上、高い音はそれより上で 20000 Hz まで、長さは 1〜500 ms にしてください。', badVib: '1 ≦ 短い ≦ 長い ≦ 2000 ms にしてください。',
    badCoin: '10〜20000 µs にしてください。', badTest: '回数は 1〜100000、間隔は 15〜60000 ms にしてください。',
    devTitle: 'つながっている部品', devOled: 'OLED', devBme: 'BME280（気温・湿度・気圧）', devSd: 'SD', found: 'あり', notFound: 'なし',
    sdLogging: '{f} に記録中', sdNotLogging: '記録していない（カードなし？）', sdOff: 'OFF',
    timeTitle: '時刻', timeSend: 'PC の時刻を送る', timePc: '基板の時計 {d}（PC から）', timeNone: 'PC の時刻をまだ受け取っていない',
    timeNote: 'つないだときに PC の時刻を送ります。ログには「### TIME」の行として残ります。',
    testTitle: 'TEST パルス', testLead: 'TEST パルスは 4 つのチャンネルに同時に入ります。立ち上がりから 12 ms 以内のイベントには印 8（TEST）が付きます。',
    testN: '回数', testMs: '間隔', testGo: '始める', testStop: '止める', testRun: '送っている: 残り {n} 回（{ms} ms ごと）', testIdle: '止まっている',
    sdTitle: 'SD カード', sdLead: '基板の SD カードのファイルを USB で読み出して PC に保存します（2 KB ずつ、CRC で確かめる）。大きいファイルは時間がかかります。読み出しのあいだも計測は続きます。',
    sdList: '一覧', sdFetch: 'PC に取り込む', sdCurrent: '記録中', sdNone: 'ファイルがありません。', sdName: 'ファイル', sdSize: '大きさ',
    sdErr: 'SD: {m}', sdProg: '{f} を読み出し中: {p}', sdDone: '{f} を取り込みました（{b}、CRC 一致）。', sdFail: '{f} の読み出しに失敗しました（{m}）。',
    sdBusy: 'ほかのファイルを読み出し中です。', sdCancel: '中止', sdFiles: '{n} 個のファイル',
  },
  en: {
    tagTest: 'test', connectUsb: 'Connect USB', demo: 'Demo', disconnect: 'Disconnect', backMain: 'Other models',
    intro: 'This page talks to the 4ch board\'s firmware (<b>firmware/fourch</b> in the 4ch repository). <b>Measure</b> counts events, <b>Position</b> shows the map of a detector read from four sides, <b>Tune</b> sets VTH, OFS and the trigger levels with the scope, <b>Settings</b> switches the trigger, SD card and outputs. With the older tuning-only firmware (firmware/fourch_console) only Tune works. Do not flash the v2 / v2.1 firmware onto this board.',
    notConnected: 'Not connected', connected: 'Connected (USB)', demoOn: 'Demo (simulated board)', connecting: 'Connecting…',
    scopeRun: 'Run scope', trigMode: 'Capture', normal: 'Trigger', free: 'Free run', src: 'Trigger source', rate: 'max', perSec: '/s',
    persist: 'Persistence', yAxis: 'Y axis', yAuto: 'Auto', yFull: '0-4095', showVth: 'VTH lines', freeze: 'Freeze', resume: 'Resume', clear: 'Clear', save: 'Save waveforms',
    frames: 'Waveforms', period: 'Point', bad: 'Broken lines',
    srcAny: 'Any shown channel (ADC)', srcAdc: 'CH{n} ADC', srcCmp: 'CH{n} comparator (TRIG)',
    srcLblAdc: 'ADC', srcLblCmp: 'Comparator', logicOr: 'OR (any)', logicAnd: 'AND (all)', win: 'coincidence window',
    srcHintAny: 'No source selected: the scope fires when the ADC of any shown channel goes above its level. Pick any number of ADC / comparator sources (OR: the first one to react fires, AND: all selected ones must have reacted).',
    srcHintOr: 'Fires when any of {list} reacts.',
    srcHintAnd: 'Fires when all of {list} have reacted within {w} µs (0 µs = the first one to react).',
    srcHintWide: ' The picture only shows {s} µs after the first one, so a later one can fall off the screen.',
    srcHintAnd1: 'AND works with two or more sources (with one it is the same as OR).',
    srcHintOld: 'This board firmware takes one trigger source only (several sources and AND/OR need firmware/fourch 2026-12-19j or later).',
    srcName: { adc: 'CH{n} ADC', cmp: 'CH{n} comparator' }, srcJoinOr: ' / ', srcJoinAnd: ' + ',
    scopeNote: 'Y = raw ESP32 ADC counts (0-4095; right axis: calibrated mV), after the shaper (ANA_OUT). Dashed lines: software trigger levels, drag them up or down. Dotted VTH lines compare with the amplifier output (before the shaper), so pulse heights differ from the trace; only their position relative to the baseline is meaningful. With a comparator as the source the position is uncertain by the sample interval (12 µs x channels) plus the nearest-sample mapping (measured on TEST pulses: the ADC crossing lags the comparator by 20-50 us; real pulses 要確認). With several channels shown, their samples are 12 µs apart in time: the x axis puts the sample of the trigger channel at 0 for a single ADC source, and the start of the round at 0 otherwise (AND, comparator, free run). Showing fewer channels shortens the sampling interval (12 µs x number of channels; the ADC allows 12 µs per sample in total, so one channel is the fastest). When ANDing a comparator with an ADC, the ADC crosses later because of the shaper (estimate: tens of µs), so use a wider window.',
    baseline: 'Baseline', cmpRate: 'Comparator (TRIG)', swRate: 'Software trigger', duty: 'TRIG high fraction', cmpInWf: 'Comparator fired in waveforms',
    gnTitle: 'Gain adjustment readout (while turning the trimmers)', gnNoise: 'Noise', gnRate: 'Events/s (above THR)', gnKeep: 'Remember these values', gnDrop: 'Forget', gnWas: 'was {v}', gnKept: 'remembered at {t}',
    gnNote: 'ADC counts. Near the bottom of the ADC the baseline reads low, so it is not proportional to the gain. To see the gain ratio, hold the pulse-height distribution as the reference and compare.',
    notSampled: '— (not shown in the scope)', perS: '/s', show: 'Show in scope',
    vthHint: 'VTH compares with the amplifier output (before the shaper). Where the comparator switches differs from the ADC baseline ({b} mV): check it with a VTH scan first.',
    vthBelow: 'VTH is below the baseline (about {b} mV): the comparator should stay high.',
    storm: 'The comparator switches more than 300 times in 10 ms (VTH inside the noise; on a channel with a SiPM its dark pulses can do this too). The firmware has paused this channel\'s interrupt, so comparator edges are not counted meanwhile. Raise VTH.',
    vthScanTip: 'Sets VTH 20 mV above the top of the range where the last VTH scan saw the comparator react to noise (high >= 2 %, > 200 edges/s or interrupt paused). Run a scan first.',
    paused: 'paused (too many)',
    vscanQuiet: 'Top of the noisy range: {v} mV ("quiet+20" sets {w} mV)', vscanNoisyTop: 'The comparator reacts to noise up to the end of the scan: scan higher.',
    thrBelow: 'The trigger level is within the baseline noise (3σ): noise will keep triggering.',
    thrAuto: 'Baseline+{k}σ', thrAutoTip: 'Sets THR {k} times the noise width σ of the last 10 s above the baseline (at least +150): now {v} (baseline {b}, σ {s}). After the click it measures again for a few seconds and corrects the value. Use it with no source nearby and no light getting in.', thrAutoWait: 'Measuring the noise width (not possible for a channel that is not shown).', vscan: 'Scan VTH', vscanRun: 'Scan', vscanStop: 'Stop', from: 'From', to: 'To', step: 'Step', dwell: 'Dwell',
    vscanLead: 'Steps VTH and measures how long the comparator output is high and how many rising edges it makes. A working comparator drops from 1 to 0 near the baseline.',
    vscanHalf: 'VTH at 50 %: {v} mV', vscanNoCross: 'The fraction never crossed 0.5 (always {s}).', always0: '0', always1: '1',
    toolsTitle: 'Board settings', toolsLead: 'Changes are lost when the board is powered off. "Save to board" makes them the values used at the next boot.',
    dead: 'Dead time', deadSet: 'Set', rawShort: 'raw',
    deadLead: 'After a channel triggers, its further triggers within this time are not counted (the chatter of one pulse counts once). 0 = off. Applies to comparator edges (the Tune cards\' count, the comparator trigger, the VTH scan) and, with the measuring firmware, to the ADC trigger too. "raw" in the cards is the count before.',
    deadMoved: 'The dead time setting has moved to the Settings tab.',
    avBanner: 'VTH is still 2000 mV (the comparators do not work yet). It can be set just above the noise automatically.',
    avGo: 'Auto-adjust', avLater: 'Later', avBtn: 'Auto-adjust VTH (4 CH)',
    avNote: 'Scans VTH of every channel and sets it to the top of the range where the comparator reacts to noise + 20 mV (the same rule as "quiet + 20" of each channel\'s VTH scan). The result moves with HV, temperature and dwell time, so repeat it when conditions change. Nothing is written to the board\'s flash: press "Save settings to board" to keep it (otherwise the next boot starts at 2000 mV).',
    avNeedScope: 'Auto-adjust works only while the scope is running (counting is paused during the scan).',
    avRunning: 'Scanning CH{c}... ({n} / 4)', avStopped: 'Stopped.', avAllFail: 'No channel could be adjusted. VTH stays as it was (at 2000 mV the comparators count nothing).', avDone: 'Done: {list}.',
    avOne: 'CH{c} {v} mV', avFail: 'CH{c} not found (stays at 2000)',
    avSaveHint: ' Press "Save settings to board" to keep it.',
    avResets: 'After the adjustment the board counts from zero again (as RESET). Continue?',
    avFwRunning: 'The board is setting VTH of every channel (about 15 s; counting is paused)...',
    avCancelled: 'The automatic adjustment did not start ({why}).', avPartial: 'Some channels could not be adjusted ({list}); they keep their old VTH.',
    stCount: 'Counting', stSrcEff: 'effective trigger {e}', stSrcReq: '(requested {r}; the comparator is not used until every enabled channel has a VTH, ADC is counting)', stCh: 'CH {m}',
    stAuto: 'Automatic adjustment {c} / 4 - not counting', stAutoPend: 'Automatic adjustment pending (waiting for HV / conditions) - not counting', stScope: 'Scope on - counting paused', stStop: 'Counting stopped', stIdle: 'Not connected', stStale: 'last data {t} ({s} s ago)', stFail: 'adjustment failed CH {m}', stDemo: 'demo',
    scopeVthTag: 'pre-shaper', thrDiff: 'above baseline',
    ledTitle: 'LED brightness and behaviour', ledLevel: 'Brightness', ledMs: 'On time', ledMode: 'Style', ledFlat: 'Flat', ledHeight: 'By pulse height', ledMin: 'Light when',
    ledMin1: 'every event', ledMin2: '2 or more CH', ledMin3: '3 or more CH', ledMin4: 'all 4 CH', ledTest: 'Test flash',
    ledCur: 'board: level {l} / 64, {ms} ms, {m}, {n}+ CH', ledModeFlat: 'flat', ledModeHeight: 'brightness follows height (1/4 to full)',
    ledOld: 'This firmware has no LED settings (firmware/fourch 2026-12-19k or later).',
    ledNote: 'The level is capped at 64. Four LEDs lit for long could still exceed the target of the plan (20 mA for all four) because the current per colour is unchecked. Flashes are short, so the average should be small, but do not raise it much before measuring the current.',
    dacRead: 'Read back DACs', saveCfg: 'Save to board', resetCfg: 'Defaults', safeVth: 'All VTH to 2000 mV',
    resetConfirm: 'Clear the saved settings and set every channel to VTH 2000 mV, OFS 1591 mV, trigger level 400?',
    logTitle: 'Serial log', logAll: 'Also show ST4 / WF4 / RUN4 / event / SD lines', send: 'Send',
    dacCol: ['Output', 'Code', 'mV', 'Set', 'Vref', 'PD', 'Gain'],
    noSerial: 'This browser has no Web Serial. Use Chrome or Edge.',
    openFail: 'Could not open the port (another program may hold it): {m}',
    wrongFw: 'The board does not answer like the 4ch console firmware. Check that no v2 / v2.1 firmware or other sketch is on it (never flash v2 / v2.1 firmware onto the 4ch board).',
    dacWarn: 'DAC not answering (0x60: {a}, 0x61: {b}).',
    dacSwapped: 'On this board the two DACs (MCP4728) are fitted the other way round from the design (0x60 serves CH3/CH4, 0x61 CH1/CH2). The firmware found this with the comparators at boot and swaps them; the CH numbers on this page are the board\'s CH numbers.',
    dacUnknown: 'The firmware could not check the DAC map at boot (no comparator answered), so it uses the design (0x60 = CH1/CH2). If VTH or OFS acts on another channel, press "Check DAC map".',
    dacProbe: 'Check DAC map', dacMapSwapped: 'swapped', dacMapDesign: 'as designed',
    savedWf: 'Saved {n} waveforms.',
    cmdHint: 'HELP lists the commands',
    // ---- tabs / measuring view
    tabMeas: 'Measure', tabMap: 'Position', tabTune: 'Tune', tabSet: 'Settings',
    scopeStop: 'Stop the scope', goTune: 'Go to Tune',
    pausedScope: 'While the scope runs the board does not count events (that time is dead time). Leaving the Tune tab stops the scope.',
    pausedRun: 'The board is not counting events (RUN4 measuring = 0).',
    oldFw: 'The firmware on this board is the tuning firmware (fourch_console); it does not count events. Flash firmware/fourch to measure. Tune works as it is.',
    oldFwSet: 'This is the tuning firmware (fourch_console): only the dead time works here.',
    noTest: 'Leave out TEST pulses', resetRun: 'RESET (count again)', pcBeep: 'Beep on the PC', saveLog: 'Save log',
    autoSave: 'Start a long recording…', autoStop: 'Stop recording',
    demoBar: 'DEMO: the numbers on this page are simulated, not a measurement of a real detector', demoEnd: 'End the demo', demoSave: 'This is simulated demo data, not a measurement.\n\nSave it anyway? ({f})',
    hcLight: 'Baseline or noise went up on most channels at the same time. Light may be getting in: check the cover of the detector',
    hcLow: 'On most channels the trigger level is inside the noise: light is getting in, or the levels are too low',
    hcNoisy: 'Baseline or noise is high on CH{m}. Check the cover and the cable', hcStuck: 'CH{m} is stuck at the top of the range. Check the cable (HV and SIG swapped?)',
    hcQuiet: 'The noise of CH{m} suddenly became small. The head cable may be unplugged', hcSilent: 'CH{m} suddenly stopped reacting. Check the cable and the trigger level',
    hcHv: 'The bias voltage is {v} V (usually {r} V). Check the supply and the cables', hcRate: 'The rate jumped from {r} /s to {v} /s. This is fine if you moved a source closer',
    hcSince: 'since {t}', hcNow: '{v} events/s', hcAccept: 'Take this as normal',
    recTitle: 'Start a long recording', recLead: 'Checks the measurement, then keeps saving to the folder you choose. A new file is started every hour (or every 20 MB).',
    recC1: 'A real board is connected', recC1Demo: 'This is the demo. Simulated data cannot be recorded', recC1No: 'Not connected. Press "Connect USB" first',
    recC2: 'The board is counting', recC2No: 'The board is not counting (scope on, or automatic adjustment running)', recC3: 'Everything looks normal ({v} events/s)', recC3Wait: 'Checking the measurement (about 20 s)', recC3No: 'There is a warning: {m}',
    recSrc: 'Is a radioactive source nearby?', recSrcNo: 'No', recSrcYes: 'Yes', recSrcUnk: 'I do not know', recSrcName: 'Source name and distance', recNote: 'Note (arrangement etc.)',
    recReset: 'Reset the counts to 0 first', recPc: 'While recording, keep this page open and the PC on mains power.', recGo: 'Choose a folder and start', recGoWarn: 'Start despite the warning', recCancel: 'Cancel',
    recOn: 'Recording {t}', recSt: '{f} (file {p}) · {n} lines · last saved {a} s ago', recErr: 'Not saved yet ({n} failures, retrying): {m}',
    recLost: 'The connection to the board was lost and the recording ended there. Check the USB cable, connect again and start a new recording', recNoData: 'No data from the board for {s} s', recNoReset: 'The board did not confirm the reset; recording continues from here', recStopAsk: 'A recording is running. Stop it and disconnect?', recDone: 'Recording stopped: {p} files, {n} lines', autoSt: '{n} lines in {f}', autoErr: 'Auto-save failed and was stopped: {m}',
    stEvents: 'Events', stElapsed: 'Elapsed', stLive: 'Live time', stRate: 'Total rate', stM2: '2ch or more', stEnv: 'Temp · humidity', stTrig: 'Trigger',
    boardN: 'board count {n}', lost: 'board lost {n}', deadPct: 'dead {p} %', perSecU: '/s',
    discardConfirm: '{n} events have not been saved yet ("Save log" or a long recording). Connecting again clears this page\'s log. Clear it and connect?',
    scopeStopsRun: 'While the scope runs the board stops counting (that time goes into the dead time). Run the scope? "Cancel" opens the tuning view with the scope stopped.',
    unloadUnsaved: 'Some events have not been saved yet.',
    resetConfirm2: 'Set the board\'s event count, time and dead time to 0 and clear this page\'s statistics (histograms, rate history, latest events)? The received log lines are kept; new header lines follow (as on the SD card).',
    chCount: 'Count', chRate: 'Rate', chMean: 'Mean height', chOff: 'not used for triggering',
    fmLay: 'SiPM layout', fmLaySide: 'four sides (opposite)', fmLayC1: 'corners, CH1 top left', fmLayC2: 'corners, CH2 top left', fmRL: 'right - left', fmTB: 'top - bottom',
    fmNoteCorner: 'For a detector read by four heads at the corners below. Seen from above, "CH1 top left" is CH1 top left, CH2 top right, CH3 bottom left, CH4 bottom right; "CH2 top left" is CH2 top left, CH1 top right, CH3 bottom left, CH4 bottom right. Across: (right two - left two) / sum of four; up: (top two - bottom two) / sum; the lower limit applies to the sum of four. Saturated and overlapping events are left out. Check the orientation (rotation, mirror) with a source at a known place.',
    fmTitle: 'Position map', fmShown: 'Events in the map', fmMode: 'Coordinates', fmModeSum: 'divide by the sum of four', fmModePair: 'divide by each opposite pair', fmMin: 'Lower limit', fmWin: 'Range', fmWinAll: 'whole run', fmWin1: 'last 1 min', fmWin5: 'last 5 min', fmBins: 'Bins', fmLogC: 'Log colour', fmClear: 'Clear map',
    fmNote: 'For a detector read from four sides (CH1 opposite CH3, CH2 opposite CH4). One event = one point, pulled towards the brighter channel. "Sum of four": (CH1 - CH3) / sum and (CH2 - CH4) / sum, the limit applies to the sum of four. "Each opposite pair": (CH1 - CH3) / (CH1 + CH3) and (CH2 - CH4) / (CH2 + CH4), the limit applies to both pair sums (for use once light reaches all four sides). Saturated and overlapping events are left out. The orientation follows the channel order and can be a mirror image of the real block.',
    fmInfo: '{n} events shown (left out: saturated / overlapping {b}, below the limit {l})', fmAt: ' · x {x}, y {y}: {c} events', fmWait: 'Waiting for events', fmCap: ' · only the latest {k} events are kept',
    histTitle: 'Pulse heights', binW: 'Bin', hMult: 'Events', multAll: 'all', multM2: '2ch or more', logY: 'Log y',
    histNote: 'x = height above the baseline (ADC counts, 0-4095). A channel\'s histogram holds only the events in which that channel triggered.',
    histNote2: 'Drag to zoom to a range, double-click to show all (shared by the four channels). With "Peak" pressed (or Shift held) a drag reports the centroid, FWHM and net counts of that range below the plot; the background is the straight line between the range\'s end bins. A click in peak mode removes it. The reference is scaled by the live-time ratio s to overlay or subtract it; when subtracting, the error bars are √(n + s²·r) (n current counts, r reference counts) and the y axis is linear. After "Clear histograms" rates and the ratio use the live time since that clear.',
    hY: 'Y', hYn: 'counts / bin', hYr: 'rate / bin', hRange: 'X', hCounts: 'counts', hXAll: 'All', hPeak: 'Peak',
    hClear: 'Clear histograms', hCsv: 'Save CSV', hPng: 'Save PNG',
    hRefT: 'Reference', hRefHold: 'Hold current as reference', hRefLoad: 'Load reference', hRefDrop: 'Drop reference', hRefShow: 'Show', hRefNone: 'none', hRefOver: 'overlay', hRefSub: 'subtract',
    hClearConfirm: 'Clear the pulse-height histograms only? Counts, rates, rate history, the log and the reference are kept.',
    clsNoTest: 'no TEST', clsTest: 'with TEST',
    refDemo: 'the reference is a DEMO (simulated) distribution, not a measurement', refNone: 'no reference', refInfo: 'reference: live {s} s, {d}, {src}', refFromHold: 'held from this page', refRatio: 's = {s}',
    refClassDiff: 'reference events ({a}) differ from the current view ({b})',
    refHeld: 'Holding the current histograms as reference (live {s} s).', refLoaded: 'Reference loaded from {f} (live {s} s).',
    refBad: 'Could not read the reference: {m}', refEmpty: 'Nothing to hold yet (live time or counts are 0).',
    refErrLive: 'no "# live_s=" line, or it is not above 0', refErrBin: 'bins are not 4 counts wide (use a CSV saved by this page)', refErrRows: 'no data rows', refErrRow: 'unreadable line: {l}',
    yUnitN: 'counts / {b}', yUnitR: '/s / {b} counts', unitN: 'events', unitR: '/s', refShort: 'ref',
    histHlive: 'live {s} s', noLive: 'No live time yet',
    est: 'estimate', peakRes: 'centroid {c} counts, FWHM {w} counts ({p} %), net {n} events{r}', peakRate: ' ({x} /s)',
    peakRange: 'range {a}-{b}', peakNarrow: 'Range too narrow (make it at least 3 bins at the current bin width)', peakNoFwhm: 'does not fall to half height inside the range', peakNone: 'net above the line is 0 or less',
    peakSub: ' (after subtracting the reference)', savedCsv: 'Histograms saved as CSV (live {s} s).',
    lcTitle: 'Rate history', lcWin: 'Point width', min10: '10 min', total: 'Total', m2: '≥2ch', lcWait: 'Waiting for data', lcLive: 'live {s} s',
    multTitle: 'Channels per event', pairNote: 'Table: events in which both CH a and CH b triggered.',
    recentTitle: 'Latest events', colT: 'Time s', colFlag: 'Flags',
    flagNote: 'Time: seconds since RESET (or boot). Flags: ov = overlapping pulse, sat = ADC saturated, ag = the other trigger source agrees (ADC trigger: comparator; CMP trigger: ADC), TEST = right after a TEST pulse. Numbers are channels.',
    flagOv: 'ov', flagSat: 'sat', flagAgree: 'ag', flagTest: 'TEST',
    logCapNote: 'The page keeps the latest 500 000 log lines (older ones are not in "Save log"). For long runs use "Start a long recording…" and choose a folder (appends about every 10 s).',
    savedLog: 'Saved {n} lines.', nothingToSave: 'Nothing to save yet.', reboot: 'The board seems to have restarted (its time went back). Statistics go on.',
    // ---- settings view
    rawTitle: '4ch raw waveforms (RAW4, diagnostics)', rawLead: 'Counting and coincidence are unchanged; for each event the board also sends the raw ADC counts of ALL four channels (24 rounds, -12..+11 around the group\'s first round) so that other height estimators can be tried later on the very same events. Default OFF, back to OFF at power-up. Independent of the channels shown and of what the ADC reads: 4-channel simultaneous acquisition is not changed.', rawOff: 'OFF', rawAll: 'All', rawEvery: 'Every Nth', rawEveryN: '1 in {n}', rawNoise: 'Trigger-free windows (noise / baseline)', rawNoiseSet: 'Set', rawNoiseUnit: 's apart (0 = none)', rawNow: 'State: {m}. Groups seen {seen}, waveforms {q} (sent {sent}), skipped: queue full {dq}, host slow {dh}; trigger-free windows {nz} (skipped {nd}).', rawCap: 'Size: about {b} bytes per event (measured {mb} bytes), at {r} events/s about {kb} kB/s, about {mb150} MB in 150 min (estimate).', rawNote: 'When a waveform is skipped the board still counts the event (the RAW4X line gives the reason). But when the PC does not read, or reads too slowly, event lines themselves can be missing from the PC log (R8: 60 s without reading left 613 event numbers missing and one RAW4 line cut short). This page counts missing event numbers and broken lines on the receiving side (Measure tab) and shows no rate and no reference overlay / subtraction for an interval that spans a gap, a restart or a settings change (counts only). Check a saved log with tools/raw4.py (joined by boot id + RESET count + event number + board time; counts gaps and broken lines).',
    rxMiss: 'missing on the PC {m} ({g} gaps)', rxBad: 'broken lines {n}', rxDup: 'duplicate lines {n}', rxBack: 'number went back {n}',
    brkGap: 'gap on the PC side (event {a} -> {b}, {m} missing)', brkBack: 'restart or event number went back ({a} -> {b}, no RESET:OK)', brkSet: 'settings changed ({w})', brkFit: 'incomplete FIT4 coverage ({m} of {n})',
    noRateHist: 'These histograms are counts only: {r}. The live time of this interval does not match the lines counted, so no rate, no reference overlay / subtraction and no holding as a reference ("Clear histograms" starts a new interval).',
    noRateRun: 'no rate ({r}); RESET counts again', noRateMore: ' and {n} more',
    covFit: 'FIT4 for {m} of {n} events (events {a}-{b})', covRaw: 'RAW4 received by this page: {m} of {n} events (events {a}-{b}; skipped by RAW4X {x}; broken lines {bad}).',
    refErrInvalid: 'this CSV covers an interval whose live time cannot be restored ({w}); it holds counts only and cannot be a reference scaled by the live-time ratio', rawNoBoard: 'This firmware has no RAW4 (build o or later).',
    setTrigTitle: 'Trigger', trigSrc: 'Source', set: 'Set', boardNow: 'board: {v}',
    trigSrcNote: 'ADC = the sampled waveform goes above THR (software trigger). CMP = a rising edge of the comparator output TRIG. Before choosing CMP set VTH above the noise in Tune.',
    coinWin: 'Coincidence window', coinNote: 'Channels that trigger within this time of the first trigger form one event (one line); 10-20000 µs.',
    chMask: 'Channels that trigger',
    swAUTOTHR: 'Set THR automatically at every boot (build u on; works without a PC)',
    athTitle: 'Automatic trigger level (THR)', athK: 'Times the noise', athGo: 'Set it now', athAsk: 'Measure the noise and set THR of all four channels (about 2 s)? The present THR values are replaced.', athNote: 'THR = baseline + (width of the noise x this factor), at least baseline + 150. If you save a THR set by hand with "Save to board", the automatic setting at boot is switched OFF and the saved value is used. "Set it now" takes about 2 s and sets the counts back to 0.',
    athDone: 'The board has set THR by itself: {list}', athKept: 'unchanged: {list}', athStop: 'The automatic THR setting did not finish ({why}); THR is unchanged.', athOff: 'A THR set by hand was saved, so the automatic THR at boot is now OFF (Settings tab turns it on again).',
    athWhy: { SAT: 'input at the top', HAND: 'set by hand', FAIL: 'no samples' }, athHigh: 'CH{m} is still very noisy. Check for light.',
    hdSat: 'CH{m}: HV and signal of the cable may be swapped', hdSatSub: 'The input is stuck at the top of the range. A short or strong light looks the same. Switch the power off, then check that the cable joins pin 1 to 1, 2 to 2 and 3 to 3.', hdNone: 'CH{m}: no head seems to be connected', hdNoneSub: 'The TEST pulse is seen, but not the noise of a SiPM. Check the cable. For a channel you do not use, untick it in "Channels that trigger" (Settings) and this message goes away.', hdHide: 'Close',
    bdTitle: 'Records of the board', bdLead: 'What the board has checked and kept by itself, also while no PC was connected.', hdTitle: 'Head connections', hdCols: ['CH', 'verdict', 'baseline', 'noise', 'TEST height', 'noise / TEST'], hdSt: { OK: 'head connected', NOHEAD: 'no head?', SAT: 'stuck at the top (swapped?)', UNKNOWN: 'not yet (the self-test about 1 min after a boot decides)' },
    stTitle: 'Self-test', stGo: 'Test now', stRun: 'running (about 20 s)', stNone: 'not yet', stOk: 'nothing found', stNoRef: 'no reference to compare with yet (all channels react)', stWarn: 'please check: {w}', stBoard: 'board', stOffNow: 'the automatic self-test is OFF',
    alTitle: 'Alarm records', alGet: 'Read again', alClr: 'Clear the records', alClrAsk: 'This deletes all alarm records kept on the board and cannot be undone. Delete them?', alNo: 'no records', alCols: ['when', 'what', 'CH', 'duration', 'highest rate'], alBoot: 'date unknown ({s} after boot)', alOpen: ' (open)',
    alKind: { LIGHT: 'light leak suspected', LOW: 'THR inside the noise', NOISY: 'noisy', STUCK: 'stuck at the top', QUIET: 'noise gone (unplugged?)', SILENT: 'no reaction', HV: 'HV fault', RATE: 'rate jumped' },
    sdStop: 'The SD card is not being written. Next try in {s} s. If this goes on, check the free space and the card.',
    setOutTitle: 'Display, sound, vibration, SD', swSD: 'SD logging', swOLED: 'OLED display', swLED: 'LEDs', swBUZZER: 'Buzzer', swVIB: 'Vibration', swFIT: 'Pulse-height template fit (FIT4, build h on)', swAUTOVTH: 'Set VTH automatically at every boot (build m on; works without a PC)',
    hSrc: 'Height', hSrcMax: 'Max method', hSrcFit: 'Template fit (FIT4)', hFitPartial: 'Fitted heights exist for only {m} of the {n} events in these histograms. No rate is shown for the fit; counts only.', hSrcNoFit: 'No fitted heights yet. Turn on "Pulse-height template fit" in the Settings tab (firmware build h or later).',
    beepTitle: 'Buzzer pitch', low: 'Low', high: 'High', length: 'Length', beepTest: 'Test beep', beepCur: 'board: {a}-{b} Hz, {c} ms',
    vibTitle: 'Vibration length', short: 'Short', long: 'Long', vibTest: 'Test vibration', vibCur: 'board: {a}-{b} ms',
    memoTitle: 'Measurement memo', memoNote: 'Written at the top of saved CSV / waveform / log files (kept in this browser). Empty fields are written as "unknown". The automatic lines below come from the board.', memoClear: 'Clear the memo',
    memo_head: 'Head ID (per channel)', memo_crystal: 'Crystal / scintillator', memo_dist: 'Distance / orientation', memo_cable: 'Cable', memo_trim: 'Trimmer positions', memo_src: 'Source / arrangement', memo_note: 'Other',
    outNote: 'Higher pulses give a higher pitch and a longer vibration (heights 30-4000 counts mapped on a log scale). These settings are saved on the board at once.',
    badBeep: 'Low >= 50 Hz, high above low and <= 20000 Hz, length 1-500 ms.', badVib: '1 <= short <= long <= 2000 ms.',
    badCoin: 'Use 10-20000 µs.', badTest: 'Count 1-100000, interval 15-60000 ms.',
    devTitle: 'Parts found', devOled: 'OLED', devBme: 'BME280 (temp, humidity, pressure)', devSd: 'SD', found: 'found', notFound: 'not found',
    sdLogging: 'logging to {f}', sdNotLogging: 'not logging (no card?)', sdOff: 'OFF',
    timeTitle: 'Time', timeSend: 'Send PC time', timePc: 'board clock {d} (from the PC)', timeNone: 'no PC time received yet',
    timeNote: 'The page sends the PC time when it connects. The log keeps it as "### TIME" lines.',
    testTitle: 'TEST pulse', testLead: 'The TEST pulse goes into all four channels at once. Events within 12 ms after its rising edge get flag 8 (TEST).',
    testN: 'Count', testMs: 'Interval', testGo: 'Start', testStop: 'Stop', testRun: 'running: {n} left (every {ms} ms)', testIdle: 'stopped',
    sdTitle: 'SD card', sdLead: 'Reads files from the board\'s SD card over USB and saves them on the PC (2 KB at a time, CRC checked). Large files take a while. Counting goes on meanwhile.',
    sdList: 'List', sdFetch: 'Copy to PC', sdCurrent: 'logging', sdNone: 'No files.', sdName: 'File', sdSize: 'Size',
    sdErr: 'SD: {m}', sdProg: 'reading {f}: {p}', sdDone: 'Copied {f} ({b}, CRC ok).', sdFail: 'Reading {f} failed ({m}).',
    sdBusy: 'Another file is being read.', sdCancel: 'Cancel', sdFiles: '{n} files',
  },
};
let lang = (() => {
  try { const s = localStorage.getItem('uiLang'); if (s === 'ja' || s === 'en') return s; } catch (_) {}
  return (navigator.language || '').toLowerCase().startsWith('ja') ? 'ja' : 'en';
})();
function t(k, p) {
  let s = (TEXT[lang] && TEXT[lang][k]) ?? TEXT.ja[k] ?? k;
  if (p && typeof s === 'string') for (const [a, b] of Object.entries(p)) s = s.split('{' + a + '}').join(b);
  return s;
}
function applyText() {
  document.documentElement.lang = lang;
  document.querySelectorAll('[data-t]').forEach(el => {
    if (el.hasAttribute('data-html')) el.innerHTML = t(el.dataset.t); else el.textContent = t(el.dataset.t);
  });
  $('btnLang').textContent = lang === 'ja' ? 'EN' : '日本語';
  $('cmdIn').placeholder = t('cmdHint');
  buildSrc();
  for (let c = 0; c < 4; c++) renderCh(c, true);
  renderStatus();
  $('btnFreeze').textContent = S.frozen ? t('resume') : t('freeze');
  buildMeasCards(); buildLcSeries(); buildSwitches(); buildMaskBoxes();
  document.querySelectorAll('[data-ph]').forEach(e => { e.placeholder = t(e.dataset.ph); });
  renderStatus(); renderSet(); renderAutoSt(); renderMeas();
}

// ---------------------------------------------------------------- state
let autoVthRun = null;          // { stop } while the automatic VTH adjustment runs
const S = {
  mode: null,              // null | 'usb' | 'demo'
  port: null, reader: null, writer: null, readLoop: null,
  demo: null,
  lastRx: 0, gotVer: false,
  fw: null, dacOk: [null, null], hv: null,
  cal: null,               // 17 points: mV at raw 0, 256, ..., 4095
  cfg: [0, 1, 2, 3].map(() => ({ vth: 2000, ofs: 1591, thr: 400 })),
  scope: { on: false, free: false, src: 'ANY', srcMask: 0, logic: 'OR', win: 200, hasLogic: null, mask: 15, rate: 10, rearm: 8, periodNs: 48000, npre: 12, ntot: 56 },
  want: { on: true, mask: 15, free: false, srcMask: 0, logic: 'OR', win: 200, rate: 10 },   // srcMask: bit 0-3 = ADC of CH1-4, bit 4-7 = comparator of CH1-4, 0 = any shown ADC
  st: { hist: [], base: [-1, -1, -1, -1], sd: [-1, -1, -1, -1], duty: [0, 0, 0, 0], lvl: 0, rateCmp: [null, null, null, null], rateSw: [null, null, null, null] },
  traces: [], raw: [], nWf: 0, nBad: 0, stamps: [], frozen: false, fired: [[], [], [], []],
  vscan: [0, 1, 2, 3].map(() => ({ open: false, running: false, pts: [] })),
  dac: [],
  editing: new Set(),
  dead: null,              // comparator dead time, us (DEAD4)
  // ---- measuring firmware (firmware/fourch)
  tab: 'meas',             // 'meas' | 'map' | 'tune' | 'set'
  fwKind: null,            // null (not known yet) | 'meas' (MEAS4 seen) | 'console' (fourch_console: no MEAS4)
  meas: { src: null, coin: null, mask: null },          // MEAS4
  dev: null, test: null, time: null, beep: null, vibms: null, ledcfg: null,
  cfgGot: 0, avDismissed: false,
  sw: { SD: null, OLED: null, LED: null, BUZZER: null, VIB: null, FIT: null, AUTOVTH: null, AUTOTHR: null },
  rw4: { cfg: null, stat: null, bytes: 0, n: 0, x: 0, nz: 0, bad: 0 },   // RAW4 diagnostics (build o); per connection
  run: null,               // statistics of this run (newRun)
  lcShow: [true, true, true, true, true, true],         // light curve: CH1-4, total, >=2ch
  save: { lines: [], dropped: 0, setup: [], hasHeader: false, demo: false, pending: [], fh: null, fname: '', written: 0, busy: false, timer: null },
  sd: { files: null, tmp: [], current: null, xfer: null, msg: '' },
};

function rawToMv(raw) {
  const c = S.cal;
  if (!c) return raw * 3100 / 4095;
  const x = Math.max(0, Math.min(4095, raw));
  const k = Math.min(15, Math.floor(x / 256));
  const x0 = k * 256, x1 = k === 15 ? 4095 : (k + 1) * 256;
  return c[k] + (c[k + 1] - c[k]) * (x - x0) / (x1 - x0);
}
function mvToRaw(mv) {
  const c = S.cal;
  if (!c) return mv * 4095 / 3100;
  for (let k = 0; k < 16; k++) {
    if (mv <= c[k + 1] || k === 15) {
      const x0 = k * 256, x1 = k === 15 ? 4095 : (k + 1) * 256;
      const f = (c[k + 1] - c[k]) ? (mv - c[k]) / (c[k + 1] - c[k]) : 0;
      return Math.max(0, Math.min(4095, x0 + f * (x1 - x0)));
    }
  }
  return 4095;
}

const PAGE_TITLE = document.title;
// what the page shows is simulated: during the demo, and after it was ended until a board is connected
const isDemo = () => S.mode === 'demo' || (!S.mode && !!S.save.demo);

// ---------------------------------------------------------------- messages / log
function notice(text, warn, key) {
  if (key && document.querySelector(`.f4-msg[data-key="${key}"]`)) return;
  const d = document.createElement('div');
  d.className = 'f4-msg' + (warn ? ' warn' : '');
  if (key) d.dataset.key = key;
  d.innerHTML = '<span></span><button type="button" aria-label="close">✕</button>';
  d.firstChild.textContent = text;
  d.lastChild.onclick = () => d.remove();
  $('msgs').appendChild(d);
}
const LOG_MAX = 400;
let logLines = [];
function log(text, cls) {
  if (!$('logAll').checked && (/^(ST4|WF4|RUN4),|^SDDATA:|^> SD_READ:/.test(text) || isEventLine(text))) return;
  logLines.push([text.length > 300 ? text.slice(0, 300) + ' …' : text, cls]);
  if (logLines.length > LOG_MAX) logLines.splice(0, logLines.length - LOG_MAX);
  scheduleLog();
}
let logPending = false;
function scheduleLog() {
  if (logPending) return;
  logPending = true;
  requestAnimationFrame(() => {
    logPending = false;
    const el = $('log');
    const atEnd = el.scrollTop + el.clientHeight >= el.scrollHeight - 30;
    el.innerHTML = '';
    const frag = document.createDocumentFragment();
    for (const [s, c] of logLines) { const d = document.createElement('div'); if (c) d.className = c; d.textContent = s; frag.appendChild(d); }
    el.appendChild(frag);
    if (atEnd) el.scrollTop = el.scrollHeight;
  });
}

// ---------------------------------------------------------------- scope trigger sources
function srcToMask(s) {
  let m = 0;
  if (!s || s === 'ANY') return 0;
  for (const x of String(s).split(/[+,]/)) { const mm = x.trim().match(/^(C?)([1-4])$/i); if (mm) m |= 1 << ((mm[1] ? 4 : 0) + (+mm[2] - 1)); }
  return m;
}
function maskToList(m) {
  const l = [];
  for (let i = 0; i < 8; i++) if (m & (1 << i)) l.push((i >= 4 ? 'C' : '') + ((i & 3) + 1));
  return l;
}

// ---------------------------------------------------------------- sending
let sendChain = Promise.resolve();
const enc = new TextEncoder();
function send(cmd) {
  log('> ' + cmd, 'tx');
  if (S.mode === 'demo') { S.demo.cmd(cmd); return Promise.resolve(); }
  if (S.mode !== 'usb' || !S.writer) return Promise.resolve();
  sendChain = sendChain.then(() => S.writer.write(enc.encode(cmd + '\n'))).catch(e => console.error(e));
  return sendChain;
}
// slider drags: at most one command per channel/kind every 80 ms, the last value always goes out
const throttles = {};
function sendThrottled(key, cmd) {
  const th = throttles[key] || (throttles[key] = { last: 0, timer: null, cmd: null });
  th.cmd = cmd;
  const now = performance.now();
  if (now - th.last >= 80) { th.last = now; send(cmd); th.cmd = null; return; }
  if (!th.timer) th.timer = setTimeout(() => { th.timer = null; th.last = performance.now(); if (th.cmd) send(th.cmd); th.cmd = null; }, 80);
}

// ---------------------------------------------------------------- receiving
function onLine(line) {
  S.lastRx = Date.now();
  if (line.startsWith('WF4,')) { log(line); return onWf(line); }
  if (line.startsWith('ST4,')) { log(line); return onSt(line); }
  if (line.startsWith('DEAD4,')) { log(line); S.dead = +line.split(',')[1]; renderDead(); checkSettings(); return; }
  if (line.startsWith('CFG4,')) {
    log(line);
    const p = line.split(','); const c = +p[1] - 1;
    if (c >= 0 && c < 4) { S.cfg[c] = { vth: +p[2], ofs: +p[3], thr: +p[4] }; S.cfgGot |= 1 << c; renderCh(c); drawSoon(); renderAutoBanner(); checkSettings(); }
    return;
  }
  if (line.startsWith('SCOPE4,')) {
    log(line);
    const p = line.split(',');
    // firmware 2026-12-19i and later: src = ANY or ADC / comparator sources joined by '+' (1+C2), and two more fields: OR|AND, window us
    Object.assign(S.scope, { on: p[1] === '1', free: p[2] === 'FREE', src: p[3], srcMask: srcToMask(p[3]), mask: +p[4], rate: +p[5], rearm: +p[6], periodNs: +p[7], npre: +p[8], ntot: +p[9],
      hasLogic: p.length >= 12, logic: p[10] === 'AND' ? 'AND' : 'OR', win: p.length >= 12 && +p[11] > 0 ? +p[11] : 200 });
    renderScopeCtl();
    return;
  }
  if (line.startsWith('CAL4,')) { log(line); const v = line.split(',').slice(1).map(Number); if (v.length === 17 && v.every(isFinite)) S.cal = v; return; }
  if (line.startsWith('VER4,')) {
    log(line);
    const p = line.split(',');
    S.fw = p[1]; S.dacOk = [p[2] === '1', p[3] === '1']; S.gotVer = true;
    S.dacSwap = p.length > 5 ? p[4] === '1' : null; S.dacSwapSrc = p.length > 5 ? +p[5] : null;
    if (!S.dacOk[0] || !S.dacOk[1]) notice(t('dacWarn', { a: S.dacOk[0] ? 'ok' : 'NG', b: S.dacOk[1] ? 'ok' : 'NG' }), true, 'dac');
    if (S.dacSwap) notice(t('dacSwapped'), false, 'dacswap');
    else if (S.dacSwapSrc === 0) notice(t('dacUnknown'), true, 'dacunknown');
    renderStatus();
    return;
  }
  if (line.startsWith('VSCAN4,')) {
    log(line);
    const p = line.split(','); const c = +p[1] - 1;
    if (c >= 0 && c < 4) { const vs = S.vscan[c]; vs.running = true; vs.pts.push({ v: +p[2], d: +p[3], e: +p[4], st: p[5] === '1' }); renderVscan(c); }
    return;
  }
  if (line.startsWith('BUSY4,')) { log(line, 'wn'); S.busySeen = true; return; }     // build n: refused while AUTO_VTH runs
  if (onBoardLine(line)) return;                                                     // build u: head verdict, automatic THR, self-test, alarm records
  if (line.startsWith('AUTOVTH4')) {
    log(line);
    const p = line.split(',');
    if (p[0] === 'AUTOVTH4' && p.length >= 5) { const c = +p[1]; const r = autoVthRun; if (r && r.fw) r.list.push(p[4] === 'OK' ? t('avOne', { c, v: Math.round(+p[3]) }) : t('avFail', { c })); }
    else if (p[0] === 'AUTOVTH4_END') {
      // AUTOVTH4_END,<ok mask>,<ms>,<0 done | 1 stopped | 2 cancelled before it started>[,<reason>]   (build n; build m has no 4th field and no kind 2)
      const r = autoVthRun; S.auto = Object.assign(S.auto || {}, { state: 'IDLE', last: p[3] === '2' ? 'CANCELLED' : p[3] === '1' ? 'STOPPED' : (+p[1] === 15 ? 'OK' : +p[1] === 0 ? 'FAIL' : 'PARTIAL'), reason: p[4] || '', okMask: +p[1], at: Date.now() });
      if (r && r.fw) { r.stop = p[3] === '1'; r.cancelled = p[3] === '2'; r.reason = p[4] || ''; r.okMask = +p[1]; r.end(); }
      // build n refuses the scope commands while it adjusts (BUSY4): the page's connect sequence sends them right after GET_CFG, so when a run that
      // this page did not start ends, or a command was refused, send the wanted scope setup again (idempotent)
      if (S.busySeen || !(r && r.fw && !r.observed)) { S.busySeen = false; if (S.mode) applyScopeWant(); }
      renderState();
    }
    else if (p[0] === 'AUTOVTH4_STATE') {
      // AUTOVTH4_STATE,<IDLE|PENDING|RUNNING>,<ch>,<pass>,<ok mask>,<elapsed ms>,<last>,<reason>,<fail mask>,<age ms>,<last ms>,<switch>   (build n)
      S.auto = { state: p[1], ch: +p[2], pass: +p[3], okMask: +p[4], elapsed: +p[5], last: p[6], reason: p[7], failMask: +p[8] || 0, at: Date.now() };
      if ((p[1] === 'RUNNING' || p[1] === 'PENDING') && !autoVthRun && S.mode) {      // the page was (re)connected while the board adjusts: show it, do not start another
        const run = autoVthRun = { stop: false, fw: true, list: [], observed: true, t0: Date.now() };
        run.poll = setInterval(() => {                       // if the END line was lost: ask again; give up after 150 s (the board's own limit is 120 s)
          if (!S.mode || autoVthRun !== run) { clearInterval(run.poll); return; }
          if (Date.now() - run.t0 > 150000) { run.end(); return; }
          send('AUTOVTH_STATE');
        }, 3000);
        run.end = () => { clearInterval(run.poll); if (autoVthRun === run) autoVthRun = null; $('autoVthSt').textContent = ''; renderStatus(); };
        $('autoVthSt').textContent = t('avFwRunning'); renderStatus();
      } else if (p[1] === 'IDLE' && autoVthRun && autoVthRun.fw && autoVthRun.observed) autoVthRun.end();
      if (p[1] === 'IDLE' && S.busySeen) { S.busySeen = false; if (S.mode) applyScopeWant(); }      // refused during an AUTO_THR without a VTH part
      renderState();
    }
    return;
  }
  if (line.startsWith('VSCAN4_END,')) {
    log(line);
    const c = +line.split(',')[1] - 1;
    if (c >= 0 && c < 4) { S.vscan[c].running = false; renderVscan(c); const w = S.vscan[c].done; if (w) { S.vscan[c].done = null; w(); } }
    return;
  }
  if (line.startsWith('DACREAD')) { log(line); onDacRead(line); return; }
  if (line === 'PONG') return;
  if (onMeasLine(line)) return;          // event / RUN4 / MEAS4 / DEV4 / TEST4 / switches / SD ... (measuring firmware)
  if (/^### (FMT:4|Settings:|CH\d: VTH|Event |TIME \d)/.test(line)) keepLine(line);   // what the SD card gets too
  log(line, /WARN|ERROR|unknown/i.test(line) ? 'wn' : '');
  if (line.startsWith('### WARN') || line.startsWith('### ERROR')) notice(line.replace(/^###\s*/, ''), true);
}

function onSt(line) {
  const p = line.split(',');
  if (p.length < 25) return;
  const ms = +p[1];
  S.hv = +p[3];
  S.st.lvl = +p[4];
  const edges = p.slice(5, 9).map(Number), sw = p.slice(9, 13).map(Number);
  S.st.base = p.slice(13, 17).map(Number); S.st.sd = p.slice(17, 21).map(Number); S.st.duty = p.slice(21, 25).map(Number);
  S.st.storm = p.length > 25 ? +p[25] : 0;
  S.st.stormT = S.st.stormT || [0, 0, 0, 0];
  for (let c = 0; c < 4; c++) if (S.st.storm & (1 << c)) S.st.stormT[c] = Date.now();   // keep the warning up 3 s
  const h = S.st.hist;
  if (h.length && ms < h[h.length - 1].ms) h.length = 0;      // the board restarted
  const raw = p.length > 29 ? p.slice(26, 30).map(Number) : null;
  h.push({ ms, edges, sw, raw, mask: p[2] === '1' ? S.scope.mask : 15, base: S.st.base.slice(), sd: S.st.sd.slice(), key: S.cfg.map(noiseKey) });
  while (h.length > 2 && ms - h[0].ms > 10000) h.shift();
  const o = h[0];
  for (let c = 0; c < 4; c++) {
    const dt = (ms - o.ms) / 1000;
    S.st.rateCmp[c] = dt > 0.4 ? (edges[c] - o.edges[c]) / dt : null;
    S.st.rateRaw = S.st.rateRaw || [null, null, null, null];
    S.st.rateRaw[c] = dt > 0.4 && raw && o.raw ? (raw[c] - o.raw[c]) / dt : null;
    // software triggers only count while the channel is sampled; drop the rate if it was not sampled throughout
    const sampledAll = h.every(x => x.mask & (1 << c));
    S.st.rateSw[c] = dt > 0.4 && sampledAll && S.st.base[c] >= 0 ? (sw[c] - o.sw[c]) / dt : null;
  }
  thrSettle();
  renderStatus();
  for (let c = 0; c < 4; c++) renderCh(c);
  healthTick(ms, sw);
}

// ---------------------------------------------------------------- big readout for turning the gain trimmers (user, 2026-12-29)
// Only what the status line carries. No gain figure from the baseline: near the bottom of the ADC it does not follow the gain (bench 2026-12-29).
const GAIN_REF_KEY = 'crd4ch-gainref';
function loadGainRef() { try { const r = JSON.parse(localStorage.getItem(GAIN_REF_KEY)); return r && Array.isArray(r.base) && Array.isArray(r.sd) && Array.isArray(r.rate) ? r : null; } catch (e) { return null; } }
function saveGainRef(r) { S.gainRef = r; try { if (r) localStorage.setItem(GAIN_REF_KEY, JSON.stringify(r)); else localStorage.removeItem(GAIN_REF_KEY); } catch (e) { /* kept for this page only */ } renderGain(); }
function keepGain() {
  if (!S.mode || !S.st.base.some(v => v >= 0)) return;
  saveGainRef({ base: S.st.base.slice(), sd: S.st.sd.slice(), rate: S.st.rateSw.slice(), at: new Date().toLocaleString(), demo: S.mode === 'demo' });
}
function renderGain() {
  const box = $('gainBox'); if (!box || !box.open) return;
  const ref = S.gainRef, on = !!S.mode;
  const cell = (id, v, was, d) => {
    const have = on && v != null && v >= 0, had = was != null && was >= 0;
    const diff = have && had ? (v - was >= 0 ? '+' : '') + (v - was).toFixed(d) : '';
    $(id).innerHTML = `<b class="num">${have ? v.toFixed(d) : '--'}</b><small>${had ? t('gnWas', { v: was.toFixed(d) }) + (diff ? ` (${diff})` : '') : ''}</small>`;
  };
  for (let c = 0; c < 4; c++) {
    cell('gnB' + c, S.st.base[c], ref && ref.base[c], 0);
    cell('gnS' + c, S.st.sd[c], ref && ref.sd[c], 1);
    cell('gnR' + c, S.st.rateSw[c], ref && ref.rate[c], 1);
  }
  $('gnKeep').disabled = !on; $('gnDrop').disabled = !ref;
  $('gnWhen').textContent = ref ? t('gnKept', { t: ref.at }) + (ref.demo ? ' (DEMO)' : '') : '';
}

// ---------------------------------------------------------------- is the measurement still normal?
// Bench 2026-12-22: light (suspected) got in and the board counted 1900 /s instead of 42 without a word on this page. The status line (every 500 ms)
// has what is needed: baseline and noise per channel. 'Normal' = the first HC.REF seconds of counting without an absolute fault, followed slowly
// afterwards (time constant HC.TAU: warming up is no alarm, a step is). The limits come from that bench run (baseline +90..118 counts, noise x4)
// and are not tuned on anything else. A higher rate alone may be a source: a mild message, not an alarm.
const HC = { REF: 20, AVG: 5, RATE: 10, ON: 5, SOFT: 15, OFF: 10, TAU: 3600 };       // seconds (SOFT: the rate is a 10 s mean, so a short burst must not count)
const newHealth = () => ({ h: [], ev: [], ref: null, key: '', cur: null, bad: null, badMs: null, okMs: null, alarm: null, idle: true, baseAt: 0 });
S.hc = newHealth();
function healthCheck(ref, cur, thr) {       // -> null or { kind, chs, soft }: the most useful reason only
  const pick = f => [0, 1, 2, 3].filter(f);
  if (cur.hv < 20 || (ref && Math.abs(cur.hv - ref.hv) > 1)) return { kind: 'hv', chs: [] };
  const stuck = pick(c => cur.base[c] >= 3500); if (stuck.length) return { kind: 'stuck', chs: stuck };
  const up = ref ? pick(c => cur.base[c] - ref.base[c] > Math.max(15, 0.6 * ref.sd[c]) || (cur.sd[c] > 2 * ref.sd[c] && cur.sd[c] > ref.sd[c] + 10)) : [];
  if (up.length >= 3) return { kind: 'light', chs: up };
  const low = pick(c => thr[c] - cur.base[c] < 3 * cur.sd[c]);
  if (low.length >= 3) return { kind: 'low', chs: low };
  const noisy = pick(c => up.includes(c) || low.includes(c)); if (noisy.length) return { kind: 'noisy', chs: noisy };
  if (!ref) return null;
  const quiet = pick(c => ref.sd[c] >= 8 && cur.sd[c] < 0.4 * ref.sd[c]); if (quiet.length) return { kind: 'quiet', chs: quiet };
  const silent = pick(c => cur.sw && ref.sw && cur.sw[c] === 0 && ref.sw[c] * HC.RATE >= 30); if (silent.length) return { kind: 'silent', chs: silent };
  if (cur.rate != null && ref.rate != null && cur.rate > 5 * ref.rate && cur.rate - ref.rate > 10) return { kind: 'rate', chs: [], soft: true };
  return null;
}
function healthCur(H, ms, sec) {            // means over the last sec seconds; rates over at least HC.RATE seconds
  const w = H.h.filter(x => ms - x.ms <= sec * 1000), mean = k => [0, 1, 2, 3].map(c => w.reduce((q, x) => q + x[k][c], 0) / w.length);
  const long = Math.max(sec, HC.RATE), r = H.h.filter(x => ms - x.ms <= long * 1000), a = r[0], b = r[r.length - 1], dt = (b.ms - a.ms) / 1000;
  const te = H.ev.length ? H.ev[H.ev.length - 1].t : 0, e = H.ev.filter(x => te - x.t <= long * 1e6), e0 = e[0], e1 = e[e.length - 1];
  return { base: mean('base'), sd: mean('sd'), hv: w.reduce((q, x) => q + x.hv, 0) / w.length,
    sw: dt >= HC.RATE * 0.8 ? b.sw.map((v, c) => (v - a.sw[c]) / dt) : null, rate: e.length > 1 && e1.t - e0.t > 3e6 ? (e1.n - e0.n) / ((e1.t - e0.t) / 1e6) : null };
}
const healthActive = () => !!S.mode && S.fwKind === 'meas' && !S.scope.on && S.cfgGot === 15 && !autoVthRun && !(S.auto && (S.auto.state === 'RUNNING' || S.auto.state === 'PENDING'));
function healthTick(ms, sw) {               // once per ST4 line; ms = board clock
  const H = S.hc, st = S.st;
  if (!healthActive() || st.base.some(x => !(x >= 0))) { H.h = []; H.ev = []; H.bad = null; H.badMs = H.okMs = null; H.idle = true; renderHealth(); return; }
  H.idle = false;
  const key = S.cfg.map(c => c.ofs + '/' + c.thr).join() + '|' + S.meas.mask + '|' + S.meas.src;
  if (key !== H.key) {
    if (H.alarm) keepLine(`### ALARM (console) end ${new Date().toISOString()} kind=${H.alarm.kind} (settings changed)`);
    Object.assign(H, { key, ref: null, h: [], ev: [], alarm: null, bad: null, badMs: null, okMs: null });
  }
  if (H.h.length && ms < H.h[H.h.length - 1].ms) { H.h = []; H.ev = []; H.ref = null; H.badMs = H.okMs = null; }      // the board restarted
  H.h.push({ ms, base: st.base.slice(), sd: st.sd.slice(), sw, hv: S.hv });
  while (ms - H.h[0].ms > (HC.REF + 1) * 1000) H.h.shift();
  const span = (ms - H.h[0].ms) / 1000; if (span < HC.AVG) { renderHealth(); return; }
  const cur = H.cur = healthCur(H, ms, HC.AVG), bad = healthCheck(H.ref, cur, S.cfg.map(c => c.thr));
  if (!H.ref && !bad && span >= HC.REF) { const r = healthCur(H, ms, HC.REF); if (r.sw && r.rate != null) H.ref = r; }
  else if (H.ref && !bad && !H.alarm) {
    const k = 0.5 / HC.TAU, f = (o, n) => o + (n - o) * k, R = H.ref;
    R.base = R.base.map((v, c) => f(v, cur.base[c])); R.sd = R.sd.map((v, c) => f(v, cur.sd[c])); R.hv = f(R.hv, cur.hv);
    if (cur.sw) R.sw = R.sw.map((v, c) => f(v, cur.sw[c]));
    if (cur.rate != null) R.rate = f(R.rate, cur.rate);
  }
  const num = a => a.map(x => x.toFixed(1)).join(','), facts = () => `base=${num(cur.base)} sd=${num(cur.sd)} hv=${cur.hv.toFixed(2)} rate=${cur.rate == null ? '?' : cur.rate.toFixed(1)}/s`;
  if (bad) {
    H.okMs = null; if (H.badMs == null || !H.bad || H.bad.kind !== bad.kind) H.badMs = ms; H.bad = bad;
    if (ms - H.badMs >= (bad.soft ? HC.SOFT : HC.ON) * 1000) {
      if (!H.alarm || H.alarm.kind !== bad.kind) keepLine(`### ALARM (console) start ${new Date().toISOString()} kind=${bad.kind} ch=${bad.chs.map(c => c + 1).join('') || '-'} ${facts()}`);
      H.alarm = Object.assign({ at: H.alarm ? H.alarm.at : Date.now() }, bad);
    }
  } else {
    H.bad = null; H.badMs = null; if (H.okMs == null) H.okMs = ms;
    if (H.alarm && ms - H.okMs >= HC.OFF * 1000) { keepLine(`### ALARM (console) end ${new Date().toISOString()} kind=${H.alarm.kind} ${facts()}`); H.alarm = null; }
  }
  if (Date.now() - H.baseAt >= 60000 && S.save.lines.length) { H.baseAt = Date.now(); keepLine(`### BASE (console) ${new Date().toISOString()} ${facts()}`); }   // once a minute: shows later when something changed
  renderHealth();
}
const rateTxt = x => x == null ? '?' : x < 10 ? x.toFixed(1) : String(Math.round(x));
function healthText(A) {
  const H = S.hc, key = { light: 'hcLight', low: 'hcLow', noisy: 'hcNoisy', stuck: 'hcStuck', quiet: 'hcQuiet', silent: 'hcSilent', hv: 'hcHv', rate: 'hcRate' }[A.kind];
  return t(key, A.kind === 'hv' ? { v: H.cur.hv.toFixed(1), r: H.ref ? H.ref.hv.toFixed(1) : '28.7' } : { m: A.chs.map(c => c + 1).join('・'), v: rateTxt(H.cur.rate), r: rateTxt(H.ref && H.ref.rate) });
}
function renderHealth() {
  const H = S.hc, A = S.mode && !H.idle ? H.alarm : null, el = $('mAlarm');
  el.hidden = !A || (A.kind === 'stuck' && A.chs.every(c => headChs('SAT').includes(c)));      // the head banner says the same with more help
  document.title = (A && !A.soft ? '⚠ ' : '') + (isDemo() ? '[DEMO] ' : '') + PAGE_TITLE;
  if (A) {
    el.className = 'f4-banner ' + (A.soft ? 'soft' : 'alarm');
    $('mAlarmTxt').textContent = healthText(A);
    $('mAlarmSub').textContent = t('hcSince', { t: new Date(A.at).toLocaleTimeString() }) + (H.cur.rate != null ? ' · ' + t('hcNow', { v: rateTxt(H.cur.rate) }) : '');
  }
  renderRecDlg();
}
function healthAccept() {                   // e.g. a source was moved closer on purpose: learn 'normal' again
  const H = S.hc; if (H.alarm) keepLine(`### ALARM (console) taken as normal by the user ${new Date().toISOString()} kind=${H.alarm.kind}`);
  Object.assign(H, { ref: null, alarm: null, bad: null, badMs: null, okMs: null, h: [], ev: [] }); renderHealth();
}

// ---------------------------------------------------------------- what the board finds by itself (firmware build u): head verdict, automatic THR, self-test, alarm records
// HEAD4 is the first line only build u sends, so it is also the sign to ask for the alarm records. Older firmware: nothing of this appears.
const newBoard = () => ({ head: [null, null, null, null], hide: '', k: null, athr: [], self: null, cfg: null, alarms: new Map(), known: false });
S.bd = newBoard();
function onBoardLine(line) {
  const p = line.split(','), B = S.bd, c = +p[1] - 1;
  switch (p[0]) {
    case 'HEAD4':        // HEAD4,<ch>,<UNKNOWN|OK|NOHEAD|SAT>,<baseline>,<noise|->,<TEST height|->,<ratio|->,<s since boot>,<channel enabled>
      log(line); keepLine(line); if (!(c >= 0 && c < 4) || p.length < 9) return true;
      B.head[c] = { st: p[2], base: p[3], sd: p[4], s: p[5], r: p[6] };
      if (!B.known) { B.known = true; send('GET_ALARMS'); }
      renderHead(); renderBoard(); renderHealth(); return true;
    case 'AUTOTHR4_BEGIN': log(line); B.athr = []; return true;
    case 'AUTOTHR4':     // AUTOTHR4,<ch>,<baseline>,<noise>,<THR>,<OK|MIN|HIGH|SAT|HAND|FAIL>,<THR before>,<samples>
      log(line); keepLine(line); if (c >= 0 && c < 4) B.athr[c] = { thr: +p[4], code: p[5] }; return true;
    case 'AUTOTHR4_END': {   // AUTOTHR4_END,<mask of channels set>,<K>,<0 done | 1 stopped | 2 cancelled>,<reason>
      log(line); keepLine(line); document.querySelectorAll('.f4-msg[data-key^="ath"]').forEach(x => x.remove());
      if (p[3] !== '0') notice(t('athStop', { why: p[4] || '?' }), true, 'ath');
      else {
        const set = [], kept = [], high = []; B.athr.forEach((a, k) => { if (!a) return; if (+p[1] >> k & 1) set.push(`CH${k + 1} ${a.thr}`); else kept.push(`CH${k + 1} (${t('athWhy')[a.code] || a.code})`); if (a.code === 'HIGH') high.push(k + 1); });
        if (set.length || kept.length) notice([set.length ? t('athDone', { list: set.join(' / ') }) : '', kept.length ? t('athKept', { list: kept.join(' / ') }) : '', high.length ? t('athHigh', { m: high.join(sep()) }) : ''].filter(Boolean).join(' '), !set.length || !!high.length, 'ath');
      }
      send('AUTOVTH_STATE'); return true;                                     // a run without the VTH part has no AUTOVTH4_END: ask whether the board is done
    }
    case 'SELF4_BEGIN': log(line); keepLine(line); B.self = { run: true }; renderBoard(); return true;
    case 'SELF4': log(line); keepLine(line); return true;
    case 'SELF4_END':    // SELF4_END,<OK|WARN|NOREF|RECHECK|STOPPED>,<mask>,<board flags>, ...
      log(line); keepLine(line); B.self = p[1] === 'RECHECK' ? { run: true } : p[1] === 'STOPPED' ? null : { res: p[1], mask: +p[2], brd: +p[3], at: Date.now() }; renderBoard(); return true;
    case 'SELFCFG4':     // SELFCFG4,<ON|OFF>,<hours>,<state>,<reference 0/1>,<s to the next|->,<last result|NONE>,<last mask>,<last board flags>
      log(line); B.cfg = { on: p[1] === 'ON' }; if (p[3] === 'RUNNING') B.self = { run: true }; else if (/^(OK|WARN|NOREF)$/.test(p[6]) && !(B.self && B.self.at)) B.self = { res: p[6], mask: +p[7], brd: +p[8] }; renderBoard(); return true;
    case 'ALARM4': {     // ALARM4,<START|CHANGE|END|LOG>,<no>,<kind>,<channels|->,<start s>,<start UTC|0>,<duration s>,<open>,<normal rate>,<highest rate>, ...
      log(line); if (p[1] !== 'LOG') keepLine(line); if (p.length < 12) return true;
      B.alarms.set(+p[2], { no: +p[2], kind: p[3], chs: p[4], t0: +p[5], utc: +p[6], dur: +p[7], open: p[8] === '1' && p[1] !== 'END', max: +p[10] }); renderBoard(); return true;
    }
    case 'ALARMCFG4': log(line); if (+p[1] === 0) B.alarms.clear(); renderBoard(); return true;
    case 'CLOCK4': log(line); keepLine(line); return true;
  }
  let m;
  if ((m = line.match(/^THRK:([\d.]+)$/))) { log(line); B.k = +m[1]; renderBoard(); return true; }
  // sentences of the firmware that the page says in the user's language (or shows as a banner) instead of as an English notice
  if (/^### WARN: (CH\d is stuck at the top|noise above )/.test(line)) { log(line, 'wn'); return true; }
  if ((m = line.match(/^### WARN: SD: the log is not being written; next try in (\d+) s/))) { log(line, 'wn'); document.querySelectorAll('.f4-msg[data-key="sdstop"]').forEach(x => x.remove()); notice(t('sdStop', { s: m[1] }), true, 'sdstop'); return true; }
  if (line.startsWith('### SAVE_CFG: a THR was set by hand')) { log(line); notice(t('athOff'), false, 'athoff'); return true; }
  return false;
}
const sep = () => lang === 'ja' ? '・' : ', ';
const headChs = st => [0, 1, 2, 3].filter(c => S.bd.head[c] && S.bd.head[c].st === st && (S.meas.mask == null || S.meas.mask >> c & 1));
function renderHead() {
  const sat = S.mode ? headChs('SAT') : [], none = S.mode ? headChs('NOHEAD') : [], key = none.join(), el = $('mHead'), two = sat.length > 0;
  const showNone = none.length > 0 && S.bd.hide !== key; el.hidden = !two && !showNone; if (el.hidden) return;
  const N = a => a.map(c => c + 1).join(sep());
  el.className = 'f4-banner ' + (two ? 'alarm' : 'soft');
  $('mHeadTxt').textContent = [two ? t('hdSat', { m: N(sat) }) : '', showNone ? t('hdNone', { m: N(none) }) : ''].filter(Boolean).join(' / ');
  $('mHeadSub').textContent = [two ? t('hdSatSub') : '', showNone ? t('hdNoneSub') : ''].filter(Boolean).join(' ');
  $('mHeadOk').hidden = two || !showNone;
}
const durTxt = s => s >= 3600 ? `${Math.floor(s / 3600)} h ${Math.floor(s / 60 % 60)} min` : s >= 60 ? `${Math.floor(s / 60)} min ${Math.round(s % 60)} s` : `${Math.round(s)} s`;
function renderBoard() {
  const B = S.bd, on = !!S.mode && B.known; $('sBoard').hidden = !on; $('sAthr').hidden = !(S.mode && B.k != null);
  if (B.k != null) { setIdle($('sThrK'), B.k); $('sThrKCur').textContent = t('boardNow', { v: B.k + ' σ' }); }
  if (!on) return;
  $('sHeads').innerHTML = `<tr>${t('hdCols').map(x => `<th>${x}</th>`).join('')}</tr>` + B.head.map((h, c) => `<tr><td>CH${c + 1}</td>` + (h ? `<td>${esc(t('hdSt')[h.st] || h.st)}</td><td>${esc(h.base)}</td><td>${esc(h.sd)}</td><td>${esc(h.s)}</td><td>${esc(h.r)}</td>` : '<td>--</td><td></td><td></td><td></td><td></td>') + '</tr>').join('');
  const X = B.self, who = X && !X.run ? [...[0, 1, 2, 3].filter(c => X.mask >> c & 1).map(c => 'CH' + (c + 1)), ...(X.brd ? [t('stBoard')] : [])].join(sep()) : '';
  $('sSelf').textContent = (!X ? t('stNone') : X.run ? t('stRun') : X.res === 'OK' ? t('stOk') : who ? t('stWarn', { w: who }) : t('stNoRef')) + (X && X.at ? ` · ${new Date(X.at).toLocaleTimeString()}` : '') + (B.cfg && !B.cfg.on ? ' · ' + t('stOffNow') : '');
  const L = [...B.alarms.values()].sort((a, b) => b.no - a.no).slice(0, 16);
  $('sAlarms').innerHTML = !L.length ? `<tr><td>${t('alNo')}</td></tr>` : `<tr>${t('alCols').map(x => `<th>${x}</th>`).join('')}</tr>` + L.map(a => `<tr><td>${a.utc ? new Date(a.utc * 1000).toLocaleString() : t('alBoot', { s: durTxt(a.t0) })}</td><td>${esc(t('alKind')[a.kind] || a.kind)}</td><td>${esc(a.chs === '-' ? '' : a.chs)}</td><td>${durTxt(a.dur)}${a.open ? t('alOpen') : ''}</td><td>${isFinite(a.max) ? rateTxt(a.max) : '?'} /s</td></tr>`).join('');
}

function onDacRead(line) {
  // DACREAD 0x60 chA (VTH1) REG code=4000 (2000.0 mV) vref=int pd=0 gain=x1 | EE code=0
  const m = line.match(/^DACREAD (0x6[01]) ch([A-D]) \((\w+)\) REG code=(\d+) \(([\d.]+) mV\) vref=(\w+) pd=(\d) gain=x(\d)/);
  if (!m) { S.dac.push({ err: line }); renderDac(); return; }
  const [, addr, , name, code, mv, vref, pd, gain] = m;
  if (addr === '0x60' && line.includes('chA')) S.dac = [];
  const kind = name.slice(0, 3), c = +name.slice(3) - 1;
  const set = kind === 'VTH' ? S.cfg[c].vth : S.cfg[c].ofs;
  S.dac.push({ name, addr, code: +code, mv: +mv, set, vref, pd: +pd, gain: +gain });
  renderDac();
}
function renderDead() {
  const n = $('deadN'); if (!n) return;
  if (S.dead != null && document.activeElement !== n) n.value = S.dead;
  $('deadCur').textContent = S.mode && S.dead != null ? `${S.dead} µs` : '--';
}
function renderDac() {
  const tb = $('dacTable'); tb.hidden = !S.dac.length;
  const cols = t('dacCol');
  let h = '<tr>' + cols.map(x => `<th>${x}</th>`).join('') + '</tr>';
  for (const r of S.dac) {
    if (r.err) { h += `<tr><td colspan="7">${r.err.replace(/</g, '&lt;')}</td></tr>`; continue; }
    const off = Math.abs(r.mv - r.set) > 0.6;
    h += `<tr><td>${r.name} (${r.addr})</td><td>${r.code}</td><td${off ? ' class="bad"' : ''}>${r.mv.toFixed(1)}</td><td>${r.set.toFixed(1)}</td>` +
         `<td${r.vref !== 'int' ? ' class="bad"' : ''}>${r.vref}</td><td${r.pd ? ' class="bad"' : ''}>${r.pd}</td><td${r.gain !== 1 ? ' class="bad"' : ''}>×${r.gain}</td></tr>`;
  }
  tb.innerHTML = h;
}

// WF4,<n>,<ms>,<npre>,<ntot>,<period ns>,<mask>,<trig>,<cmp mask>,<values...>
// Offsets (us) of the channels of one WF4 frame: the channels of a round are sampled 12 us apart in the order of the mask, so the same index is not
// the same time. Origin: the sample of the trigger channel for a single ADC source (trig 0..3), else the start of the round (AND codes >= 1000,
// comparator 10..13, free run 99). Example (task review 2026-12-19, 3): CH2 + CH4 shown, CH4 trigger -> -12 / 0 us.
function wfChanOffsets(chs, trig) {
  const kT = trig >= 0 && trig < 4 && chs.indexOf(trig) >= 0 ? chs.indexOf(trig) : 0;
  return chs.map((c, k) => 12 * (k - kT));
}
// A single missing FIT4 already makes the live time of the fit subset unknown.
// This becomes false again when the last event's pending FIT4 arrives.
const fitPartial = R => !!R && R.nHist > 0 && R.fitN !== R.nHist;
const WF_KEEP = 3000;                     // WF4 lines kept for "Save waveforms"
function onWf(line) {
  const p = line.split(',');
  const bad = () => { S.nBad++; $('nBad').textContent = S.nBad; };
  if (p.length < 9) return bad();
  const npre = +p[3], ntot = +p[4], periodNs = +p[5], mask = +p[6], trig = +p[7], cmp = +p[8];
  const chs = [0, 1, 2, 3].filter(c => mask & (1 << c));
  if (!(ntot > 0) || !(periodNs > 0) || !chs.length || p.length !== 9 + chs.length * ntot) return bad();
  const chans = [];
  for (let k = 0; k < chs.length; k++) {
    const v = new Float32Array(ntot);
    for (let i = 0; i < ntot; i++) { const x = +p[9 + k * ntot + i]; if (!isFinite(x)) return bad(); v[i] = x; }
    let b = 0; const nb = Math.max(1, Math.floor(npre * 0.8));
    for (let i = 0; i < nb; i++) b += v[i];
    b /= nb;
    let pk = -Infinity, pi = 0;
    for (let i = npre; i < ntot; i++) if (v[i] - b > pk) { pk = v[i] - b; pi = i; }
    // the channels of one round are sampled 12 us apart, in the order of the mask: the same index is NOT the same time.
    // origin: the trigger channel's own sample for a single ADC source (code 0..3), else the start of the round
    const off = wfChanOffsets(chs, trig)[k];
    chans.push({ ch: chs[k], v, base: b, peak: pk, off, tPeak: (pi - npre) * periodNs / 1000 + off });
  }
  S.nWf++;
  S.stamps.push(performance.now()); if (S.stamps.length > 60) S.stamps.shift();
  // the scope's received WF4 lines ("Save waveforms"; emptied by Clear / connect). S.rw4 is the RAW4 statistics object, not this list.
  S.raw.push(line); if (S.raw.length > WF_KEEP) S.raw.shift();
  for (const c of chs) { const f = S.fired[c]; f.push(!!(cmp & (1 << c))); if (f.length > 100) f.shift(); }
  $('nWf').textContent = S.nWf;
  if (S.frozen) return;
  S.traces.push({ chans, npre, ntot, periodNs, trig, cmp });
  const keep = Math.max(1, (parseInt($('persist').value) || 0) + 1);
  while (S.traces.length > keep) S.traces.shift();
  drawSoon();
}

// ---------------------------------------------------------------- USB
// events this page holds that were neither downloaded nor auto-saved (a demo log does not count)
const unsavedEvents = () => { const L = S.save; return L && !L.demo && !L.fh ? (L.evUnsaved || 0) : 0; };
function okToDiscard() { const n = unsavedEvents(); return !n || confirm(t('discardConfirm', { n })); }
async function connectUsb() {
  if (S.mode) return;
  if (!okToDiscard()) return;
  if (!('serial' in navigator)) { notice(t('noSerial'), true, 'noserial'); return; }
  let port;
  try { port = await navigator.serial.requestPort(); } catch (e) { return; }
  try { await port.open({ baudRate: 115200 }); } catch (e) { notice(t('openFail', { m: e.message || e }), true); return; }
  // ESP32-S3 native USB: DTR/RTS reset the chip. Raise both right after open (see core.js connectUSB / disconnect).
  try { await port.setSignals({ dataTerminalReady: true, requestToSend: true }); } catch (_) {}
  S.port = port; S.writer = port.writable.getWriter(); S.mode = 'usb';
  S.readLoop = readLoop(port);
  onConnected();
}
async function readLoop(port) {
  const reader = port.readable.getReader(); S.reader = reader;
  const dec = new TextDecoder(); let buf = '';
  try {
    while (true) {
      const { value, done } = await reader.read();
      if (done) break;
      buf += dec.decode(value, { stream: true });
      let k;
      while ((k = buf.search(/\r?\n/)) >= 0) {
        const ln = buf.slice(0, k).replace(/\r$/, ''); buf = buf.slice(k + 1).replace(/^\n/, '');
        if (ln.trim()) onLine(ln.trim());
      }
      if (buf.length > 20000) buf = '';
    }
  } catch (e) { console.warn('read loop', e); }
  finally { try { reader.releaseLock(); } catch (_) {} }
  if (S.mode === 'usb') {                   // not asked for: the cable or the board went away
    if (S.save.fh) { keepLine(`### (console) connection lost ${new Date().toISOString()}`); $('mLost').hidden = false; disconnect().then(recStop); }     // not awaited here: disconnect() waits for this loop to end
    else disconnect();
  }
}
async function disconnect() {
  autoVthStop();
  if (autoVthRun && autoVthRun.fw && autoVthRun.end) autoVthRun.end();
  const mode = S.mode;
  S.mode = null;
  clearInterval(S.pingTimer); S.pingTimer = null;
  if (mode === 'demo') { S.demo.stop(); S.demo = null; }
  if (mode === 'usb') {
    const port = S.port;
    try { await S.writer.write(enc.encode('SET_SCOPE:OFF\n')); } catch (_) {}
    // RTS then DTR low before close(): dropping both at once resets the ESP32-S3 into download mode.
    try { await port.setSignals({ requestToSend: false }); } catch (_) {}
    try { await port.setSignals({ dataTerminalReady: false }); } catch (_) {}
    try { await S.reader.cancel(); } catch (_) {}
    try { await S.readLoop; } catch (_) {}
    try { S.writer.releaseLock(); } catch (_) {}
    try { await port.close(); } catch (_) {}
    S.port = S.writer = S.reader = null;
  }
  renderStatus(); renderHead(); renderBoard();
}
window.addEventListener('beforeunload', (ev) => {
  // the board would keep the scope on (and not count) after the page goes away
  if (S.mode === 'usb' && S.writer && S.tab === 'tune') { try { S.writer.write(enc.encode('SET_SCOPE:OFF\n')); } catch (_) {} }
  if (unsavedEvents() || S.save.fh) { ev.preventDefault(); ev.returnValue = t('unloadUnsaved'); }
  if (S.mode === 'usb' && S.port) { try { S.port.setSignals({ requestToSend: false }); S.port.setSignals({ dataTerminalReady: false }); } catch (_) {} }
});

async function onConnected() {
  S.connGen = (S.connGen || 0) + 1; S.auto = null;
  S.gotVer = false; S.fw = null; S.st.hist = []; S.traces = []; S.raw = []; S.nWf = 0; S.nBad = 0;
  S.fired = [[], [], [], []]; S.dac = []; S.dacSwap = null; S.dacSwapSrc = null; renderDac();
  S.vscan.forEach((v, c) => { v.pts = []; v.running = false; v.cross = v.quiet = null; renderVscan(c); });
  S.fwKind = null; S.meas = { src: null, coin: null, mask: null }; S.dev = S.test = S.time = S.beep = S.vibms = S.ledcfg = null; S.cfgGot = 0; S.avDismissed = false;
  S.sw = { SD: null, OLED: null, LED: null, BUZZER: null, VIB: null, FIT: null, AUTOVTH: null, AUTOTHR: null };
  S.sd.files = null; S.sd.tmp = []; S.sd.current = null; S.sd.msg = ''; sdAbort();
  S.run = newRun(); S.lastBoardT = 0; S.hc = newHealth(); S.bd = newBoard(); renderHead(); renderBoard(); $('mLost').hidden = true;
  S.rw4 = { cfg: null, stat: null, bytes: 0, n: 0, x: 0, nz: 0, bad: 0 };
  // the log is per connection: a demo session never mixes into a real one
  if (S.save.fh) stopAuto();
  Object.assign(S.save, { lines: [], dropped: 0, setup: [], hasHeader: false, demo: S.mode === 'demo', rxMissing: 0, rxGaps: 0, rxBad: 0, rxDup: 0, rxBack: 0 });
  renderStatus(); renderSet(); renderMeas();
  await new Promise(r => setTimeout(r, 400));
  await send('GET_VER');
  await send('GET_CFG');
  if (S.mode === 'usb') await send('AUTOVTH_STATE');     // build n answers; older builds say 'unknown command' (harmless)
  S.scope.hasLogic = null;
  await new Promise(r => setTimeout(r, 300));      // the SCOPE4 answer tells whether the firmware takes several sources
  await applyScopeWant();
  S.pingTimer = setInterval(() => send('PING'), 15000);
  setTimeout(() => { if (S.mode && !S.gotVer) notice(t('wrongFw'), true, 'wrongfw'); }, 3500);
  // the measuring firmware answers GET_CFG with MEAS4 (-> markMeasFw); fourch_console does not
  setTimeout(() => { if (S.mode && S.gotVer && !S.fwKind) { S.fwKind = 'console'; renderStatus(); renderSet(); renderMeas(); } }, 3000);
}

async function applyScopeWant() {
  const w = S.want;
  const list = [0, 1, 2, 3].filter(c => w.mask & (1 << c)).map(c => c + 1);
  await send('SET_SCOPE_CH:' + list.join(','));
  await send('SET_SCOPE_TRIG:' + (w.free ? 'FREE' : 'NORMAL'));
  await send('SET_SCOPE_SRC:' + (maskToList(multiSrc() ? w.srcMask : w.srcMask & -w.srcMask).join(',') || 'ANY'));
  if (S.scope.hasLogic) { await send('SET_SCOPE_LOGIC:' + w.logic); await send('SET_SCOPE_WIN:' + w.win); }
  await send('SET_SCOPE_RATE:' + w.rate);
  await send('SET_SCOPE:' + (scopeWanted() ? 'ON' : 'OFF'));
}
// the scope runs only while the Tune tab is shown: with it on the measuring firmware does not count
const scopeWanted = () => S.want.on && S.tab === 'tune';

// ---------------------------------------------------------------- scope drawing
const cv = $('scope');
let drawPending = false;
function drawSoon() { if (!drawPending) { drawPending = true; requestAnimationFrame(() => { drawPending = false; draw(); }); } }
let view = { y0: 0, y1: 4095, x0: 0, x1: 1, padL: 56, padR: 58, padT: 14, padB: 30, w: 0, h: 0 };
function draw() {
  const dpr = window.devicePixelRatio || 1;
  const W = cv.clientWidth, H = cv.clientHeight;
  if (cv.width !== Math.round(W * dpr) || cv.height !== Math.round(H * dpr)) { cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr); }
  const g = cv.getContext('2d');
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, W, H);
  const V = view; V.w = W; V.h = H;
  const last = S.traces[S.traces.length - 1];
  const shown = [0, 1, 2, 3].filter(c => (last ? last.chans.some(x => x.ch === c) : (S.scope.mask & (1 << c))));
  // x range
  if (last) {
    const offs = last.chans.map(x => x.off || 0), o0 = Math.min(0, ...offs), o1 = Math.max(0, ...offs);
    V.x0 = -last.npre * last.periodNs / 1000 + o0; V.x1 = (last.ntot - last.npre - 1) * last.periodNs / 1000 + o1;
  }
  else { V.x0 = -S.scope.npre * S.scope.periodNs / 1000; V.x1 = (S.scope.ntot - S.scope.npre - 1) * S.scope.periodNs / 1000; }
  // y range
  if ($('yMode').value === 'full' || !S.traces.length) { V.y0 = 0; V.y1 = 4095; }
  else {
    let lo = Infinity, hi = -Infinity;
    for (const tr of S.traces) for (const ch of tr.chans) for (const x of ch.v) { if (x < lo) lo = x; if (x > hi) hi = x; }
    for (const c of shown) { lo = Math.min(lo, S.cfg[c].thr); hi = Math.max(hi, S.cfg[c].thr); }
    const pad = Math.max(20, (hi - lo) * 0.08);
    V.y0 = Math.max(0, Math.floor((lo - pad) / 10) * 10); V.y1 = Math.min(4095, Math.ceil((hi + pad) / 10) * 10);
    if (V.y1 - V.y0 < 60) { const m = (V.y0 + V.y1) / 2; V.y0 = Math.max(0, m - 30); V.y1 = V.y0 + 60; }
  }
  const X = us => V.padL + (us - V.x0) / (V.x1 - V.x0) * (W - V.padL - V.padR);
  const Y = v => V.padT + (1 - (v - V.y0) / (V.y1 - V.y0)) * (H - V.padT - V.padB);
  // grid
  g.font = '11px "IBM Plex Mono", Consolas, monospace';
  g.strokeStyle = 'rgba(42,39,48,.08)'; g.fillStyle = '#6E6776'; g.lineWidth = 1;
  const ys = niceStep((V.y1 - V.y0) / 6);
  g.textAlign = 'right'; g.textBaseline = 'middle';
  for (let v = Math.ceil(V.y0 / ys) * ys; v <= V.y1; v += ys) {
    g.beginPath(); g.moveTo(V.padL, Y(v) + .5); g.lineTo(W - V.padR, Y(v) + .5); g.stroke();
    g.fillText(String(Math.round(v)), V.padL - 6, Y(v));
  }
  g.textAlign = 'left';
  const mvStep = niceStep((rawToMv(V.y1) - rawToMv(V.y0)) / 6);
  for (let mv = Math.ceil(rawToMv(V.y0) / mvStep) * mvStep; mv <= rawToMv(V.y1); mv += mvStep) g.fillText(mv + ' mV', W - V.padR + 6, Y(mvToRaw(mv)));
  const xs = niceStep((V.x1 - V.x0) / 8);
  g.textAlign = 'center'; g.textBaseline = 'top';
  for (let u = Math.ceil(V.x0 / xs) * xs; u <= V.x1; u += xs) {
    g.beginPath(); g.moveTo(X(u) + .5, V.padT); g.lineTo(X(u) + .5, H - V.padB); g.stroke();
    g.fillText(String(Math.round(u)), X(u), H - V.padB + 6);
  }
  g.fillText('µs', W - V.padR + 20, H - V.padB + 6);
  g.save(); g.translate(14, (V.padT + H - V.padB) / 2); g.rotate(-Math.PI / 2); g.textBaseline = 'middle'; g.fillText('ADC counts', 0, 0); g.restore();
  g.strokeStyle = 'rgba(42,39,48,.35)';
  g.beginPath(); g.moveTo(X(0) + .5, V.padT); g.lineTo(X(0) + .5, H - V.padB); g.stroke();
  // clip the plot
  g.save(); g.beginPath(); g.rect(V.padL, V.padT, W - V.padL - V.padR, H - V.padT - V.padB); g.clip();
  // traces, older ones faded
  S.traces.forEach((tr, i) => {
    const age = S.traces.length - 1 - i;
    const alpha = age === 0 ? 1 : Math.max(0.08, 0.35 * Math.pow(0.88, age));
    const dt = tr.periodNs / 1000;
    for (const ch of tr.chans) {
      g.strokeStyle = CH_COLORS[ch.ch]; g.globalAlpha = alpha; g.lineWidth = age === 0 ? 1.8 : 1;
      g.beginPath();
      for (let k = 0; k < tr.ntot; k++) { const x = X((k - tr.npre) * dt + (ch.off || 0)), y = Y(ch.v[k]); k ? g.lineTo(x, y) : g.moveTo(x, y); }
      g.stroke();
    }
  });
  g.globalAlpha = 1;
  // software trigger levels (dashed, draggable) and VTH (dotted)
  for (const c of shown) {
    g.strokeStyle = CH_COLORS[c]; g.lineWidth = 1.3; g.setLineDash([7, 5]);
    const y = Y(S.cfg[c].thr);
    g.beginPath(); g.moveTo(V.padL, y); g.lineTo(W - V.padR, y); g.stroke();
    g.setLineDash([]); g.fillStyle = CH_COLORS[c]; g.textAlign = 'left'; g.textBaseline = 'bottom';
    const bs = S.st.base[c]; g.fillText(`CH${c + 1} THR ${S.cfg[c].thr}` + (bs >= 0 ? ` (+${Math.round(S.cfg[c].thr - bs)})` : ''), V.padL + 4 + 138 * c, y - 2);
    if ($('showVth').checked) {
      const yv = Y(mvToRaw(S.cfg[c].vth));
      g.setLineDash([2, 4]); g.lineWidth = 1.2;
      g.beginPath(); g.moveTo(V.padL, yv); g.lineTo(W - V.padR, yv); g.stroke(); g.setLineDash([]);
      g.textAlign = 'right'; g.fillText(`VTH${c + 1} ${S.cfg[c].vth.toFixed(0)} mV (${t('scopeVthTag')})`, W - V.padR - 4, yv - 2 - 13 * c);
    }
  }
  g.restore();
  renderScopeFoot(last);
}
function niceStep(raw) {
  const p = Math.pow(10, Math.floor(Math.log10(Math.max(raw, 1e-9)))), f = raw / p;
  return (f < 1.5 ? 1 : f < 3.5 ? 2 : f < 7.5 ? 5 : 10) * p;
}
function renderScopeFoot(last) {
  let h = '';
  for (const c of [0, 1, 2, 3]) {
    const ch = last && last.chans.find(x => x.ch === c);
    if (!ch) continue;
    const fired = last.cmp & (1 << c);
    h += `<span style="--c:${CH_COLORS[c]}"><i></i>CH${c + 1} <b class="num">${ch.peak.toFixed(0)}</b>` +
         (fired ? ` <span class="f4-fire">TRIG</span>` : '') + '</span>';
  }
  $('legend').innerHTML = h;
  const st = S.stamps; let fps = 0;
  if (st.length > 1) { const span = (performance.now() - st[0]) / 1000; fps = span > 0 ? (st.length - 1) / Math.max(span, 1) : 0; }
  $('fps').textContent = fps.toFixed(1);
  $('period').textContent = last ? (last.periodNs / 1000).toFixed(0) : (S.scope.periodNs / 1000).toFixed(0);
}

// drag the software trigger levels
let drag = null;
cv.addEventListener('pointerdown', e => {
  const r = cv.getBoundingClientRect(), y = e.clientY - r.top;
  const V = view, H = V.h;
  const Yv = v => V.padT + (1 - (v - V.y0) / (V.y1 - V.y0)) * (H - V.padT - V.padB);
  let best = null, bd = 9;
  for (let c = 0; c < 4; c++) {
    if (!(S.scope.mask & (1 << c))) continue;
    const d = Math.abs(Yv(S.cfg[c].thr) - y);
    if (d < bd) { bd = d; best = c; }
  }
  if (best == null) return;
  drag = best; cv.setPointerCapture(e.pointerId); e.preventDefault();
});
cv.addEventListener('pointermove', e => {
  const r = cv.getBoundingClientRect(), y = e.clientY - r.top, V = view;
  const v = V.y0 + (1 - (y - V.padT) / (V.h - V.padT - V.padB)) * (V.y1 - V.y0);
  if (drag == null) {
    let near = false;
    for (let c = 0; c < 4; c++) if (S.scope.mask & (1 << c)) {
      const yy = V.padT + (1 - (S.cfg[c].thr - V.y0) / (V.y1 - V.y0)) * (V.h - V.padT - V.padB);
      if (Math.abs(yy - y) < 9) near = true;
    }
    cv.style.cursor = near ? 'ns-resize' : 'default';
    return;
  }
  S.cfg[drag].thr = Math.max(1, Math.min(4095, Math.round(v)));
  renderCh(drag); drawSoon();
});
cv.addEventListener('pointerup', () => {
  if (drag == null) return;
  send(`SET_THR:${drag + 1},${S.cfg[drag].thr}`);
  drag = null;
});

// ---------------------------------------------------------------- scope controls
function buildChips() {
  const el = $('chips'); el.innerHTML = '';
  for (let c = 0; c < 4; c++) {
    const b = document.createElement('button');
    b.type = 'button'; b.className = 'f4-chip'; b.style.setProperty('--c', CH_COLORS[c]); b.textContent = 'CH' + (c + 1);
    b.onclick = () => {
      let m = S.want.mask ^ (1 << c);
      if (!m) return;
      S.want.mask = m; S.want.srcMask &= (m | (m << 4)); S.traces = []; drawSoon();
      send('SET_SCOPE_CH:' + [0, 1, 2, 3].filter(k => m & (1 << k)).map(k => k + 1).join(','));
      renderScopeCtl();
    };
    el.appendChild(b);
  }
}
const multiSrc = () => S.scope.hasLogic !== false;       // false = the old firmware (one source, no AND)
function buildSrc() {
  for (const [id, base, key] of [['srcAdc', 0, 'srcAdc'], ['srcCmp', 4, 'srcCmp']]) {
    const el = $(id); el.innerHTML = '';
    for (let c = 0; c < 4; c++) {
      const b = document.createElement('button');
      b.type = 'button'; b.className = 'f4-chip sm' + (base ? ' cmp' : ''); b.style.setProperty('--c', CH_COLORS[c]);
      b.textContent = String(c + 1); b.title = t(key, { n: c + 1 });
      b.dataset.bit = String(base + c);
      b.onclick = () => toggleSrc(base + c);
      el.appendChild(b);
    }
  }
  renderScopeCtl();
}
function sendSrc() { send('SET_SCOPE_SRC:' + (maskToList(S.want.srcMask).join(',') || 'ANY')); }
function toggleSrc(i) {
  let m = S.want.srcMask ^ (1 << i);
  if (!multiSrc() && m) m = 1 << i;                       // old firmware: one source only
  S.want.srcMask = m; sendSrc();
  if (!S.mode) renderScopeCtl();
}
function srcHintText(sc, free) {
  const m = sc.srcMask;
  if (S.mode && sc.hasLogic === false) return t('srcHintOld');
  if (!m) return t('srcHintAny');
  const names = maskToList(m).map(x => t('srcName')[x[0] === 'C' ? 'cmp' : 'adc'].replace('{n}', x.replace('C', '')));
  const n = names.length;
  if (sc.logic === 'AND') {
    if (n < 2) return t('srcHintAnd1');
    const span = (S.scope.ntot - S.scope.npre) * S.scope.periodNs / 1000;      // what the picture shows after the earliest source
    return t('srcHintAnd', { list: names.join(t('srcJoinAnd')), w: sc.win }) + (sc.win > span ? t('srcHintWide', { s: Math.round(span) }) : '');
  }
  return t('srcHintOr', { list: names.join(t('srcJoinOr')) });
}
function renderScopeCtl() {
  if (S.mode) { Object.assign(S.want, { srcMask: S.scope.srcMask, mask: S.scope.mask, free: S.scope.free }); if (S.scope.hasLogic) { S.want.logic = S.scope.logic; S.want.win = S.scope.win; } }
  const src = S.want;
  const m = S.mode ? S.scope.mask : S.want.mask;
  [...$('chips').children].forEach((b, c) => b.setAttribute('aria-pressed', String(!!(m & (1 << c)))));
  const free = S.want.free;
  [...$('trigMode').children].forEach(b => b.setAttribute('aria-pressed', String((b.dataset.v === 'FREE') === free)));
  const multi = multiSrc();
  document.querySelectorAll('#srcAdc button, #srcCmp button').forEach(b => {
    const i = +b.dataset.bit;
    b.setAttribute('aria-pressed', String(!!(src.srcMask & (1 << i))));
    b.disabled = free || !(m & (1 << (i & 3)));            // a channel that is not shown cannot trigger
  });
  [...$('logic').children].forEach(b => { b.setAttribute('aria-pressed', String(b.dataset.v === src.logic)); b.disabled = free || !multi; });
  $('winLbl').hidden = src.logic !== 'AND' || !multi;
  $('win').disabled = free;
  if (document.activeElement !== $('win')) $('win').value = src.win;
  $('srcHint').textContent = free ? '' : srcHintText({ srcMask: src.srcMask, logic: src.logic, win: src.win, hasLogic: S.scope.hasLogic }, free);
  drawSoon();
}

// ---------------------------------------------------------------- one line of effective state (every tab; the board's answers first)
// Counting / start-up adjustment / scope / stopped, the trigger source in effect against the one asked for (MEAS4 of build n),
// channels whose adjustment failed. With no data for a while the time of the last line is shown instead of a stale 'counting'.
function renderState() {
  const el = $('stateLine'); if (!el) return;
  if (!S.mode) { el.textContent = ''; el.className = 'f4-state'; return; }
  const A = S.auto, M = S.meas, R = S.run, parts = []; let cls = 'f4-state';
  const autoActive = (A && (A.state === 'RUNNING' || A.state === 'PENDING')) || (autoVthRun && autoVthRun.fw);
  if (S.mode === 'demo') parts.push(t('stDemo'));
  if (autoActive) { parts.push(A && A.state === 'PENDING' ? t('stAutoPend') : t('stAuto', { c: A && A.ch ? A.ch : '…' })); cls += ' warn'; }
  else if (S.fwKind === 'meas') {
    if (S.scope.on) { parts.push(t('stScope')); cls += ' warn'; }
    else if (R && R.zero >= 2) { parts.push(t('stStop')); cls += ' warn'; }
    else {
      parts.push(t('stCount') + ' · ' + t('stSrcEff', { e: M.src || '--' }) + ' · ' + t('stCh', { m: maskTxt(M.mask) }));
      if (M.req && M.src && M.req !== M.src) { parts.push(t('stSrcReq', { r: M.req })); cls += ' warn'; }
    }
    if (A && A.failMask && !autoActive) { parts.push(t('stFail', { m: maskTxt(A.failMask) })); cls += ' warn'; }
  }
  const age = S.lastRx ? (Date.now() - S.lastRx) / 1000 : 0;
  if (S.mode === 'usb' && age > 3) { parts.push(t('stStale', { t: new Date(S.lastRx).toLocaleTimeString(), s: Math.round(age) })); cls += ' warn'; }
  el.textContent = parts.join(' · '); el.className = cls;
}

// ---------------------------------------------------------------- status / channel cards
function renderStatus() {
  if (S.tab === 'meas') renderGain();      // also on connect / disconnect, and with every status line
  const dot = $('dot');
  dot.className = 'f4-dot' + (S.mode === 'usb' ? ' on' : S.mode === 'demo' ? ' demo' : '');
  $('statusText').textContent = S.mode === 'usb' ? t('connected') : S.mode === 'demo' ? t('demoOn') : t('notConnected');
  $('btnUsb').hidden = !!S.mode; $('btnDemo').hidden = !!S.mode; $('btnDisc').hidden = !S.mode;
  $('hv').textContent = S.mode && S.hv != null && isFinite(S.hv) ? S.hv.toFixed(1) : '--';
  $('fw').textContent = S.mode && S.fw ? S.fw.replace(/^4ch-(console-)?/, S.fwKind === 'console' ? 'console ' : '') : '--';
  $('dacSt').textContent = !S.mode || S.dacOk[0] == null ? '--' : (S.dacOk[0] && S.dacOk[1] ? 'ok' : `0x60 ${S.dacOk[0] ? 'ok' : 'NG'} / 0x61 ${S.dacOk[1] ? 'ok' : 'NG'}`) +
    (S.mode && S.dacSwap != null ? ' · ' + (S.dacSwap ? t('dacMapSwapped') : t('dacMapDesign')) : '');
  document.querySelectorAll('[data-need-conn]').forEach(b => { b.disabled = !S.mode; });
  const meas = !!S.mode && S.fwKind === 'meas';
  document.querySelectorAll('[data-need-meas]').forEach(b => { b.disabled = !meas; });
  document.querySelectorAll('[data-need-led]').forEach(b => { b.disabled = !(meas && S.ledcfg); });
  $('btnAutoVth').disabled = !S.mode || !!autoVthRun || (S.tab !== 'tune' && !hasFwAutoVth());
  $('btnAutoStop').hidden = !autoVthRun;
  $('demoBar').hidden = !isDemo(); $('btnDemoEnd').hidden = S.mode !== 'demo'; renderHealth(); renderRecBar();
  renderAutoBanner(); renderState();
  const old = !!S.mode && S.fwKind === 'console';
  $('mOldFw').hidden = !old; $('sOldFw').hidden = !old;
  renderPaused();
}

const chEls = [];
function buildChannels() {
  const root = $('chs'); root.innerHTML = '';
  for (let c = 0; c < 4; c++) {
    const n = c + 1;
    const d = document.createElement('article');
    d.className = 'f4-ch'; d.style.setProperty('--c', CH_COLORS[c]);
    d.innerHTML = `
      <div class="f4-ch-head"><h3>CH${n}</h3><span class="f4-led" data-k="led"><i></i>TRIG</span>
        <label class="f4-show"><input type="checkbox" data-k="show"><span data-k="showTxt"></span></label></div>
      <dl class="f4-kv">
        <dt data-k="lBase"></dt><dd data-k="base">--</dd>
        <dt data-k="lCmp"></dt><dd data-k="cmp">--</dd>
        <dt data-k="lDuty"></dt><dd data-k="duty">--</dd>
        <dt data-k="lSw"></dt><dd data-k="sw">--</dd>
        <dt data-k="lFired"></dt><dd data-k="fired">--</dd>
      </dl>
      <div class="f4-ctl">
        <div class="f4-ctl-row"><b>VTH</b><input type="range" min="0" max="2047.5" step="0.5" data-k="vthR"><input type="number" min="0" max="2047.5" step="0.5" data-k="vthN"><span class="unit">mV</span></div>
        <div class="f4-ctl-row"><b></b><button type="button" class="btn btn-line btn-sm" data-k="vthM">−5</button><button type="button" class="btn btn-line btn-sm" data-k="vthP">+5</button><button type="button" class="btn btn-line btn-sm" data-k="vthB">base+30</button><button type="button" class="btn btn-line btn-sm" data-k="vthOff">2000</button></div>
        <p class="f4-hint" data-k="vthHint"></p>
        <p class="f4-hint warn" data-k="storm" hidden></p>
        <div class="f4-ctl-row"><b>OFS</b><input type="range" min="0" max="2047.5" step="0.5" data-k="ofsR"><input type="number" min="0" max="2047.5" step="0.5" data-k="ofsN"><span class="unit">mV</span></div>
        <div class="f4-ctl-row"><b>THR</b><input type="range" min="1" max="4095" step="1" data-k="thrR"><input type="number" min="1" max="4095" step="1" data-k="thrN"><span class="unit">counts</span></div>
        <div class="f4-ctl-row"><b></b><button type="button" class="btn btn-line btn-sm" data-k="thrB"></button></div>
        <p class="f4-hint warn" data-k="thrHint" hidden></p>
      </div>
      <div class="actions"><button type="button" class="btn btn-line btn-sm" data-k="vsToggle"></button></div>
      <div class="f4-vscan" data-k="vs" hidden>
        <p class="f4-hint" data-k="vsLead"></p>
        <div class="f4-ctl-row"><span class="f4-hint" data-k="lFrom"></span><input type="number" step="1" data-k="vsFrom"><span class="f4-hint" data-k="lTo"></span><input type="number" step="1" data-k="vsTo"></div>
        <div class="f4-ctl-row"><span class="f4-hint" data-k="lStep"></span><input type="number" step="0.5" min="0.5" value="2" data-k="vsStep"><span class="f4-hint" data-k="lDwell"></span><input type="number" step="5" min="5" max="1000" value="30" data-k="vsDwell"><span class="unit">ms</span></div>
        <div class="actions"><button type="button" class="btn btn-primary btn-sm" data-k="vsRun"></button><button type="button" class="btn btn-line btn-sm" data-k="vsStop"></button></div>
        <canvas data-k="vsCv"></canvas>
        <p class="f4-hint" data-k="vsRes"></p>
      </div>`;
    root.appendChild(d);
    const q = k => d.querySelector(`[data-k="${k}"]`);
    const E = {}; d.querySelectorAll('[data-k]').forEach(x => { E[x.dataset.k] = x; });
    chEls[c] = E;
    // editing guards: while a number field has focus, incoming CFG4 lines do not overwrite it
    for (const k of ['vthN', 'ofsN', 'thrN', 'vthR', 'ofsR', 'thrR']) {
      E[k].addEventListener('focus', () => S.editing.add(c + k));
      E[k].addEventListener('blur', () => { S.editing.delete(c + k); renderCh(c, true); });
    }
    const setVth = (v, fast) => { v = clamp(+v, 0, 2047.5); if (!isFinite(v)) return; S.cfg[c].vth = v; renderCh(c, true); drawSoon(); (fast ? sendThrottled : (k, cmd) => send(cmd))('vth' + c, `SET_VTH:${n},${v}`); };
    const setOfs = (v, fast) => { v = clamp(+v, 0, 2047.5); if (!isFinite(v)) return; S.cfg[c].ofs = v; renderCh(c, true); (fast ? sendThrottled : (k, cmd) => send(cmd))('ofs' + c, `SET_OFS:${n},${v}`); };
    const setThr = (v, fast) => { v = Math.round(clamp(+v, 1, 4095)); if (!isFinite(v)) return; S.cfg[c].thr = v; renderCh(c, true); drawSoon(); (fast ? sendThrottled : (k, cmd) => send(cmd))('thr' + c, `SET_THR:${n},${v}`); };
    E.vthR.addEventListener('input', () => setVth(E.vthR.value, true));
    E.vthN.addEventListener('change', () => setVth(E.vthN.value));
    E.ofsR.addEventListener('input', () => setOfs(E.ofsR.value, true));
    E.ofsN.addEventListener('change', () => setOfs(E.ofsN.value));
    E.thrR.addEventListener('input', () => setThr(E.thrR.value, true));
    E.thrN.addEventListener('change', () => setThr(E.thrN.value));
    E.vthM.onclick = () => setVth(S.cfg[c].vth - 5);
    E.vthP.onclick = () => setVth(S.cfg[c].vth + 5);
    E.vthOff.onclick = () => setVth(2000);
    // not "baseline + 30": the comparator sees the amplifier output, whose level differs from the ADC baseline
    // (CH4 of the first board flipped at 83 mV with an ADC baseline of 49 mV), so use the measured 50 % point
    E.vthB.onclick = () => { const x = S.vscan[c].quiet; if (x != null) setVth(Math.round(x + 20)); };
    E.thrB.onclick = () => { const a = thrAuto(c); if (!a) return; setThr(a.thr); thrRe[c] = { thr: a.thr, left: 4 }; };
    E.show.onchange = () => { const b = chips()[c]; b.click(); };
    E.vsToggle.onclick = () => { const vs = S.vscan[c]; vs.open = !vs.open; if (vs.open && !E.vsFrom.value) presetVscan(c); renderVscan(c); };
    E.vsRun.onclick = () => {
      const a = +E.vsFrom.value, b = +E.vsTo.value, st = +E.vsStep.value, dw = +E.vsDwell.value;
      if (!isFinite(a) || !isFinite(b) || !(st >= 0.5)) return;
      S.vscan[c].pts = []; S.vscan[c].running = true; S.vscan[c].dwell = dw || 30; renderVscan(c);
      send(`VSCAN:${n},${a},${b},${st},${dw || 30}`);
    };
    E.vsStop.onclick = () => send('VSCAN_STOP');
    renderCh(c, true);
  }
}
const chips = () => [...$('chips').children];
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
function presetVscan(c) {
  const E = chEls[c], b = S.st.base[c];
  const bm = b >= 0 ? rawToMv(b) : 100;
  E.vsFrom.value = Math.max(0, Math.round(bm - 60)); E.vsTo.value = Math.round(bm + 240);
}

// ---- automatic VTH (the buttons' name follows plan 11 AUTO_VTH / CALIBRATE; done here with VSCAN, the board has no such command)
// Per channel: VSCAN from baseline - 60 mV to + 300 mV (5 mV steps, 30 ms), if the comparator still reacts to noise at the
// top, once more 0..1000 mV in 10 mV steps; VTH = top of the noisy range + 20 mV, the rule of each channel's "quiet+20".
function setVthFor(c, v) {
  v = clamp(+v, 0, 2047.5); if (!isFinite(v)) return;
  S.cfg[c].vth = v; renderCh(c, true); drawSoon(); send(`SET_VTH:${c + 1},${v}`);
}
function runVscan(c, a, z, step, dw) {
  return new Promise(res => {
    const vs = S.vscan[c];
    vs.pts = []; vs.quiet = null; vs.cross = null; vs.running = true; vs.dwell = dw; vs.open = true; renderVscan(c);
    const guard = setTimeout(() => { vs.done = null; send('VSCAN_STOP'); res(); }, Math.max(20000, Math.abs(z - a) / step * (dw + 40) * 3));
    vs.done = () => { clearTimeout(guard); res(); };
    send(`VSCAN:${c + 1},${a},${z},${step},${dw}`);
  });
}
function autoVthStop(user) {       // the Tune tab is left or the board is gone: stop at once (the scope goes off, the board counts again)
  if (!autoVthRun) return;
  if (autoVthRun.fw) {              // the board runs it by itself: leaving the tab does not matter; only the Stop button stops it
    if (user && S.mode) send('AUTO_VTH_STOP');
    return;
  }
  autoVthRun.stop = true;
  if (S.mode) send('VSCAN_STOP');
  S.vscan.forEach(v => { v.running = false; if (v.done) { const w = v.done; v.done = null; w(); } });
}
const hasFwAutoVth = () => S.fwKind === 'meas' && S.sw.AUTOVTH != null;   // build m on: the board does it by itself (AUTO_VTH)
async function autoVthFw() {
  const run = autoVthRun = { stop: false, fw: true, list: [] };
  const gen = S.connGen;
  S.avDismissed = true; renderAutoBanner(); renderStatus();
  $('autoVthSt').textContent = t('avFwRunning');
  const done = new Promise(res => {
    const guard = setTimeout(res, 90000);
    run.end = () => { clearTimeout(guard); res(); };
  });
  send('AUTO_VTH');
  await done;
  if (gen !== S.connGen) return;                            // another connection began meanwhile: it owns the state now
  if (autoVthRun === run) autoVthRun = null;
  $('autoVthSt').textContent = run.cancelled ? t('avCancelled', { why: run.reason || '?' }) : run.stop ? t('avStopped') : run.okMask === 0 ? t('avAllFail') : t('avDone', { list: run.list.join(' / ') }) + (run.okMask != null && run.okMask !== 15 ? ' ' + t('avPartial', { list: [0, 1, 2, 3].filter(c => !(run.okMask & (1 << c))).map(c => 'CH' + (c + 1)).join(', ') }) : '') + t('avSaveHint');
  renderStatus();
  if (S.mode && scopeWanted()) send('SET_SCOPE:ON');           // the board switched the scope off for the run
}
async function autoVth() {
  if (!S.mode || autoVthRun) return;
  if (hasFwAutoVth()) {
    const n = S.run ? S.run.nEv[0] + S.run.nEv[1] : 0;          // the board resets its counters after the run (live time stays honest)
    if (S.fwKind === 'meas' && n > 0 && !confirm(t('avResets'))) return;
    return autoVthFw();
  }
  if (S.tab !== 'tune') return;
  if (!S.want.on) { notice(t('avNeedScope'), true, 'avscope'); return; }
  const run = autoVthRun = { stop: false };
  S.avDismissed = true; renderAutoBanner(); renderStatus();
  const res = [];
  for (let c = 0; c < 4 && !run.stop; c++) {
    $('autoVthSt').textContent = t('avRunning', { c: c + 1, n: c + 1 });
    const vs = S.vscan[c];
    for (let pass = 0; pass < 2 && !run.stop; pass++) {
      const b = S.st.base[c], bm = b >= 0 ? rawToMv(b) : 100;
      if (pass === 0) await runVscan(c, Math.max(0, Math.round(bm - 60)), Math.round(bm + 300), 5, 30);
      else await runVscan(c, 0, 1000, 10, 30);
      renderVscan(c);
      if (vs.quiet != null) break;
    }
    if (run.stop) break;
    if (vs.quiet != null) { const v = Math.round(vs.quiet + 20); setVthFor(c, v); res.push(t('avOne', { c: c + 1, v })); }
    else res.push(t('avFail', { c: c + 1 }));
  }
  autoVthRun = null;
  $('autoVthSt').textContent = run.stop ? t('avStopped') : t('avDone', { list: res.join(' / ') }) + t('avSaveHint');
  renderStatus();
}
function renderAutoBanner() {
  const el = $('aVthBanner'); if (!el) return;
  const stuck = S.mode && S.cfgGot === 15 && S.cfg.every(x => x.vth >= 1999.9);
  el.hidden = !(stuck && S.tab === 'tune' && !S.avDismissed && !autoVthRun);
}

// THR suggestion: THR_K x the noise width above the baseline, at least +150 (what the button did before; right for a quiet channel).
// Means over the status lines of the last 10 s: a single 0.5 s line scatters by about 10 % (60.5..68.1 counts on the second board).
// THR_K is a starting value from the bench, not a promised rate: the first board counts 4-5 /s per channel at about 9 sigma. Dark pulses are not Gaussian.
// The board takes baseline and width from the samples below THR - rearm only (fourch.ino, ADC task), so a THR inside the noise makes both read low;
// with THR below the noise there is no width at all (-1). So one click sets a value and thrSettle() repeats it on the lines measured with that value.
const THR_K = 10;
const noiseKey = x => x.ofs + '/' + x.thr;
function thrLines(c) {                      // status lines whose whole 0.5 s was measured with the present OFS and THR
  const h = S.st.hist, k = noiseKey(S.cfg[c]);
  return h.filter((x, i) => x.key[c] === k && (i === 0 || h[i - 1].key[c] === k) && x.base[c] >= 0);
}
function thrAuto(c) {
  const a = thrLines(c), w = a.some(x => x.sd[c] >= 0) ? a.filter(x => x.sd[c] >= 0) : a; if (!w.length || !(S.st.base[c] >= 0)) return null;
  const mean = k => w.reduce((q, x) => q + x[k][c], 0) / w.length, base = mean('base'), sd = mean('sd');      // sd < 0: not known yet
  return { base, sd, thr: Math.min(4095, Math.round(base + Math.max(150, THR_K * sd))) };
}
const thrRe = [null, null, null, null];     // { thr, left }: value set by the button, repeats left
function thrSettle() {
  for (let c = 0; c < 4; c++) {
    const R = thrRe[c]; if (!R) continue;
    if (!S.mode || S.cfg[c].thr !== R.thr) { thrRe[c] = null; continue; }        // changed by hand meanwhile: leave it alone
    if (thrLines(c).length < 4) continue;
    const a = thrAuto(c); thrRe[c] = null;
    if (!a || Math.abs(a.thr - R.thr) < 15) continue;
    S.cfg[c].thr = a.thr; send(`SET_THR:${c + 1},${a.thr}`); renderCh(c, true); drawSoon();
    if (R.left > 1) thrRe[c] = { thr: a.thr, left: R.left - 1 };
  }
}

function renderCh(c, all) {
  const E = chEls[c]; if (!E) return;
  const cfg = S.cfg[c];
  if (all) {
    E.showTxt.textContent = t('show');
    E.lBase.textContent = t('baseline'); E.lCmp.textContent = t('cmpRate'); E.lDuty.textContent = t('duty'); E.lSw.textContent = t('swRate'); E.lFired.textContent = t('cmpInWf');
    E.vsToggle.textContent = t('vscan'); E.vsLead.textContent = t('vscanLead'); E.vsRun.textContent = t('vscanRun'); E.vsStop.textContent = t('vscanStop');
    E.lFrom.textContent = t('from'); E.lTo.textContent = t('to'); E.lStep.textContent = t('step'); E.lDwell.textContent = t('dwell');
    E.thrB.textContent = t('thrAuto', { k: THR_K });
    E.vthB.textContent = lang === 'ja' ? '静かな点+20' : 'quiet+20'; E.vthB.title = t('vthScanTip');
    renderVscan(c);
  }
  const ed = k => S.editing.has(c + k);
  if (!ed('vthN')) E.vthN.value = cfg.vth; if (!ed('vthR')) E.vthR.value = cfg.vth;
  if (!ed('ofsN')) E.ofsN.value = cfg.ofs; if (!ed('ofsR')) E.ofsR.value = cfg.ofs;
  if (!ed('thrN')) E.thrN.value = cfg.thr; if (!ed('thrR')) E.thrR.value = cfg.thr;
  E.show.checked = !!((S.mode ? S.scope.mask : S.want.mask) & (1 << c));
  const b = S.st.base[c], sd = S.st.sd[c];
  const on = !!S.mode;
  if (on && b >= 0) E.base.innerHTML = `${b.toFixed(1)} <small>${sd >= 0 ? '±' + sd.toFixed(1) : ''} counts · ${rawToMv(b).toFixed(0)} mV</small>`;
  else E.base.textContent = on ? t('notSampled') : '--';
  const rc = S.st.rateCmp[c], rs = S.st.rateSw[c];
  const paused = on && S.st.stormT && Date.now() - S.st.stormT[c] < 3000;
  const rr = S.st.rateRaw ? S.st.rateRaw[c] : null;
  E.cmp.textContent = paused ? t('paused') : on && rc != null ? rc.toFixed(2) + ' ' + t('perS') + (rr != null && rr > rc + 0.05 ? ` (${t('rawShort')} ${rr.toFixed(1)})` : '') : '--';
  E.duty.textContent = on ? (S.st.duty[c] * 100).toFixed(1) + ' %' : '--';
  E.sw.textContent = on && rs != null ? rs.toFixed(2) + ' ' + t('perS') : (on ? t('notSampled') : '--');
  const f = S.fired[c];
  E.fired.textContent = f.length ? `${f.filter(Boolean).length} / ${f.length}` : '--';
  E.led.className = 'f4-led' + (on && (S.st.lvl & (1 << c)) ? ' hi' : '');
  const bmv = b >= 0 ? rawToMv(b) : null;
  E.vthHint.textContent = bmv != null && cfg.vth < bmv ? t('vthBelow', { b: bmv.toFixed(0) }) : t('vthHint', { b: bmv != null ? bmv.toFixed(0) : '?' });
  E.vthHint.className = 'f4-hint' + (bmv != null && cfg.vth < bmv ? ' warn' : '');
  E.thrHint.hidden = !(b >= 0 && cfg.thr <= b + 3 * Math.max(sd, 1));
  E.thrHint.textContent = t('thrBelow');
  for (const k of ['vthR', 'vthN', 'vthM', 'vthP', 'vthB', 'vthOff', 'ofsR', 'ofsN', 'thrR', 'thrN', 'thrB', 'vsRun', 'vsStop']) E[k].disabled = !on;
  const ta = thrAuto(c); E.thrB.disabled = !on || !ta;
  E.thrB.title = ta ? t('thrAutoTip', { k: THR_K, v: ta.thr, b: ta.base.toFixed(0), s: ta.sd >= 0 ? ta.sd.toFixed(0) : '?' }) : t('thrAutoWait');
  E.vthB.disabled = !on || S.vscan[c].quiet == null || S.vscan[c].running;
  E.storm.hidden = !(on && S.st.stormT && Date.now() - S.st.stormT[c] < 3000); E.storm.textContent = t('storm');
}

function renderVscan(c) {
  const E = chEls[c], vs = S.vscan[c];
  E.vs.hidden = !vs.open;
  if (!vs.open) return;
  E.vsRun.hidden = vs.running; E.vsStop.hidden = !vs.running;
  const cvs = E.vsCv, dpr = window.devicePixelRatio || 1, W = cvs.clientWidth || 260, H = cvs.clientHeight || 110;
  cvs.width = W * dpr; cvs.height = H * dpr;
  const g = cvs.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, W, H);
  const pts = vs.pts;
  if (!pts.length) { E.vsRes.textContent = ''; return; }
  const v0 = Math.min(...pts.map(p => p.v)), v1 = Math.max(...pts.map(p => p.v)) || v0 + 1;
  const emax = Math.max(1, ...pts.map(p => p.e));
  const X = v => 30 + (v - v0) / Math.max(1e-6, v1 - v0) * (W - 40), Y = d => 8 + (1 - d) * (H - 26);
  g.font = '10px "IBM Plex Mono", monospace'; g.fillStyle = '#6E6776'; g.strokeStyle = 'rgba(42,39,48,.15)';
  g.beginPath(); g.moveTo(30, Y(0)); g.lineTo(W - 10, Y(0)); g.moveTo(30, Y(1)); g.lineTo(W - 10, Y(1)); g.stroke();
  g.textAlign = 'right'; g.textBaseline = 'middle'; g.fillText('1', 26, Y(1)); g.fillText('0', 26, Y(0));
  g.textAlign = 'center'; g.textBaseline = 'top'; g.fillText(v0.toFixed(0), X(v0), H - 14); g.fillText(v1.toFixed(0) + ' mV', X(v1) - 16, H - 14);
  const bm = S.st.base[c] >= 0 ? rawToMv(S.st.base[c]) : null;
  if (bm != null && bm >= v0 && bm <= v1) { g.strokeStyle = 'rgba(42,39,48,.4)'; g.setLineDash([3, 3]); g.beginPath(); g.moveTo(X(bm), 6); g.lineTo(X(bm), H - 18); g.stroke(); g.setLineDash([]); }
  g.fillStyle = 'rgba(200,101,78,.35)';
  for (const p of pts) { const h = (p.e / emax) * (H - 26) * 0.6; g.fillRect(X(p.v) - 1, Y(0) - h, 2, h); }
  g.strokeStyle = CH_COLORS[c]; g.lineWidth = 1.6; g.beginPath();
  pts.forEach((p, i) => i ? g.lineTo(X(p.v), Y(p.d)) : g.moveTo(X(p.v), Y(p.d))); g.stroke();
  let cross = null;
  for (let i = 1; i < pts.length; i++) {
    const a = pts[i - 1], b = pts[i];
    if ((a.d - 0.5) * (b.d - 0.5) <= 0 && a.d !== b.d) { cross = a.v + (0.5 - a.d) / (b.d - a.d) * (b.v - a.v); break; }
  }
  // top of the range where the comparator reacts to noise: high >= 2 %, > 200 edges/s or its interrupt paused
  const dw = Math.max(1, vs.dwell || 30);
  const noisy = pts.filter(p => p.d >= 0.02 || p.st || p.e * 1000 / dw > 200).map(p => p.v);
  const top = noisy.length ? Math.max(...noisy) : null, vmax = Math.max(...pts.map(p => p.v));
  vs.cross = vs.running ? null : cross;
  vs.quiet = !vs.running && top != null && top < vmax ? top : null;
  E.vthB.disabled = !S.mode || vs.quiet == null;
  const parts = [];
  if (cross != null) parts.push(t('vscanHalf', { v: cross.toFixed(1) }));
  else if (!vs.running) parts.push(t('vscanNoCross', { s: pts.every(p => p.d < 0.5) ? t('always0') : t('always1') }));
  if (!vs.running && top != null) parts.push(vs.quiet != null ? t('vscanQuiet', { v: top.toFixed(0), w: Math.round(top + 20) }) : t('vscanNoisyTop'));
  E.vsRes.textContent = parts.join(' · ');
}

// ---------------------------------------------------------------- save
function fileStamp(d) {
  const pad = x => String(x).padStart(2, '0');
  return `${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}_${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
}
function download(name, blob) {            // every file the page saves goes through here; false = not saved
  if (/DEMO_/.test(name) && !confirm(t('demoSave', { f: name }))) return false;
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob); a.download = name;
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 2000);
  return true;
}
function saveWaveforms() {
  if (!S.raw.length) return;
  const d = new Date(), stamp = fileStamp(d);
  const head = [
    '# CosmicRay Recorder 4ch console - waveforms (raw ADC counts after the shaper, ANA_OUT)',
    `# saved ${d.toISOString()}  firmware ${S.fw || '?'}  ${isDemo() ? 'DEMO (simulated, NOT a measurement)' : ''}`,
    '# WF4,<n>,<ms>,<npre>,<ntot>,<period ns>,<mask bit0=CH1>,<trig 0-3 ADC CH1-4, 10-13 comparator CH1-4, 99 free, 1000+set = AND of sources (bit 0-3 ADC, bit 4-7 comparator)>,<comparator-fired mask>,<values: shown channels in order, ntot each>',
    ...S.cfg.map((c, i) => `# CH${i + 1} VTH ${c.vth} mV  OFS ${c.ofs} mV  THR ${c.thr} counts`),
    S.cal ? '# CAL4 (mV at raw 0,256,...,4095): ' + S.cal.join(',') : '# CAL4 unknown',
    ...memoLines(),
  ];
  const blob = new Blob([head.join('\n') + '\n' + S.raw.join('\n') + '\n'], { type: 'text/plain' });
  download(`CosmicRay4ch_${isDemo() ? 'DEMO_' : ''}${stamp}.wf4.txt`, blob);
  notice(t('savedWf', { n: S.raw.length }), false);
}

// ---------------------------------------------------------------- small helpers
const esc = s => String(s).replace(/[&<>"]/g, ch => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[ch]));
const popcount = m => (m & 1) + (m >> 1 & 1) + (m >> 2 & 1) + (m >> 3 & 1);
const maskTxt = m => m ? [0, 1, 2, 3].filter(c => m & (1 << c)).map(c => c + 1).join('') : '-';
function fmtRate(r) { return !isFinite(r) ? '--' : r >= 100 ? r.toFixed(1) : r >= 1 ? r.toFixed(2) : r.toFixed(3); }
function fmtDur(s) {
  if (!isFinite(s) || s < 0) return '--';
  s = Math.floor(s); const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, x = s % 60, p = v => String(v).padStart(2, '0');
  return h ? `${h}:${p(m)}:${p(x)}` : `${m}:${p(x)}`;
}
function fmtBytes(n) { return n < 1024 ? n + ' B' : n < 1048576 ? (n / 1024).toFixed(1) + ' KB' : (n / 1048576).toFixed(2) + ' MB'; }
const CRC_T = (() => { const tb = new Uint32Array(256); for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; tb[n] = c >>> 0; } return tb; })();
function crc32(b) { let c = 0xFFFFFFFF; for (let i = 0; i < b.length; i++) c = CRC_T[(c ^ b[i]) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; }
function canvasCtx(cvs) {
  const dpr = window.devicePixelRatio || 1, W = cvs.clientWidth, H = cvs.clientHeight;
  if (!W || !H) return { W: 0 };                     // hidden tab: drawn again when shown
  if (cvs.width !== Math.round(W * dpr) || cvs.height !== Math.round(H * dpr)) { cvs.width = Math.round(W * dpr); cvs.height = Math.round(H * dpr); }
  const g = cvs.getContext('2d');
  g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, W, H);
  g.font = '11px "IBM Plex Mono", Consolas, monospace'; g.lineWidth = 1;
  return { g, W, H };
}

// ---------------------------------------------------------------- measuring firmware: received lines
// event line (FMT:4): count time_us adc dead_us T H P d1 d2 d3 a1 a2 a3 Mask H1..H4 F1..F4 Dt1..Dt4 (26 numbers)
const EV_RE = /^\d+ -?\d+ /;
const isEventLine = s => EV_RE.test(s);
const EV_HEADER = '### Event Time[us] ADC Deadtime[us] Temp[C] Hum[%] Press[hPa] Dig1 Dig2 Dig3 Ana1 Ana2 Ana3 Mask H1 H2 H3 H4 F1 F2 F3 F4 Dt1[us] Dt2[us] Dt3[us] Dt4[us]';
const SW_KEYS = ['SD', 'OLED', 'LED', 'BUZZER', 'VIB', 'FIT', 'AUTOVTH', 'AUTOTHR'];

function onMeasLine(line) {
  let m;
  if (isEventLine(line)) {
    const p = line.split(/\s+/).map(Number);
    // a cut / glued line (USB stream stalled): kept in the log as it came, counted as broken, not counted as an event
    if (p.length !== 26 || !p.every(isFinite)) { log(line, 'wn'); rxBroken(line); return true; }
    log(line); onEventLine(line, p); return true;
  }
  if (line.startsWith('RUN4,')) { log(line); if (line.split(',').length < 12) rxBroken(line); else onRun(line); return true; }
  if (line.startsWith('MEAS4,')) {
    log(line); const p = line.split(',');
    S.meas = { src: p[1], coin: +p[2], mask: +p[3], req: p[4] || p[1] };      // build n: p[4] = requested source (p[1] = effective)
    markMeasFw(); renderSet('meas'); measSoon(); renderState(); checkSettings(); return true;
  }
  if (line.startsWith('DEV4,')) {
    log(line); const p = line.split(',');
    S.dev = { oled: p[1] === '1', bme: p[2] === '1', sdOn: p[3] === '1', sdLog: p[4] === '1', file: p[5] || '-' };
    renderSet(); return true;
  }
  if (line.startsWith('TEST4,')) { log(line); const p = line.split(','); S.test = { left: +p[1], ms: +p[2], at: Date.now() }; renderSet(); return true; }
  // RAW4,<n>,<boot>,<reset>,<seg>,<t us>,<period>,<mask>,<rd1..4>,<g0>,12,11,<96 counts> = 111 fields; RAW4N 107; RAW4X,<n>,Q|H
  if (line.startsWith('RAW4,')) {
    keepLine(line);
    const p = line.split(',');
    if (p.length !== 111 || !p.slice(3).every(x => x !== '' && isFinite(x))) { rxBroken(line); S.rw4.bad++; return true; }
    S.rw4.bytes += line.length + 1; S.rw4.n++;
    const R = S.run, e = R.lastEv;       // joined to the event line just before: same number AND same board time (RAW4 field 5 = time_us)
    if (e && e.n === +p[1] && e.t === +p[5] && !e.raw) { e.raw = true; R.rawN++; if (R.rawFirst == null) R.rawFirst = e.n; R.rawLast = e.n; }
    renderRaw(); return true;
  }
  if (line.startsWith('RAW4N,')) { keepLine(line); if (line.split(',').length !== 107) { rxBroken(line); S.rw4.bad++; } else S.rw4.nz++; return true; }
  if (line.startsWith('RAW4X,')) {
    keepLine(line);
    const p = line.split(',');
    if (p.length !== 3 || !/^[QH]$/.test(p[2])) { rxBroken(line); S.rw4.bad++; return true; }
    S.rw4.x++; const e = S.run.lastEv; if (e && e.n === +p[1] && !e.rawx) { e.rawx = true; S.run.rawX++; }
    return true;
  }
  if (line.startsWith('RAW4_META,')) { keepLine(line); if (line.split(',').length !== 28) { rxBroken(line); S.rw4.bad++; } return true; }
  if (line.startsWith('RAWCFG4,')) { log(line); const p = line.split(','); S.rw4.cfg = { mode: p[1], n: +p[2], noise: +p[3] }; renderRaw(); return true; }
  if (line.startsWith('RAWSTAT4,')) { log(line); const p = line.split(',').slice(1).map(Number); S.rw4.stat = { seen: p[0], q: p[1], sent: p[2], dq: p[3], dh: p[4], nz: p[5], nd: p[6], inq: p[7] }; renderRaw(); return true; }
  if (line.startsWith('FIT4,')) { log(line); onFitLine(line); return true; }
  if ((m = line.match(/^(SD|OLED|LED|BUZZER|VIB|FIT|AUTOVTH|AUTOTHR):(ON|OFF)$/))) { log(line); S.sw[m[1]] = m[2] === 'ON'; renderSet(); return true; }
  if ((m = line.match(/^LEDCFG:(\d+),(\d+),(FLAT|HEIGHT),(\d)$/))) { log(line); S.ledcfg = { level: +m[1], ms: +m[2], mode: m[3], min: +m[4] }; renderSet('led'); renderStatus(); return true; }
  if ((m = line.match(/^BEEP:(\d+),(\d+),(\d+)$/))) { log(line); S.beep = { min: +m[1], max: +m[2], ms: +m[3] }; renderSet('beep'); return true; }
  if ((m = line.match(/^VIBMS:(\d+),(\d+)$/))) { log(line); S.vibms = { min: +m[1], max: +m[2] }; renderSet('vib'); return true; }
  if ((m = line.match(/^TIME:(\d+)(?:\s+SRC:(\w+))?/))) { log(line); S.time = { s: +m[1], src: m[2] || '', at: Date.now() }; renderSet(); return true; }
  if (line === 'RESET:OK') { log(line); S.save.resetAt = S.save.lines.length + S.save.dropped; S.run = newRun(); S.run.oldClock = S.lastBoardT || 0; renderMeas(); return true; }
  if (line.startsWith('SDFILE:')) { log(line); const f = line.slice(7).match(/^(\S+) (\d+)$/); if (f) S.sd.tmp.push({ name: f[1], size: +f[2] }); return true; }
  if ((m = line.match(/^SDLIST:END (\d+)(?: current=(\S+))?/))) {
    log(line); S.sd.files = S.sd.tmp; S.sd.tmp = []; S.sd.current = m[2] && m[2] !== '-' ? m[2] : null;
    S.sd.msg = t('sdFiles', { n: S.sd.files.length }); renderSd(); return true;
  }
  if (line.startsWith('SDDATA:')) { log(line); onSdData(line); return true; }
  if (line.startsWith('SDERR:')) { log(line, 'wn'); onSdErr(line.slice(6)); return true; }
  return false;
}
// first MEAS4 / RUN4 / event: this is the measuring firmware (fourch_console never sends them)
function markMeasFw() {
  if (S.fwKind === 'meas' || !S.mode) return;
  S.fwKind = 'meas';
  send('SET_TIME:' + Date.now());
  renderStatus(); renderSet(); measSoon();
}

// ---------------------------------------------------------------- run statistics
// The page counts from the first RUN4 / event it sees (or RESET:OK): its own N over its own live time. Board time
// going back without RESET:OK = a restart: the page clock goes on (offsets), statistics are kept.
const HB = 4;                              // histogram: base bins of 4 counts over 0..4095 (the view rebins)
const NB = 4096 / HB;
const LC_W = [10, 60, 600];                // light curve point widths, s
const LC_MAX = 240;                        // points kept per width
const newHist = () => [0, 1, 2, 3].map(() => [0, 1, 2, 3].map(() => new Uint32Array(NB)));
// ---- position map (four-sided readout). R.fm keeps [CH1..CH4, flag bits, TEST] per event in a ring; the grid is rebuilt when a control changes
// (or a time window is on) and only extended by the new events otherwise.
const FM_CAP = 300000, FM_R = 1.15;
const newFlood = () => ({ h: new Int16Array(FM_CAP * 4), f: new Uint8Array(FM_CAP), t: new Float64Array(FM_CAP), n: 0, grid: null, key: '', done: 0, used: 0, bad: 0, low: 0 });
const FM_CORNERS = { c1234: [1, 2, 3, 4], c2134: [2, 1, 3, 4] };   // heads under the block: the CH at top left, top right, bottom left, bottom right (seen from above)
function floodXY(a, b, c, d, mode, lim, lay) {  // heights of CH1..CH4 -> [x, y], or null below the limit ('side': same definition as firmware/fourch flood.py)
  const s13 = a + c, s24 = b + d, s = s13 + s24;
  if (lay === 'c1234' || lay === 'c2134') return s > lim && s > 0 ? [(lay === 'c1234' ? s24 - s13 : a + d - b - c) / s, (a + b - c - d) / s] : null;
  if (mode === 'pair') return s13 > lim && s24 > lim ? [(a - c) / s13, (b - d) / s24] : null;
  return s > lim && s > 0 ? [(a - c) / s, (b - d) / s] : null;
}
function floodBin(v, nb) { const i = Math.floor((v + FM_R) / (2 * FM_R) * nb); return i >= 0 && i < nb ? i : -1; }
function newRun() {
  return {
    t0: null, d0: null, tNow: null, dNow: null, off: 0, dOff: 0, lastAbs: null, lastDAbs: 0, lastRun: null,
    zero: 0, measuring: null, boardN: null, lost: 0, ovf: 0, env: null, hv: null, oldClock: 0,
    nEv: [0, 0],                           // [not TEST, TEST]
    ch: [0, 1, 2, 3].map(() => ({ n: [0, 0], sh: [0, 0] })),
    mult: [0, 1, 2, 3, 4].map(() => [0, 0]),
    pair: Array.from({ length: 16 }, () => [0, 0]),
    hist: newHist(),                       // [ch][test * 2 + (>= 2ch)][bin of HB counts]
    histFit: newHist(),                    // the same from the FIT4 lines (template fit, firmware build h)
    fitN: 0, nHist: 0, lastEv: null,                 // FIT4 lines used; the last event line (FIT4 follows it)
    fitFirst: null, fitLast: null, rawN: 0, rawX: 0, rawFirst: null, rawLast: null,   // FIT4 / RAW4 coverage (event numbers)
    hLive0: 0,                             // live time (s) when the histograms were last cleared on their own
    lc: LC_W.map(w => ({ w: w * 1e6, bins: [] })),
    fm: newFlood(),                        // position map: the four heights of every event
    recent: [],
    // receiving side: the board numbers its events 1, 2, 3 ... per RESET. A missing number = an event line the PC did not get
    // (the board counted it); a broken line = cut / glued by a stalled stream.  Rates and reference scaling need the live
    // time of exactly the lines counted, so a gap, a restart or a settings change makes the interval "counts only".
    rx: { lastN: null, lastLine: null, lastT: null, missing: 0, gaps: 0, bad: 0, dup: 0, back: 0 },
    brk: [], hBrk: [],                     // reasons {kind, txt}: since the run began / since the histograms were last cleared
    set0: null, hSet0: null,               // settings at the start of the run / histogram interval (checkSettings)
    gapsAbs: [], lastEvAbs: null,          // page-clock spans lost on the receiving side (the rate history leaves them out)
  };
}
// a line that should have had a fixed form but did not (event, RUN4, FIT4, RAW4*): kept in the log as it came, counted here
function rxBroken(line) {
  const R = S.run; if (R) R.rx.bad++;
  S.save.rxBad = (S.save.rxBad || 0) + 1;
  measSoon();
}
function noteBreak(R, kind, txt, mark) {
  const b = { kind, txt };
  R.brk.push(b); R.hBrk.push(b);
  if (mark) keepLine(mark);              // the saved log says where the interval was cut (### GAP / ### BOUNDARY / ### SEGMENT)
}
// settings that change what is counted or its heights: effective trigger, COIN, mask, dead time, VTH / OFS / THR per channel.
// Known only when all four CFG4 lines and MEAS4 have arrived; a change after events were counted cuts the interval.
function setNow() {
  const M = S.meas || {};
  if (S.cfgGot !== 15 || M.src == null) return null;
  return { src: M.src, coin: M.coin, mask: M.mask, dead: S.dead, ch: S.cfg.map(c => [+c.vth, +c.ofs, +c.thr]) };
}
function setDiff(a, b) {
  const d = [];
  for (const k of ['src', 'coin', 'mask', 'dead']) if (a[k] != null && b[k] != null && a[k] !== b[k]) d.push(`${k} ${a[k]}→${b[k]}`);
  ['VTH', 'OFS', 'THR'].forEach((nm, j) => { for (let c = 0; c < 4; c++) if (a.ch[c][j] !== b.ch[c][j]) d.push(`CH${c + 1} ${nm} ${a.ch[c][j]}→${b.ch[c][j]}`); });
  return d;
}
function checkSettings() {
  const R = S.run, now = setNow(); if (!R || !now) return;
  const runHas = R.nEv[0] + R.nEv[1] > 0, histHas = R.nHist > 0;
  const dr = R.set0 && runHas ? setDiff(R.set0, now) : [], dh = R.hSet0 && histHas ? setDiff(R.hSet0, now) : [];
  if (dr.length || dh.length) {
    const w = (dr.length ? dr : dh).join(', '), b = { kind: 'set', txt: t('brkSet', { w }) };
    if (dr.length) R.brk.push(b);
    if (dh.length) R.hBrk.push(b);
    keepLine(`### SEGMENT (console) settings changed after event ${R.rx.lastN ?? '?'}: ${w} (do not join counts or rates across this line)`);
  }
  if (!runHas || dr.length || !R.set0) R.set0 = now;
  if (!histHas || dh.length || !R.hSet0) R.hSet0 = now;
  measSoon();
}
const brkText = list => list.length ? list[0].txt + (list.length > 1 ? t('noRateMore', { n: list.length - 1 }) : '') : '';
function runAbs(R, tUs, dUs) {             // board us since boot / RESET -> page clock (us)
  let a = tUs + R.off;
  if (R.lastAbs != null && a < R.lastAbs - 2e6) { R.off = R.lastAbs; R.dOff = R.lastDAbs; a = tUs + R.off; notice(t('reboot'), true, 'reboot'); }
  const da = dUs + R.dOff;
  if (R.t0 == null) { R.t0 = a; R.d0 = da; R.lastRun = { a, da }; }
  if (R.lastAbs == null || a >= R.lastAbs) { R.lastAbs = a; R.lastDAbs = da; R.tNow = a; R.dNow = da; }
  return a;
}
function lcBin(L, i) {
  const b = L.bins, last = b[b.length - 1];
  if (!last || i > last.i) {
    for (let k = last ? Math.max(last.i + 1, i - LC_MAX) : i; k <= i; k++) b.push({ i: k, n: [[0, 0, 0, 0, 0, 0], [0, 0, 0, 0, 0, 0]], dead: 0 });
    if (b.length > LC_MAX) b.splice(0, b.length - LC_MAX);
    return b[b.length - 1];
  }
  for (let j = b.length - 1; j >= 0 && b[j].i >= i; j--) if (b[j].i === i) return b[j];
  return null;
}
function lcDead(R, a0, a1, dd) {           // spread dead time dd (us) evenly over [a0, a1]
  if (!(dd > 0)) return;
  for (const L of R.lc) {
    if (a1 <= a0) { const b = lcBin(L, Math.floor(a1 / L.w)); if (b) b.dead += dd; continue; }
    for (let i = Math.floor(a0 / L.w); i <= Math.floor(a1 / L.w); i++) {
      const ov = Math.min(a1, (i + 1) * L.w) - Math.max(a0, i * L.w);
      if (ov <= 0) continue;
      const b = lcBin(L, i); if (b) b.dead += dd * ov / (a1 - a0);
    }
  }
}
function onEventLine(line, p) {
  markMeasFw();
  if (!S.save.hasHeader) joinedHeader();
  const R = S.run;
  if (isOldClock(R, p[1])) { keepLine(line); return; }
  // receiving side: event numbers go up by one inside a run (RESET:OK starts a new run)
  const rx = R.rx, n = p[0], L = S.save;
  if (rx.lastN != null && line === rx.lastLine) { rx.dup++; L.rxDup = (L.rxDup || 0) + 1; keepLine(line); measSoon(); return; }   // the same line twice: kept, counted once
  let gapFrom = null;
  if (rx.lastN != null && n > rx.lastN + 1) {
    const m = n - rx.lastN - 1;
    rx.missing += m; rx.gaps++; L.rxMissing = (L.rxMissing || 0) + m; L.rxGaps = (L.rxGaps || 0) + 1; gapFrom = R.lastEvAbs;
    noteBreak(R, 'gap', t('brkGap', { a: rx.lastN, b: n, m }),
      `### GAP (console) event ${rx.lastN} -> ${n}: ${m} event lines missing on the PC side (the board counted them; board time ${(rx.lastT / 1e6).toFixed(3)} -> ${(p[1] / 1e6).toFixed(3)} s)`);
  } else if (rx.lastN != null && n <= rx.lastN) {
    rx.back++; L.rxBack = (L.rxBack || 0) + 1;
    noteBreak(R, 'back', t('brkBack', { a: rx.lastN, b: n }), `### BOUNDARY (console) event number went back ${rx.lastN} -> ${n} without RESET:OK (restart?)`);
  }
  keepLine(line);
  const mask = p[13] & 15, h = p.slice(14, 18), f = p.slice(18, 22);
  const test = f.some(x => x & 8) ? 1 : 0, nch = popcount(mask), multi = nch >= 2 ? 1 : 0;
  const a = runAbs(R, p[1], p[3]);
  if (gapFrom != null) R.gapsAbs.push([gapFrom, a]);
  rx.lastN = n; rx.lastLine = line; rx.lastT = p[1]; R.lastEvAbs = a;
  if (!R.set0 || !R.hSet0) checkSettings();      // the settings this interval starts with
  R.boardN = p[0]; R.nHist++;
  R.nEv[test]++; R.mult[nch][test]++;
  for (let c = 0; c < 4; c++) {
    if (!(mask & (1 << c))) continue;
    R.ch[c].n[test]++; R.ch[c].sh[test] += h[c];
    R.hist[c][test * 2 + multi][clamp(Math.floor(h[c] / HB), 0, NB - 1)]++;
    for (let d = c + 1; d < 4; d++) if (mask & (1 << d)) R.pair[c * 4 + d][test]++;
  }
  for (const L of R.lc) {
    const b = lcBin(L, Math.floor(a / L.w)); if (!b) continue;
    const n = b.n[test];
    for (let c = 0; c < 4; c++) if (mask & (1 << c)) n[c]++;
    n[4]++; if (multi) n[5]++;
  }
  { const M = R.fm, k = M.n % FM_CAP; for (let c = 0; c < 4; c++) M.h[k * 4 + c] = h[c]; M.f[k] = (f.some(x => x & 3) ? 1 : 0) | test << 1; M.t[k] = a; M.n++; }
  R.lastEv = { n: p[0], t: p[1], mask, cl: test * 2 + multi, fit: false, raw: false, rawx: false };
  R.recent.unshift({ n: p[0], t: p[1], mask, h, f });
  if (R.recent.length > 20) R.recent.length = 20;
  if (!(test && $('mNoTest').checked)) pcBeep(p[2]);
  measSoon();
}
// FIT4,<count>,<A1..A4>,<tp1..tp4>: template-fit heights of the event line just before (firmware build h, SET_FIT:ON)
function onFitLine(line) {
  keepLine(line);
  const p = line.split(',').slice(1).map(Number), R = S.run, e = R.lastEv;
  if (p.length !== 9 || !p.every(isFinite)) { rxBroken(line); return; }
  if (!e || e.n !== p[0] || e.fit) return;          // not the event just before, or a second FIT4 for it: not counted
  e.fit = true;
  for (let c = 0; c < 4; c++) if (e.mask & (1 << c)) R.histFit[c][e.cl][clamp(Math.floor(p[1 + c] / HB), 0, NB - 1)]++;
  R.fitN++; if (R.fitFirst == null) R.fitFirst = e.n; R.fitLast = e.n;
  measSoon();
}
// After RESET:OK, lines the board had queued before it still carry the old clock (board time, not the PC's clock,
// so a burst of lines read at once is judged right). They are left out until a time well below the old one shows
// that the new clock has started. A reset within 3 s of the old clock's start cannot be told apart and is taken as new.
function isOldClock(R, tUs) {
  const prev = S.lastBoardT || 0;
  if (tUs > prev || !R.oldClock) S.lastBoardT = tUs;
  if (!R.oldClock) return false;
  if (R.oldClock > 3e6 && tUs >= R.oldClock - 2e6) return true;
  R.oldClock = 0; S.lastBoardT = tUs;
  return false;
}
// RUN4,<count>,<time_us>,<dead_us>,<measuring>,<lost>,<DMA overflows>,<T>,<H>,<P>,<HV>,<period ns>
function onRun(line) {
  const p = line.split(',');
  if (p.length < 12) return;
  markMeasFw();
  const R = S.run, prev = R.lastRun;
  if (isOldClock(R, +p[2])) return;
  const a = runAbs(R, +p[2], +p[3]), da = +p[3] + R.dOff;
  if (prev && a >= prev.a) lcDead(R, prev.a, a, da - prev.da);
  R.lastRun = { a, da };
  for (const L of R.lc) lcBin(L, Math.floor(a / L.w));      // points with no events exist too
  R.measuring = p[4] === '1'; R.zero = R.measuring ? 0 : R.zero + 1;
  R.boardN = +p[1]; R.lost = +p[5]; R.ovf = +p[6];
  R.env = [+p[7], +p[8], +p[9]]; R.hv = +p[10];
  if (isFinite(R.env[0])) { R.tMin = R.tMin == null ? R.env[0] : Math.min(R.tMin, R.env[0]); R.tMax = R.tMax == null ? R.env[0] : Math.max(R.tMax, R.env[0]); }
  if (isFinite(R.hv)) { R.hvMin = R.hvMin == null ? R.hv : Math.min(R.hvMin, R.hv); R.hvMax = R.hvMax == null ? R.hv : Math.max(R.hvMax, R.hv); }
  { const e = S.hc.ev, l = e[e.length - 1]; if (l && +p[2] < l.t) e.length = 0; e.push({ t: +p[2], n: +p[1] }); while (e.length > 2 && +p[2] - e[0].t > (HC.REF + 1) * 1e6) e.shift(); }
  renderPaused(); measSoon();
}
function renderPaused() {
  const R = S.run, el = $('mPaused'); if (!el || !R) return;
  const meas = !!S.mode && S.fwKind === 'meas';
  const scope = meas && S.scope.on, stop = meas && R.zero >= 2;   // one RUN4 can catch the 12 ms HV read
  el.hidden = !(scope || stop);
  $('mPausedTxt').textContent = scope ? t('pausedScope') : t('pausedRun');
  $('mScopeOff').hidden = !scope;
}

// ---------------------------------------------------------------- measuring view: drawing
const classesT = () => $('mNoTest').checked ? [0] : [0, 1];
const sumT = (arr, T) => T.reduce((s, k) => s + arr[k], 0);
function runTimes(R) {
  if (R.t0 == null) return null;
  const el = (R.tNow - R.t0) / 1e6, dead = (R.dNow - R.d0) / 1e6;
  return { el, dead, live: Math.max(0, el - dead) };
}
let measPending = false, measLast = 0;
function measSoon() {                      // at most ~3 redraws per second
  if (measPending) return;
  measPending = true;
  setTimeout(() => requestAnimationFrame(() => { measPending = false; measLast = performance.now(); renderMeas(); }),
             Math.max(0, 300 - (performance.now() - measLast)));
}
function renderMeas() {
  const R = S.run; if (!R) return;
  if (S.tab === 'map') { renderMap(); return; }
  if (S.tab !== 'meas') return;
  const T = classesT(), tm = runTimes(R);
  // a gap / restart / settings change inside the run: the live time does not belong to the lines counted -> counts only
  const runBad = R.brk.length > 0, live = tm && !runBad ? tm.live : 0;
  const N = sumT(R.nEv, T), m2 = [2, 3, 4].reduce((s, k) => s + sumT(R.mult[k], T), 0);
  const err = n => live > 0 ? '± ' + fmtRate(Math.sqrt(n) / live) + ' /s' : '';
  const rx = R.rx;
  $('mN').textContent = R.t0 == null ? '--' : N;
  $('mBoardN').textContent = [R.boardN != null ? t('boardN', { n: R.boardN }) : '', R.lost ? t('lost', { n: R.lost }) : '',
    rx.missing ? t('rxMiss', { m: rx.missing, g: rx.gaps }) : '', rx.bad ? t('rxBad', { n: rx.bad }) : '', rx.dup ? t('rxDup', { n: rx.dup }) : '',
    rx.back ? t('rxBack', { n: rx.back }) : ''].filter(Boolean).join(' · ');
  $('mEl').textContent = tm ? fmtDur(tm.el) : '--';
  $('mLive').textContent = tm ? fmtDur(tm.live) : '--';
  $('mDead').textContent = tm && tm.el > 0 ? t('deadPct', { p: (tm.dead / tm.el * 100).toFixed(1) }) : '';
  $('mRate').textContent = live > 0 ? fmtRate(N / live) + ' /s' : '--'; $('mRateE').textContent = runBad ? t('noRateRun', { r: brkText(R.brk) }) : err(N);
  $('mM2').textContent = R.t0 == null ? '--' : m2; $('mM2R').textContent = live > 0 ? `${fmtRate(m2 / live)} ${err(m2)}` : '';
  const hv = R.hv != null ? R.hv : S.hv;
  $('mHv').textContent = hv != null && isFinite(hv) ? hv.toFixed(1) : '--';
  const env = R.env && R.env.some(x => x) ? R.env : null;
  $('mEnv').textContent = env ? `${env[0].toFixed(1)} °C · ${env[1].toFixed(0)} %` : '--';
  $('mEnvP').textContent = env ? `${env[2].toFixed(1)} hPa` : '';
  const M = S.meas;
  $('mTrig').textContent = M.src || '--';
  $('mTrigW').textContent = M.coin != null ? `COIN ${M.coin} µs · CH ${maskTxt(M.mask)}` : '';
  for (let c = 0; c < 4; c++) {
    const E = mEls[c]; if (!E) continue;
    const n = sumT(R.ch[c].n, T), sh = sumT(R.ch[c].sh, T);
    E.r.innerHTML = live > 0 ? `${fmtRate(n / live)} <small>± ${fmtRate(Math.sqrt(n) / live)} /s</small>` : '--';
    E.n.textContent = R.t0 == null ? '--' : n;
    E.h.textContent = n ? (sh / n).toFixed(0) : '--';
    E.off.hidden = M.mask == null || !!(M.mask & (1 << c));
  }
  drawHists(); drawLc(); renderMult(); renderRecent();
}
const mEls = [];
function buildMeasCards() {
  const root = $('mCh'); root.innerHTML = '';
  for (let c = 0; c < 4; c++) {
    const d = document.createElement('article');
    d.className = 'f4-mc'; d.style.setProperty('--c', CH_COLORS[c]);
    d.innerHTML = `<h3>CH${c + 1}</h3><div class="f4-big num" data-k="r">--</div>
      <dl class="f4-kv"><dt>${t('chCount')}</dt><dd data-k="n">--</dd><dt>${t('chMean')}</dt><dd data-k="h">--</dd></dl>
      <p class="f4-hint warn" data-k="off" hidden>${t('chOff')}</p>`;
    const E = {}; d.querySelectorAll('[data-k]').forEach(x => { E[x.dataset.k] = x; });
    mEls[c] = E; root.appendChild(d);
  }
}
// ---------------------------------------------------------------- pulse-height histograms
// R.hist holds bins of HB = 4 counts; the view adds them up to the chosen bin width. "Clear histograms" sets
// R.hLive0 = the live time at that moment, so rates, the reference scale s and the CSV use the live time the
// histograms actually cover. The reference (S.ref) is kept across clears and RESET.
const histCls = () => { const C = []; for (const te of classesT()) { if ($('hMult').value !== 'm2') C.push(te * 2); C.push(te * 2 + 1); } return C; };
const clsTag = () => ($('mNoTest').checked ? 'noTEST' : 'withTEST') + ',' + ($('hMult').value === 'm2' ? 'm2' : 'all');
function clsText(tag) {
  const [a, b] = String(tag || '').split(',');
  return [a === 'withTEST' ? t('clsTest') : a === 'noTEST' ? t('clsNoTest') : (a || '?'), b === 'm2' ? t('multM2') : b === 'all' ? t('multAll') : (b || '?')].join(' · ');
}
function histBase(R, c, C) {                // sum of the classes C, bins of HB counts
  const a = new Float64Array(NB);
  const src = $('hSrc') && $('hSrc').value === 'fit' ? R.histFit : R.hist;
  for (const cl of C) { const h = src[c][cl]; for (let i = 0; i < NB; i++) a[i] += h[i]; }
  return a;
}
function rebin(a, k) { const o = new Float64Array(Math.ceil(a.length / k)); for (let i = 0; i < a.length; i++) o[(i / k) | 0] += a[i]; return o; }
function histLive(R) { const tm = runTimes(R); return tm ? Math.max(0, tm.live - (R.hLive0 || 0)) : 0; }
function fmtSig(v) { if (!isFinite(v)) return '--'; const a = Math.abs(v); return a === 0 ? '0' : a >= 100 ? v.toFixed(1) : a >= 1 ? v.toFixed(2) : String(+v.toPrecision(3)); }
function fmtWhen(iso) {
  const d = new Date(iso); if (!iso || isNaN(d)) return iso || '?';
  const p = x => String(x).padStart(2, '0');
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}`;
}

const HV = { x0: 0, x1: 4096, peakMode: false, hover: null, drag: null, peak: [null, null, null, null], geo: [], last: [] };
const histCvs = [], histRead = [];
function buildHists() {
  const root = $('hists'); root.innerHTML = '';
  for (let c = 0; c < 4; c++) {
    const cell = document.createElement('div'); cell.className = 'f4-hcell';
    cell.innerHTML = '<div class="f4-hist"><canvas></canvas></div><p class="f4-hread"><span class="hv"></span><span class="pk"></span></p>';
    root.appendChild(cell);
    const cv = cell.querySelector('canvas');
    histCvs[c] = cv; histRead[c] = { hv: cell.querySelector('.hv'), pk: cell.querySelector('.pk') };
    cv.addEventListener('pointerdown', e => {
      if (e.button !== 0) return;
      const p = histPos(c, e); if (!p) return;
      cv.setPointerCapture(e.pointerId);
      HV.drag = { c, x: p.x, a: p.v, b: p.v, peak: e.shiftKey || HV.peakMode, moved: false };
    });
    cv.addEventListener('pointermove', e => {
      const p = histPos(c, e); if (!p) return;
      const d = HV.drag;
      if (d && d.c === c) { d.b = p.v; if (Math.abs(p.x - d.x) > 4) d.moved = true; }
      HV.hover = { c, v: p.v }; drawHist(c);
    });
    cv.addEventListener('pointerup', () => {
      const d = HV.drag; HV.drag = null;
      if (!d || d.c !== c) return;
      const a = Math.min(d.a, d.b), b = Math.max(d.a, d.b);
      if (!d.moved) { if (d.peak) HV.peak[c] = null; drawHist(c); return; }   // a click: in peak mode it removes the peak
      if (d.peak) { HV.peak[c] = { a, b }; drawHist(c); } else setZoom(a, b);
    });
    cv.addEventListener('pointercancel', () => { HV.drag = null; drawHist(c); });
    cv.addEventListener('pointerleave', () => { if (HV.drag && HV.drag.c === c) return; HV.hover = null; drawHist(c); });
    cv.addEventListener('dblclick', () => setZoom(0, 4096));
  }
}
function histPos(c, e) {                    // pointer -> {x px, v counts}
  const G = HV.geo[c]; if (!G) return null;
  const x = e.clientX - histCvs[c].getBoundingClientRect().left;
  return { x, v: clamp(G.x0 + (x - G.pl) / (G.W - G.pl - G.pr) * (G.x1 - G.x0), 0, 4096) };
}
function setZoom(a, b) {
  if (!(isFinite(a) && isFinite(b))) { a = 0; b = 4096; }
  if (b < a) [a, b] = [b, a];
  a = clamp(Math.floor(a / HB) * HB, 0, 4096 - 16); b = clamp(Math.ceil(b / HB) * HB, 0, 4096);
  if (b - a < 16) { b = Math.min(4096, a + 16); a = b - 16; }
  HV.x0 = a; HV.x1 = b;
  $('hX0').value = a; $('hX1').value = b;
  drawHists();
}
// one channel's data at the chosen bin width: n = counts now, r = reference counts (unscaled), s = live-time ratio
// why the histogram interval has no usable live time: receiving gaps / restarts / settings changes since the last clear, and for the
// fit view a fit switched ON / OFF inside it. Empty = rates, reference scaling and subtraction are allowed.
function histInvalid(R) {
  if (!R) return [];
  const why = [...R.hBrk];
  if ($('hSrc').value === 'fit' && fitPartial(R)) why.push({ kind: 'fit', txt: t('brkFit', { m: R.fitN, n: R.nHist }) });
  return why;
}
function histSeries(c) {
  const R = S.run, bw = +$('hBin').value, k = bw / HB;
  const base = histBase(R, c, histCls());
  let N = 0, sum = 0;
  for (let i = 0; i < NB; i++) if (base[i]) { N += base[i]; sum += base[i] * ((i + 0.5) * HB - 0.5); }   // heights are integers: bin [lo, hi) averages lo + (bw - 1) / 2
  // FIT heights exist only for the events that came with a FIT4 line (SET_FIT:ON at that time), and event lines can be missing on the
  // receiving side: when the interval is not valid (histInvalid) its live time does not belong to these counts, so there is no rate,
  // no reference overlay / subtraction (both scale by the live time) and no rate in the peak result: counts only
  const partial = histInvalid(R).length > 0, live = partial ? 0 : histLive(R);
  const mode = S.ref && !partial ? $('hRefMode').value : 'none';
  const r = mode !== 'none' ? rebin(S.ref.hist[c], k) : null;
  const s = r && S.ref.live > 0 ? live / S.ref.live : 0;
  return { bw, n: rebin(base, k), r, s, live, mode, N, mean: N ? sum / N : NaN, partial };
}
// what is drawn: y per bin (counts or /s), e = error bar (subtract mode), ry = scaled reference (overlay mode)
function histDisp(H, rate) {
  const div = rate ? H.live : 1;
  if (!(div > 0)) return null;
  const nb = H.n.length, y = new Float64Array(nb), sub = H.mode === 'sub';
  const e = sub ? new Float64Array(nb) : null, ry = H.mode === 'over' ? new Float64Array(nb) : null;
  for (let j = 0; j < nb; j++) {
    const rs = H.r ? H.s * H.r[j] : 0;
    if (sub) { y[j] = (H.n[j] - rs) / div; e[j] = Math.sqrt(H.n[j] + H.s * rs) / div; }
    else y[j] = H.n[j] / div;
    if (ry) ry[j] = rs / div;
  }
  return { y, e, ry, div };
}
// peak in [P.a, P.b): straight-line background through the first and last bin of the range (counts after the
// reference subtraction in subtract mode); centroid and net of what lies above it, FWHM by linear interpolation
function peakCalc(H, P) {
  const bw = H.bw, nb = H.n.length;
  const ja = clamp(Math.floor(P.a / bw), 0, nb - 1), jb = clamp(Math.ceil(P.b / bw) - 1, 0, nb - 1);
  const out = { ja, jb, a: ja * bw, b: Math.min(4096, (jb + 1) * bw) };
  if (jb - ja < 2) return { ...out, err: 'narrow' };
  const y = j => H.n[j] - (H.mode === 'sub' ? H.s * H.r[j] : 0);
  const yA = y(ja), yB = y(jb), bg = j => yA + (yB - yA) * (j - ja) / (jb - ja), v = j => y(j) - bg(j);
  Object.assign(out, { yA, yB });
  let net = 0, m1 = 0, pk = -Infinity, jp = ja;
  for (let j = ja; j <= jb; j++) { const x = v(j); net += x; m1 += x * (j + 0.5) * bw; if (x > pk) { pk = x; jp = j; } }
  out.net = net;
  if (!(net > 0) || !(pk > 0)) return { ...out, err: 'none' };
  out.cen = m1 / net - 0.5;               // integer heights: a bin's mean is its centre - 0.5
  const half = pk / 2; let xl = null, xr = null;
  for (let j = jp; j > ja; j--) { const v0 = v(j - 1), v1 = v(j); if (v0 < half) { xl = (j - 0.5 + (half - v0) / (v1 - v0)) * bw; break; } }
  for (let j = jp; j < jb; j++) { const v0 = v(j), v1 = v(j + 1); if (v1 < half) { xr = (j + 0.5 + (v0 - half) / (v0 - v1)) * bw; break; } }
  out.fwhm = xl != null && xr != null ? xr - xl : null;
  return out;
}
function peakText(H, P, html) {
  const lab = html ? `<span class="est">${t('est')}</span>` : `[${t('est')}] `;
  const rng = t('peakRange', { a: P.a, b: P.b });
  if (P.err === 'narrow') return lab + t('peakNarrow') + ' · ' + rng;
  if (P.err === 'none') return lab + t('peakNone') + ' · ' + rng;
  const w = P.fwhm != null ? P.fwhm.toFixed(0) : '--', pc = P.fwhm != null ? (P.fwhm / P.cen * 100).toFixed(1) : '--';
  const r = H.live > 0 ? t('peakRate', { x: fmtSig(P.net / H.live) }) : '';
  const n = H.mode === 'sub' ? P.net.toFixed(1) : P.net.toFixed(0);
  let s = t('peakRes', { c: P.cen.toFixed(1), w, p: pc, n, r });
  if (P.fwhm == null) s += ' · ' + t('peakNoFwhm');
  if (H.mode === 'sub') s += t('peakSub');
  return lab + (html ? s.replace(/(-?[\d.]+)/g, '<b>$1</b>') : s) + ' · ' + rng;
}
function H_partialOf(c) { return histInvalid(S.run).length > 0; }
function drawHists() {
  const fit = $('hSrc').value === 'fit';
  const R_ = S.run, part = fit && fitPartial(R_);
  if (part && !drawHists.partWarned) notice(t('hFitPartial', { m: R_.fitN, n: R_.nHist }), true);
  drawHists.partWarned = !!part;
  if (fit && S.run && !S.run.fitN && !drawHists.warned) notice(t('hSrcNoFit'), true);
  drawHists.warned = fit && !(S.run && S.run.fitN);
  for (let c = 0; c < 4; c++) drawHist(c); renderRefInfo();
}
function drawHist(c) {
  const cvs = histCvs[c]; if (!cvs || !S.run) return;
  const { g, W, H: Hh } = canvasCtx(cvs); if (!W) return;
  const H = histSeries(c), rate = $('hY').value === 'r' && !H_partialOf(c), sub = H.mode === 'sub', logY = $('hLog').checked && !sub;
  const D = histDisp(H, rate), bw = H.bw, x0 = HV.x0, x1 = HV.x1;
  const pl = 52, pr = 10, pt = 20, pb = 22, ph = Hh - pt - pb;
  const X = v => pl + (v - x0) / (x1 - x0) * (W - pl - pr);
  HV.geo[c] = { pl, pr, W, x0, x1 };
  const P = HV.peak[c] ? peakCalc(H, HV.peak[c]) : null;
  HV.last[c] = { H, D, P, rate };
  // title
  g.textBaseline = 'top'; g.textAlign = 'left'; g.fillStyle = CH_COLORS[c]; g.font = '700 12px "Noto Sans JP", sans-serif'; g.fillText(`CH${c + 1}`, pl + 4, 3);
  g.font = '11px "IBM Plex Mono", Consolas, monospace'; g.fillStyle = '#6E6776';
  g.fillText(t(rate ? 'yUnitR' : 'yUnitN', { b: bw }), pl + 40, 4);
  g.textAlign = 'right';
  g.fillText(`N ${H.N}` + (H.N ? ` · ${t('chMean')} ${H.mean.toFixed(0)}` : '') + (rate || H.mode !== 'none' ? ` · ${t('histHlive', { s: H.live.toFixed(1) })}` : ''), W - pr, 4);
  if (!D) { g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(t('noLive'), W / 2, Hh / 2); renderHread(c); return; }
  // y range from the visible bins
  const j0 = Math.max(0, Math.floor(x0 / bw)), j1 = Math.min(D.y.length - 1, Math.ceil(x1 / bw) - 1);
  let lo = 0, hi = 0, minPos = Infinity;
  for (let j = j0; j <= j1; j++) {
    const v = D.y[j], ee = D.e ? D.e[j] : 0;
    if (v + ee > hi) hi = v + ee; if (v - ee < lo) lo = v - ee;
    if (v > 0 && v < minPos) minPos = v;
    if (D.ry) { if (D.ry[j] > hi) hi = D.ry[j]; if (D.ry[j] > 0 && D.ry[j] < minPos) minPos = D.ry[j]; }
  }
  const unit = 1 / D.div;                  // one count
  if (!(hi > 0)) hi = unit;
  let Y, ticks = [], tickTxt;
  if (logY) {
    const Lb = Math.log10(Math.min(minPos, unit) * 0.5), Lt = Math.log10(hi) + 0.15;
    Y = v => v > 0 ? pt + (1 - (Math.log10(v) - Lb) / (Lt - Lb)) * ph : pt + ph;
    for (let k = Math.ceil(Lb); k <= Math.floor(Lt); k++) ticks.push(Math.pow(10, k));
    tickTxt = v => v >= 1 ? String(Math.round(v)) : String(+v.toPrecision(1));
  } else {
    const top = hi + (hi - lo) * 0.08, bot = lo < 0 ? lo - (hi - lo) * 0.08 : 0;
    Y = v => pt + (1 - (v - bot) / (top - bot)) * ph;
    let st = niceStep((top - bot) / 4); if (!rate && !sub) st = Math.max(1, st);
    for (let v = Math.ceil(bot / st) * st; v <= top; v += st) ticks.push(Math.abs(v) < st * 1e-6 ? 0 : v);
    const dig = st >= 1 ? 0 : Math.min(8, Math.ceil(-Math.log10(st) - 1e-9));
    tickTxt = v => v.toFixed(dig);
  }
  const Y0 = logY ? pt + ph : Y(0);
  g.strokeStyle = 'rgba(42,39,48,.08)'; g.fillStyle = '#6E6776'; g.lineWidth = 1;
  g.textAlign = 'right'; g.textBaseline = 'middle';
  for (const v of ticks) { const y = Math.round(Y(v)) + .5; g.beginPath(); g.moveTo(pl, y); g.lineTo(W - pr, y); g.stroke(); g.fillText(tickTxt(v), pl - 5, y); }
  g.textAlign = 'center'; g.textBaseline = 'top';
  const xs = Math.max(HB, niceStep((x1 - x0) / 5));
  for (let v = Math.ceil(x0 / xs) * xs; v <= x1; v += xs) { const x = Math.round(X(v)) + .5; g.beginPath(); g.moveTo(x, pt); g.lineTo(x, Hh - pb); g.stroke(); g.fillText(String(v), x, Hh - pb + 5); }
  g.save(); g.beginPath(); g.rect(pl, pt - 1, W - pl - pr, ph + 2); g.clip();
  // peak range, drag band, hovered bin
  if (P) { g.fillStyle = CH_COLORS[c]; g.globalAlpha = 0.08; g.fillRect(X(P.a), pt, X(P.b) - X(P.a), ph); g.globalAlpha = 1; }
  const d = HV.drag;
  if (d && d.c === c && d.moved) {
    const a = Math.min(d.a, d.b), b = Math.max(d.a, d.b);
    g.fillStyle = d.peak ? CH_COLORS[c] : 'rgba(42,39,48,1)'; g.globalAlpha = d.peak ? 0.18 : 0.10;
    g.fillRect(X(a), pt, X(b) - X(a), ph); g.globalAlpha = 1;
  }
  if (HV.hover && HV.hover.c === c) { const j = Math.min(D.y.length - 1, Math.floor(HV.hover.v / bw)); g.fillStyle = 'rgba(42,39,48,.07)'; g.fillRect(X(j * bw), pt, X((j + 1) * bw) - X(j * bw), ph); }
  // the histogram
  g.beginPath(); g.moveTo(X(j0 * bw), Y0);
  for (let j = j0; j <= j1; j++) { const y = Y(D.y[j]); g.lineTo(X(j * bw), y); g.lineTo(X(Math.min(4096, (j + 1) * bw)), y); }
  g.lineTo(X(Math.min(4096, (j1 + 1) * bw)), Y0); g.closePath();
  g.globalAlpha = 0.22; g.fillStyle = CH_COLORS[c]; g.fill(); g.globalAlpha = 1;
  g.strokeStyle = CH_COLORS[c]; g.lineWidth = 1.3; g.stroke();
  if (sub) {
    g.strokeStyle = 'rgba(42,39,48,.55)'; g.lineWidth = 1; g.beginPath(); g.moveTo(pl, Math.round(Y0) + .5); g.lineTo(W - pr, Math.round(Y0) + .5); g.stroke();
    g.strokeStyle = CH_COLORS[c]; g.globalAlpha = 0.7; g.beginPath();
    for (let j = j0; j <= j1; j++) { const x = X((j + 0.5) * bw); g.moveTo(x, Y(D.y[j] - D.e[j])); g.lineTo(x, Y(D.y[j] + D.e[j])); }
    g.stroke(); g.globalAlpha = 1;
  }
  if (D.ry) {
    g.strokeStyle = '#8C8794'; g.lineWidth = 1.2; g.beginPath();
    for (let j = j0; j <= j1; j++) { const y = Y(D.ry[j]); j === j0 ? g.moveTo(X(j * bw), y) : g.lineTo(X(j * bw), y); g.lineTo(X(Math.min(4096, (j + 1) * bw)), y); }
    g.stroke();
  }
  if (P && P.yA != null) {                  // background line and centroid
    const xa = (P.ja + 0.5) * bw, xb = (P.jb + 0.5) * bw;
    g.strokeStyle = '#2A2730'; g.lineWidth = 1; g.setLineDash([4, 3]); g.beginPath();
    g.moveTo(X(xa), Y(P.yA / D.div)); g.lineTo(X(xb), Y(P.yB / D.div)); g.stroke(); g.setLineDash([]);
    if (P.cen != null) { g.strokeStyle = CH_COLORS[c]; g.lineWidth = 1.5; g.beginPath(); g.moveTo(X(P.cen) + .5, pt); g.lineTo(X(P.cen) + .5, Hh - pb); g.stroke(); }
  }
  g.restore();
  renderHread(c);
}
function renderHread(c) {
  const E = histRead[c], L = HV.last[c]; if (!E || !L) return;
  let hv = '';
  if (HV.hover && HV.hover.c === c && L.D) {
    const bw = L.H.bw, j = Math.min(L.D.y.length - 1, Math.floor(HV.hover.v / bw)), a = j * bw, b = Math.min(4096, a + bw);
    const u = L.rate ? ' ' + t('unitR') : ' ' + t('unitN');
    let val = L.rate || L.H.mode === 'sub' ? fmtSig(L.D.y[j]) : String(L.D.y[j]);
    if (L.D.e) val += ' ± ' + fmtSig(L.D.e[j]);
    hv = `CH${c + 1} · ${a}–${b} counts · ${val}${u}` + (L.D.ry ? ` · ${t('refShort')} ${fmtSig(L.D.ry[j])}${u}` : '');
  }
  E.hv.textContent = hv;
  E.pk.innerHTML = L.P ? peakText(L.H, L.P, true) : '';
}
function renderRefInfo() {
  const el = $('hRefInfo'); if (!el) return;
  $('hRefMode').disabled = !S.ref;
  // validity of this histogram interval (gaps / restarts / settings / partial FIT) and the FIT4 coverage, shown with or without a reference
  const R = S.run, bad = histInvalid(R), tail = [];
  if (bad.length) tail.push(t('noRateHist', { r: brkText(bad) }));
  if (R && R.fitN && (R.fitN !== R.nHist || $('hSrc').value === 'fit')) tail.push(t('covFit', { m: R.fitN, n: R.nHist, a: R.fitFirst ?? '-', b: R.fitLast ?? '-' }));
  if (!S.ref) { el.textContent = [t('refNone'), ...tail].join(' · '); el.classList.toggle('warn', bad.length > 0); return; }
  const live = S.run ? histLive(S.run) : 0, cur = clsTag();
  const parts = [t('refInfo', { s: S.ref.live.toFixed(1), d: fmtWhen(S.ref.date), src: S.ref.src || t('refFromHold') })];
  if ($('hRefMode').value !== 'none' && !bad.length) parts.push(t('refRatio', { s: (S.ref.live > 0 ? live / S.ref.live : 0).toFixed(3) }));
  const diff = S.ref.cls && S.ref.cls !== cur;
  if (diff) parts.push(t('refClassDiff', { a: clsText(S.ref.cls), b: clsText(cur) }));
  if (S.ref.demo) parts.push(t('refDemo'));
  el.textContent = [...parts, ...tail].join(' · ');
  el.classList.toggle('warn', !!diff || !!S.ref.demo || bad.length > 0);
}
function clearHists() {
  if (!confirm(t('hClearConfirm'))) return;
  const R = S.run, tm = runTimes(R);
  R.hist = newHist(); R.histFit = newHist(); R.fitN = 0; R.nHist = 0; R.hLive0 = tm ? tm.live : 0;
  R.hBrk = []; R.hSet0 = null; R.fitFirst = R.fitLast = null;      // a new interval: valid until the next gap / restart / settings change
  drawHists();
}
function holdRef() {
  const R = S.run, C = histCls(), live = histLive(R), bad = histInvalid(R);
  if (bad.length) { notice(t('noRateHist', { r: brkText(bad) }), true); return; }     // the live time is not the interval of these counts
  const hist = [0, 1, 2, 3].map(c => histBase(R, c, C));
  if (!(live > 0) || !hist.some(h => h.some(v => v > 0))) { notice(t('refEmpty'), true); return; }
  S.ref = { hist, live, date: new Date().toISOString(), cls: clsTag(), src: '', demo: isDemo() };
  if ($('hRefMode').value === 'none') $('hRefMode').value = 'over';
  notice(t('refHeld', { s: live.toFixed(1) }), false);
  drawHists();
}
function histCsv() {
  const R = S.run, C = histCls(), live = histLive(R), d = new Date(), bad = histInvalid(R);
  if (!(live > 0) && !bad.length) bad.push({kind: 'time', txt: 'no positive live time'});
  const hs = [0, 1, 2, 3].map(c => histBase(R, c, C)), M = S.meas, rx = R.rx;
  // an interval whose live time does not belong to the counts (receiving gap, restart, settings change, partial FIT) is written
  // with live_s=unknown and live_valid=0: parseRefCsv refuses it as a reference, so no rate or subtraction can come from it later
  const out = [
    '# CosmicRay Recorder 4ch console - pulse-height histograms: events per bin, x = height above the baseline (ADC counts), bin_lo <= h < bin_hi',
    `# live_s=${bad.length ? 'unknown' : live}`, `# live_valid=${bad.length ? 0 : 1}`,
    ...(bad.length ? [`# live_invalid_reason=${[...new Set(bad.map(b => b.kind))].join('+')}  ${bad.map(b => b.txt).join(' / ')}`,
      `# live_s_board=${live} (board live time of the interval; NOT the live time of these counts - counts only)`] : []),
    `# date=${d.toISOString()}`, `# classes=${clsTag()}`, `# bin=${HB}`, `# height=${$('hSrc').value === 'fit' ? 'fit (FIT4)' : 'max'}`,
    `# events_counted=${R.nHist} rx_missing_events=${rx.missing} rx_gaps=${rx.gaps} rx_broken_lines=${rx.bad} rx_duplicate_lines=${rx.dup} rx_number_back=${rx.back} (receiving side, this run)`,
    ...($('hSrc').value === 'fit' ? [`# fit_events=${R.fitN} of ${R.nHist} (events ${R.fitFirst ?? '-'}..${R.fitLast ?? '-'})` + (fitPartial(R) ? ' (incomplete FIT4 coverage, counts only)' : '')] : []),
    `# firmware=${S.fw || '?'}`, `# trigger=${M.src || '?'} coin_us=${M.coin ?? '?'} mask=${M.mask ?? '?'}`,
    ...memoLines(),
    ...S.cfg.map((x, c) => `# CH${c + 1} VTH=${x.vth} OFS=${x.ofs} THR=${x.thr} N=${hs[c].reduce((a, b) => a + b, 0)}`),
  ];
  if (isDemo()) out.push('# DEMO (simulated board or replay, NOT a live measurement)');
  out.push('bin_lo,bin_hi,CH1,CH2,CH3,CH4');
  for (let i = 0; i < NB; i++) out.push(`${i * HB},${(i + 1) * HB},${hs[0][i]},${hs[1][i]},${hs[2][i]},${hs[3][i]}`);
  return { text: out.join('\n') + '\n', live, d };
}
function saveHistCsv() {
  const { text, live, d } = histCsv();
  download(`CosmicRay4ch_hist_${isDemo() ? 'DEMO_' : ''}${fileStamp(d)}.csv`, new Blob([text], { type: 'text/csv' }));
  notice(histInvalid(S.run).length || !(live > 0) ? (lang === 'ja' ? '件数のみの CSV を保存しました。' : 'Saved counts-only CSV.') : t('savedCsv', { s: live.toFixed(1) }), false);
}
function parseRefCsv(text) {
  const meta = {}, hist = [0, 1, 2, 3].map(() => new Float64Array(NB));
  let rows = 0, demo = false, oldPartial = false;
  for (const raw of String(text).split(/\r?\n/)) {
    const l = raw.trim(); if (!l) continue;
    if (/^#\s*DEMO\b/i.test(l)) demo = true;
    const coverage = l.match(/^#\s*fit_events=(\d+)\s+of\s+(\d+)\b/);
    if (coverage && +coverage[1] !== +coverage[2]) oldPartial = true;
    if (/^#\s*fit_events=.*live_s is NOT the live time/.test(l)) oldPartial = true;    // a CSV of the page before 2026-12-20: partial FIT, live_s still written
    if (l.startsWith('#')) { const m = l.match(/^#\s*(\w+)=(\S*)/); if (m && !(m[1] in meta)) meta[m[1]] = m[2]; continue; }
    if (/^bin_lo\b/i.test(l)) continue;
    const p = l.split(',').map(Number);
    if (p.length < 6 || !p.slice(0, 6).every(isFinite)) throw new Error(t('refErrRow', { l: l.slice(0, 40) }));
    if (p[1] - p[0] !== HB || p[0] % HB || p[0] < 0 || p[0] >= 4096) throw new Error(t('refErrBin'));
    for (let c = 0; c < 4; c++) hist[c][p[0] / HB] += p[2 + c];
    rows++;
  }
  if (meta.bin != null && +meta.bin !== HB) throw new Error(t('refErrBin'));
  if (meta.live_valid === '0' || oldPartial) throw new Error(t('refErrInvalid', { w: meta.live_invalid_reason || (oldPartial ? 'fit' : '?') }));
  const live = +meta.live_s;
  if (!(live > 0)) throw new Error(t('refErrLive'));
  if (!rows) throw new Error(t('refErrRows'));
  return { hist, live, date: meta.date || '', cls: meta.classes || '', demo };
}
async function loadRefFile(f) {
  try {
    const r = parseRefCsv(await f.text());
    S.ref = { ...r, src: f.name };
    if ($('hRefMode').value === 'none') $('hRefMode').value = 'over';
    notice(t('refLoaded', { f: f.name, s: r.live.toFixed(1) }), false);
    drawHists();
  } catch (e) { notice(t('refBad', { m: e.message || e }), true); }
}
function saveHistPng() {
  drawHists();
  const cs = histCvs; if (!cs[0] || !cs[0].width) return;
  const dpr = window.devicePixelRatio || 1, w = cs[0].width, h = cs[0].height;
  const gap = Math.round(10 * dpr), head = Math.round(28 * dpr), foot = Math.round(36 * dpr);
  const out = document.createElement('canvas');
  out.width = 2 * w + 3 * gap; out.height = head + 2 * (h + foot) + gap;
  const g = out.getContext('2d'), st = getComputedStyle(document.body), cell = getComputedStyle(cs[0].parentElement);
  g.fillStyle = st.backgroundColor && st.backgroundColor !== 'rgba(0, 0, 0, 0)' ? st.backgroundColor : '#fff';
  g.fillRect(0, 0, out.width, out.height);
  const R = S.run, d = new Date(), ink = st.color || '#2A2730';
  g.fillStyle = ink; g.textBaseline = 'middle'; g.font = `${Math.round(13 * dpr)}px "Noto Sans JP", sans-serif`;
  const valid = !histInvalid(R).length && histLive(R) > 0;
  const refTxt = valid && S.ref && $('hRefMode').value !== 'none' ? ` · ${t('refShort')} ${t($('hRefMode').value === 'sub' ? 'hRefSub' : 'hRefOver')} (${S.ref.live.toFixed(1)} s)` : '';
  g.fillText(`${t('histTitle')} · ${clsText(clsTag())} · ${valid ? t('histHlive', { s: histLive(R).toFixed(1) }) : (lang === 'ja' ? '件数のみ（有効時間不明）' : 'Counts only · unknown live time')} · ${fmtWhen(d.toISOString())}${refTxt}${isDemo() ? ' · DEMO' : ''}`, gap, head / 2);
  g.font = `${Math.round(11 * dpr)}px "IBM Plex Mono", Consolas, monospace`; g.fillStyle = '#6E6776'; g.textBaseline = 'top';
  for (let c = 0; c < 4; c++) {
    const x = gap + (c % 2) * (w + gap), y = head + Math.floor(c / 2) * (h + foot);
    g.fillStyle = cell.backgroundColor || '#fff'; g.fillRect(x, y, w, h);
    g.drawImage(cs[c], x, y);
    const L = HV.last[c];
    if (L && L.P) { g.fillStyle = '#6E6776'; g.fillText(peakText(L.H, L.P, false), x + 4 * dpr, y + h + 4 * dpr, w - 8 * dpr); }
  }
  out.toBlob(b => { if (b) download(`CosmicRay4ch_hist_${isDemo() ? 'DEMO_' : ''}${fileStamp(d)}.png`, b); }, 'image/png');
}
// ---------------------------------------------------------------- position map
const FM_LIM = { sum: 1500, pair: 500 };   // lower limit per mode (sum of four / each pair sum)
const VIR = [[68, 1, 84], [72, 40, 120], [62, 74, 137], [49, 104, 142], [38, 130, 142], [31, 158, 137], [53, 183, 121], [109, 205, 89], [180, 222, 44], [253, 231, 37]];
function virCol(u) { const x = clamp(u, 0, 1) * (VIR.length - 1), i = Math.min(VIR.length - 2, Math.floor(x)), f = x - i; return `rgb(${VIR[i].map((v, k) => Math.round(v + (VIR[i + 1][k] - v) * f)).join(',')})`; }
let fmGeo = null, fmHover = null;
function floodGrid(R) {
  const M = R.fm, lay = $('fmLayout')?.value || 'side', mode = lay === 'side' ? $('fmMode').value : 'sum', lim = FM_LIM[mode], nb = +$('fmBins').value, win = +$('fmWin').value * 1e6, noTest = $('mNoTest').checked;
  const key = [mode, lim, nb, win, noTest, lay].join();
  if (key !== M.key || win || M.n > FM_CAP) { M.key = key; M.grid = new Uint32Array(nb * nb); M.done = Math.max(0, M.n - FM_CAP); M.used = M.bad = M.low = 0; }
  const from = win ? (R.lastEvAbs || 0) - win : -Infinity;
  for (; M.done < M.n; M.done++) {
    const k = M.done % FM_CAP, f = M.f[k];
    if (M.t[k] < from || (noTest && f & 2)) continue;
    if (f & 1) { M.bad++; continue; }
    const q = floodXY(M.h[k * 4], M.h[k * 4 + 1], M.h[k * 4 + 2], M.h[k * 4 + 3], mode, lim, lay);
    if (!q) { M.low++; continue; }
    M.used++;
    const i = floodBin(q[0], nb), l = floodBin(q[1], nb); if (i >= 0 && l >= 0) M.grid[l * nb + i]++;
  }
  return { M, nb, mode, lay };
}
function renderMap() {                     // the 位置 tab: the map and four numbers of the same run
  const R = S.run, T = classesT(), tm = runTimes(R), N = sumT(R.nEv, T), live = tm && !R.brk.length ? tm.live : 0;   // no rate when the live time does not fit the lines (see renderMeas)
  drawFlood();
  $('fmN').textContent = R.t0 == null ? '--' : R.fm.used;
  $('fmEv').textContent = R.t0 == null ? '--' : N;
  $('fmRate').textContent = live > 0 ? fmtRate(N / live) + ' /s' : '--';
  $('fmEl').textContent = tm ? fmtDur(tm.el) : '--';
}
function drawFlood() {
  const { g, W, H } = canvasCtx($('flood')); if (!W || !S.run) return;
  const { M, nb, mode, lay } = floodGrid(S.run), corner = FM_CORNERS[lay], pl = 54, pt = 12, pb = 40, side = Math.min(W - pl - 74, H - pt - pb), cw = side / nb, ink = '#6E6776', log = $('fmLog').checked;
  fmGeo = { pl, pt, side, nb };
  let max = 0; for (const v of M.grid) if (v > max) max = v;
  g.fillStyle = '#fff'; g.fillRect(pl, pt, side, side);
  const U = v => log ? (max > 1 ? Math.log(v) / Math.log(max) : 1) : v / max;
  for (let y = 0; y < nb; y++) for (let x = 0; x < nb; x++) {
    const v = M.grid[y * nb + x]; if (!v) continue;
    g.fillStyle = virCol(U(v)); g.fillRect(pl + x * cw, pt + side - (y + 1) * cw, cw + .4, cw + .4);
  }
  const P = v => (v + FM_R) / (2 * FM_R) * side;
  g.strokeStyle = 'rgba(42,39,48,.35)'; g.strokeRect(pl + .5, pt + .5, side - 1, side - 1); g.fillStyle = ink;
  for (const v of [-1, -.5, 0, .5, 1]) {
    g.textAlign = 'center'; g.textBaseline = 'top'; g.fillText(v.toFixed(1), pl + P(v), pt + side + 5);
    g.textAlign = 'right'; g.textBaseline = 'middle'; g.fillText(v.toFixed(1), pl - 6, pt + side - P(v));
  }
  g.font = '12px "Noto Sans JP", sans-serif'; g.textAlign = 'center'; g.textBaseline = 'top';
  const cn = i => 'CH' + corner[i];            // corner: 0 top left, 1 top right, 2 bottom left, 3 bottom right
  g.fillText(corner ? `← ${cn(0)}・${cn(2)}    (${t('fmRL')}) / Σ    ${cn(1)}・${cn(3)} →` : `← CH3    (CH1 − CH3) / ${mode === 'pair' ? '(CH1 + CH3)' : 'Σ'}    CH1 →`, pl + side / 2, pt + side + 21);
  g.save(); g.translate(12, pt + side / 2); g.rotate(-Math.PI / 2); g.textBaseline = 'middle';
  g.fillText(corner ? `← ${cn(2)}・${cn(3)}    (${t('fmTB')}) / Σ    ${cn(0)}・${cn(1)} →` : `← CH4    (CH2 − CH4) / ${mode === 'pair' ? '(CH2 + CH4)' : 'Σ'}    CH2 →`, 0, 0); g.restore();
  if (corner) for (let i = 0; i < 4; i++) {   // name the corners inside the frame
    g.fillStyle = ink; g.textAlign = i % 2 ? 'right' : 'left'; g.textBaseline = i < 2 ? 'top' : 'bottom';
    g.fillText(cn(i), i % 2 ? pl + side - 6 : pl + 6, i < 2 ? pt + 5 : pt + side - 5);
  }
  if (max) {                               // colour scale: events per bin
    const bx = pl + side + 14; for (let i = 0; i < side; i++) { g.fillStyle = virCol(1 - i / side); g.fillRect(bx, pt + i, 12, 1.5); }
    g.fillStyle = ink; g.font = '11px "IBM Plex Mono", Consolas, monospace'; g.textAlign = 'left';
    const T = [max]; if (log) { for (let v = 1; v < max; v *= 10) T.push(v); } else T.push(0, Math.round(max / 2));
    const seen = []; for (const v of T) { const y = pt + side * (1 - (v ? U(v) : 0)); if (seen.some(s => Math.abs(s - y) < 13)) continue; seen.push(y); g.textBaseline = 'middle'; g.fillText(v, bx + 17, clamp(y, pt + 6, pt + side - 6)); }
  } else { g.fillStyle = ink; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(t('fmWait'), pl + side / 2, pt + side / 2); }
  let s = t('fmInfo', { n: M.used, b: M.bad, l: M.low }) + (M.n > FM_CAP ? t('fmCap', { k: FM_CAP }) : '');
  if (fmHover) {
    const i = Math.floor((fmHover[0] - pl) / cw), l = Math.floor((pt + side - fmHover[1]) / cw), V = k => ((k + .5) / nb * 2 * FM_R - FM_R).toFixed(2);
    if (i >= 0 && i < nb && l >= 0 && l < nb) s += t('fmAt', { x: V(i), y: V(l), c: M.grid[l * nb + i] });
  }
  $('fmInfo').textContent = s;
}
function saveFloodPng() {
  drawFlood(); const c = $('flood'); if (!c.width) return;
  const k = c.width / c.clientWidth, o = document.createElement('canvas'), d = new Date(); o.width = c.width; o.height = c.height + 26 * k;
  const g = o.getContext('2d'); g.fillStyle = '#fff'; g.fillRect(0, 0, o.width, o.height); g.drawImage(c, 0, 26 * k);
  g.fillStyle = '#2A2730'; g.font = `${Math.round(12 * k)}px "Noto Sans JP", sans-serif`; g.textBaseline = 'middle';
  const lay = $('fmLayout').value === 'side' ? '' : ` · ${t($('fmLayout').value === 'c1234' ? 'fmLayC1' : 'fmLayC2')}`;
  g.fillText(`${isDemo() ? 'DEMO · ' : ''}${t('fmTitle')}${lay} · N ${S.run.fm.used} · ${t('fmMin')} ${FM_LIM[$('fmMode').value]} · ${fmtWhen(d.toISOString())}`, 10 * k, 14 * k);
  o.toBlob(b => { if (b) download(`CosmicRay4ch_map_${isDemo() ? 'DEMO_' : ''}${fileStamp(d)}.png`, b); }, 'image/png');
}
const LC_COL = [...CH_COLORS, '#2A2730', '#B8860B'];
let lcPts = [], lcView = null, lcHover = -1;
function lcPoints() {
  const R = S.run, T = classesT(), ws = +$('lcWin').value, w = ws * 1e6, L = R.lc[LC_W.indexOf(ws)];
  if (!L || R.t0 == null) return [];
  const pts = [], need = Math.min(0.25 * w, 5e6);
  for (const b of L.bins) {
    const s = Math.max(b.i * w, R.t0), e = Math.min((b.i + 1) * w, R.tNow), live = e - s - b.dead;
    if (!(e > s) || live < need) continue;
    if (R.gapsAbs.some(([g0, g1]) => g1 > s && g0 < e)) continue;       // event lines of this point were lost on the receiving side

    pts.push({ s: (s - R.t0) / 1e6, e: (e - R.t0) / 1e6, live: live / 1e6, v: [0, 1, 2, 3, 4, 5].map(k => T.reduce((x, te) => x + b.n[te][k], 0) / (live / 1e6)) });
  }
  return pts;
}
function timeStep(raw) { for (const s of [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 10800, 21600, 43200, 86400]) if (s >= raw) return s; return 86400 * Math.ceil(raw / 86400); }
function drawLc() {
  const { g, W, H } = canvasCtx($('lc')); if (!W) return;
  lcPts = lcPoints();
  if (!lcPts.length) { lcView = null; g.fillStyle = '#6E6776'; g.textAlign = 'center'; g.fillText(t('lcWait'), W / 2, H / 2); return; }
  const ws = +$('lcWin').value, pl = 54, pr = 14, pt = 12, pb = 26;
  const x0 = lcPts[0].s, x1 = Math.max(lcPts[lcPts.length - 1].e, x0 + ws);
  let ymax = 0; for (const p of lcPts) S.lcShow.forEach((on, k) => { if (on && p.v[k] > ymax) ymax = p.v[k]; });
  ymax = ymax > 0 ? ymax * 1.12 : 1;
  const X = x => pl + (x - x0) / (x1 - x0) * (W - pl - pr), Y = v => pt + (1 - v / ymax) * (H - pt - pb);
  lcView = { X, pl, pr, W };
  g.strokeStyle = 'rgba(42,39,48,.08)'; g.fillStyle = '#6E6776'; g.textAlign = 'right'; g.textBaseline = 'middle';
  const ys = niceStep(ymax / 5);
  for (let v = 0; v <= ymax; v += ys) { const y = Y(v) + .5; g.beginPath(); g.moveTo(pl, y); g.lineTo(W - pr, y); g.stroke(); g.fillText(fmtRate(v), pl - 5, y); }
  g.save(); g.translate(12, (pt + H - pb) / 2); g.rotate(-Math.PI / 2); g.textAlign = 'center'; g.fillText('/s', 0, 0); g.restore();
  const xs = timeStep((x1 - x0) / 7);
  g.textAlign = 'center'; g.textBaseline = 'top';
  for (let x = Math.ceil(x0 / xs) * xs; x <= x1; x += xs) { const px = X(x) + .5; g.beginPath(); g.moveTo(px, pt); g.lineTo(px, H - pb); g.stroke(); g.fillText(fmtDur(x), px, H - pb + 6); }
  if (lcHover >= 0 && lcHover < lcPts.length) { const px = X((lcPts[lcHover].s + lcPts[lcHover].e) / 2); g.strokeStyle = 'rgba(42,39,48,.35)'; g.beginPath(); g.moveTo(px, pt); g.lineTo(px, H - pb); g.stroke(); }
  for (let k = 0; k < 6; k++) {
    if (!S.lcShow[k]) continue;
    g.strokeStyle = g.fillStyle = LC_COL[k]; g.lineWidth = k === 4 ? 2 : 1.4; g.setLineDash(k === 5 ? [5, 4] : []);
    g.beginPath();
    lcPts.forEach((p, i) => { const x = X((p.s + p.e) / 2), y = Y(p.v[k]); i ? g.lineTo(x, y) : g.moveTo(x, y); });
    g.stroke(); g.setLineDash([]);
    if (lcPts.length < 90) for (const p of lcPts) { g.beginPath(); g.arc(X((p.s + p.e) / 2), Y(p.v[k]), 2, 0, 7); g.fill(); }
  }
  renderLcHover();
}
function renderLcHover() {
  const p = lcPts[lcHover];
  if (!p) { $('lcHover').textContent = ''; return; }
  const name = k => k < 4 ? 'CH' + (k + 1) : k === 4 ? t('total') : t('m2');
  $('lcHover').textContent = `${fmtDur(p.s)}–${fmtDur(p.e)} · ` + [0, 1, 2, 3, 4, 5].map(k => `${name(k)} ${fmtRate(p.v[k])}`).join(' · ') + ` /s · ${t('lcLive', { s: p.live.toFixed(1) })}`;
}
function buildLcSeries() {
  const el = $('lcSeries'); el.innerHTML = '';
  ['CH1', 'CH2', 'CH3', 'CH4', t('total'), t('m2')].forEach((txt, k) => {
    const b = document.createElement('button');
    b.type = 'button'; b.className = 'f4-chip'; b.style.setProperty('--c', LC_COL[k]); b.textContent = txt;
    b.setAttribute('aria-pressed', String(S.lcShow[k]));
    b.onclick = () => { S.lcShow[k] = !S.lcShow[k]; b.setAttribute('aria-pressed', String(S.lcShow[k])); drawLc(); };
    el.appendChild(b);
  });
}
function renderMult() {
  const R = S.run, T = classesT();
  const v = [1, 2, 3, 4].map(k => sumT(R.mult[k], T)), mx = Math.max(1, ...v), tot = v.reduce((a, b) => a + b, 0);
  $('mMult').innerHTML = v.map((n, i) => `<div class="f4-bar"><span>${i + 1}ch</span><span class="f4-bar-t"><i style="width:${(n / mx * 100).toFixed(1)}%"></i></span><b class="num">${n}</b><small class="num">${tot ? (n / tot * 100).toFixed(1) + ' %' : ''}</small></div>`).join('');
  let h = '<tr><th></th>' + [2, 3, 4].map(b => `<th>CH${b}</th>`).join('') + '</tr>';
  for (let a = 0; a < 3; a++) {
    h += `<tr><th>CH${a + 1}</th>`;
    for (let b = 1; b < 4; b++) h += b > a ? `<td>${sumT(R.pair[a * 4 + b], T)}</td>` : '<td></td>';
    h += '</tr>';
  }
  $('mPairs').innerHTML = h;
}
function flagText(f) {
  const out = [], sep = lang === 'ja' ? '' : '+';
  if (f.some(x => x & 8)) out.push(t('flagTest'));
  f.forEach((x, c) => {
    const s = [x & 1 ? t('flagOv') : '', x & 2 ? t('flagSat') : '', x & 4 ? t('flagAgree') : ''].filter(Boolean).join(sep);
    if (s) out.push(`${c + 1}:${s}`);
  });
  return out.join(' ');
}
function renderRecent() {
  let h = `<tr><th>#</th><th>${t('colT')}</th><th>CH</th>` + [1, 2, 3, 4].map(c => `<th>H${c}</th>`).join('') + `<th>${t('colFlag')}</th></tr>`;
  for (const e of S.run.recent) {
    const chips = [0, 1, 2, 3].filter(c => e.mask & (1 << c)).map(c => `<span class="f4-cc" style="--c:${CH_COLORS[c]}">${c + 1}</span>`).join('');
    const hs = e.h.map((v, c) => e.mask & (1 << c) ? `<td><b>${v}</b></td>` : `<td class="dim">${v}</td>`).join('');
    h += `<tr><td>${e.n}</td><td>${(e.t / 1e6).toFixed(3)}</td><td class="l">${chips}</td>${hs}<td class="l">${esc(flagText(e.f))}</td></tr>`;
  }
  $('mRecent').innerHTML = h;
}

// PC beep: pitch from the largest height as the firmware's buzzer, f = fmin * (fmax / fmin)^x
let audio = null, lastBeep = 0;
function pcBeep(hmax) {
  if (!audio || !$('mBeep').checked) return;
  const now = performance.now(); if (now - lastBeep < 60) return; lastBeep = now;
  const fmin = S.beep ? S.beep.min : 500, fmax = S.beep ? S.beep.max : 4000;
  const x = hmax <= 30 ? 0 : clamp(Math.log(hmax / 30) / Math.log(4000 / 30), 0, 1);
  const f = Math.min(18000, fmin * Math.pow(fmax / fmin, x)), at = audio.currentTime;
  const o = audio.createOscillator(), gn = audio.createGain();
  o.type = 'sine'; o.frequency.value = f;
  gn.gain.setValueAtTime(0.0001, at); gn.gain.exponentialRampToValueAtTime(0.12, at + 0.004); gn.gain.exponentialRampToValueAtTime(0.0001, at + 0.06);
  o.connect(gn).connect(audio.destination); o.start(at); o.stop(at + 0.07);
}

// ---------------------------------------------------------------- measurement memo (user fields + facts from the board), written into saved files
const MEMO_KEYS = ['head', 'crystal', 'dist', 'cable', 'trim', 'src', 'note'];
const memoGet = k => { try { return (localStorage.getItem('f4memo_' + k) || '').trim(); } catch (_) { return ''; } };
function memoAuto() {
  const R = S.run, A = S.auto, M = S.meas || {}, d = x => x == null || (typeof x === 'number' && !isFinite(x)) ? 'unknown' : x;
  const rng = (lo, hi, u) => lo == null || hi == null ? 'unknown' : (lo === hi ? lo : lo + '..' + hi) + u;
  const dac = S.dacSwap == null ? 'unknown' : (S.dacSwap ? 'swapped (0x60 serves CH3/CH4)' : 'as designed') + (S.dacSwapSrc != null ? ' (source code ' + S.dacSwapSrc + ': 0 = not determined, nonzero = probe at boot / default - see firmware header)' : '');
  const auto = !A ? 'unknown (no AUTOVTH state received)' : `${A.state || '?'} last=${A.last || '?'} reason=${A.reason || '?'} ok_mask=${d(A.okMask)}`;
  return [
    `firmware=${S.fw || 'unknown'}`, `dac_map=${dac}`, `auto_vth=${auto}`,
    ...S.cfg.map((c, i) => `ch${i + 1}_vth_mV=${c.vth} ofs_mV=${c.ofs} thr_counts=${c.thr}`),
    `trigger=${M.src || 'unknown'} requested=${M.req || 'unknown'} coin_us=${d(M.coin)} mask=${d(M.mask)}`,
    `temperature_C=${R ? rng(R.tMin, R.tMax, '') : 'unknown'} hv_V=${R ? rng(R.hvMin, R.hvMax, '') : 'unknown'}`,
    `live_s=${R ? (histInvalid(R).length ? 'unknown (' + histInvalid(R).map(b => b.kind).join('+') + ')' : histLive(R).toFixed(1)) : 'unknown'} event_lines_received=${R ? R.nHist : 'unknown'} board_lost_events=${R && R.lost != null ? R.lost : 'unknown'} (RUN4 counter)`,
    `receiving_side (this connection): missing_event_numbers=${S.save.rxMissing || 0} gaps=${S.save.rxGaps || 0} broken_lines=${S.save.rxBad || 0} duplicate_lines=${S.save.rxDup || 0} number_went_back=${S.save.rxBack || 0}`,
    `source=${isDemo() ? 'DEMO (simulated, NOT a measurement)' : S.mode === 'usb' ? 'live board' : 'not connected'}`,
  ];
}
function memoLines() {
  const lines = ['# measurement memo (typed by the user; empty = unknown)'];
  for (const k of MEMO_KEYS) lines.push(`# memo.${k}=${memoGet(k) || 'unknown'}`);
  for (const l of memoAuto()) lines.push('# auto.' + l);
  return lines;
}
function memoInit() {
  for (const k of MEMO_KEYS) {
    const el = $('memo_' + k); if (!el) continue;
    el.value = memoGet(k);
    el.oninput = () => { try { localStorage.setItem('f4memo_' + k, el.value); } catch (_) {} };
  }
  const b = $('memoClear'); if (b) b.onclick = () => { for (const k of MEMO_KEYS) { const el = $('memo_' + k); if (el) el.value = ''; try { localStorage.removeItem('f4memo_' + k); } catch (_) {} } };
}

// ---------------------------------------------------------------- log of the run (same text as the SD card)
const SAVE_MAX = 500000;                   // lines the page keeps for "Save log"; auto-save is not limited
function keepLine(line) {
  const L = S.save;
  if (line.startsWith('### FMT:4')) L.setup = [line];
  else if (/^### (Settings:|CH\d: VTH|Event )/.test(line) && L.setup.length < 12) L.setup.push(line);
  if (line.startsWith('### Event ')) L.hasHeader = true;
  L.lines.push(line);
  if (/^\d/.test(line)) L.evUnsaved = (L.evUnsaved || 0) + 1;
  if (L.fh) L.pending.push(line);
  if (L.lines.length > SAVE_MAX) { L.lines.splice(0, 50000); L.dropped += 50000; }
}
function settingLines() {
  const M = S.meas, h = [];
  if (M.src) h.push(`### (console) settings: trigger ${M.src}, COIN_WIN ${M.coin} us, channels 0x${(M.mask || 0).toString(16).toUpperCase()}, dead time ${S.dead ?? '?'} us`);
  S.cfg.forEach((x, c) => h.push(`### (console) CH${c + 1}: VTH ${x.vth.toFixed(1)} mV, OFS ${x.ofs.toFixed(1)} mV, THR ${x.thr} counts`));
  return h;
}
// joined a board that was already running: it printed its header lines before the port opened
function joinedHeader() {
  const d = new Date();
  keepLine(`### (console) joined a running board at ${d.toISOString()}; the board's header lines came before that`);
  settingLines().forEach(keepLine);
  keepLine(EV_HEADER);
}
function logHead() {
  const L = S.save, h = [];
  if (L.demo) h.push('### DEMO: simulated board (console demo), not a measurement');
  h.push(...memoLines().map(x => '### ' + x.replace(/^# /, '')));
  if (L.dropped) h.push(...L.setup, `### (console) the ${L.dropped} oldest lines are not in this file (page memory: ${SAVE_MAX} lines)`);
  if (L.rxMissing || L.rxBad || L.rxDup || L.rxBack)
    h.push(`### (console) receiving check: ${L.rxMissing || 0} event numbers missing in ${L.rxGaps || 0} gaps, ${L.rxBad || 0} broken lines, ${L.rxDup || 0} duplicate lines, ${L.rxBack || 0} times the number went back without RESET:OK (see the ### GAP / ### BOUNDARY / ### SEGMENT lines; do not take rates across them)`);
  return h;
}
const logName = () => `CosmicRay4ch_${S.save.demo ? 'DEMO_' : ''}${fileStamp(new Date())}.txt`;
function saveLog() {
  const L = S.save;
  if (!L.lines.length) { notice(t('nothingToSave'), false, 'nosave'); return; }
  if (!download(logName(), new Blob([logHead().concat(L.lines).join('\n') + '\n'], { type: 'text/plain' }))) return;
  L.evUnsaved = 0;
  notice(t('savedLog', { n: L.lines.length }), false);
}
// Long recording: the same lines, written to a folder by the page. A new file every PART_MS / PART_BYTES, because each append (createWritable with
// keepExistingData) copies the whole file. Every part starts with the memo and the settings, so it can be read alone; joined in name order they are the run.
const PART_MS = 3600e3, PART_BYTES = 20e6, FLUSH_MS = 10000;
let recWake = null;
async function recWakeLock() { try { if (S.save.fh && navigator.wakeLock && document.visibilityState === 'visible') recWake = await navigator.wakeLock.request('screen'); } catch (_) {} }
document.addEventListener('visibilitychange', recWakeLock);
async function recOpenPart() {              // -> name of the part before
  const L = S.save, prev = L.fname, name = `${L.base}_p${String(L.part + 1).padStart(3, '0')}.txt`;
  L.fh = await L.dir.getFileHandle(name, { create: true });
  L.fname = name; L.part++; L.partAt = Date.now(); L.partBytes = 0;
  return prev;
}
function partHead(prev) {
  const L = S.save;
  return [`### (console) part ${L.part} of a recording, continues ${prev}`, ...memoLines().map(x => '### ' + x.replace(/^# /, '')), ...L.setup.filter(x => x.startsWith('### FMT:4')), ...settingLines(), EV_HEADER];
}
async function recStart(dir, reset) {
  const L = S.save, sleep = ms => new Promise(r => setTimeout(r, ms));
  let from = 0;
  if (reset) {
    L.resetAt = null; await send('RESET');
    for (let k = 0; k < 50 && L.resetAt == null; k++) await sleep(100);
    if (L.resetAt == null) notice(t('recNoReset'), true, 'recnoreset'); else from = Math.max(0, L.resetAt - L.dropped);
  }
  Object.assign(L, { dir, base: logName().replace(/\.txt$/, ''), part: 0, written: 0, fails: 0, err: '', startAt: Date.now(), okAt: Date.now(), fname: '' });
  try { await recOpenPart(); } catch (e) { L.fh = null; notice(t('autoErr', { m: e.message || e }), true); return false; }
  // keepLine() queues lines from the moment L.fh is set; the copy of the page's own lines replaces that queue in one step, so nothing is lost or doubled
  L.pending = logHead().concat(from ? [...settingLines(), EV_HEADER] : [], L.lines.slice(from));
  L.timer = setInterval(flushAuto, FLUSH_MS); recWakeLock(); renderAutoSt();
  await flushAuto(); return true;
}
function stopAuto() {
  const L = S.save; clearInterval(L.timer); L.timer = null; L.fh = null; L.pending = [];
  if (recWake) { recWake.release().catch(() => {}); recWake = null; }
  renderAutoSt();
}
async function recStop() {                  // writes what is left, then stops
  const L = S.save; if (!L.fh || L.stopping) return;
  L.stopping = true;
  for (let k = 0; k < 100 && L.busy; k++) await new Promise(r => setTimeout(r, 100));
  await flushAuto(true);
  const left = L.pending.length, p = L.part, n = L.written; L.stopping = false; stopAuto();
  notice(left ? t('autoErr', { m: L.err }) : t('recDone', { p, n: n.toLocaleString() }), !!left);
}
async function flushAuto(last) {
  const L = S.save;
  if (!L.fh || L.busy || !L.pending.length) return;
  L.busy = true;
  const chunk = L.pending; L.pending = []; let done = false;
  try {
    const fh = L.fh, size = (await fh.getFile()).size, blob = new Blob([chunk.join('\n') + '\n']);
    const w = await fh.createWritable({ keepExistingData: true });
    await w.seek(size); await w.write(blob); await w.close(); done = true;
    L.written += chunk.length; L.partBytes = size + blob.size; L.fails = 0; L.err = ''; L.okAt = Date.now();
    if (!L.pending.length) L.evUnsaved = 0;
    if (last !== true && (L.partBytes > PART_BYTES || Date.now() - L.partAt > PART_MS)) { const prev = await recOpenPart(); L.pending = partHead(prev).concat(L.pending); }
  } catch (e) {                             // one refused write (virus scanner, network drive) must not end a night's recording: keep the lines, try again in 10 s
    if (!done) L.pending = chunk.concat(L.pending);
    L.fails++; L.err = String(e.message || e);
  }
  L.busy = false; renderAutoSt();
}
function renderAutoSt() {
  const L = S.save, b = $('mAuto');
  b.hidden = !('showDirectoryPicker' in window);
  b.textContent = L.fh ? t('autoStop') : t('autoSave');
  renderRecBar();
}
const recTime = ms => { const x = Math.floor(ms / 1000); return `${Math.floor(x / 3600)}:${String(Math.floor(x / 60) % 60).padStart(2, '0')}:${String(x % 60).padStart(2, '0')}`; };
function renderRecBar() {
  const L = S.save, el = $('recBar');
  el.hidden = !L.fh; if (!L.fh) return;
  const age = S.lastRx ? Math.round((Date.now() - S.lastRx) / 1000) : 0, bad = L.fails ? t('recErr', { n: L.fails, m: L.err }) : age > 5 ? t('recNoData', { s: age }) : '';
  el.classList.toggle('alarm', !!bad); $('recOn').textContent = t('recOn', { t: recTime(Date.now() - L.startAt) });
  $('recSt').textContent = bad || t('recSt', { f: L.fname, p: L.part, n: L.written.toLocaleString(), a: Math.max(0, Math.round((Date.now() - L.okAt) / 1000)) });
}
// the start dialog: a real board, counting, normal - and is there a source?
let recSrc = null;
function openRecDlg() { recSrc = null; $('recSrcName').value = ''; $('recNote').value = memoGet('note'); $('recDlg').showModal(); renderRecDlg(); }
function renderRecDlg() {
  if (!$('recDlg').open) return;
  const H = S.hc, R = S.run, usb = S.mode === 'usb', cnt = usb && healthActive() && !!R && !!R.measuring, A = H.alarm || H.bad, wait = !cnt || (!A && !H.ref);
  const set = (id, st, txt) => { $(id).dataset.st = st; $(id + 'T').textContent = txt; };
  set('recC1', usb ? 'ok' : 'ng', usb ? t('recC1') : isDemo() ? t('recC1Demo') : t('recC1No'));
  set('recC2', cnt ? 'ok' : usb ? 'ng' : 'wait', cnt || !usb ? t('recC2') : t('recC2No'));
  set('recC3', wait ? 'wait' : A ? 'warn' : 'ok', wait ? t('recC3Wait') : A ? t('recC3No', { m: healthText(A) }) : t('recC3', { v: rateTxt(H.cur && H.cur.rate) }));
  [...$('recSrcSeg').children].forEach(b => b.setAttribute('aria-pressed', String(b.dataset.v === recSrc)));
  $('recSrcName').hidden = recSrc !== 'yes';
  $('recGo').disabled = wait || !recSrc; $('recGo').textContent = t(!wait && A ? 'recGoWarn' : 'recGo');
}
async function recGo() {
  let dir; try { dir = await window.showDirectoryPicker({ id: 'crd4ch', mode: 'readwrite' }); } catch (e) { return; }   // cancelled
  const put = (k, x) => { try { localStorage.setItem('f4memo_' + k, x); } catch (_) {} const el = $('memo_' + k); if (el) el.value = x; };
  const ja = lang === 'ja';
  put('src', recSrc === 'no' ? (ja ? 'なし' : 'none') : recSrc === 'yes' ? ($('recSrcName').value.trim() || (ja ? 'あり（名前の記入なし）' : 'yes (not named)')) : (ja ? 'わからない' : 'not known'));
  put('note', $('recNote').value.trim());
  $('recDlg').close(); await recStart(dir, $('recReset').checked);
}
async function recButton() { if (S.save.fh) await recStop(); else openRecDlg(); }

// ---------------------------------------------------------------- settings view
function setIdle(el, v) { if (v != null && document.activeElement !== el) el.value = v; }
function buildSwitches() {
  const root = $('sSw'); root.innerHTML = '';
  for (const k of SW_KEYS) {
    const d = document.createElement('div'); d.className = 'f4-sw'; d.dataset.k = k;
    d.innerHTML = `<span>${t('sw' + k)}</span><span class="f4-seg"><button type="button" data-v="ON" data-need-meas>ON</button><button type="button" data-v="OFF" data-need-meas>OFF</button></span>`;
    d.querySelectorAll('button').forEach(b => { b.onclick = () => send(`SET_${k}:${b.dataset.v}`); });
    root.appendChild(d);
  }
}
function buildMaskBoxes() {
  const root = $('sMask'); if (root.children.length) return;
  for (let c = 0; c < 4; c++) {
    const l = document.createElement('label'); l.style.setProperty('--c', CH_COLORS[c]);
    l.innerHTML = `<input type="checkbox" checked data-need-meas><span>CH${c + 1}</span>`;
    l.firstChild.onchange = () => {
      const m = [...root.querySelectorAll('input')].reduce((s, x, k) => s | (x.checked ? 1 << k : 0), 0);
      send('SET_CH_MASK:' + m);
    };
    root.appendChild(l);
  }
}
function renderRaw() {
  const R = S.rw4, c = R.cfg, el = $('rawNow'); if (!el) return;
  [...$('rawMode').children].forEach(b => b.setAttribute('aria-pressed', String(!!c && ((b.dataset.v === 'OFF' && c.mode === 'OFF') || (b.dataset.v === 'ALL' && c.mode === 'ALL') || (b.dataset.v === 'EVERY' && c.mode === 'EVERY')))));
  // what this page actually received (the board's RAWSTAT4 counts what it sent): RAW4 joined to the events of this run
  const U = S.run, nEv = U ? U.nEv[0] + U.nEv[1] : 0;
  const cov = U && (U.rawN || U.rawX || R.bad) ? ' ' + t('covRaw', { m: U.rawN, n: nEv, a: U.rawFirst ?? '-', b: U.rawLast ?? '-', x: U.rawX, bad: R.bad }) : '';
  if (!c) { el.textContent = cov.trim(); $('rawCap').textContent = ''; return; }
  const st = R.stat, mode = c.mode === 'EVERY' ? t('rawEveryN', { n: c.n }) : c.mode;
  el.textContent = (st ? t('rawNow', { m: mode, seen: st.seen, q: st.q, sent: st.sent, dq: st.dq, dh: st.dh, nz: st.nz, nd: st.nd }) : t('rawNow', { m: mode, seen: 0, q: 0, sent: 0, dq: 0, dh: 0, nz: 0, nd: 0 })) + cov;
  const per = R.n ? Math.round(R.bytes / R.n) : 560, Rn = S.run ? S.run.nEv[0] + S.run.nEv[1] : 0, rs = S.run && S.run.tNow != null && S.run.t0 != null ? (S.run.tNow - S.run.t0) / 1e6 : 0, rate = rs > 10 && Rn > 0 ? Rn / rs : null;   // events/s since the run began (a long-run average, not live)
  const evs = rate != null ? rate * (c.mode === 'EVERY' && c.n > 1 ? 1 / c.n : 1) : null;
  $('rawCap').textContent = c.mode === 'OFF' ? '' : t('rawCap', { b: 560, mb: R.n ? per : '-', r: rate != null ? rate.toFixed(1) : '-', kb: evs != null ? (evs * per / 1000).toFixed(1) : '-', mb150: evs != null ? (evs * per * 9000 / 1e6).toFixed(0) : '-' });
}
function renderSet(what) {
  const M = S.meas;
  [...$('sTrigSrc').children].forEach(b => b.setAttribute('aria-pressed', String(b.dataset.v === M.src)));
  $('sTrigCur').textContent = M.src ? t('boardNow', { v: M.src }) : '';
  if (what === 'meas' || what === 'all') setIdle($('sCoin'), M.coin);
  $('sCoinCur').textContent = M.coin != null ? t('boardNow', { v: M.coin + ' µs' }) : '';
  [...$('sMask').querySelectorAll('input')].forEach((x, c) => { x.checked = M.mask == null || !!(M.mask & (1 << c)); });
  $('sMaskCur').textContent = M.mask != null ? t('boardNow', { v: 'CH ' + maskTxt(M.mask) }) : '';
  renderHead(); renderBoard();
  [...$('sSw').children].forEach(d => {
    const v = S.sw[d.dataset.k]; if (d.dataset.k === 'AUTOTHR') d.hidden = v == null;      // older firmware does not know it
    d.querySelectorAll('button').forEach(b => b.setAttribute('aria-pressed', String(v != null && v === (b.dataset.v === 'ON'))));
  });
  const Lc = S.ledcfg;
  if (Lc && (what === 'led' || what === 'all')) {
    setIdle($('sLedLevel'), Lc.level); setIdle($('sLedMs'), Lc.ms); setIdle($('sLedMin'), Lc.min);
    [...$('sLedMode').children].forEach(b => b.setAttribute('aria-pressed', String(b.dataset.v === Lc.mode)));
  }
  $('sLedLevelV').textContent = Lc ? `${$('sLedLevel').value} / 64` : '';
  $('sLedCur').textContent = Lc ? t('ledCur', { l: Lc.level, ms: Lc.ms, m: Lc.mode === 'HEIGHT' ? t('ledModeHeight') : t('ledModeFlat'), n: Lc.min }) + ' · ' + t('ledNote') : (S.fwKind === 'meas' && S.gotVer ? t('ledOld') : t('ledNote'));
  const B = S.beep, V = S.vibms;
  if (B && (what === 'beep' || what === 'all')) { setIdle($('sBeepMin'), B.min); setIdle($('sBeepMax'), B.max); setIdle($('sBeepMs'), B.ms); }
  $('sBeepCur').textContent = B ? t('beepCur', { a: B.min, b: B.max, c: B.ms }) : '';
  if (V && (what === 'vib' || what === 'all')) { setIdle($('sVibMin'), V.min); setIdle($('sVibMax'), V.max); }
  $('sVibCur').textContent = V ? t('vibCur', { a: V.min, b: V.max }) : '';
  const D = S.dev, yes = x => x ? t('found') : t('notFound');
  $('sDev').innerHTML = D ? `<dt>${t('devOled')}</dt><dd>${yes(D.oled)}</dd><dt>${t('devBme')}</dt><dd>${yes(D.bme)}</dd>` +
    `<dt>${t('devSd')}</dt><dd>${!D.sdOn ? t('sdOff') : D.sdLog ? esc(t('sdLogging', { f: D.file })) : t('sdNotLogging')}</dd>` : '<dt>--</dt><dd></dd>';
  const Tm = S.time;
  $('sTime').textContent = !Tm ? '--' : Tm.src === 'PC' ? t('timePc', { d: new Date(Tm.s * 1000).toLocaleString() }) : t('timeNone');
  renderTestSt(); renderSd();
}
function renderTestSt() {
  const X = S.test;
  if (!X) { $('sTestSt').textContent = '--'; return; }
  // TEST4 comes only on the command and when the train ends: count down here meanwhile
  const left = X.left > 0 ? Math.max(1, X.left - Math.floor((Date.now() - X.at) / Math.max(15, X.ms))) : 0;
  $('sTestSt').textContent = left ? t('testRun', { n: left, ms: X.ms }) : t('testIdle');
}

// ---------------------------------------------------------------- SD card: list and read (SD_READ, 2048-byte chunks)
function renderSd() {
  const sd = S.sd, tb = $('sSdTable'), x = sd.xfer;
  $('sSdSt').textContent = x ? t('sdProg', { f: x.name, p: fmtBytes(x.off) + (x.size ? ` / ${fmtBytes(x.size)} (${Math.min(100, x.off / x.size * 100).toFixed(0)} %)` : '') }) : sd.msg;
  tb.hidden = !sd.files;
  if (!sd.files) return;
  if (!sd.files.length) { tb.innerHTML = `<tr><td>${t('sdNone')}</td></tr>`; return; }
  let h = `<tr><th>${t('sdName')}</th><th>${t('sdSize')}</th><th></th></tr>`;
  sd.files.forEach((f, i) => {
    h += `<tr><td>${esc(f.name)}${f.name === sd.current ? ` <span class="f4-tagc">${t('sdCurrent')}</span>` : ''}</td><td>${fmtBytes(f.size)}</td>` +
         `<td><button type="button" class="btn btn-line btn-sm" data-i="${i}">${x && x.name === f.name ? t('sdCancel') : t('sdFetch')}</button></td></tr>`;
  });
  tb.innerHTML = h;
  tb.querySelectorAll('button').forEach(b => {
    b.disabled = !(S.mode && S.fwKind === 'meas') || (!!x && x.name !== sd.files[+b.dataset.i].name);
    b.onclick = () => { const f = sd.files[+b.dataset.i]; if (S.sd.xfer && S.sd.xfer.name === f.name) { sdAbort(); renderSd(); } else sdStart(f); };
  });
}
function sdStart(f) {
  if (S.sd.xfer) { notice(t('sdBusy'), true, 'sdbusy'); return; }
  S.sd.xfer = { name: f.name, size: f.size, off: 0, parts: [], tries: 0, timer: null };
  sdReq(); renderSd();
}
function sdReq() {
  const x = S.sd.xfer; if (!x) return;
  clearTimeout(x.timer); x.timer = setTimeout(() => sdRetry('timeout'), 5000);
  send(`SD_READ:${x.name},${x.off}`);
}
function sdRetry(why) { const x = S.sd.xfer; if (!x) return; if (++x.tries > 3) { sdFail(why); return; } sdReq(); }
function sdFail(why) { const x = S.sd.xfer; sdAbort(); if (x) notice(t('sdFail', { f: x.name, m: why }), true); S.sd.msg = ''; renderSd(); }
function sdAbort() { const x = S.sd.xfer; if (x) clearTimeout(x.timer); S.sd.xfer = null; }
// SDDATA:<name> <offset> <len> <crc32 hex> <hex data>   (len 0 = end of file)
function onSdData(line) {
  const x = S.sd.xfer; if (!x) return;
  const m = line.match(/^SDDATA:(\S+) (\d+) (\d+) ([0-9a-fA-F]{8})(?: ([0-9a-fA-F]*))?$/);
  if (!m || m[1] !== x.name || +m[2] !== x.off) return;      // a late answer to a request already retried
  const len = +m[3], hex = m[5] || '';
  if (hex.length !== len * 2) { sdRetry('length'); return; }
  const bytes = new Uint8Array(len);
  for (let i = 0; i < len; i++) bytes[i] = parseInt(hex.substr(2 * i, 2), 16);
  if (crc32(bytes) !== parseInt(m[4], 16)) { sdRetry('crc'); return; }
  clearTimeout(x.timer);
  if (!len) {
    download(`CosmicRay4ch_${isDemo() ? 'DEMO_' : ''}SD_${x.name}`, new Blob(x.parts, { type: 'text/plain' }));
    S.sd.msg = t('sdDone', { f: x.name, b: fmtBytes(x.off) }); notice(S.sd.msg, false);
    sdAbort(); renderSd(); return;
  }
  x.parts.push(bytes); x.off += len; x.tries = 0;
  sdReq(); renderSd();
}
function onSdErr(why) {
  if (S.sd.xfer) { sdFail(why); return; }
  S.sd.msg = t('sdErr', { m: why }); S.sd.files = null; renderSd();
}

// ---------------------------------------------------------------- tabs
function setTab(tab) {
  const prev = S.tab; S.tab = tab;
  if (prev === 'tune' && tab !== 'tune') autoVthStop();
  renderAutoBanner();
  document.querySelectorAll('#tabs [data-tab]').forEach(b => b.setAttribute('aria-selected', String(b.dataset.tab === tab)));
  document.querySelectorAll('.f4-view').forEach(v => { v.hidden = v.dataset.view !== tab; });
  const slot = tab === 'set' ? $('logSlotSet') : $('logSlotTune');
  if ($('logBox').parentNode !== slot) slot.appendChild($('logBox'));
  if (S.mode && prev !== tab) {
    if (prev === 'tune') send('SET_SCOPE:OFF');          // the board counts again
    if (tab === 'tune' && S.want.on) {
      // the measuring firmware stops counting while the scope runs: ask once a run has events
      const n = S.run ? S.run.nEv[0] + S.run.nEv[1] : 0;
      if (S.fwKind === 'meas' && n > 0 && !confirm(t('scopeStopsRun'))) { S.want.on = false; $('scopeOn').checked = false; }
      else send('SET_SCOPE:ON');
    }
  }
  if (tab === 'tune') { drawSoon(); for (let c = 0; c < 4; c++) renderVscan(c); }
  $('runBanners').hidden = tab !== 'meas' && tab !== 'map';
  if (tab === 'meas' || tab === 'map') renderMeas();
  if (tab === 'set') renderSet();
  scheduleLog();
}

// ---------------------------------------------------------------- demo board (same lines as the firmware)
// legacy = true behaves like fourch_console (tuning only; fourch.html?demo=old), otherwise like firmware/fourch
class DemoBoard {
  constructor(out, legacy) {
    this.out = out;
    this.legacy = !!legacy;
    this.fwName = legacy ? '4ch-console-demo' : '4ch-demo';
    // ---- measuring firmware part
    this.meas = { cmp: false, coin: 100, mask: 15 };
    this.sw = { SD: true, OLED: true, LED: true, BUZZER: false, VIB: true, FIT: false, AUTOVTH: true, AUTOTHR: true }; this.thrK = 10; this.alarmDemo = true;
    this.beep = [500, 4000, 25]; this.vib = [20, 120]; this.led = [24, 80, 'FLAT', 1];
    this.test = { left: 0, ms: 100, next: 0 };
    this.evRate = [0, 0, 1.5, 3]; this.coinRate = 0.12;   // events/s per channel (CH3 / CH4 have SiPMs); CH3+CH4 together /s
    this.gain = [1, 1, 1, 0.85];
    this.evT0 = performance.now(); this.lastMeas = this.evT0; this.dtot = 0; this.nextHv = this.evT0 + 15000; this.evN = 0;
    this.env = [26.5, 22.7, 1015.8];
    this.pc = null;
    this.sdFiles = { 'LOG0002.TXT': this.fakeLog(), 'LOG0003.TXT': '' }; this.sdCur = 'LOG0003.TXT';
    this.cfg = [0, 1, 2, 3].map(() => ({ vth: 2000, ofs: 1591, thr: 400 }));
    this.sc = { on: false, free: false, src: 'ANY', mask: 15, rate: 5, rearm: 8, logic: 'OR', win: 200 };
    this.base0 = [122, 108, 145, 54];            // ADC counts at OFS 1591 (from the real board, 2026-12-18)
    this.sd = [2, 2, 40, 22];                    // CH3 / CH4 have a SiPM (dark pulses)
    this.rate = [0, 0, 9, 4];                    // pulses per second over the software threshold
    this.edges = [0, 0, 0, 0]; this.swc = [0, 0, 0, 0]; this.n = 0; this.t0 = performance.now(); this.lastWf = 0;
    this.vs = null;
    this.timer = setInterval(() => this.tick(), 50);
    this.stTimer = setInterval(() => this.status(), 500);
    setTimeout(() => this.boot(), 50);
  }
  boot() {
    this.out(`### FMT:4 BOARD:4ch FW:${this.fwName}  (simulated board)`);
    if (this.legacy) return;
    this.out('### SD: logging to /LOG0003.TXT (demo)');
    this.setup(true);
    this.out('### OLED not found, BME280 found');
  }
  outSd(s) { this.out(s); if (this.sw.SD && this.sdCur) this.sdFiles[this.sdCur] += s + '\n'; }
  setup(toSd) {
    const o = s => toSd ? this.outSd(s) : this.out(s), M = this.meas;
    o(`### FMT:4 BOARD:4ch FW:${this.fwName}`);
    o(`### Settings: trigger ${M.cmp ? 'CMP' : 'ADC'}, COIN_WIN ${M.coin} us, channels 0x${M.mask.toString(16).toUpperCase()}, dead time ${this.dead ?? 300} us, HV 28.70 V`);
    this.cfg.forEach((x, c) => o(`### CH${c + 1}: VTH ${x.vth.toFixed(1)} mV, OFS ${x.ofs.toFixed(1)} mV, THR ${x.thr} counts`));
    o(EV_HEADER);
  }
  fakeLog() {                                  // an older log file on the fake SD card
    const L = ['### FMT:4 BOARD:4ch FW:4ch-demo', '### Settings: trigger ADC, COIN_WIN 100 us, channels 0xF, dead time 300 us, HV 28.70 V',
      ...[1, 2, 3, 4].map(c => `### CH${c}: VTH 2000.0 mV, OFS 1591.0 mV, THR 400 counts`), EV_HEADER];
    let tt = 0;
    for (let n = 1; n <= 90; n++) {
      tt += Math.round(-Math.log(Math.random()) * 220000);
      const c = Math.random() < 0.35 ? 2 : 3, h = [0, 0, 0, 0].map(() => Math.round(gauss() * 8)); h[c] = Math.round(this.landau());
      const f = [0, 0, 0, 0]; f[c] = 4; const dt = [-1, -1, -1, -1]; dt[c] = 0;
      L.push(`${n} ${tt} ${h[c]} ${12500 * Math.floor(tt / 15e6)} 26.40 22.80 1015.70 0 0 0 0 0 0 ${1 << c} ${h.join(' ')} ${f.join(' ')} ${dt.join(' ')}`);
    }
    return L.join('\n') + '\n';
  }
  evUs() { return Math.round((performance.now() - this.evT0) * 1000); }
  envTxt() { return this.env.map(x => x.toFixed(2)).join(' '); }
  measLine() { this.out(`MEAS4,${this.meas.cmp ? 'CMP' : 'ADC'},${this.meas.coin},${this.meas.mask}`); }
  devLine() { this.out(`DEV4,0,1,${this.sw.SD ? 1 : 0},${this.sw.SD && this.sdCur ? 1 : 0},${this.sw.SD && this.sdCur ? this.sdCur : '-'}`); }
  testLine() { this.out(`TEST4,${this.test.left},${this.test.ms}`); }
  swLine(k) { this.out(`${k}:${this.sw[k] ? 'ON' : 'OFF'}`); }
  beepLine() { this.out(`BEEP:${this.beep.join(',')}`); }
  vibLine() { this.out(`VIBMS:${this.vib.join(',')}`); }
  ledLine() { this.out(`LEDCFG:${this.led.join(',')}`); }
  timeLine() { this.out(this.pc ? `TIME:${Math.floor((this.pc.ms + performance.now() - this.pc.at) / 1000)} SRC:PC` : 'TIME:0 SRC:NONE'); }
  timeLog() {                                  // "### TIME <t_us> <utc_s> src=PC" at the next whole second
    if (!this.pc) return;
    const utc = this.pc.ms + performance.now() - this.pc.at, next = Math.floor(utc / 1000) + 1;
    this.outSd(`### TIME ${this.evUs() + Math.round((next * 1000 - utc) * 1000)} ${next} src=PC`);
  }
  cfgMeas() {
    this.measLine(); this.devLine(); this.testLine();
    for (const k of SW_KEYS) this.swLine(k);
    this.beepLine(); this.vibLine(); this.ledLine(); this.timeLine();
    this.out('SELFCFG4,ON,24,IDLE,1,86000,OK,0,0'); this.out('THRK:' + this.thrK.toFixed(1)); this.headLines();
  }
  headLines() { for (let c = 0; c < 4; c++) this.out(`HEAD4,${c + 1},OK,${this.base(c).toFixed(1)},52.0,111.0,0.468,76.0,${this.meas.mask >> c & 1}`); }
  setSd(on) {
    if (on && !this.sw.SD) {
      const idx = Math.max(0, ...Object.keys(this.sdFiles).map(n => +(n.match(/^LOG(\d+)\.TXT$/) || [0, 0])[1])) + 1;
      this.sw.SD = true; this.sdCur = `LOG${String(idx).padStart(4, '0')}.TXT`; this.sdFiles[this.sdCur] = '';
      this.out(`### SD: logging to /${this.sdCur} (demo)`); this.setup(true); this.timeLog(); this.devLine();
    } else if (!on && this.sw.SD) {
      this.out('### SD: logging stopped (SET_SD:OFF)'); this.sw.SD = false; this.sdCur = null; this.devLine();
    }
  }
  sdList() {
    if (!this.sw.SD) { this.out('SDERR:no card (SD is OFF or not mounted)'); return; }
    const names = Object.keys(this.sdFiles).sort();
    for (const n of names) this.out(`SDFILE:${n} ${new TextEncoder().encode(this.sdFiles[n]).length}`);
    this.out(`SDLIST:END ${names.length} current=${this.sdCur || '-'}`);
  }
  sdRead(arg) {
    if (!this.sw.SD) { this.out('SDERR:no card (SD is OFF or not mounted)'); return; }
    const k = arg.lastIndexOf(','), name = arg.slice(0, k), off0 = +arg.slice(k + 1);
    if (k < 1 || !/^\d+$/.test(arg.slice(k + 1))) { this.out('SDERR:bad arguments'); return; }
    if (!(name in this.sdFiles)) { this.out('SDERR:cannot open file'); return; }
    const all = new TextEncoder().encode(this.sdFiles[name]), off = Math.min(off0, all.length);
    const b = all.subarray(off, off + 2048);
    let hex = ''; for (const x of b) hex += (x < 16 ? '0' : '') + x.toString(16);
    this.out(`SDDATA:${name} ${off} ${b.length} ${crc32(b).toString(16).padStart(8, '0')} ${hex}`);
  }
  // the commands of the measuring firmware; false = not one of them
  cmdMeas(c, u) {
    let m;
    if (u === 'RESET') {
      this.evT0 = this.lastMeas = performance.now(); this.dtot = 0; this.evN = 0;
      this.out('RESET:OK'); this.setup(true); this.timeLog();
    }
    else if ((m = u.match(/^SET_TRIG_SRC:(ADC|CMP)$/))) { this.meas.cmp = m[1] === 'CMP'; this.measLine(); }
    else if (u.startsWith('SET_COIN:')) { const w = Math.trunc(+u.slice(9)); if (w >= 10 && w <= 20000) this.meas.coin = w; this.measLine(); }
    else if (u.startsWith('SET_CH_MASK:')) { const k = Math.trunc(+u.slice(12)); if (k >= 0 && k <= 15) this.meas.mask = k; this.measLine(); }
    else if (u === 'GET_MEAS') this.measLine();
    else if (u.startsWith('SET_RAW4:') || u === 'GET_RAW4' || u.startsWith('SET_RAW4N:')) {   // demo of build o: RAW4 diagnostics
      this.rawS = this.rawS || { mode: 'OFF', n: 1, noise: 0, seen: 0, q: 0, sent: 0 };
      if (u.startsWith('SET_RAW4N:')) this.rawS.noise = Math.max(0, Math.min(3600, Math.trunc(+u.slice(10)) || 0));
      else if (u.startsWith('SET_RAW4:')) { const a = u.slice(9); if (a === 'OFF' || a === 'ALL') this.rawS.mode = a; else { const k = Math.trunc(+a); if (k >= 2 && k <= 10000) { this.rawS.mode = 'EVERY'; this.rawS.n = k; } } }
      this.out(`RAWCFG4,${this.rawS.mode},${this.rawS.n},${this.rawS.noise}`);
      this.out(`RAWSTAT4,${this.rawS.seen},${this.rawS.q},${this.rawS.sent},0,0,0,0,0`);
    }
    else if (u.startsWith('TEST_PULSE:')) {
      const [a, b] = u.slice(11).split(','), n = Math.trunc(+a), ms = b == null ? 100 : Math.trunc(+b);
      if (n >= 1 && n <= 100000 && ms >= 15 && ms <= 60000) this.test = { left: n, ms, next: performance.now() };
      else this.out('### TEST_PULSE:<n 1..100000>[,<ms 15..60000>]');
      this.testLine();
    }
    else if (u === 'TEST_STOP') { this.test.left = 0; this.testLine(); }
    else if (u === 'AUTO_VTH') {
      this.out('AUTOVTH4_BEGIN');
      const res = [171, 159, 90, 100];
      res.forEach((v, k) => setTimeout(() => { this.cfg[k].vth = v; this.out(`AUTOVTH4,${k + 1},${v - 20},${v},OK,1`); this.out(`CFG4,${k + 1},${v}.0,${this.cfg[k].ofs}.0,${this.cfg[k].thr}`); }, 1200 * (k + 1)));
      setTimeout(() => this.out('AUTOVTH4_END,15,5000,0,all-ok'), 1200 * 5);
    }
    else if (u === 'AUTO_THR') {
      this.out('AUTOTHR4_BEGIN');
      setTimeout(() => {
        for (let c = 0; c < 4; c++) { const b = this.base(c), q = this.thrK * this.sd[c], old = this.cfg[c].thr; this.cfg[c].thr = Math.round(b + Math.max(150, q)); this.out(`AUTOTHR4,${c + 1},${b.toFixed(1)},${this.sd[c].toFixed(1)},${this.cfg[c].thr},${q > 150 ? 'OK' : 'MIN'},${old},40001`); }
        this.out(`AUTOTHR4_END,15,${this.thrK.toFixed(1)},0,all-set`);
        this.cfg.forEach((x, c) => this.out(`CFG4,${c + 1},${x.vth.toFixed(1)},${x.ofs.toFixed(1)},${x.thr}`)); this.cmdMeas('RESET', 'RESET');
      }, 2000);
    }
    else if (u.startsWith('SET_THR_K:') || u === 'GET_THR_K') { const k = +u.slice(10); if (k >= 4 && k <= 20) this.thrK = k; this.out('THRK:' + this.thrK.toFixed(1)); }
    else if (u === 'GET_HEADS') this.headLines();
    else if (u === 'SELFTEST') {
      this.out('SELF4_BEGIN,CMD,400,40');
      setTimeout(() => { for (let c = 1; c <= 4; c++) this.out(`SELF4,${c},111.20,3.60,${this.base(c - 1).toFixed(1)},52.00,400,110.00,${this.base(c - 1).toFixed(1)},52.00,10.0,OK,0`); this.out('SELF4_END,OK,0,0,28.70,28.70,26.50,26.50,1015.80,16800'); this.headLines(); }, 3000);
    }
    else if (u === 'GET_ALARMS' || u === 'ALARMS_CLEAR') {
      if (u === 'ALARMS_CLEAR') this.alarmDemo = false; else if (this.alarmDemo) this.out('ALARM4,LOG,1,RATE,-,451.9,0,29.0,0,1.2,117.7,1.6');
      this.out(`ALARMCFG4,${this.alarmDemo ? 1 : 0},NORMAL,-,FLASH,1`);
    }
    else if (u === 'AUTO_VTH_STOP') { this.out('AUTOVTH4_END,0,0,1,stopped'); }
    else if (u === 'AUTOVTH_STATE') { this.out('AUTOVTH4_STATE,IDLE,0,0,15,0,OK,all-ok,0,0,5000,1'); }
    else if ((m = u.match(/^(SET|GET)_(SD|OLED|LED|BUZZER|VIB|FIT|AUTOVTH|AUTOTHR)(?::(ON|OFF))?$/))) {
      if (m[1] === 'SET' && m[3]) { if (m[2] === 'SD') this.setSd(m[3] === 'ON'); else this.sw[m[2]] = m[3] === 'ON'; }
      this.swLine(m[2]);
    }
    else if (u.startsWith('SET_BEEP:')) {
      const v = u.slice(9).split(',').map(x => Math.trunc(+x));
      if (v.length >= 2 && v[0] >= 50 && v[1] > v[0] && v[1] <= 20000) { this.beep[0] = v[0]; this.beep[1] = v[1]; if (v.length >= 3 && v[2] >= 1 && v[2] <= 500) this.beep[2] = v[2]; }
      this.beepLine();
    }
    else if (u === 'GET_BEEP' || u === 'BEEP_TEST') this.beepLine();
    else if ((m = u.match(/^SET_LED_(LEVEL|MS|MIN|MODE):(\w+)$/))) {
      const v = m[1] === 'MODE' ? m[2] : Math.trunc(+m[2]);
      if (m[1] === 'LEVEL' && v >= 1 && v <= 64) this.led[0] = v;
      else if (m[1] === 'MS' && v >= 20 && v <= 2000) this.led[1] = v;
      else if (m[1] === 'MODE' && (v === 'FLAT' || v === 'HEIGHT')) this.led[2] = v;
      else if (m[1] === 'MIN' && v >= 1 && v <= 4) this.led[3] = v;
      this.ledLine();
    }
    else if (u === 'GET_LEDCFG' || u === 'LED_TEST') this.ledLine();
    else if (u.startsWith('SET_VIB_MS:')) {
      const v = u.slice(11).split(',').map(x => Math.trunc(+x));
      if (v.length === 2 && v[0] >= 1 && v[1] >= v[0] && v[1] <= 2000) this.vib = v;
      this.vibLine();
    }
    else if (u === 'GET_VIB_MS' || u === 'VIB_TEST') this.vibLine();
    else if (u.startsWith('SET_TIME:')) {
      const ms = +c.trim().slice(9);
      if (ms >= 1577836800000 && ms < 4102444800000) { this.pc = { ms, at: performance.now() }; this.timeLog(); }
      this.timeLine();
    }
    else if (u === 'GET_TIME') this.timeLine();
    else if (u === 'GET_DEV') this.devLine();
    else if (u === 'SD_LIST') this.sdList();
    else if (u.startsWith('SD_READ:')) this.sdRead(c.trim().slice(8));
    else return false;
    return true;
  }
  landau() {                                   // pulse heights above the baseline, counts: Moyal (Landau-like) + a low tail
    if (Math.random() < 0.3) return 280 - 220 * Math.log(Math.random());
    const z = gauss(); return 650 + 110 * -Math.log(z * z + 1e-12);
  }
  // events of the measuring firmware, from real elapsed time (timers run slow in a hidden tab)
  measTick() {
    const now = performance.now(), a = this.lastMeas; this.lastMeas = now;
    if (this.legacy) return;
    const dtS = Math.min(120, (now - a) / 1000), evs = [];
    while (this.test.left > 0 && this.test.next <= now) {      // the TEST train runs with the scope on too (nothing counted then)
      if (this.test.next >= a) evs.push({ t: this.test.next, test: true });
      this.test.next += this.test.ms;
      if (--this.test.left === 0) this.testLine();
    }
    if (this.sc.on) { this.dtot += (now - a) * 1000; return; }   // scope time is dead time
    if (now >= this.nextHv) { this.dtot += 12500; this.nextHv = now + 15000; }   // HV read every 15 s
    for (let c = 0; c < 4; c++) { const n = poisson(this.evRate[c] * dtS); for (let k = 0; k < n; k++) evs.push({ t: a + Math.random() * (now - a), m: 1 << c }); }
    const nb = poisson(6 * dtS); for (let k = 0; k < nb; k++) evs.push({ t: a + Math.random() * (now - a), m: 15, cube: Math.floor(Math.random() * 9) });
    const nc = poisson(this.coinRate * dtS); for (let k = 0; k < nc; k++) evs.push({ t: a + Math.random() * (now - a), m: 12 });
    evs.sort((x, y) => x.t - y.t);
    for (const e of evs) this.event(e);
  }
  event(e) {
    const M = this.meas, h = [0, 0, 0, 0], f = [0, 0, 0, 0], dt = [-1, -1, -1, -1];
    let mask = 0;
    const cube = e.cube == null ? null : (() => {       // 0-3 along CH1 - CH3, 4-7 along CH2 - CH4, 8 = centre
      const E = 1100 - 500 * Math.log(Math.random()), r = [.76, .36, -.38, -.74][e.cube % 4], v = [0, 0, 0, 0], i = e.cube < 4 ? 0 : 1;
      if (e.cube === 8) v.fill(E / 3); else { v[i] = E * (1 + r) / 2; v[i + 2] = E * (1 - r) / 2; }
      return v.map(x => Math.round(x + gauss() * 65));
    })();
    for (let c = 0; c < 4; c++) {
      const sat = 4095 - Math.round(this.base(c));
      if (e.test) h[c] = Math.round(900 * this.gain[c] + gauss() * 15);
      else if (e.m & (1 << c)) h[c] = Math.min(sat, cube ? cube[c] : Math.round(this.landau() * this.gain[c]));
      else { h[c] = Math.round(gauss() * (this.sd[c] > 10 ? 12 : 3)); continue; }
      const fires = M.cmp ? this.cmpFires(c, h[c] * 0.84) : this.base(c) + h[c] > this.cfg[c].thr;
      if (!(M.mask & (1 << c)) || !fires) continue;
      mask |= 1 << c;
      if (h[c] >= sat) f[c] |= 2;
      if (Math.random() < 0.8) f[c] |= 4;
      if (Math.random() < 0.005) f[c] |= 1;
    }
    if (!mask) return;
    const trig = [0, 1, 2, 3].filter(c => mask & (1 << c));
    const c0 = e.test ? trig[0] : trig[Math.floor(Math.random() * trig.length)];
    for (const c of trig) dt[c] = c === c0 ? 0 : 12 * ((c - c0 + 4) % 4) + (e.test ? 0 : 48 * Math.floor(Math.random() * 2));
    if (e.test) for (let c = 0; c < 4; c++) f[c] |= 8;
    this.evN++;
    const hmax = Math.max(...trig.map(c => h[c]));
    this.outSd(`${this.evN} ${Math.round((e.t - this.evT0) * 1000)} ${hmax} ${Math.round(this.dtot)} ${this.envTxt()} 0 0 0 0 0 0 ${mask} ${h.join(' ')} ${f.join(' ')} ${dt.join(' ')}`);
    if (this.rawS && this.rawS.mode !== 'OFF') {   // demo RAW4: 24 rounds x 4 channels of baseline + the pulse shape (DEMO data, not a measurement)
      this.rawS.seen++;
      if (this.rawS.mode === 'ALL' || this.rawS.seen % this.rawS.n === 1) {
        const w = [];
        for (let r = 0; r < 24; r++) for (let c = 0; c < 4; c++) { const k = r - 12, x = k < 0 ? 0 : (k / 1) * Math.exp(1 - k); w.push(Math.round(100 + gauss() * 2 + (mask >> c & 1 ? h[c] * x : 0))); }
        const rd = [0, 1, 2, 3].map(c => (mask >> c & 1) ? Math.max(0, Math.round(dt[c] / 48)) : 99);
        this.outSd(`RAW4,${this.evN},demo0000,0,1,${Math.round((e.t - this.evT0) * 1000)},48000,${mask},${rd.join(',')},${5000 + this.evN},12,11,${w.join(',')}`);
        this.rawS.q++; this.rawS.sent++;
      }
      if (this.evN % 20 === 0) this.out(`RAWSTAT4,${this.rawS.seen},${this.rawS.q},${this.rawS.sent},0,0,0,0,0`);
    }
    // demo FIT4: about 4 % above the max method with half its scatter, as measured offline (tools/fit_sim.py)
    if (this.sw.FIT) this.outSd(`FIT4,${this.evN},${h.map(x => (x * 1.04 + gauss() * 2).toFixed(1)).join(',')},${[0, 1, 2, 3].map(c => (dt[c] < 0 ? 0 : dt[c]) + 60 + Math.round(gauss() * 10)).join(',')}`);
  }
  stop() { clearInterval(this.timer); clearInterval(this.stTimer); }
  ms() { return Math.round(performance.now() - this.t0); }
  base(c) { return this.base0[c] + (this.cfg[c].ofs - 1591) * 0.11; }   // what OFS is meant to do (about +0.11 count per mV)
  mvOf(raw) { return raw * 0.84 + 0; }
  cfgLine(c) { const x = this.cfg[c]; this.out(`CFG4,${c + 1},${x.vth.toFixed(1)},${x.ofs.toFixed(1)},${x.thr}`); }
  geom() { const nch = [0, 1, 2, 3].filter(c => this.sc.mask & (1 << c)).length; const PRE = [0, 32, 20, 14, 12], TOT = [0, 161, 100, 70, 56]; return { nch, npre: PRE[nch], ntot: TOT[nch], periodNs: 12000 * nch }; }
  scopeLine() { const g = this.geom(); const s = this.sc; this.out(`SCOPE4,${s.on ? 1 : 0},${s.free ? 'FREE' : 'NORMAL'},${s.src},${s.mask},${s.rate},${s.rearm},${g.periodNs},${g.npre},${g.ntot}` + (this.legacy ? '' : `,${s.logic},${s.win}`)); }
  pruneSrc() {                                   // sources of channels that are not shown can never fire; empty = ANY
    const keep = (this.sc.mask & 15) | ((this.sc.mask & 15) << 4);
    this.sc.src = maskToList(srcToMask(this.sc.src) & keep).join('+') || 'ANY';
  }
  cmd(c) {
    const u = c.trim().toUpperCase(); let m;
    if (!this.legacy && this.cmdMeas(c, u)) return;
    const ver = `VER4,${this.fwName},1,1,0,1`;
    if (u === 'PING') this.out('PONG');
    else if (u === 'GET_VER') { this.out(`### FMT:4 BOARD:4ch FW:${this.fwName}`); this.out(ver); }
    else if (u === 'DAC_PROBE') { this.out('### DAC map: 0x60 = CH1/CH2, 0x61 = CH3/CH4 (as designed) (demo)'); this.out(ver); }
    else if (u.startsWith('SET_DEAD:')) { this.dead = Math.max(0, Math.min(100000, Math.round(+u.slice(9)) || 0)); this.out('DEAD4,' + this.dead); }
    else if (u === 'GET_CFG') {
      for (let k = 0; k < 4; k++) this.cfgLine(k); this.out('DEAD4,' + (this.dead ?? 300)); this.scopeLine(); this.out('CAL4,' + Array.from({ length: 17 }, (_, k) => (Math.min(4095, k * 256) * 0.84).toFixed(1)).join(',')); this.out(ver);
      if (!this.legacy) this.cfgMeas();
    }
    else if ((m = u.match(/^SET_(VTH|OFS|THR):([1-4]),([-\d.]+)$/))) {
      const k = +m[2] - 1, v = +m[3];
      if (m[1] === 'VTH') this.cfg[k].vth = clamp(v, 0, 2047.5); else if (m[1] === 'OFS') this.cfg[k].ofs = clamp(v, 0, 2047.5); else this.cfg[k].thr = Math.round(clamp(v, 1, 4095));
      this.cfgLine(k);
    }
    else if (u.startsWith('SET_SCOPE:')) {
      this.measTick();                         // dead time up to now belongs to the old state
      this.sc.on = /ON|1/.test(u.slice(10));
      this.out('### SCOPE: ' + (this.legacy ? (this.sc.on ? 'ON' : 'OFF') : this.sc.on ? 'ON (counting paused; the scope time is dead time)' : 'OFF (counting again)'));
      this.scopeLine();
    }
    else if (u.startsWith('SET_SCOPE_CH:')) { let mk = 0; for (const x of u.slice(13).split(',')) if (+x >= 1 && +x <= 4) mk |= 1 << (+x - 1); if (mk) { this.sc.mask = mk; this.pruneSrc(); } this.scopeLine(); }
    else if (u.startsWith('SET_SCOPE_TRIG:')) { this.sc.free = u.endsWith('FREE'); this.scopeLine(); }
    else if (u.startsWith('SET_SCOPE_SRC:')) {
      const a = u.slice(14); let mk = srcToMask(a);
      if (this.legacy) mk &= -mk;                // the old firmware knows one source only
      if (/ANY/.test(a) || mk) { this.sc.src = mk && !/ANY/.test(a) ? maskToList(mk).join('+') : 'ANY'; this.pruneSrc(); }
      this.scopeLine();
    }
    else if (!this.legacy && u.startsWith('SET_SCOPE_LOGIC:')) { const a = u.slice(16); if (a === 'OR' || a === 'AND') this.sc.logic = a; this.scopeLine(); }
    else if (!this.legacy && u.startsWith('SET_SCOPE_WIN:')) { const w = Math.round(+u.slice(14)); if (w >= 10 && w <= 20000) this.sc.win = w; this.scopeLine(); }
    else if (u.startsWith('SET_SCOPE_RATE:')) { const r = +u.slice(15); if (r >= 1 && r <= 20) this.sc.rate = r; this.scopeLine(); }
    else if ((m = u.match(/^VSCAN:([1-4]),([-\d.]+),([-\d.]+),([\d.]+)(?:,(\d+))?$/))) {
      const k = +m[1] - 1, a = +m[2], b = +m[3], st = (b >= a ? 1 : -1) * Math.abs(+m[4]);
      this.vs = { k, v: a, b, st, next: performance.now() + 300, dw: +(m[5] || 30) };
    }
    else if (u === 'VSCAN_STOP') { if (this.vs) this.out(`VSCAN4_END,${this.vs.k + 1}`); this.vs = null; }
    else if (u === 'DAC_READ') {
      for (let d = 0; d < 2; d++) for (let ch = 0; ch < 4; ch++) {
        const k = d * 2 + (ch & 1), mv = ch < 2 ? this.cfg[k].vth : this.cfg[k].ofs;
        this.out(`DACREAD 0x6${d} ch${'ABCD'[ch]} (${ch < 2 ? 'VTH' : 'OFS'}${k + 1}) REG code=${Math.round(mv * 2)} (${mv.toFixed(1)} mV) vref=int pd=0 gain=x1 | EE code=0`);
      }
    }
    else if (u === 'SAVE_CFG') this.out('### SAVE_CFG: VTH / OFS / THR of CH1-4 saved; used at the next boot. (demo: nothing is saved)');
    else if (u === 'RESET_CFG') {
      this.cfg = [0, 1, 2, 3].map(() => ({ vth: 2000, ofs: 1591, thr: 400 })); for (let k = 0; k < 4; k++) this.cfgLine(k);
      this.dead = 300; this.out('DEAD4,300');
      if (!this.legacy) {
        this.meas = { cmp: false, coin: 100, mask: 15 }; this.sw.OLED = this.sw.LED = this.sw.VIB = true; this.sw.BUZZER = false;
        this.beep = [500, 4000, 25]; this.vib = [20, 120]; this.led = [24, 80, 'FLAT', 1]; this.measLine(); this.ledLine();
      }
      this.out('### RESET_CFG: flash cleared, VTH 2000 / OFS 1591 / THR 400 on all channels.');
    }
    else if (u === 'HELP') {
      this.out('### (demo) GET_VER GET_CFG PING SET_VTH/OFS/THR:<n>,<v> SET_DEAD:<us> SET_SCOPE... VSCAN:<n>,<from>,<to>,<step>[,<ms>] DAC_READ SAVE_CFG RESET_CFG');
      if (!this.legacy) this.out('### (demo) RESET SET_TRIG_SRC:ADC/CMP SET_COIN:<us> SET_CH_MASK:<0-15> TEST_PULSE:<n>[,<ms>] TEST_STOP SET_SD/OLED/LED/BUZZER/VIB:ON/OFF SET_BEEP:<min>,<max>[,<ms>] BEEP_TEST SET_VIB_MS:<min>,<max> VIB_TEST SET_TIME:<unix ms> GET_TIME SD_LIST SD_READ:<name>,<off> GET_DEV GET_MEAS');
    }
    else if (u.startsWith('GET_SCOPE')) this.scopeLine();
    else this.out('### unknown command: ' + c + ' (HELP)');
  }
  heightMv() { return 40 + 600 * Math.pow(Math.random(), 2.2); }   // pulse heights after the shaper, mV
  cmpFires(c, hMv) { const bm = this.mvOf(this.base(c)); return bm + hMv * 1.6 > this.cfg[c].vth; }
  tick() {
    this.measTick();
    const dt = 0.05;
    let trig = null;
    let fs = 0; const hitsNow = {};                 // sources that fired in this tick (bit 0-3 ADC, 4-7 comparator) and the pulses behind them
    const arm = this.sc.on && !this.sc.free;
    const reg = (c, h, raw) => {
      if (!(this.sc.mask & (1 << c))) return;
      const a = this.base(c) + raw > this.cfg[c].thr, k = this.cmpFires(c, h);
      if (!a && !k) return;
      fs |= (a ? 1 << c : 0) | (k ? 1 << (4 + c) : 0);
      if (!hitsNow[c] || raw > hitsNow[c].raw) hitsNow[c] = { raw, cmp: k };
    };
    for (let c = 0; c < 4; c++) {
      const bm = this.mvOf(this.base(c));
      if (this.cfg[c].vth < bm) continue;           // comparator stuck high: no edges
      for (let k = 0; k < 3; k++) if (Math.random() < this.rate[c] * dt / 3 * 1.5) {
        const h = this.heightMv();
        const raw = h / 0.84;
        if (this.cmpFires(c, h)) this.edges[c]++;
        const sampled = !this.sc.on || (this.sc.mask & (1 << c));
        if (sampled && this.base(c) + raw > this.cfg[c].thr && this.base(c) < this.cfg[c].thr) this.swc[c]++;
        if (arm) reg(c, h, raw);
      }
    }
    // now and then a particle crosses every channel at once (so that AND has something to find)
    if (arm && Math.random() < 0.1) for (let c = 0; c < 4; c++) { const h = this.heightMv(); reg(c, h, h / 0.84); }
    if (arm && fs) {
      const m = srcToMask(this.sc.src), sel = m || (this.sc.mask & 15);
      const and = !!m && !this.legacy && this.sc.logic === 'AND' && maskToList(sel).length >= 2;
      if (and ? (fs & sel) === sel : (fs & sel) !== 0) {
        const c0 = Object.keys(hitsNow).map(Number).find(c => sel & ((1 << c) | (1 << (c + 4))));
        if (c0 != null) trig = { c: c0, raw: hitsNow[c0].raw, cmp: hitsNow[c0].cmp, hits: hitsNow, code: and ? 1000 + sel : (sel & (1 << c0) ? c0 : 10 + c0) };
      }
    }
    if (this.vs && performance.now() >= this.vs.next) {
      const s = this.vs, bm = this.mvOf(this.base(s.k));
      const x = (s.v - bm) / 3, duty = 1 / (1 + Math.exp(x));
      const e = s.v > bm ? Math.round(this.rate[s.k] * s.dw / 1000 * Math.exp(-(s.v - bm) / 150) * 3) : 0;
      this.out(`VSCAN4,${s.k + 1},${s.v.toFixed(1)},${duty.toFixed(3)},${e}`);
      s.v += s.st; s.next = performance.now() + s.dw + 10;
      if ((s.st > 0) ? s.v > s.b + 0.01 : s.v < s.b - 0.01) { this.out(`VSCAN4_END,${s.k + 1}`); this.vs = null; }
    }
    if (!this.sc.on) return;
    const now = performance.now();
    if (now - this.lastWf < 1000 / this.sc.rate) return;
    if (this.sc.free) this.wf(null);
    else if (trig) this.wf(trig);
    else return;
    this.lastWf = now;
  }
  wf(trig) {
    const g = this.geom(), dtUs = g.periodNs / 1000, tau = 47;
    const chs = [0, 1, 2, 3].filter(c => this.sc.mask & (1 << c));
    let cmpMask = 0; const vals = [];
    for (const c of chs) {
      const b = this.base(c), sd = Math.min(this.sd[c], 6);
      let amp = 0, t0 = 0;
      const hit = trig && (trig.hits ? trig.hits[c] : trig.c === c ? { raw: trig.raw, cmp: trig.cmp } : null);
      if (hit) { amp = hit.raw; t0 = -dtUs * 0.5; if (hit.cmp) cmpMask |= 1 << c; }
      else if (Math.random() < 0.08 * (this.rate[c] > 0)) { amp = this.heightMv() / 0.84 * 0.5; t0 = (Math.random() - 0.3) * g.ntot * dtUs; }
      for (let i = 0; i < g.ntot; i++) {
        const tt = (i - g.npre) * dtUs - t0 + 1;
        let v = b + gauss() * sd + (this.rate[c] ? gauss() * this.sd[c] * 0.4 : 0);
        if (amp && tt > 0) v += amp * (tt / tau) * Math.exp(1 - tt / tau);
        vals.push(Math.round(clamp(v, 0, 4095)));
      }
    }
    this.n++;
    this.out(`WF4,${this.n},${this.ms()},${g.npre},${g.ntot},${g.periodNs},${this.sc.mask},${trig ? trig.code : 99},${cmpMask},${vals.join(',')}`);
  }
  status() {
    const lv = this.cfg.reduce((m, x, c) => m | ((x.vth < this.mvOf(this.base(c))) ? 1 << c : 0), 0);
    const base = [0, 1, 2, 3].map(c => (!this.sc.on || (this.sc.mask & (1 << c))) ? (this.base(c) + gauss() * 0.3).toFixed(1) : '-1');
    const sd = [0, 1, 2, 3].map(c => base[c] === '-1' ? '-1' : this.sd[c].toFixed(1));
    const duty = [0, 1, 2, 3].map(c => (lv & (1 << c)) ? '1.000' : '0.000');
    this.out(`ST4,${this.ms()},${this.sc.on ? 1 : 0},28.70,${lv},${this.edges.join(',')},${this.swc.join(',')},${base.join(',')},${sd.join(',')},${duty.join(',')}`);
    if (this.legacy) return;
    this.measTick();
    const s = performance.now() / 1000;
    this.env = [26.5 + 0.3 * Math.sin(s / 300), 22.7 + 0.5 * Math.sin(s / 500), 1015.8 + 0.2 * Math.sin(s / 900)];
    this.out(`RUN4,${this.evN},${this.evUs()},${Math.round(this.dtot)},${this.sc.on ? 0 : 1},0,0,${this.env.map(x => x.toFixed(2)).join(',')},28.70,48000.2`);
  }
}
function gauss() { let u = 0, v = 0; while (!u) u = Math.random(); while (!v) v = Math.random(); return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * v); }
function poisson(lam) {
  if (!(lam > 0)) return 0;
  if (lam > 50) return Math.max(0, Math.round(lam + Math.sqrt(lam) * gauss()));
  const L = Math.exp(-lam); let k = 0, p = 1;
  do { k++; p *= Math.random(); } while (p > L);
  return k - 1;
}

function startDemo() {
  if (S.mode) return;
  if (!okToDiscard()) return;
  S.mode = 'demo';
  const legacy = new URLSearchParams(location.search).get('demo') === 'old';   // fourch.html?demo=old: the tuning-only firmware
  S.demo = new DemoBoard(line => setTimeout(() => onLine(line), 0), legacy);
  onConnected();
}

// ---------------------------------------------------------------- wiring
function init() {
  setInterval(renderState, 1000);
  S.run = newRun();
  buildChips(); buildChannels(); buildSrc(); buildHists();
  $('btnUsb').onclick = connectUsb;
  $('btnDemo').onclick = startDemo;
  $('btnDisc').onclick = async () => { if (S.save.fh) { if (!confirm(t('recStopAsk'))) return; await recStop(); } disconnect(); };
  $('btnDemoEnd').onclick = disconnect; $('mAlarmOk').onclick = healthAccept; $('mLostX').onclick = () => { $('mLost').hidden = true; };
  $('recStop').onclick = recStop; $('recGo').onclick = recGo; $('recCancel').onclick = () => $('recDlg').close();
  [...$('recSrcSeg').children].forEach(b => { b.onclick = () => { recSrc = b.dataset.v; renderRecDlg(); }; });
  setInterval(() => { renderRecBar(); renderRecDlg(); }, 1000);
  memoInit();
  $('btnLang').onclick = () => { lang = lang === 'ja' ? 'en' : 'ja'; try { localStorage.setItem('uiLang', lang); } catch (_) {} applyText(); };
  $('scopeOn').onchange = () => { S.want.on = $('scopeOn').checked; if (S.tab === 'tune') send('SET_SCOPE:' + (S.want.on ? 'ON' : 'OFF')); };
  [...$('trigMode').children].forEach(b => b.onclick = () => { S.want.free = b.dataset.v === 'FREE'; send('SET_SCOPE_TRIG:' + b.dataset.v); if (!S.mode) renderScopeCtl(); });
  [...$('logic').children].forEach(b => b.onclick = () => { S.want.logic = b.dataset.v; send('SET_SCOPE_LOGIC:' + b.dataset.v); if (!S.mode) renderScopeCtl(); });
  $('win').onchange = () => { const w = clamp(Math.round(+$('win').value / 10) * 10 || 200, 10, 20000); $('win').value = w; S.want.win = w; send('SET_SCOPE_WIN:' + w); if (!S.mode) renderScopeCtl(); };
  $('rate').onchange = () => { const r = clamp(parseInt($('rate').value) || 5, 1, 20); $('rate').value = r; S.want.rate = r; send('SET_SCOPE_RATE:' + r); };
  $('persist').onchange = () => { const k = Math.max(1, (parseInt($('persist').value) || 0) + 1); while (S.traces.length > k) S.traces.shift(); drawSoon(); };
  $('yMode').onchange = drawSoon; $('showVth').onchange = drawSoon;
  $('btnFreeze').onclick = () => { S.frozen = !S.frozen; $('btnFreeze').textContent = S.frozen ? t('resume') : t('freeze'); };
  $('btnClear').onclick = () => { S.traces = []; S.raw = []; S.nWf = 0; S.nBad = 0; S.stamps = []; S.fired = [[], [], [], []]; $('nWf').textContent = 0; $('nBad').textContent = 0; drawSoon(); for (let c = 0; c < 4; c++) renderCh(c); };
  $('btnSave').onclick = saveWaveforms;
  $('btnDacRead').onclick = () => { S.dac = []; send('DAC_READ'); };
  $('btnSaveCfg').onclick = () => send('SAVE_CFG');
  // RESET_CFG of the measuring firmware also resets the switches but reports only MEAS4: ask for the rest
  $('btnResetCfg').onclick = () => { if (confirm(t('resetConfirm'))) { send('RESET_CFG'); if (S.fwKind === 'meas') send('GET_CFG'); } };
  $('btnAutoVth').onclick = autoVth;
  $('mHeadOk').onclick = () => { S.bd.hide = headChs('NOHEAD').join(); renderHead(); };
  $('sThrKSet').onclick = () => { const k = Math.round(+$('sThrK').value * 10) / 10; if (k >= 4 && k <= 20) send('SET_THR_K:' + k); else setIdle($('sThrK'), S.bd.k); };
  $('sAthrGo').onclick = () => { if (confirm(t('athAsk') + ' ' + t('resetConfirm2'))) send('AUTO_THR'); };
  $('sSelfGo').onclick = () => send('SELFTEST');
  $('sAlGet').onclick = () => { S.bd.alarms.clear(); send('GET_ALARMS'); };
  $('sAlClr').onclick = () => { if (confirm(t('alClrAsk'))) send('ALARMS_CLEAR'); };
  $('btnAutoStop').onclick = () => autoVthStop(true);
  $('aVthGo').onclick = autoVth;
  $('aVthLater').onclick = () => { S.avDismissed = true; renderAutoBanner(); };
  $('sLedLevel').oninput = () => { $('sLedLevelV').textContent = `${$('sLedLevel').value} / 64`; };
  $('sLedSet').onclick = () => {
    const l = Math.round(+$('sLedLevel').value), ms = Math.round(+$('sLedMs').value), n = Math.round(+$('sLedMin').value);
    if (l >= 1 && l <= 64) send('SET_LED_LEVEL:' + l);
    if (ms >= 20 && ms <= 2000) send('SET_LED_MS:' + ms);
    if (n >= 1 && n <= 4) send('SET_LED_MIN:' + n);
  };
  $('sLedLevel').onchange = () => { const l = Math.round(+$('sLedLevel').value); if (l >= 1 && l <= 64) { send('SET_LED_LEVEL:' + l); send('LED_TEST'); } };   // the slider shows the result at once
  [...$('sLedMode').children].forEach(b => { b.onclick = () => send('SET_LED_MODE:' + b.dataset.v); });
  $('sLedTest').onclick = () => send('LED_TEST');
  $('btnSafe').onclick = () => { for (let c = 1; c <= 4; c++) send(`SET_VTH:${c},2000`); };
  $('btnProbe').onclick = () => { document.querySelectorAll('.f4-msg[data-key^="dac"]').forEach(x => x.remove()); send('DAC_PROBE'); };
  $('deadSet').onclick = () => { const v = Math.round(+$('deadN').value); if (isFinite(v) && v >= 0 && v <= 100000) send(`SET_DEAD:${v}`); };
  $('deadN').onkeydown = e => { if (e.key === 'Enter') $('deadSet').click(); };
  ['btnDacRead', 'btnSaveCfg', 'btnResetCfg', 'btnSafe', 'btnProbe', 'deadSet'].forEach(id => $(id).setAttribute('data-need-conn', ''));
  $('btnLogClear').onclick = () => { logLines = []; scheduleLog(); };
  $('cmdForm').onsubmit = e => { e.preventDefault(); const v = $('cmdIn').value.trim(); if (v) send(v); $('cmdIn').value = ''; };
  // ---- tabs, measuring view, settings view
  document.querySelectorAll('#tabs [data-tab]').forEach(b => { b.onclick = () => setTab(b.dataset.tab); });
  $('mGoTune').onclick = () => setTab('tune');
  $('mScopeOff').onclick = () => send('SET_SCOPE:OFF');
  $('mReset').onclick = () => { if (confirm(t('resetConfirm2'))) send('RESET'); };
  S.gainRef = loadGainRef(); $('gnKeep').onclick = keepGain; $('gnDrop').onclick = () => saveGainRef(null); $('gainBox').ontoggle = renderGain;
  $('mSaveLog').onclick = saveLog;
  $('mAuto').onclick = recButton;
  $('mBeep').onchange = () => {
    if (!$('mBeep').checked) return;
    try { audio = audio || new (window.AudioContext || window.webkitAudioContext)(); audio.resume(); } catch (_) { audio = null; }
  };
  $('fmNoTest').onchange = () => { $('mNoTest').checked = $('fmNoTest').checked; renderMeas(); };   // one setting, shown in both tabs
  $('mNoTest').addEventListener('change', () => { $('fmNoTest').checked = $('mNoTest').checked; });
  for (const id of ['mNoTest', 'hBin', 'hMult', 'hLog', 'hY', 'hSrc', 'hRefMode', 'lcWin']) $(id).onchange = () => { lcHover = -1; renderMeas(); };
  for (const id of ['fmWin', 'fmBins', 'fmLog']) $(id).onchange = renderMap;
  $('fmMode').onchange = () => { $('fmMin').value = FM_LIM[$('fmMode').value]; renderMap(); };
  $('fmMin').onchange = () => { const v = clamp(Math.round(+$('fmMin').value || 0), 0, 16000); $('fmMin').value = v; FM_LIM[$('fmMode').value] = v; renderMap(); };
  const fmLayoutApply = () => {            // the four-corner layouts have one definition only (sum of four); the note below follows the layout
    const corner = $('fmLayout').value !== 'side', n = $('fmNote');
    if (corner) $('fmMode').value = 'sum';
    $('fmMode').disabled = corner; $('fmMin').value = FM_LIM[$('fmMode').value];
    n.dataset.t = corner ? 'fmNoteCorner' : 'fmNote'; n.textContent = t(n.dataset.t);
  };
  try { const v = localStorage.getItem('f4fmLayout'); if (v === 'side' || FM_CORNERS[v]) $('fmLayout').value = v; } catch (_) {}
  fmLayoutApply();
  $('fmLayout').onchange = () => { try { localStorage.setItem('f4fmLayout', $('fmLayout').value); } catch (_) {} fmLayoutApply(); renderMap(); };
  $('fmClear').onclick = () => { S.run.fm = newFlood(); renderMap(); };
  $('fmPng').onclick = saveFloodPng;
  $('flood').addEventListener('pointermove', e => { const r = $('flood').getBoundingClientRect(); fmHover = [e.clientX - r.left, e.clientY - r.top]; drawFlood(); });
  $('flood').addEventListener('pointerleave', () => { fmHover = null; drawFlood(); });
  $('hX0').onchange = $('hX1').onchange = () => setZoom(+$('hX0').value, +$('hX1').value);
  $('hXAll').onclick = () => setZoom(0, 4096);
  $('hPeak').onclick = () => { HV.peakMode = !HV.peakMode; $('hPeak').setAttribute('aria-pressed', String(HV.peakMode)); };
  $('hClear').onclick = clearHists;
  $('hCsv').onclick = saveHistCsv;
  $('hPng').onclick = saveHistPng;
  $('hRefHold').onclick = holdRef;
  $('hRefLoad').onclick = () => $('hRefFile').click();
  $('hRefDrop').onclick = () => { S.ref = null; $('hRefMode').value = 'none'; drawHists(); };
  $('hRefFile').onchange = () => { const f = $('hRefFile').files[0]; $('hRefFile').value = ''; if (f) loadRefFile(f); };
  $('lc').addEventListener('pointermove', e => {
    if (!lcView || !lcPts.length) return;
    const x = e.clientX - $('lc').getBoundingClientRect().left;
    let best = -1, bd = 1e9;
    lcPts.forEach((p, i) => { const d = Math.abs(lcView.X((p.s + p.e) / 2) - x); if (d < bd) { bd = d; best = i; } });
    if (best !== lcHover) { lcHover = best; drawLc(); }
  });
  $('lc').addEventListener('pointerleave', () => { lcHover = -1; drawLc(); });
  [...$('sTrigSrc').children].forEach(b => { b.onclick = () => send('SET_TRIG_SRC:' + b.dataset.v); });
  [...$('rawMode').children].forEach(b => { b.onclick = () => { const v = b.dataset.v; send(v === 'EVERY' ? 'SET_RAW4:' + Math.max(2, Math.round(+$('rawN').value || 10)) : 'SET_RAW4:' + v); }; });
  $('rawNoiseSet').onclick = () => send('SET_RAW4N:' + Math.max(0, Math.min(3600, Math.round(+$('rawNoise').value || 0))));
  $('sCoinSet').onclick = () => { const v = Math.round(+$('sCoin').value); if (v >= 10 && v <= 20000) send('SET_COIN:' + v); else notice(t('badCoin'), true, 'badcoin'); };
  $('sCoin').onkeydown = e => { if (e.key === 'Enter') $('sCoinSet').click(); };
  $('sBeepSet').onclick = () => {
    const a = Math.round(+$('sBeepMin').value), b = Math.round(+$('sBeepMax').value), ms = Math.round(+$('sBeepMs').value);
    if (a >= 50 && b > a && b <= 20000 && ms >= 1 && ms <= 500) send(`SET_BEEP:${a},${b},${ms}`); else notice(t('badBeep'), true, 'badbeep');
  };
  $('sBeepTest').onclick = () => send('BEEP_TEST');
  $('sVibSet').onclick = () => {
    const a = Math.round(+$('sVibMin').value), b = Math.round(+$('sVibMax').value);
    if (a >= 1 && b >= a && b <= 2000) send(`SET_VIB_MS:${a},${b}`); else notice(t('badVib'), true, 'badvib');
  };
  $('sVibTest').onclick = () => send('VIB_TEST');
  $('sTimeSet').onclick = () => send('SET_TIME:' + Date.now());
  $('sTestGo').onclick = () => {
    const n = Math.round(+$('sTestN').value), ms = Math.round(+$('sTestMs').value);
    if (n >= 1 && n <= 100000 && ms >= 15 && ms <= 60000) send(`TEST_PULSE:${n},${ms}`); else notice(t('badTest'), true, 'badtest');
  };
  $('sTestStop').onclick = () => send('TEST_STOP');
  $('sSdList').onclick = () => { S.sd.tmp = []; send('SD_LIST'); };
  window.addEventListener('resize', drawSoon);
  window.addEventListener('resize', () => renderMeas());
  setInterval(() => { if (S.mode) renderScopeFoot(S.traces[S.traces.length - 1]); if (S.tab === 'set') renderTestSt(); }, 1000);
  applyText();
  renderScopeCtl();
  setTab('meas');
  draw();
}
init();
