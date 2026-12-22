'use strict';
// 「くらべる」タブ: 条件の名前と長さを決めて測り、結果を並べて比べる。
//
// 測定は、流れ続ける記録に「ここからここまで」の区切りを付けるだけ。記録を止めたり消したりはしない。
// 数え方は「記録の終了条件」と同じで、始めたあとの最初のイベントを基準に、基板のカウンタの差で数える
// （件数 ÷ ライブタイム、誤差は √件数 ÷ ライブタイム）。区切りは保存ファイルに "### MARK" の行で残る。
// ここに持つのは 1 回につき 1 行の集計だけなので、長く測っても増えない。
const Compare = (() => {
  const LENGTHS = [60, 180, 300, 600, 0];   // 秒。0 = 止めるまで
  const MIN_COUNTS = 10;                    // これより少ない回は、差の判定に使わない
  const CHART_ROWS = 8;

  const S = {
    len: 180,        // 次に測る長さ [s]
    run: null,       // 測っている回
    rows: [],        // 終わった回（古い順）
    pick: [null, null],
    nextId: 1,
    dirty: true,     // 表・グラフ・判定を描き直す
    lang: '',
    msg: null,       // 保存・コピーの結果 {key, params}
  };

  const letter = id => String.fromCharCode(65 + (id - 1) % 26) + (id > 26 ? Math.floor((id - 1) / 26) + 1 : '');
  const snapshotCounts = () => {
    const r = rateSummary();
    return { counts: r.counts, elapsedUs: r.elapsedUs, deadUs: r.deadUs };
  };

  // 基準からの差。tailS は最後のイベントのあと、信号がなかった時間（止めた・中断した回だけ足す）
  function values(run, tailS) {
    if (!run.base) return { counts: 0, durS: 0, liveS: 0, rate: 0, err: 0 };
    const counts = run.cur.counts - run.base.counts;
    const durS = (run.cur.elapsedUs - run.base.elapsedUs) / 1e6 + (tailS || 0);
    const liveS = Math.max(0, durS - (run.cur.deadUs - run.base.deadUs) / 1e6);
    return {
      counts, durS, liveS,
      rate: liveS > 0 ? counts / liveS : 0,
      err: liveS > 0 ? Math.sqrt(counts) / liveS : 0,
    };
  }

  const tailSeconds = run => run.base ? Math.max(0, (Date.now() - run.lastAtMs) / 1000) : 0;

  // いま測れない理由。測れるなら null
  function blocker() {
    if (!state.isConnected || state.reconnecting) return 'disconnected';
    if (state.paused) return measTimer.done ? 'endcond' : 'paused';
    if (scope.active) return 'scope';
    if (state.pwmCalibrating) return 'calib';
    return null;
  }

  // 印の行は時刻順に混ぜるので、同じミリ秒に届いた信号とは前後することがある。
  // 終わりの印にはイベント番号の範囲も書く（first より後、last まで がこの回の件数）。
  function mark(label, extra) {
    if (!state.connectionType) return;   // 接続を閉じたあとは書かない（次の接続の保存ファイルに混ざる）
    recordInfoLine(`### MARK utc=${new Date().toISOString()} label=${label}${extra || ''}`);
  }
  const markName = name => name.replace(/[\s,;="]+/g, '_').slice(0, 40);

  function start(name) {
    if (S.run || blocker()) return false;
    const id = S.nextId++;
    S.run = {
      id, len: S.len,
      name: String(name || '').replace(/\s+/g, ' ').trim().slice(0, 40) || t('cmp.defaultName', { n: id }),
      startedAtMs: Date.now(), lastAtMs: 0, seg: null,
      base: null, cur: null,
      demo: state.connectionType === 'demo',
      firstEv: 0, lastEv: 0,   // 基準にした信号と、最後に数えた信号の番号
    };
    S.msg = null;
    $('cmpName').value = '';   // 前の条件の名前を、次の回にうっかり使わないように
    render();
    return true;
  }

  // 記録したイベントごとに core.js の processLine から呼ぶ
  function onEvent(ev) {
    const run = S.run;
    if (!run) return;
    const seg = state.rate.seg ? state.rate.seg.id : null;
    run.lastAtMs = Date.now();
    if (!run.base) {
      run.base = snapshotCounts();
      run.cur = run.base;
      run.seg = seg;
      run.firstEv = run.lastEv = ev.count;
      mark(`cmp_start_${run.id}_${markName(run.name)}`);
      return;
    }
    if (seg !== run.seg) { interrupt('reset'); return; }   // 基板の再起動・RESET。カウンタがつながらない
    run.cur = snapshotCounts();
    run.lastEv = ev.count;
    if (run.len > 0 && (run.cur.elapsedUs - run.base.elapsedUs) / 1e6 >= run.len) finish('ok');
  }

  function finish(status, reason) {
    const run = S.run;
    if (!run) return;
    S.run = null;
    if (!run.base) {   // 1 件も届かないうちに終わった: 表には残さない
      showNotice('cmp.noticeNothing', { name: run.name });
      render();
      return;
    }
    const tail = status === 'ok' && run.len > 0 ? 0 : tailSeconds(run);
    mark(`${status === 'ok' ? 'cmp_end' : 'cmp_abort'}_${run.id}_${markName(run.name)}`,
      ` first_event=${run.firstEv} last_event=${run.lastEv}`);
    S.rows.push(Object.assign({
      id: run.id, name: run.name, startedAtMs: run.startedAtMs,
      status, reason: reason || null, demo: run.demo, saved: false,
    }, values(run, tail)));
    S.pick = [null, null];   // 新しい回が入ったら、比べる組は「いちばん新しい 2 回」に戻す
    S.dirty = true;
    if (status === 'ok') {
      if (pcSound.on) [0, 160, 320].forEach((ms, i) => setTimeout(() => playTone(880, 1760, 120, [300, 1200, 4095][i], 100), ms));
      showNotice('cmp.noticeDone', { name: run.name });
    }
    render();
  }

  const interrupt = reason => finish('cut', reason);
  function stop() { if (S.run && S.run.len === 0) finish('ok'); }
  function cancel() {
    const run = S.run;
    if (!run) return;
    S.run = null;
    if (run.base) mark(`cmp_cancel_${run.id}`);
    render();
  }

  function check() {
    if (!S.run) return;
    const why = blocker();
    if (why) interrupt(why);
  }

  function reset() {
    S.run = null; S.rows = []; S.pick = [null, null]; S.nextId = 1; S.msg = null; S.dirty = true;
    render();
  }

  // ---------- 比べる ----------
  const complete = () => S.rows.filter(r => r.status === 'ok');

  function pair() {
    const ok = complete();
    if (ok.length < 2) return null;
    let a = ok.find(r => r.id === S.pick[0]), b = ok.find(r => r.id === S.pick[1]);
    if (!a) a = ok[ok.length - 2];
    if (!b) b = ok[ok.length - 1];
    return [a, b];
  }

  // 誤差は計数の統計。差が、合わせた誤差の 2 倍を超えたら「差があると言えそう」
  function judge(a, b) {
    const diff = Math.abs(a.rate - b.rate);
    const limit = 2 * Math.sqrt(a.err * a.err + b.err * b.err);
    if (a.counts < MIN_COUNTS || b.counts < MIN_COUNTS) return { kind: 'few', diff, limit };
    return { kind: diff > limit ? 'differ' : 'unclear', diff, limit };
  }

  // ---------- 表示 ----------
  const digits = v => v !== 0 && v < 0.1 ? 3 : 2;
  const num = (v, d) => v.toFixed(d);
  function clock(sec) {
    const s = Math.max(0, Math.round(sec));
    const h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60), r = String(s % 60).padStart(2, '0');
    return h ? `${h}:${String(m).padStart(2, '0')}:${r}` : `${m}:${r}`;
  }
  function el(tag, cls, text) {
    const e = document.createElement(tag);
    if (cls) e.className = cls;
    if (text != null) e.textContent = text;
    return e;
  }
  const setText = (id, text) => { const e = $(id); if (e.textContent !== text) e.textContent = text; };

  function renderForm() {
    const run = S.run;
    $('cmpForm').hidden = !!run;
    $('cmpRunning').hidden = !run;
    if (run) return;
    qsa('#cmpLen button').forEach(b => {
      const on = Number(b.dataset.sec) === S.len;
      b.classList.toggle('active', on);
      b.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
    $('cmpName').placeholder = t('cmp.defaultName', { n: S.nextId });
    const rate = rateSummary().rate;
    const expected = rate * S.len;
    $('cmpHint').hidden = !(state.isConnected && expected >= 1);
    if (!$('cmpHint').hidden) {
      setText('cmpHint', t('cmp.hint', {
        rate: num(rate, digits(rate)), len: clock(S.len),
        n: Math.round(expected).toLocaleString(uiLocale()), pct: Math.max(1, Math.round(100 / Math.sqrt(expected))),
      }));
    }
    const why = blocker();
    $('cmpStart').disabled = !!why;
    $('cmpBlocked').hidden = !why;
    if (why) setText('cmpBlockedText', t('cmp.blocked.' + why));
    $('cmpResume').hidden = !(why === 'paused' || why === 'endcond');
    $('cmpEndCondNote').hidden = !(measTimer.active && !why);
  }

  function renderRunning() {
    const run = S.run;
    if (!run) return;
    setText('cmpRunTitle', t('cmp.running', { name: run.name }));
    const tail = tailSeconds(run);
    const v = values(run, 0);
    const passed = run.base ? v.durS + tail : 0;
    const open = run.len === 0;
    setText('cmpClockLabel', t(open ? 'cmp.passed' : 'cmp.left'));
    setText('cmpClock', clock(open ? passed : run.len - passed));
    $('cmpBar').hidden = open;
    $('cmpBarFill').style.width = open ? '0' : Math.min(100, passed / run.len * 100) + '%';
    $('cmpStop').hidden = !open;
    $('cmpStop').disabled = !run.base;
    let line;
    if (!run.base) line = t('cmp.waiting');
    else if (!open && passed >= run.len) line = t('cmp.lastSignal');
    else line = t('cmp.soFar', { n: v.counts.toLocaleString(uiLocale()), rate: num(v.rate, digits(v.rate)), err: num(v.err, digits(v.rate)) });
    setText('cmpNow', line);
    const quiet = quietSeconds();
    $('cmpQuiet').hidden = !quiet;
    if (quiet) setText('cmpQuiet', t('meas.silent', { s: quiet }));
  }

  function renderTable() {
    const body = $('cmpRows');
    body.textContent = '';
    for (const r of S.rows) {
      const tr = el('tr', r.status === 'ok' ? '' : 'is-cut');
      const name = el('td');
      name.append(el('b', '', letter(r.id)), ' ', el('span', 'cmp-name', r.name));
      if (r.status !== 'ok') name.append(el('span', 'cmp-cut', t('cmp.cut', { why: t('cmp.why.' + r.reason) })));
      const del = el('button', 'cmp-del', '×');
      del.type = 'button';
      del.title = t('cmp.delete');
      del.setAttribute('aria-label', t('cmp.delete') + ': ' + r.name);
      del.addEventListener('click', () => remove(r.id));
      const cell = el('td'); cell.append(del);
      tr.append(name, el('td', 'num', clock(r.durS)), el('td', 'num', r.counts.toLocaleString(uiLocale())),
        el('td', 'num', `${num(r.rate, digits(r.rate))} ± ${num(r.err, digits(r.rate))}`), cell);
      body.append(tr);
    }
  }

  function niceMax(v) {
    if (!(v > 0)) return 1;
    const p = Math.pow(10, Math.floor(Math.log10(v)));
    return [1, 2, 3, 4, 5, 6, 8, 10].map(k => k * p).find(x => x >= v);
  }

  function renderChart() {
    const box = $('cmpChart');
    box.textContent = '';
    const rows = complete().slice(-CHART_ROWS);
    box.hidden = rows.length === 0;
    if (!rows.length) return;
    const NS = 'http://www.w3.org/2000/svg';
    const svgEl = (tag, attrs, text) => {
      const e = document.createElementNS(NS, tag);
      for (const k in attrs) e.setAttribute(k, attrs[k]);
      if (text != null) e.textContent = text;
      return e;
    };
    // 画面の幅で描く（縮小すると、スマートフォンで字が小さくなりすぎる）
    const W = Math.max(300, Math.min(640, Math.round(box.clientWidth) || 500)), left = 96, right = W - 12, rowH = 30, H = rows.length * rowH + 22;
    const max = niceMax(Math.max(...rows.map(r => r.rate + r.err)));
    const x = v => left + (right - left) * v / max;
    const svg = svgEl('svg', { viewBox: `0 0 ${W} ${H}`, role: 'img', 'aria-label': t('cmp.chartLabel') });
    for (let i = 0; i <= 4; i++) {
      const v = max * i / 4;
      svg.append(svgEl('line', { x1: x(v), x2: x(v), y1: 4, y2: H - 18, class: 'cmp-grid' }),
        svgEl('text', { x: x(v), y: H - 4, class: 'cmp-tick', 'text-anchor': i === 4 ? 'end' : 'middle' }, String(+v.toFixed(3))));
    }
    rows.forEach((r, i) => {
      const y = 8 + i * rowH, mid = y + 9;
      const label = `${letter(r.id)} ${r.name}`;
      svg.append(svgEl('text', { x: 4, y: mid + 4, class: 'cmp-label' }, label.length > 9 ? label.slice(0, 8) + '…' : label),
        svgEl('rect', { x: left, y, width: Math.max(0, x(r.rate) - left), height: 18, class: 'cmp-bar-rect' }),
        svgEl('path', { class: 'cmp-errbar', d: `M${x(Math.max(0, r.rate - r.err))} ${mid}H${x(r.rate + r.err)}M${x(Math.max(0, r.rate - r.err))} ${mid - 6}v12M${x(r.rate + r.err)} ${mid - 6}v12` }));
    });
    box.append(svg, el('p', 'hint', t('cmp.chartNote')));
  }

  function renderVerdict() {
    const p = pair();
    $('cmpJudge').hidden = !p;
    if (!p) return;
    const [a, b] = p;
    ['cmpPickA', 'cmpPickB'].forEach((id, i) => {
      const sel = $(id);
      sel.textContent = '';
      for (const r of complete()) {
        const o = el('option', '', `${letter(r.id)} ${r.name}`);
        o.value = r.id;
        sel.append(o);
      }
      sel.value = p[i].id;
    });
    const same = a.id === b.id;
    const j = judge(a, b);
    const d = digits(Math.max(a.rate, b.rate));
    const key = same ? 'cmp.verdict.same' : 'cmp.verdict.' + j.kind;
    setText('cmpVerdict', t(key, { a: letter(a.id), b: letter(b.id), diff: num(j.diff, d), limit: num(j.limit, d), min: MIN_COUNTS }));
    $('cmpVerdict').dataset.kind = same ? 'few' : j.kind;
  }

  function renderResults() {
    const has = S.rows.length > 0;
    $('cmpEmpty').hidden = has;
    $('cmpHas').hidden = !has;
    if (S.dirty) {
      S.dirty = false;
      renderTable();
      renderChart();
      renderVerdict();
    }
    $('cmpUnsaved').hidden = !S.rows.some(r => !r.saved && !r.demo);
    $('cmpMsg').hidden = !S.msg;
    if (S.msg) setText('cmpMsg', t(S.msg.key, S.msg.params));
  }

  function render() {
    const tab = document.querySelector('#vtabs [data-vtab="compare"]');
    if (!tab) return;
    tab.classList.toggle('is-running', !!S.run);
    if ($('comparePanel').hidden || document.body.dataset.view !== 'measure') return;
    if (S.lang !== currentLang) { S.lang = currentLang; S.dirty = true; }
    renderForm();
    renderRunning();
    renderResults();
  }

  // ---------- 保存・コピー・削除 ----------
  const HEAD = ['No', 'Condition', 'Start', 'Duration_s', 'Counts', 'LiveTime_s', 'Rate_cps', 'RateErr_cps', 'Status'];
  const tableRows = () => S.rows.map(r => [
    letter(r.id), r.name, new Date(r.startedAtMs).toISOString(), r.durS.toFixed(1), r.counts, r.liveS.toFixed(1),
    r.rate.toFixed(4), r.err.toFixed(4), r.status === 'ok' ? 'ok' : 'interrupted_' + r.reason,
  ]);
  // 表計算ソフトが式として読まないように、= + - @ で始まる名前には ' を付ける
  const safeCell = v => /^[=+\-@]/.test(String(v)) ? "'" + v : String(v);
  const csvCell = v => { const s = safeCell(v); return /[",\r\n]/.test(s) ? '"' + s.replace(/"/g, '""') + '"' : s; };

  function csvText() {
    const lines = [];
    if (S.rows.some(r => r.demo)) lines.push('# DEMO: synthetic data, not a measurement');
    lines.push(HEAD.join(','));
    for (const row of tableRows()) lines.push(row.map(csvCell).join(','));
    return '\uFEFF' + lines.join('\r\n') + '\r\n';   // BOM: Excel が日本語の条件名を正しく読む
  }

  async function save() {
    if (!S.rows.length) return null;
    const rows = S.rows.slice();
    const text = csvText();
    const filename = (rows.some(r => r.demo) ? 'DEMO_' : '') + `CosmicRay_compare_${formatDateForFile(new Date())}.csv`;
    let via = 'download';
    if (window.showSaveFilePicker) {
      try {
        // クリックから最初の await がこれ（保存先の画面はユーザーの操作からしか開けない）
        const handle = await window.showSaveFilePicker({ suggestedName: filename, types: [{ description: 'CSV', accept: { 'text/csv': ['.csv'] } }] });
        const w = await handle.createWritable();
        await w.write(text);
        await w.close();
        via = 'file';
      } catch (e) {
        if (e && e.name === 'AbortError') return 'cancel';
        console.warn('showSaveFilePicker unavailable, falling back to download:', e);
      }
    }
    if (via === 'download') downloadBlob(filename, new Blob([text], { type: 'text/csv;charset=utf-8' }));
    rows.forEach(r => { r.saved = true; });
    S.msg = { key: via === 'file' ? 'cmp.saved' : 'cmp.downloaded', params: { n: rows.length } };
    render();
    return via;
  }

  async function copy() {
    const text = [HEAD].concat(tableRows()).map(row => row.map(v => safeCell(v).replace(/\t/g, ' ')).join('\t')).join('\n');
    try {
      await navigator.clipboard.writeText(text);
      S.msg = { key: 'cmp.copied' };
    } catch (_) {
      S.msg = { key: 'cmp.copyFailed' };
    }
    render();
  }

  async function remove(id) {
    const r = S.rows.find(x => x.id === id);
    if (!r) return;
    const ok = await askConfirm({ title: t('cmp.deleteTitle'), body: t('cmp.deleteBody', { name: `${letter(r.id)} ${r.name}` }), ok: t('cmp.delete'), danger: true });
    if (!ok) return;
    S.rows = S.rows.filter(x => x.id !== id);
    S.dirty = true;
    render();
  }

  // このページを離れると失われる回（デモは数えない）
  const unsavedCount = () => S.rows.filter(r => !r.saved && !r.demo).length + (S.run && !S.run.demo ? 1 : 0);

  function init() {
    if (!$('comparePanel')) return;
    qsa('#cmpLen button').forEach(b => b.addEventListener('click', () => { S.len = Number(b.dataset.sec); render(); }));
    $('cmpStart').addEventListener('click', () => start($('cmpName').value));
    $('cmpName').addEventListener('keydown', e => { if (e.key === 'Enter' && !e.isComposing) start($('cmpName').value); });
    $('cmpName').addEventListener('focus', () => $('cmpName').select());
    $('cmpResume').addEventListener('click', () => { setLoggingPaused(false); render(); });
    $('cmpStop').addEventListener('click', stop);
    $('cmpCancel').addEventListener('click', cancel);
    $('cmpSave').addEventListener('click', save);
    $('cmpCopy').addEventListener('click', copy);
    ['cmpPickA', 'cmpPickB'].forEach((id, i) => $(id).addEventListener('change', () => {
      const p = pair();
      if (!p) return;
      S.pick = [p[0].id, p[1].id];
      S.pick[i] = Number($(id).value);
      S.dirty = true;
      render();
    }));
    Bus.on('paused', check);
    Bus.on('conn', () => { check(); render(); });
    Bus.on('cleared', reset);
    Bus.on('tab', () => { S.dirty = true; render(); });
    window.addEventListener('resize', () => { S.dirty = true; });
    window.addEventListener('beforeunload', e => {
      if (unsavedCount() > 0) { e.preventDefault(); e.returnValue = ''; }
    });
    setInterval(() => { check(); render(); }, 500);
  }

  document.addEventListener('DOMContentLoaded', init);
  return { state: S, LENGTHS, start, stop, cancel, interrupt, save, csvText, onEvent, judge, unsavedCount, rows: () => S.rows };
})();
