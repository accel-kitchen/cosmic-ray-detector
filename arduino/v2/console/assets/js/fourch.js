// 4ch console (fourch.html): scope over CH1-4 and per-channel VTH / OFS / software trigger level for the
// 4ch board's test firmware (cosmic-ray-detector-4ch: firmware/fourch_console; its header comment is the
// protocol). Self-contained: does not load core.js (the counting console), only its CSS.
'use strict';

const CH_COLORS = ['#2E8BA0', '#C8654E', '#5E7F1F', '#7A5BA6'];
const $ = id => document.getElementById(id);

// ---------------------------------------------------------------- text (ja / en)
const TEXT = {
  ja: {
    tagTest: '試験用', connectUsb: 'USB でつなぐ', demo: 'デモ', disconnect: '切断', backMain: 'ほかの機種',
    intro: '4ch 基板の<b>試験用ファーム</b>（4ch リポジトリの <b>firmware/fourch_console</b>）と話すページです。オシロで 4 チャンネルを見ながら、チャンネルごとに VTH（比較器のしきい値）・OFS（ベースラインの持ち上げ）・ソフトトリガーの水準を変えられます。計数の記録・SD・OLED・LED はありません。v2 / v2.1 のファームはこの基板に書き込まないでください。',
    notConnected: '未接続', connected: '接続中（USB）', demoOn: 'デモ（模擬の基板）', connecting: '接続中…',
    scopeRun: 'オシロを動かす', trigMode: '撮り方', normal: 'トリガー', free: '連続', src: 'トリガー元', rate: '最大', perSec: '本/秒',
    persist: '残像', yAxis: '縦軸', yAuto: '自動', yFull: '0〜4095', showVth: 'VTH の線', freeze: '止める', resume: '再開', clear: 'クリア', save: '波形を保存',
    frames: '波形', period: '1 点', bad: '壊れた行',
    srcAny: '表示中のどれか（ADC）', srcAdc: 'CH{n} の ADC', srcCmp: 'CH{n} の比較器（TRIG）',
    scopeNote: '縦軸は ESP32 の ADC の生の値（0〜4095、右は較正した mV）。波形は整形後（ANA_OUT）。破線はソフトトリガーの水準で、つまんで上下に動かせます。点線の VTH はアンプ出力（整形前）と比べる値なので、パルスの高さは波形と同じではありません（ベースラインとの位置関係だけ見てください）。比較器をトリガー元にしたときの位置は ±0.4 ms ほどずれます。',
    baseline: 'ベースライン', cmpRate: '比較器（TRIG）', swRate: 'ソフトトリガー', duty: 'TRIG が High の割合', cmpInWf: '波形で比較器が反応',
    notSampled: '—（オシロに出していない）', perS: '/s', show: 'オシロに出す',
    vthHint: 'VTH はアンプ出力（整形前）と比べる。比較器が切り替わる点は ADC のベースライン（{b} mV）とずれるので、VTH スキャンで確かめてから決めてください。',
    vthBelow: 'VTH がベースライン（約 {b} mV）より下です。比較器は出しっぱなしになるはずです。',
    storm: '比較器が 10 ms に 300 回を超えて切り替わっています（VTH がノイズの中。SiPM をつないだチャンネルでは暗パルスでも起こる）。ファームはこのチャンネルの割り込みを止めているので、比較器の数はこの間数えていません。VTH を上げてください。',
    vthScanTip: '直前の VTH スキャンで、比較器がノイズで反応していた範囲（High が 2 % 以上、毎秒 200 回超、または割り込み停止）の上端 +20 mV にします。先にスキャンしてください。',
    paused: '止めている（多すぎ）',
    vscanQuiet: 'ノイズで反応する範囲の上端: {v} mV（「静かな点+20」で {w} mV）', vscanNoisyTop: 'スキャンの上端までノイズで反応しています。終了をもっと上にしてください。',
    thrBelow: 'しきい値がベースラインのゆらぎ（3σ）の中にあります。ノイズでトリガーがかかり続けます。',
    thrAuto: 'ベースライン+{d}', vscan: 'VTH を掃引', vscanRun: '掃引する', vscanStop: '中止', from: '開始', to: '終了', step: '刻み', dwell: '1 点の時間',
    vscanLead: 'VTH を少しずつ変え、比較器の出力が High の割合と立ち上がりの数を測ります。比較器が動いていれば、ベースライン付近で割合が 1 から 0 に落ちます。',
    vscanHalf: '50 % を横切る VTH: {v} mV', vscanNoCross: '割合が 0.5 を横切りませんでした（ずっと {s}）。', always0: '0', always1: '1',
    toolsTitle: '基板の設定', toolsLead: '変えた値は基板の電源を切ると消えます。「設定を基板に保存」で、次の起動からその値を使います。',
    dead: '比較器のデッドタイム', deadSet: '設定', rawShort: '生',
    deadLead: '比較器が 1 回立ち上がったら、この時間のあいだの次の立ち上がりは数えません（1 個のパルスでバタつく分を 1 回にまとめる）。0 で無効。カードの「比較器」の数・比較器トリガー・掃引に効きます。かっこ内の「生」はまとめる前の回数です。',
    dacRead: 'DAC を読み返す', saveCfg: '設定を基板に保存', resetCfg: '初期値に戻す', safeVth: 'VTH を全部 2000 mV に',
    resetConfirm: '基板に保存した設定を消し、全チャンネルを VTH 2000 mV・OFS 1591 mV・しきい値 400 に戻します。よいですか？',
    logTitle: 'シリアルの記録', logAll: 'ST4・WF4 の行も出す', send: '送る',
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
  },
  en: {
    tagTest: 'test', connectUsb: 'Connect USB', demo: 'Demo', disconnect: 'Disconnect', backMain: 'Other models',
    intro: 'This page talks to the 4ch board\'s <b>test firmware</b> (<b>firmware/fourch_console</b> in the 4ch repository). Watch all four channels on the scope and set each channel\'s VTH (comparator threshold), OFS (baseline lift) and software trigger level. No event log, SD, OLED or LEDs. Do not flash the v2 / v2.1 firmware onto this board.',
    notConnected: 'Not connected', connected: 'Connected (USB)', demoOn: 'Demo (simulated board)', connecting: 'Connecting…',
    scopeRun: 'Run scope', trigMode: 'Capture', normal: 'Trigger', free: 'Free run', src: 'Trigger source', rate: 'max', perSec: '/s',
    persist: 'Persistence', yAxis: 'Y axis', yAuto: 'Auto', yFull: '0-4095', showVth: 'VTH lines', freeze: 'Freeze', resume: 'Resume', clear: 'Clear', save: 'Save waveforms',
    frames: 'Waveforms', period: 'Point', bad: 'Broken lines',
    srcAny: 'Any shown channel (ADC)', srcAdc: 'CH{n} ADC', srcCmp: 'CH{n} comparator (TRIG)',
    scopeNote: 'Y = raw ESP32 ADC counts (0-4095; right axis: calibrated mV), after the shaper (ANA_OUT). Dashed lines: software trigger levels, drag them up or down. Dotted VTH lines compare with the amplifier output (before the shaper), so pulse heights differ from the trace; only their position relative to the baseline is meaningful. With a comparator as the source, the trigger position is off by up to about 0.4 ms.',
    baseline: 'Baseline', cmpRate: 'Comparator (TRIG)', swRate: 'Software trigger', duty: 'TRIG high fraction', cmpInWf: 'Comparator fired in waveforms',
    notSampled: '— (not shown in the scope)', perS: '/s', show: 'Show in scope',
    vthHint: 'VTH compares with the amplifier output (before the shaper). Where the comparator switches differs from the ADC baseline ({b} mV): check it with a VTH scan first.',
    vthBelow: 'VTH is below the baseline (about {b} mV): the comparator should stay high.',
    storm: 'The comparator switches more than 300 times in 10 ms (VTH inside the noise; on a channel with a SiPM its dark pulses can do this too). The firmware has paused this channel\'s interrupt, so comparator edges are not counted meanwhile. Raise VTH.',
    vthScanTip: 'Sets VTH 20 mV above the top of the range where the last VTH scan saw the comparator react to noise (high >= 2 %, > 200 edges/s or interrupt paused). Run a scan first.',
    paused: 'paused (too many)',
    vscanQuiet: 'Top of the noisy range: {v} mV ("quiet+20" sets {w} mV)', vscanNoisyTop: 'The comparator reacts to noise up to the end of the scan: scan higher.',
    thrBelow: 'The trigger level is within the baseline noise (3σ): noise will keep triggering.',
    thrAuto: 'Baseline+{d}', vscan: 'Scan VTH', vscanRun: 'Scan', vscanStop: 'Stop', from: 'From', to: 'To', step: 'Step', dwell: 'Dwell',
    vscanLead: 'Steps VTH and measures how long the comparator output is high and how many rising edges it makes. A working comparator drops from 1 to 0 near the baseline.',
    vscanHalf: 'VTH at 50 %: {v} mV', vscanNoCross: 'The fraction never crossed 0.5 (always {s}).', always0: '0', always1: '1',
    toolsTitle: 'Board settings', toolsLead: 'Changes are lost when the board is powered off. "Save to board" makes them the values used at the next boot.',
    dead: 'Comparator dead time', deadSet: 'Set', rawShort: 'raw',
    deadLead: 'After a counted rising edge, further edges within this time are not counted (the chatter of one pulse counts once). 0 = off. Applies to the cards\' comparator count, the comparator trigger and the VTH scan; "raw" in brackets is the count before.',
    dacRead: 'Read back DACs', saveCfg: 'Save to board', resetCfg: 'Defaults', safeVth: 'All VTH to 2000 mV',
    resetConfirm: 'Clear the saved settings and set every channel to VTH 2000 mV, OFS 1591 mV, trigger level 400?',
    logTitle: 'Serial log', logAll: 'Also show ST4 / WF4 lines', send: 'Send',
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
}

// ---------------------------------------------------------------- state
const S = {
  mode: null,              // null | 'usb' | 'demo'
  port: null, reader: null, writer: null, readLoop: null,
  demo: null,
  lastRx: 0, gotVer: false,
  fw: null, dacOk: [null, null], hv: null,
  cal: null,               // 17 points: mV at raw 0, 256, ..., 4095
  cfg: [0, 1, 2, 3].map(() => ({ vth: 2000, ofs: 1591, thr: 400 })),
  scope: { on: false, free: false, src: 'ANY', mask: 15, rate: 10, rearm: 8, periodNs: 48000, npre: 12, ntot: 56 },
  want: { on: true, mask: 15, free: false, src: 'ANY', rate: 10 },
  st: { hist: [], base: [-1, -1, -1, -1], sd: [-1, -1, -1, -1], duty: [0, 0, 0, 0], lvl: 0, rateCmp: [null, null, null, null], rateSw: [null, null, null, null] },
  traces: [], raw: [], nWf: 0, nBad: 0, stamps: [], frozen: false, fired: [[], [], [], []],
  vscan: [0, 1, 2, 3].map(() => ({ open: false, running: false, pts: [] })),
  dac: [],
  editing: new Set(),
  dead: null,              // comparator dead time, us (DEAD4)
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
  if (!$('logAll').checked && (text.startsWith('ST4,') || text.startsWith('WF4,'))) return;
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
  if (line.startsWith('DEAD4,')) { log(line); S.dead = +line.split(',')[1]; renderDead(); return; }
  if (line.startsWith('CFG4,')) {
    log(line);
    const p = line.split(','); const c = +p[1] - 1;
    if (c >= 0 && c < 4) { S.cfg[c] = { vth: +p[2], ofs: +p[3], thr: +p[4] }; renderCh(c); drawSoon(); }
    return;
  }
  if (line.startsWith('SCOPE4,')) {
    log(line);
    const p = line.split(',');
    Object.assign(S.scope, { on: p[1] === '1', free: p[2] === 'FREE', src: p[3], mask: +p[4], rate: +p[5], rearm: +p[6], periodNs: +p[7], npre: +p[8], ntot: +p[9] });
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
  if (line.startsWith('VSCAN4_END,')) {
    log(line);
    const c = +line.split(',')[1] - 1;
    if (c >= 0 && c < 4) { S.vscan[c].running = false; renderVscan(c); }
    return;
  }
  if (line.startsWith('DACREAD')) { log(line); onDacRead(line); return; }
  if (line === 'PONG') return;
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
  h.push({ ms, edges, sw, raw, mask: p[2] === '1' ? S.scope.mask : 15 });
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
  renderStatus();
  for (let c = 0; c < 4; c++) renderCh(c);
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
    chans.push({ ch: chs[k], v, base: b, peak: pk, tPeak: (pi - npre) * periodNs / 1000 });
  }
  S.nWf++;
  S.stamps.push(performance.now()); if (S.stamps.length > 60) S.stamps.shift();
  S.raw.push(line); if (S.raw.length > 3000) S.raw.shift();
  for (const c of chs) { const f = S.fired[c]; f.push(!!(cmp & (1 << c))); if (f.length > 100) f.shift(); }
  $('nWf').textContent = S.nWf;
  if (S.frozen) return;
  S.traces.push({ chans, npre, ntot, periodNs, trig, cmp });
  const keep = Math.max(1, (parseInt($('persist').value) || 0) + 1);
  while (S.traces.length > keep) S.traces.shift();
  drawSoon();
}

// ---------------------------------------------------------------- USB
async function connectUsb() {
  if (S.mode) return;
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
  if (S.mode === 'usb') disconnect();
}
async function disconnect() {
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
  renderStatus();
}
window.addEventListener('beforeunload', () => {
  if (S.mode === 'usb' && S.port) { try { S.port.setSignals({ requestToSend: false }); S.port.setSignals({ dataTerminalReady: false }); } catch (_) {} }
});

async function onConnected() {
  S.gotVer = false; S.fw = null; S.st.hist = []; S.traces = []; S.raw = []; S.nWf = 0; S.nBad = 0;
  S.fired = [[], [], [], []]; S.dac = []; S.dacSwap = null; S.dacSwapSrc = null; renderDac();
  S.vscan.forEach((v, c) => { v.pts = []; v.running = false; v.cross = v.quiet = null; renderVscan(c); });
  renderStatus();
  await new Promise(r => setTimeout(r, 400));
  await send('GET_VER');
  await send('GET_CFG');
  await applyScopeWant();
  S.pingTimer = setInterval(() => send('PING'), 15000);
  setTimeout(() => { if (S.mode && !S.gotVer) notice(t('wrongFw'), true, 'wrongfw'); }, 3500);
}

async function applyScopeWant() {
  const w = S.want;
  const list = [0, 1, 2, 3].filter(c => w.mask & (1 << c)).map(c => c + 1);
  await send('SET_SCOPE_CH:' + list.join(','));
  await send('SET_SCOPE_TRIG:' + (w.free ? 'FREE' : 'NORMAL'));
  await send('SET_SCOPE_SRC:' + w.src);
  await send('SET_SCOPE_RATE:' + w.rate);
  await send('SET_SCOPE:' + (w.on ? 'ON' : 'OFF'));
}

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
  if (last) { V.x0 = -last.npre * last.periodNs / 1000; V.x1 = (last.ntot - last.npre - 1) * last.periodNs / 1000; }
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
      for (let k = 0; k < tr.ntot; k++) { const x = X((k - tr.npre) * dt), y = Y(ch.v[k]); k ? g.lineTo(x, y) : g.moveTo(x, y); }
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
    g.fillText(`CH${c + 1} ${S.cfg[c].thr}`, V.padL + 4 + 64 * c, y - 2);
    if ($('showVth').checked) {
      const yv = Y(mvToRaw(S.cfg[c].vth));
      g.setLineDash([2, 4]); g.lineWidth = 1.2;
      g.beginPath(); g.moveTo(V.padL, yv); g.lineTo(W - V.padR, yv); g.stroke(); g.setLineDash([]);
      g.textAlign = 'right'; g.fillText(`VTH${c + 1} ${S.cfg[c].vth.toFixed(0)} mV`, W - V.padR - 4 - 92 * c, yv - 2);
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
      S.want.mask = m; S.traces = []; drawSoon();
      send('SET_SCOPE_CH:' + [0, 1, 2, 3].filter(k => m & (1 << k)).map(k => k + 1).join(','));
      renderScopeCtl();
    };
    el.appendChild(b);
  }
}
function buildSrc() {
  const s = $('src'); const cur = S.want.src; s.innerHTML = '';
  const add = (v, txt) => { const o = document.createElement('option'); o.value = v; o.textContent = txt; s.appendChild(o); };
  add('ANY', t('srcAny'));
  for (let c = 1; c <= 4; c++) add(String(c), t('srcAdc', { n: c }));
  for (let c = 1; c <= 4; c++) add('C' + c, t('srcCmp', { n: c }));
  s.value = cur;
}
function renderScopeCtl() {
  const m = S.mode ? S.scope.mask : S.want.mask;
  [...$('chips').children].forEach((b, c) => b.setAttribute('aria-pressed', String(!!(m & (1 << c)))));
  const free = S.mode ? S.scope.free : S.want.free;
  [...$('trigMode').children].forEach(b => b.setAttribute('aria-pressed', String((b.dataset.v === 'FREE') === free)));
  if (S.mode) { $('src').value = S.scope.src; S.want.src = S.scope.src; S.want.mask = S.scope.mask; S.want.free = S.scope.free; }
  $('src').disabled = free;
  drawSoon();
}

