// CosmicRay Recorder v2 console - live readout for adjusting the gain (oscilloscope tab, 2026-12-29)
// Baseline and noise of the board's own input from the waveforms of the last few seconds, events/s of the last 10 s.
// Only reads core.js's scope / state / modelProfile and ui.js's $ / lsGet / lsSet; sends nothing to the board.

(function () {
  'use strict';

  const KEEP_MS = 3000, RATE_S = 10, KEY = 'gainRef';
  const frames = [];                    // { at, base, sd }
  let seen = null, ref = null;

  function median(a) { const s = a.slice().sort((x, y) => x - y), n = s.length; return n ? (s[(n - 1) >> 1] + s[n >> 1]) / 2 : null; }

  function onFrame() {
    const tr = scope.traces[scope.traces.length - 1];
    if (!tr || tr === seen) return;
    seen = tr;
    const ch = tr.chans.find(c => c.ch === 0);
    if (!ch) return;
    // the samples before the pulse: v2.1 reads its base -144..-24 us from the trigger, the others stop 3 samples before it
    let a = 0, b = Math.max(3, tr.npre - 3);
    if (modelProfile.fmt3) { a = Math.max(0, tr.npre + Math.round(-144 / tr.dtUs)); b = Math.max(a + 3, tr.npre + Math.round(-24 / tr.dtUs) + 1); }
    const v = Array.from(ch.v.slice(a, Math.min(b, ch.v.length)));
    if (v.length < 3) return;
    const mean = v.reduce((s, x) => s + x, 0) / v.length;
    frames.push({ at: Date.now(), base: median(v), sd: Math.sqrt(v.reduce((s, x) => s + (x - mean) * (x - mean), 0) / (v.length - 1)) });
    if (frames.length > 100) frames.shift();
  }

  function values() {
    const now = Date.now();
    while (frames.length && now - frames[0].at > KEEP_MS) frames.shift();
    const conn = !!(state.isConnected && !state.reconnecting), has = conn && frames.length > 0;
    const ev = state.events;
    let n = 0;
    for (let i = ev.length - 1; i >= 0 && ev[i].pc_timestamp >= now - RATE_S * 1000; i--) n++;
    return {
      base: has ? median(frames.map(f => f.base)) : null,
      sd: has ? median(frames.map(f => f.sd)) : null,
      rate: conn && n ? n / RATE_S : null,          // no event at all: the board may not be counting now -> '--', not 0
    };
  }

  function cell(id, v, was, d) {
    $(id).textContent = v == null ? '--' : v.toFixed(d);
    let txt = '';
    if (was != null) txt = t('gain.was', { v: was.toFixed(d) }) + (v == null ? '' : ` (${v - was >= 0 ? '+' : ''}${(v - was).toFixed(d)})`);
    $(id + 'Was').textContent = txt;
  }

  function render() {
    if (!scope.active) return;
    const v = values();
    const was = ref && ref.model === document.body.dataset.model ? ref : null;     // another model's values are not shown
    cell('gainBase', v.base, was && was.base, 0);
    cell('gainSd', v.sd, was && was.sd, 1);
    cell('gainRate', v.rate, was && was.rate, 1);
    $('gainKeep').disabled = v.base == null;
    $('gainDrop').disabled = !was;
    $('gainWhen').textContent = was ? t('gain.kept', { t: was.at }) + (was.demo ? ' (DEMO)' : '') : '';
  }

  function setRef(r) { ref = r; lsSet(KEY, r ? JSON.stringify(r) : ''); render(); }

  try { const r = JSON.parse(lsGet(KEY) || 'null'); ref = r && typeof r.base === 'number' ? r : null; } catch (_) { ref = null; }
  $('gainKeep').addEventListener('click', () => { const v = values(); if (v.base != null) setRef({ base: v.base, sd: v.sd, rate: v.rate, at: new Date().toLocaleString(), model: document.body.dataset.model, demo: state.connectionType === 'demo' }); });
  $('gainDrop').addEventListener('click', () => setRef(null));
  Bus.on('scopeStats', onFrame);
  setInterval(render, 500);
})();