// ---------------------------------------------------------------- status / channel cards
function renderStatus() {
  const dot = $('dot');
  dot.className = 'f4-dot' + (S.mode === 'usb' ? ' on' : S.mode === 'demo' ? ' demo' : '');
  $('statusText').textContent = S.mode === 'usb' ? t('connected') : S.mode === 'demo' ? t('demoOn') : t('notConnected');
  $('btnUsb').hidden = !!S.mode; $('btnDemo').hidden = !!S.mode; $('btnDisc').hidden = !S.mode;
  $('hv').textContent = S.mode && S.hv != null && isFinite(S.hv) ? S.hv.toFixed(1) : '--';
  $('fw').textContent = S.mode && S.fw ? S.fw.replace('4ch-console-', '') : '--';
  $('dacSt').textContent = !S.mode || S.dacOk[0] == null ? '--' : (S.dacOk[0] && S.dacOk[1] ? 'ok' : `0x60 ${S.dacOk[0] ? 'ok' : 'NG'} / 0x61 ${S.dacOk[1] ? 'ok' : 'NG'}`) +
    (S.mode && S.dacSwap != null ? ' · ' + (S.dacSwap ? t('dacMapSwapped') : t('dacMapDesign')) : '');
  document.querySelectorAll('[data-need-conn]').forEach(b => { b.disabled = !S.mode; });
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
    E.thrB.onclick = () => { const b = S.st.base[c]; if (b >= 0) setThr(b + 150); };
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

function renderCh(c, all) {
  const E = chEls[c]; if (!E) return;
  const cfg = S.cfg[c];
  if (all) {
    E.showTxt.textContent = t('show');
    E.lBase.textContent = t('baseline'); E.lCmp.textContent = t('cmpRate'); E.lDuty.textContent = t('duty'); E.lSw.textContent = t('swRate'); E.lFired.textContent = t('cmpInWf');
    E.vsToggle.textContent = t('vscan'); E.vsLead.textContent = t('vscanLead'); E.vsRun.textContent = t('vscanRun'); E.vsStop.textContent = t('vscanStop');
    E.lFrom.textContent = t('from'); E.lTo.textContent = t('to'); E.lStep.textContent = t('step'); E.lDwell.textContent = t('dwell');
    E.thrB.textContent = t('thrAuto', { d: 150 });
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
  E.thrB.disabled = !on || !(b >= 0);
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
function saveWaveforms() {
  if (!S.raw.length) return;
  const d = new Date(), pad = x => String(x).padStart(2, '0');
  const stamp = `${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}_${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
  const head = [
    '# CosmicRay Recorder 4ch console - waveforms (raw ADC counts after the shaper, ANA_OUT)',
    `# saved ${d.toISOString()}  firmware ${S.fw || '?'}  ${S.mode === 'demo' ? 'DEMO (simulated, NOT a measurement)' : ''}`,
    '# WF4,<n>,<ms>,<npre>,<ntot>,<period ns>,<mask bit0=CH1>,<trig 0-3 ADC CH1-4, 10-13 comparator CH1-4, 99 free>,<comparator-fired mask>,<values: shown channels in order, ntot each>',
    ...S.cfg.map((c, i) => `# CH${i + 1} VTH ${c.vth} mV  OFS ${c.ofs} mV  THR ${c.thr} counts`),
    S.cal ? '# CAL4 (mV at raw 0,256,...,4095): ' + S.cal.join(',') : '# CAL4 unknown',
  ];
  const blob = new Blob([head.join('\n') + '\n' + S.raw.join('\n') + '\n'], { type: 'text/plain' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob); a.download = `CosmicRay4ch_${S.mode === 'demo' ? 'DEMO_' : ''}${stamp}.wf4.txt`;
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 2000);
  notice(t('savedWf', { n: S.raw.length }), false);
}

// ---------------------------------------------------------------- demo board (same lines as the firmware)
class DemoBoard {
  constructor(out) {
    this.out = out;
    this.cfg = [0, 1, 2, 3].map(() => ({ vth: 2000, ofs: 1591, thr: 400 }));
    this.sc = { on: false, free: false, src: 'ANY', mask: 15, rate: 5, rearm: 8 };
    this.base0 = [122, 108, 145, 54];            // ADC counts at OFS 1591 (from the real board, 2026-12-18)
    this.sd = [2, 2, 40, 22];                    // CH3 / CH4 have a SiPM (dark pulses)
    this.rate = [0, 0, 9, 4];                    // pulses per second over the software threshold
    this.edges = [0, 0, 0, 0]; this.sw = [0, 0, 0, 0]; this.n = 0; this.t0 = performance.now(); this.lastWf = 0;
    this.vs = null;
    this.timer = setInterval(() => this.tick(), 50);
    this.stTimer = setInterval(() => this.status(), 500);
    setTimeout(() => { this.out('### FMT:4 BOARD:4ch FW:4ch-console-demo  (simulated board)'); }, 50);
  }
  stop() { clearInterval(this.timer); clearInterval(this.stTimer); }
  ms() { return Math.round(performance.now() - this.t0); }
  base(c) { return this.base0[c] + (this.cfg[c].ofs - 1591) * 0.11; }   // what OFS is meant to do (about +0.11 count per mV)
  mvOf(raw) { return raw * 0.84 + 0; }
  cfgLine(c) { const x = this.cfg[c]; this.out(`CFG4,${c + 1},${x.vth.toFixed(1)},${x.ofs.toFixed(1)},${x.thr}`); }
  geom() { const nch = [0, 1, 2, 3].filter(c => this.sc.mask & (1 << c)).length; const PRE = [0, 32, 20, 14, 12], TOT = [0, 161, 100, 70, 56]; return { nch, npre: PRE[nch], ntot: TOT[nch], periodNs: 12000 * nch }; }
  scopeLine() { const g = this.geom(); const s = this.sc; this.out(`SCOPE4,${s.on ? 1 : 0},${s.free ? 'FREE' : 'NORMAL'},${s.src},${s.mask},${s.rate},${s.rearm},${g.periodNs},${g.npre},${g.ntot}`); }
  cmd(c) {
    const u = c.trim().toUpperCase(); let m;
    if (u === 'PING') this.out('PONG');
    else if (u === 'GET_VER') { this.out('### FMT:4 BOARD:4ch FW:4ch-console-demo'); this.out('VER4,4ch-console-demo,1,1,0,1'); }
    else if (u === 'DAC_PROBE') { this.out('### DAC map: 0x60 = CH1/CH2, 0x61 = CH3/CH4 (as designed) (demo)'); this.out('VER4,4ch-console-demo,1,1,0,1'); }
    else if (u.startsWith('SET_DEAD:')) { this.dead = Math.max(0, Math.min(100000, Math.round(+u.slice(9)) || 0)); this.out('DEAD4,' + this.dead); }
    else if (u === 'GET_CFG') { for (let k = 0; k < 4; k++) this.cfgLine(k); this.out('DEAD4,' + (this.dead ?? 300)); this.scopeLine(); this.out('CAL4,' + Array.from({ length: 17 }, (_, k) => (Math.min(4095, k * 256) * 0.84).toFixed(1)).join(',')); this.out('VER4,4ch-console-demo,1,1,0,1'); }
    else if ((m = u.match(/^SET_(VTH|OFS|THR):([1-4]),([-\d.]+)$/))) {
      const k = +m[2] - 1, v = +m[3];
      if (m[1] === 'VTH') this.cfg[k].vth = clamp(v, 0, 2047.5); else if (m[1] === 'OFS') this.cfg[k].ofs = clamp(v, 0, 2047.5); else this.cfg[k].thr = Math.round(clamp(v, 1, 4095));
      this.cfgLine(k);
    }
    else if (u.startsWith('SET_SCOPE:')) { this.sc.on = /ON|1/.test(u.slice(10)); this.out('### SCOPE: ' + (this.sc.on ? 'ON' : 'OFF')); this.scopeLine(); }
    else if (u.startsWith('SET_SCOPE_CH:')) { let mk = 0; for (const x of u.slice(13).split(',')) if (+x >= 1 && +x <= 4) mk |= 1 << (+x - 1); if (mk) this.sc.mask = mk; this.scopeLine(); }
    else if (u.startsWith('SET_SCOPE_TRIG:')) { this.sc.free = u.endsWith('FREE'); this.scopeLine(); }
    else if (u.startsWith('SET_SCOPE_SRC:')) { this.sc.src = u.slice(14); this.scopeLine(); }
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
    else if (u === 'RESET_CFG') { this.cfg = [0, 1, 2, 3].map(() => ({ vth: 2000, ofs: 1591, thr: 400 })); for (let k = 0; k < 4; k++) this.cfgLine(k); this.out('### RESET_CFG: flash cleared, VTH 2000 / OFS 1591 / THR 400 on all channels.'); }
    else if (u === 'HELP') this.out('### (demo) GET_VER GET_CFG PING SET_VTH/OFS/THR:<n>,<v> SET_SCOPE... VSCAN:<n>,<from>,<to>,<step>[,<ms>] DAC_READ SAVE_CFG RESET_CFG');
    else if (u.startsWith('GET_SCOPE')) this.scopeLine();
    else this.out('### unknown command: ' + c + ' (HELP)');
  }
  heightMv() { return 40 + 600 * Math.pow(Math.random(), 2.2); }   // pulse heights after the shaper, mV
  cmpFires(c, hMv) { const bm = this.mvOf(this.base(c)); return bm + hMv * 1.6 > this.cfg[c].vth; }
  tick() {
    const dt = 0.05;
    let trig = null;
    for (let c = 0; c < 4; c++) {
      const bm = this.mvOf(this.base(c));
      if (this.cfg[c].vth < bm) continue;           // comparator stuck high: no edges
      for (let k = 0; k < 3; k++) if (Math.random() < this.rate[c] * dt / 3 * 1.5) {
        const h = this.heightMv();
        const raw = h / 0.84;
        if (this.cmpFires(c, h)) this.edges[c]++;
        const sampled = !this.sc.on || (this.sc.mask & (1 << c));
        if (sampled && this.base(c) + raw > this.cfg[c].thr && this.base(c) < this.cfg[c].thr) this.sw[c]++;
        if (this.sc.on && !this.sc.free && !trig && sampled && this.base(c) + raw > this.cfg[c].thr) {
          const src = this.sc.src;
          const okSrc = src === 'ANY' || src === String(c + 1) || (src === 'C' + (c + 1) && this.cmpFires(c, h));
          if (okSrc) trig = { c, raw, cmp: this.cmpFires(c, h), code: src.startsWith('C') ? 10 + c : c };
        }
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
      if (trig && trig.c === c) { amp = trig.raw; t0 = -dtUs * 0.5; if (trig.cmp) cmpMask |= 1 << c; }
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
    this.out(`ST4,${this.ms()},${this.sc.on ? 1 : 0},28.70,${lv},${this.edges.join(',')},${this.sw.join(',')},${base.join(',')},${sd.join(',')},${duty.join(',')}`);
  }
}
function gauss() { let u = 0, v = 0; while (!u) u = Math.random(); while (!v) v = Math.random(); return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * v); }

function startDemo() {
  if (S.mode) return;
  S.mode = 'demo';
  S.demo = new DemoBoard(line => setTimeout(() => onLine(line), 0));
  onConnected();
}

// ---------------------------------------------------------------- wiring
function init() {
  buildChips(); buildChannels(); buildSrc();
  $('btnUsb').onclick = connectUsb;
  $('btnDemo').onclick = startDemo;
  $('btnDisc').onclick = disconnect;
  $('btnLang').onclick = () => { lang = lang === 'ja' ? 'en' : 'ja'; try { localStorage.setItem('uiLang', lang); } catch (_) {} applyText(); };
  $('scopeOn').onchange = () => { S.want.on = $('scopeOn').checked; send('SET_SCOPE:' + (S.want.on ? 'ON' : 'OFF')); };
  [...$('trigMode').children].forEach(b => b.onclick = () => { S.want.free = b.dataset.v === 'FREE'; send('SET_SCOPE_TRIG:' + b.dataset.v); if (!S.mode) renderScopeCtl(); });
  $('src').onchange = () => { S.want.src = $('src').value; send('SET_SCOPE_SRC:' + S.want.src); };
  $('rate').onchange = () => { const r = clamp(parseInt($('rate').value) || 5, 1, 20); $('rate').value = r; S.want.rate = r; send('SET_SCOPE_RATE:' + r); };
  $('persist').onchange = () => { const k = Math.max(1, (parseInt($('persist').value) || 0) + 1); while (S.traces.length > k) S.traces.shift(); drawSoon(); };
  $('yMode').onchange = drawSoon; $('showVth').onchange = drawSoon;
  $('btnFreeze').onclick = () => { S.frozen = !S.frozen; $('btnFreeze').textContent = S.frozen ? t('resume') : t('freeze'); };
  $('btnClear').onclick = () => { S.traces = []; S.raw = []; S.nWf = 0; S.nBad = 0; S.stamps = []; S.fired = [[], [], [], []]; $('nWf').textContent = 0; $('nBad').textContent = 0; drawSoon(); for (let c = 0; c < 4; c++) renderCh(c); };
  $('btnSave').onclick = saveWaveforms;
  $('btnDacRead').onclick = () => { S.dac = []; send('DAC_READ'); };
  $('btnSaveCfg').onclick = () => send('SAVE_CFG');
  $('btnResetCfg').onclick = () => { if (confirm(t('resetConfirm'))) send('RESET_CFG'); };
  $('btnSafe').onclick = () => { for (let c = 1; c <= 4; c++) send(`SET_VTH:${c},2000`); };
  $('btnProbe').onclick = () => { document.querySelectorAll('.f4-msg[data-key^="dac"]').forEach(x => x.remove()); send('DAC_PROBE'); };
  $('deadSet').onclick = () => { const v = Math.round(+$('deadN').value); if (isFinite(v) && v >= 0 && v <= 100000) send(`SET_DEAD:${v}`); };
  $('deadN').onkeydown = e => { if (e.key === 'Enter') $('deadSet').click(); };
  ['btnDacRead', 'btnSaveCfg', 'btnResetCfg', 'btnSafe', 'btnProbe', 'deadSet'].forEach(id => $(id).setAttribute('data-need-conn', ''));
  $('btnLogClear').onclick = () => { logLines = []; scheduleLog(); };
  $('cmdForm').onsubmit = e => { e.preventDefault(); const v = $('cmdIn').value.trim(); if (v) send(v); $('cmdIn').value = ''; };
  window.addEventListener('resize', drawSoon);
  setInterval(() => { if (S.mode) renderScopeFoot(S.traces[S.traces.length - 1]); }, 1000);
  applyText();
  renderScopeCtl();
  draw();
}
init();
