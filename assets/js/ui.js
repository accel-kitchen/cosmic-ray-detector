// CosmicRay Recorder v2 console - screen
//
// 画面の組み立てと操作。core.js の状態を読み、Bus の通知で描き直す。
// 画面は 3 つ: 未接続（つなぐだけ）／計測中（数値とグラフ＋保存の欄）／オシロスコープ。
// 詳細設定は右から引き出すパネル、確認は <dialog>、用語の説明は「?」のポップオーバー。
//
// Web Serial / Web Bluetooth / フォルダ選択はユーザー操作の中でしか呼べないので、
// それらはクリックのハンドラから await を挟まずに直接 core の関数を呼ぶ。

'use strict';

const $ = id => document.getElementById(id);
const qsa = sel => document.querySelectorAll(sel);
const esc = s => String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const svgIcon = name => `<svg class="i"><use href="#i-${name}"/></svg>`;
const reducedMotion = !!(window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches);

function lsGet(key) { try { return localStorage.getItem(key); } catch (_) { return null; } }
function lsSet(key, value) { try { localStorage.setItem(key, value); } catch (_) {} }

// Buttons that wait for the board (re-enabled by its reply or a timeout).
const busy = { autoThresh: false, autoThreshM: 0, testVib: false, modeSwitch: null, rename: null, hv: null, hvPrev: null };
let uiAlert = null;   // { key, params } raised by core (folder API missing, demo upload)

// ========== Detector model ==========
// 機種は見た目（ケース）で選んでもらう。全機種（V1 の OWAN も）このページで扱う（v1.html は 2026-12-16 に廃止、転送だけ残す）。
// 選んだ機種は覚えておき、次回からは選ぶ画面を飛ばす。
// ?choose を付けて開くと、覚えた機種に関係なく選ぶ画面を出す。
const MODEL_KEY = 'detectorModel';
let modelChosen = false;

// OKOME は 2026-11 まで OMAME という名前だった。旧名で覚えた機種と Bluetooth 名を引き継ぐ。
function migrateOldModelName() {
  try {
    if (localStorage.getItem(MODEL_KEY) === 'omame') localStorage.setItem(MODEL_KEY, 'okome');
    const oldBle = localStorage.getItem('bleName_omame');
    if (oldBle !== null) {
      if (localStorage.getItem('bleName_okome') === null) localStorage.setItem('bleName_okome', oldBle);
      localStorage.removeItem('bleName_omame');
    }
  } catch (_) {}
}

function chooseModel(model) {
  lsSet(MODEL_KEY, model);
  // 4ch 基板は別のページ（fourch.html）。そちらの「ほかの機種」は index.html?choose に戻る。
  if (model === 'fourch') { location.href = 'fourch.html'; return; }
  // v1 (OWAN)・v2 (OHASHI)・otama (OTAMA)・okome (OKOME)・v21 (v2.1) はすべてこのページ。違いは機種プロファイル（core.js の MODEL_PROFILES）。
  setModelProfile(model);
  applyModel();
  modelChosen = true;
  // ?choose を外しておく（付いたままだと再読み込みでまた選ぶ画面になる）
  if (new URLSearchParams(location.search).has('choose')) history.replaceState(null, '', location.pathname + location.hash);
  renderView();
  window.scrollTo(0, 0);
  // キーボードで選んだとき、フォーカスが消えたカードに残らないよう、接続画面の見出しへ移す
  const h = $('connectTitle');
  if (h && document.body.dataset.view === 'connect') { h.setAttribute('tabindex', '-1'); h.focus({ preventScroll: true }); }
}

// 機種を切り替えたあとの画面の合わせ込み。出し分けは body[data-model]（CSS）、文言は t() の「キー@okome」。
// 機種ごとに Bluetooth 名を別々に覚える（OHASHI の名前で OKOME を探さないように）。
function loadBleNameForModel() {
  const saved = lsGet(modelProfile.bleKey);
  settings.bleName = saved || modelProfile.bleDefault;
  state.bleName = saved || undefined;
  $('bleName').value = $('advBleName').value = settings.bleName;
  $('bleName').placeholder = $('advBleName').placeholder = modelProfile.bleDefault;
}

function applyModel(skipRender) {
  document.body.dataset.model = modelProfile.id;
  syncDrawerNav();
  $('brandVer').textContent = { okome: 'OKOME · MUON FOB', v21: 'v2.1', otama: 'OTAMA · LED RING', v1: 'OWAN · v1' }[modelProfile.id] || 'OHASHI · v2';
  renderV1Board();
  // 書き込みのページは機種ごとのタブ（#v2 / #v21 / #okome）で開く
  $('linkFlash').href = 'flash.html#' + modelProfile.id;
  // マニュアルは、選んだ機種の説明だけを出した状態で開く（OKOME など章の無い機種では、全部の説明が出る）
  $('linkManual').href = $('linkManual2').href = 'manual.html?m=' + modelProfile.id;
  loadBleNameForModel();
  if (!skipRender) applyLanguage();   // 文言を引き直し、画面全体を描き直す
}

function showModelChooser() {
  closeDrawer();
  modelChosen = false;
  renderModelChooser();
  renderView();
  window.scrollTo(0, 0);
  // 「機種を変更」で戻ったら、前回のカード（なければ先頭）にフォーカスを置く
  const card = document.querySelector('.model-main.is-last') || document.querySelector('.model-main');
  if (card) card.focus({ preventScroll: true });
}

function renderModelChooser() {
  const last = lsGet(MODEL_KEY);
  qsa('.model[data-model]').forEach(card => {
    const tag = card.querySelector('.model-last');
    if (tag) tag.hidden = card.dataset.model !== last;
    card.classList.toggle('is-last', card.dataset.model === last);
  });
}

// 機種名（接続画面の見出し・拡大の名前）。文言は model.full.<id>
const modelFullName = id => t('model.full.' + id);

// 写真の拡大ボタンの名前は「○○の写真を拡大」。言語を切り替えたら引き直す
function renderModelZoomLabels() {
  qsa('.model-zoom[data-zoom]').forEach(b => {
    const id = b.dataset.zoom;
    const name = id === 'fourch' ? '4ch' : modelFullName(id);
    const s = t('model.zoomOf', { name });
    b.title = s;
    b.setAttribute('aria-label', s);
  });
}

// 写真を大きく見る。見るだけで、機種は選ばない（カードのボタンとは別の要素）
function openPhoto(id) {
  const card = document.querySelector(`.model[data-model="${id}"]`);
  if (!card) return;
  const dlg = $('dlgPhoto');
  $('photoTitle').textContent = id === 'fourch' ? '4ch' : modelFullName(id);
  const img = $('photoImg');
  img.src = card.querySelector('.model-photo').src;
  img.alt = $('photoTitle').textContent;
  const st = card.querySelector('.model-sticker');
  $('photoSticker').hidden = !st;
  if (st) $('photoSticker').src = st.src;
  $('photoFeat').textContent = card.querySelector('.model-feat').textContent;
  if (typeof dlg.showModal === 'function') dlg.showModal(); else dlg.setAttribute('open', '');
}

// 接続画面の見出し: 選んでいる機種を大きく出す（共有のパソコンで前の班の機種が残っていても気づけるように）
function renderConnectHero() {
  const id = modelProfile.id;
  $('connectTitle').textContent = t('connect.titleModel', { name: modelFullName(id) });
  const card = document.querySelector(`.model[data-model="${id}"] .model-photo`);
  const ph = $('connectPhoto');
  ph.hidden = !card;
  if (card) ph.src = card.src;
}

// ========== Views ==========
function currentView() {
  if (scope.active) return 'scope';
  if (state.isConnected || state.reconnecting) return 'measure';
  if (state.stats.n > 0 || state.events.length > 0) return 'measure';
  return modelChosen ? 'connect' : 'model';
}

let lastView = null;
function renderView() {
  const v = currentView();
  document.body.dataset.view = v;
  $('viewModel').hidden = v !== 'model';
  $('viewConnect').hidden = v !== 'connect';
  $('viewMeasure').hidden = v !== 'measure';
  $('viewScope').hidden = v !== 'scope';
  if (v !== lastView) {
    const prevView = lastView;
    lastView = v;
    if (v !== 'measure') closeRail(false);
    // 接続画面（や機種選択）から新しく測定画面に入ったときは、右欄を先頭（保存）に戻す。
    // 波形から戻るときは、実験中の位置をそのままにする
    if (v === 'measure' && prevView !== 'scope') $('rail').scrollTop = 0;
    requestAnimationFrame(() => {
      syncHeights();
      redrawCharts();
      if (v === 'scope') drawScope($('scopeCanvas'));
    });
  }
  renderTopActions();
  renderScopeState();
}

// Header and message strip heights feed the layout (first screen = one viewport).
function syncHeights() {
  if (!$('topbar')) return;
  const root = document.documentElement.style;
  root.setProperty('--head-h', $('topbar').offsetHeight + 'px');
  root.setProperty('--msgs-h', $('msgs').offsetHeight + 'px');
}

// ========== Top bar ==========
function renderStatus() {
  const text = $('statusText'), dot = $('liveDot'), dev = $('statusDevice'), box = $('status');
  if (state.reconnecting) {
    const sec = Math.max(0, Math.ceil((state.reconnectAtMs - Date.now()) / 1000));
    text.textContent = state.reconnectAtMs
      ? t('conn.reconnectWait', { n: state.reconnectAttempt, sec })
      : t('conn.reconnecting', { n: state.reconnectAttempt });
    dot.className = 'live retry';
    dev.textContent = state.conn.bleName || '';
    box.title = '';
    return;
  }
  if (!state.isConnected) {
    text.textContent = t('common.notConnected');
    dot.className = 'live off';
    dev.textContent = '';
    box.title = '';
    return;
  }
  const label = state.connectionType === 'demo' ? t('demo.connected')
              : state.connectionType === 'ble'  ? t('conn.connectedBle')
              : t('conn.connectedUsb');
  text.textContent = label + t(state.paused ? 'conn.pausedSuffix' : 'conn.recordingSuffix');
  dot.className = 'live ' + (state.paused ? 'paused' : 'on');
  dev.textContent = state.connectionType === 'demo' ? demo.dev.bleName
                  : (state.bleNameKnown && state.bleName) ? state.bleName
                  : (state.conn.bleName || '');
  // The top bar is narrow, so the details (VID:PID / address) go in the tooltip.
  box.title = connDetailLines().join(' / ');
}

function renderTopActions() {
  const v = document.body.dataset.view;
  const conn = state.isConnected, retry = state.reconnecting;
  $('btnPauseLog').hidden = !conn;
  $('btnDisconnect').hidden = !(conn || retry);
  $('quickConnect').hidden = !(v === 'measure' && !conn && !retry);
  $('btnOpenScope').hidden = v === 'connect' || v === 'model';
  $('btnOpenScope').disabled = !conn;
  // 機種を選ぶ前は、機種に依存する書き込みや設定を出さない
  $('linkFlash').hidden = v === 'model';
  $('btnOpenAdvanced').hidden = v === 'model';
  const paused = state.paused;
  $('btnPauseLog').querySelector('use').setAttribute('href', paused ? '#i-play' : '#i-pause');
  $('pauseLabel').textContent = t(paused ? 'conn.resumeLogging' : 'conn.stopLogging');
  // デモは「切断」ではなく「デモを終了」（実機と間違えないように）
  $('disconnectLabel').textContent = t(conn && state.connectionType === 'demo' ? 'conn.endDemo' : 'conn.disconnect');
  renderMeasureNote();
}

// 測定画面の「いまの状態と、次にできること」。数値は毎秒変わるのでここには出さず、状態が変わったときだけ書き換える。
function demoDataOnScreen() {
  const n = state.events.length;
  return (state.connectionType === 'demo' && state.isConnected) || (n > 0 && !!state.events[n - 1].demo);
}
function renderMeasureNote() {
  const el = $('measNote');
  if (!el) return;
  let key = null, params, icon = 'info';
  $('btnOpenEndCond').hidden = !state.isConnected;
  if (document.body.dataset.view === 'measure' && !state.reconnecting) {
    if (state.isConnected && state.paused) {
      icon = 'pause';
      if (measTimer.done) { key = 'meas.pausedDone'; params = { what: timerTargetText(measTimer.done.mode, measTimer.done.target) }; }
      else key = 'meas.paused';
    } else if (state.isConnected && state.stats.n === 0) key = 'meas.waiting';
    else if (!state.isConnected) key = demoDataOnScreen() ? 'meas.disconnectedDemo' : 'meas.disconnected';
    else {
      const quiet = quietSeconds();
      if (quiet) { key = 'meas.silent'; params = { s: quiet }; icon = 'alert'; }
    }
  }
  el.hidden = !key;
  if (!key) return;
  $('measNoteText').textContent = t(key, params);
  $('measNoteIcon').querySelector('use').setAttribute('href', '#i-' + icon);
  el.dataset.kind = icon === 'pause' ? 'paused' : icon === 'alert' ? 'warn' : 'info';
}

// 信号が止まっていそうなら、その秒数（10 秒きざみ）。そうでなければ 0。
// 同時計数などは数分あくのが普通なので、しきいは「これまでの平均の間隔の 10 倍、最低 60 秒」。
function quietSeconds() {
  if (!state.isConnected || state.paused || scope.active || state.pwmCalibrating || sdx.busy || state.stats.n === 0) return 0;
  const quiet = (Date.now() - Math.max(state.lastEventAt, state.connectedAtMs || 0)) / 1000;
  const rate = rateSummary().rate;
  const limit = Math.max(60, rate > 0 ? 10 / rate : 60);
  return quiet < limit ? 0 : Math.floor(quiet / 10) * 10;
}

// まだ保存していない件数（保存ボタンの下に出す）
function renderUnsaved() {
  const n = unsavedCount();
  const el = $('unsavedNote');
  el.hidden = n === 0;
  if (n) el.textContent = t('file.unsaved', { n: n.toLocaleString(uiLocale()) });
}

// 新しいイベントが来ないあいだも変わる表示
function quietTick() {
  if (scope.active) state.lastEventAt = Date.now();   // オシロ中は基板が数えていない
  renderMeasureNote();
  renderUnsaved();
}

// Pulse the live dot when events arrive (at most a few times a second).
let lastPingMs = 0;
function pingLiveDot() {
  if (reducedMotion) return;
  const now = performance.now();
  if (now - lastPingMs < 180) return;
  lastPingMs = now;
  const d = $('liveDot');
  d.classList.remove('ping');
  void d.offsetWidth;   // restart the animation
  d.classList.add('ping');
}

// ========== Messages (one strip under the top bar) ==========
function renderMessages() {
  const box = $('msgs');
  box.textContent = '';
  const add = (cls, iconName, text, onClose) => {
    const div = document.createElement('div');
    div.className = 'msg msg-' + cls;
    div.innerHTML = svgIcon(iconName);
    const span = document.createElement('span');
    span.className = 'msg-text';
    span.textContent = text;
    div.appendChild(span);
    if (onClose) {
      const b = document.createElement('button');
      b.type = 'button';
      b.className = 'icon-btn';
      b.title = t('common.close');
      b.setAttribute('aria-label', t('common.close'));
      b.innerHTML = svgIcon('close');
      b.addEventListener('click', onClose);
      div.appendChild(b);
    }
    box.appendChild(div);
  };
  if (connErrorMsg) add('error', 'alert', t(connErrorMsg.key, connErrorMsg.params), clearConnError);
  if (uiAlert) add('error', 'alert', t(uiAlert.key, uiAlert.params), () => { uiAlert = null; renderMessages(); });
  if (state.autoSave.enabled && state.autoSave.lastError) add('error', 'alert', t('autosave.errorBar', { msg: state.autoSave.lastError }));
  if (state.reconnecting) add('notice', 'info', t('conn.reconnectInfo'));
  if (pageNoticeMsg) add('notice', 'info', t(pageNoticeMsg.key, pageNoticeMsg.params), clearNotice);
  const fwNotice = state.conn.fwNotice;
  if (fwNotice) add('notice', 'info', t(fwNotice.key, fwNotice.params), closeFwNotice);
  syncHeights();
}

// ========== Connect view ==========
function renderConnectAvailability() {
  const noSerial = !('serial' in navigator);
  const noBle = !('bluetooth' in navigator);
  $('btnConnectUSB').disabled = noSerial;
  $('btnQuickUSB').disabled = noSerial;
  $('btnConnectBLE').disabled = noBle;
  $('btnQuickBLE').disabled = noBle;
  $('usbNA').hidden = !noSerial;
  // 両方とも使えないときに「代わりに Bluetooth で」「代わりに USB で」と勧め合わないように
  const none = noSerial && noBle;
  $('usbNA').textContent = none ? t('warn.noneAvailable')
    : t('warn.noSerial') + ' ' + t('warn.useChrome') + ' ' + t('warn.usbAlt');
  $('bleNA').hidden = !noBle;
  $('bleNA').textContent = none ? t('conn.na')
    : t('warn.noBle') + ' ' + t('warn.useChrome') + ' ' + t('warn.bleAlt');
  $('btnQuickUSB').title = noSerial ? $('usbNA').textContent : '';
  $('btnQuickBLE').title = noBle ? $('bleNA').textContent : '';
}

// ========== Connection details ==========
// Lines identifying the connected device: shown in the top-bar tooltip and in
// Advanced settings > Connection.
function connDetailLines() {
  const c = state.conn;
  const hex4 = v => (v == null) ? null : v.toString(16).toUpperCase().padStart(4, '0');
  const addr = c.btAddr ? c.btAddr
             : (c.btAddrTimedOut ? t('conn.addrUnknown') : t('conn.addrFetching'));
  const lines = [];
  if (state.connectionType === 'demo') {
    return [t('demo.detail'), `${t('conn.deviceName')}: ${demo.dev.bleName}`, ...fwClockLines(), t('demo.detailNote')];
  }
  if (state.connectionType === 'ble') {
    lines.push(t('conn.detailBle'));
    if (c.bleName) lines.push(`${t('conn.deviceName')}: ${c.bleName}`);
    lines.push(`${t('conn.address')}: ${addr}`);
    // Firmware that cannot report its address still gets the browser's identifier.
    if (!c.btAddr && c.bleId) lines.push(`${t('conn.browserId')}: ${c.bleId}`);
  } else {
    lines.push(t('conn.detailUsb'));
    const vid = hex4(c.usbVendorId), pid = hex4(c.usbProductId);
    if (vid && pid) lines.push(`${t('conn.vidpid')}: ${vid}:${pid}`);
    // Web Serial does not expose the COM port number.
    lines.push(`${t('conn.comPort')}: ${t('conn.comUnavailable')}`);
    lines.push(`${t('conn.boardAddr')}: ${addr}`);
  }
  return lines.concat(fwClockLines());
}

// ファームの版と基板の時計（v2 の GET_VER / SET_TIME。v2.1 は #CFG の FW だけ）。
function fwClockLines() {
  const c = state.conn;
  const out = [];
  const fw = c.fw || (modelProfile.fmt3 ? state.v21.fw : null);   // v2.1 は #CFG の FW
  if (fw) {
    let s = `${t('conn.firmware')}: ${fw}` + (c.fwBuild ? ` (${c.fwBuild})` : '');
    if (c.fwLatest && c.fwBuild && c.fwBuild < c.fwLatest) s += ' — ' + t('conn.fwNewer', { latest: c.fwLatest });
    out.push(s);
  } else if (c.fwState === 'fetching') {
    out.push(`${t('conn.firmware')}: ${t('conn.addrFetching')}`);
  } else if (c.fwState === 'none' && !c.foreign) {
    out.push(`${t('conn.firmware')}: ${t('conn.fwOld')}`);
  }
  const k = c.clock;
  if (k) {
    const src = k.src === 'GPS' ? t('conn.clockGps') : k.src === 'PC' ? t('conn.clockPc') : t('conn.clockNone');
    out.push(`${t('conn.clock')}: ${src}` + (k.src !== 'NONE' && k.utc > 0 ? ` (${formatLocalTimestamp(k.utc * 1000).slice(0, -4)})` : ''));
  }
  return out;
}

function renderConnDetail() {
  // 書き込みページは基板に合うタブで開く。LED リング版の基板には、v2 を選んでいても OTAMA のタブを出す
  $('linkFlash').href = 'flash.html#' + (state.isConnected && isRingBuild(state.conn.fwBuild) ? 'otama' : modelProfile.id);
  const list = $('connDetail');
  const show = state.isConnected || state.reconnecting;
  $('connDetailGroup').hidden = !show;
  list.textContent = '';
  if (show) {
    for (const line of connDetailLines()) {
      const li = document.createElement('li');
      li.textContent = line;
      list.appendChild(li);
    }
  }
  renderStatus();
}

// ========== Device settings (Advanced drawer) ==========
const FEATURE_KEYS = { SD: 'sdEnabled', EXT: 'extEnabled', OLED: 'oledEnabled', LED: 'ledEnabled', FACE: 'faceEnabled', BUZZER: 'buzzerEnabled', VIB: 'vibEnabled', GPS: 'gpsEnabled' };

function renderThreshInfo() {
  const el = $('threshInfo');
  if (!state.isConnected) el.textContent = '';
  else if (busy.autoThresh) el.textContent = t('thresh.calibrating', { m: busy.autoThreshM });
  else if (modelProfile.fmtV1 && state.threshold != null) el.textContent = t('v1.threshCurrent', { sig: state.threshold, rst: state.v1.thrRst ?? '?', max: ADC_MAX });
  else if (state.threshold != null) el.textContent = t('thresh.current', {
    sig: state.threshold, duty: state.pwmDuty ?? '?', vth: state.v21.vth != null ? state.v21.vth.toFixed(1) : '?' });
  else el.textContent = t('thresh.fetching');
}

// ---- v2.1 だけ: コンパレータのしきい値（VTH）、ベースラインと較正、HV の監視 ----
// AUTO_VTH・CALIBRATE・AUTO_BASE・NOISE は基板が返事をするまでボタンを押せなくする。返事が来なかった
// ときのために、それぞれ時間で戻す（基板は数秒〜十数秒かかる）。
const v21Timers = {};
function v21Busy(key, ms) {
  clearTimeout(v21Timers[key]);
  v21Timers[key] = setTimeout(() => {
    const v = state.v21;
    if (key === 'vth') { v.vthCal = false; v.vthSweep = null; }
    if (key === 'cal') v.cal = null;
    if (key === 'noise') v.noiseBusy = false;
    renderV21();
  }, ms);
}

function renderV21() {
  const on = state.isConnected, v = state.v21;
  const f1 = x => (x == null ? '--' : x.toFixed(1));
  const busyAny = v.vthCal || v.cal != null;

  // VTH
  let vthMsg = '';
  if (on) {
    if (v.vthCal) vthMsg = v.vthSweep ? t('vth.sweeping', { mv: f1(v.vthSweep.mv), rate: v.vthSweep.rate.toLocaleString(uiLocale()) }) : t('vth.sweepStart');
    else if (v.vth != null) vthMsg = t('vth.current', { mv: f1(v.vth) }) + (v.tp2Mv != null ? ' · ' + t('vth.tp2', { tp2: f1(v.tp2Mv) }) : '');
    else vthMsg = t('vth.fetching');
  }
  $('vthInfo').textContent = vthMsg;
  const res = on && !v.vthCal && v.vthResult ? v.vthResult : '';
  $('vthResult').textContent = res;
  $('vthResult').hidden = !res;
  if (v.vth != null && document.activeElement !== $('vthMv')) $('vthMv').value = v.vth;

  // ベースラインと較正
  let calMsg = '';
  if (on) {
    if (v.cal) calMsg = t('cal.running', { what: v.cal }) + (v.calMsg ? '\n' + v.calMsg : '');
    else if (v.baseMv != null || v.ofs != null) {
      calMsg = t('cal.status', { base: f1(v.baseMv), ofs: f1(v.ofs), gain: v.gain != null ? f1(v.gain) : '--' });
    } else calMsg = t('cal.fetching');
  }
  $('calInfo').textContent = calMsg;
  const low = on && !v.cal && v.baseMv != null && v.baseMv < 55;
  $('calLow').hidden = !low;
  $('calWarn').textContent = on && v.lastWarn ? v.lastWarn : '';
  $('calWarn').hidden = !(on && v.lastWarn);

  let noiseMsg = '';
  if (on && v.noiseBusy) noiseMsg = t('noise.running');
  else if (on && v.noise) {
    const nz = v.noise;
    noiseMsg = t('noise.result', {
      p50: nz.p50 != null ? nz.p50.toFixed(0) : '--', trim: f1(nz.trim), rms: f1(nz.rms),
      p98: nz.p98 != null ? nz.p98.toFixed(0) : '--',
      zero: nz.n ? (100 * (nz.zero || 0) / nz.n).toFixed(1) : '--',
    });
  }
  $('noiseInfo').textContent = noiseMsg;
  $('noiseInfo').hidden = !noiseMsg;

  // HV の監視
  let hvMsg = '';
  if (on) hvMsg = v.hvV != null
    ? t('hvmon.current', { v: v.hvV.toFixed(2) }) + (v.hvMonMv != null ? ' · ' + t('hvmon.detail', { mon: f1(v.hvMonMv), k: v.hvK != null ? v.hvK.toFixed(3) : '?' }) : '')
    : t('hvmon.fetching');
  $('hvMonInfo').textContent = hvMsg;
  $('hvMonWarn').hidden = !(on && v.hvV != null && (v.hvV < 27 || v.hvV > 31));

  ['btnSetVth', 'btnGetVth', 'btnGetBase', 'btnGetHvMon', 'btnHvCal'].forEach(id => { $(id).disabled = !on; });
  ['btnAutoVth', 'btnCalibrate', 'btnAutoBase'].forEach(id => { $(id).disabled = !on || busyAny; });
  $('btnSetVth').disabled = !on || busyAny;
  $('btnNoise').disabled = !on || v.noiseBusy;
}

function renderPwmInfo() {
  const el = $('pwmInfo');
  if (!state.isConnected) el.textContent = '';
  else if (state.pwmCalibrating) el.textContent = t('pwm.calibrating', { target: pwmCalTarget });
  else if (state.pwmDuty != null) el.textContent = t('pwm.current', { duty: state.pwmDuty });
  else el.textContent = t('pwm.fetching');
}

function renderBeepInfo() {
  const el = $('beepInfo');
  if (!state.isConnected) el.textContent = '';
  else if (state.beepMin != null) el.textContent = t('beep.current', { min: state.beepMin, max: state.beepMax, ms: state.beepMs });
  else el.textContent = t('beep.fetching');
}

function renderVibInfo() {
  const el = $('vibInfo');
  if (!state.isConnected) el.textContent = '';
  else if (state.vibMin != null) el.textContent = t('vib.current', { min: state.vibMin, max: state.vibMax });
  else el.textContent = t('vib.fetching');
}

// ---- OTAMA だけ: LED リング（RING-PROTOCOL.md）----
// 色の割り当て。x = 波高の対数での位置（0 = しきい値、1 = ADC 最大）。ファームの ringHueFromX / 色の表と同じ式。
//   PAL 0: 色相 = (1 − x) × 240°、彩度・明度は最大（青 → 水色 → 緑 → 黄 → 赤）
//   PAL 1: x = 0 青 (30,70,255) → x = 0.5 白 (255,255,255) → x = 1 橙 (255,110,0)、RGB の直線補間
function ringColorAt(pal, x) {
  x = Math.min(1, Math.max(0, x));
  if (pal === 1) {
    const a = x < 0.5 ? [30, 70, 255] : [255, 255, 255];
    const b = x < 0.5 ? [255, 255, 255] : [255, 110, 0];
    const f = x < 0.5 ? x / 0.5 : (x - 0.5) / 0.5;
    return a.map((v, i) => Math.round(v + (b[i] - v) * f));
  }
  const h = (1 - x) * 240 / 60;   // 0..4（色相 0°〜240° を 60° ずつ）。0 = 赤、4 = 青
  const k = Math.floor(h), f = h - k;
  const rgb = [[1, f, 0], [1 - f, 1, 0], [0, 1, f], [0, 1 - f, 1], [0, 0, 1]][Math.min(k, 4)];
  return rgb.map(v => Math.round(v * 255));
}

function drawRingSwatch() {
  const cv = $('ringSwatch');
  const ctx = cv.getContext('2d');
  const pal = (state.ring.cfg || RING_DEFAULTS).pal;
  const w = cv.width, h = cv.height;
  for (let i = 0; i < w; i++) {
    const [r, g, b] = ringColorAt(pal, i / (w - 1));
    ctx.fillStyle = `rgb(${r},${g},${b})`;
    ctx.fillRect(i, 0, 1, h);
  }
}

// 基板の "### RING: ..." の行を、画面に出す 1 文にする。知らない文言はそのまま見せる。
function ringMsgText(msg) {
  if (!msg) return '';
  let m;
  if ((m = msg.match(/^bad value \((\w+) ([\d-]+)\)/i))) return t('ring.msgBad', { key: m[1], range: m[2] });
  if (/^setting saved/i.test(msg)) return t('ring.msgRestart');
  if ((m = msg.match(/^preview x=([\d.]+)/i))) return t('ring.msgPreview', { x: m[1] });
  if (/^(preview|test) skipped \(ring off\)/i.test(msg)) return t('ring.msgSkipOff');
  if (/skipped \(scope on\)/i.test(msg)) return t('ring.msgSkipScope');
  if (/^wiring test done/i.test(msg)) return t('ring.msgWiringDone');
  if (/GPIO21|GPS/i.test(msg)) return t('ring.msgGps');
  return msg;
}

const ringUi = { brTimer: null, wiringUntil: 0, wiringTimer: null };

function renderRing() {
  if (!modelProfile.ring) return;
  const r = state.ring, on = state.isConnected;
  const cfg = r.cfg;
  const live = on && !!cfg;                    // 設定の欄を使える（RINGCFG が来ている）
  const ringOn = r.on === true;
  // ON/OFF
  const sw = $('ringOnSw');
  sw.disabled = !on || r.on == null;
  sw.setAttribute('aria-checked', ringOn ? 'true' : 'false');
  if (on && r.on == null) sw.dataset.unknown = ''; else delete sw.dataset.unknown;
  // ファームの案内
  const note = $('ringFwNote');
  if (on && r.checked && !cfg) { note.hidden = false; note.textContent = t('ring.fwOld'); }
  else if (on && !cfg) { note.hidden = false; note.textContent = t('ring.fetching'); }
  else if (on && r.on === false) { note.hidden = false; note.textContent = t('ring.offNote'); }
  else note.hidden = true;
  // 設定の欄
  const v = cfg || RING_DEFAULTS;
  const br = $('ringBr');
  br.disabled = !live;
  // つまみを動かしている間や、送った値の返事を待っている間は、画面の値を基板の値で上書きしない
  if (br.value !== String(v.br) && ringUi.brTimer == null && document.activeElement !== br) br.value = v.br;
  $('ringBrVal').textContent = br.value;
  for (const [id, key, descKey] of [['ringStyle', 'style', 'ring.styleDesc'], ['ringPal', 'pal', 'ring.palDesc'], ['ringIdle', 'idle', 'ring.idleDesc']]) {
    $(id).querySelectorAll('button').forEach(b => {
      b.disabled = !live;
      b.classList.toggle('active', live && parseInt(b.dataset.v) === v[key]);
    });
    $(id + 'Desc').textContent = t(descKey + v[key]);
  }
  const rare = $('ringRareSw');
  rare.disabled = !live;
  rare.setAttribute('aria-checked', live && v.rare === 1 ? 'true' : 'false');
  drawRingSwatch();
  // 試し光り・配線テスト（リングが ON のときだけ。配線テストは約 5.6 秒かかるので、そのあいだは押せない）
  const wiring = performance.now() < ringUi.wiringUntil;
  $('ringPrevX').disabled = !live || !ringOn;
  $('btnRingPreview').disabled = !live || !ringOn;
  $('btnRingWiring').disabled = !live || !ringOn || wiring;   // RING_TEST は RINGCFG に答えるファームにだけある
  $('ringPrevVal').textContent = $('ringPrevX').value;
  $('ringMsg').textContent = on ? ringMsgText(r.msg) : '';
}

// OKOME だけ: SiPM のバイアス電圧（HV）。25.9 / 27.1 / 27.9 V の 3 段。
function renderHv() {
  const on = state.isConnected;
  const el = $('hvInfo');
  $('hvSelect').querySelectorAll('button').forEach(b => {
    b.disabled = !on || busy.hv != null;
    b.classList.toggle('active', on && state.hv != null && parseFloat(b.dataset.hv) === state.hv);
  });
  if (!on) el.textContent = '';
  else if (busy.hv != null) el.textContent = t('hv.switching', { v: busy.hv });
  else if (state.hv != null) el.textContent = t('hv.current', { v: state.hv });
  else el.textContent = t('hv.fetching');
  if (!on) $('hvAfter').hidden = true;
}

const modeName = m => m ? m.charAt(0) + m.slice(1).toLowerCase() : '--';

function renderModeInfo() {
  const el = $('modeInfo');
  if (!state.isConnected) el.textContent = '';
  else if (busy.modeSwitch) el.textContent = t('mode.switching', { mode: modeName(busy.modeSwitch) });
  else if (state.mode) el.textContent = t('mode.current', { mode: modeName(state.mode) });
  else el.textContent = t('mode.fetching');
}

function renderModeButtons() {
  $('modeSelect').querySelectorAll('button').forEach(btn => {
    btn.disabled = !state.isConnected;
    btn.classList.toggle('active', state.isConnected && btn.dataset.mode === state.mode);
  });
  if (!modelProfile.fmtV1) $('modeBadge').textContent = modeName(state.mode);
}

// ---- V1: 基板の種類（Nano / ESP32-S3）、Master / Slave、ESP32-S3 だけの項目 ----
function renderV1Board() {
  const v1 = modelProfile.fmtV1;
  if (v1 && state.v1.board) document.body.dataset.v1board = state.v1.board; else delete document.body.dataset.v1board;
  syncDrawerNav();
  if (!v1) return;
  ['threshSignal', 'threshReset', 'autoMargin'].forEach(id => { $(id).max = String(ADC_MAX); });
  renderV1Mode();
  renderV1Opts();
}

function renderV1Mode() {
  if (!modelProfile.fmtV1) return;
  const on = state.isConnected, m = state.v1.mode;
  $('v1ModeSelect').querySelectorAll('button').forEach(btn => {
    btn.disabled = !on;
    btn.classList.toggle('active', on && state.v1.modeKnown && Number(btn.dataset.v1mode) === m);
  });
  const name = m ? 'Slave' : 'Master';
  $('v1ModeInfo').textContent = !on ? '' : state.v1.modeKnown ? t('mode.current', { mode: name }) : t('mode.fetching');
  $('modeBadge').textContent = on && state.v1.modeKnown ? name : '--';
}

function renderV1Opts() {
  if (!modelProfile.fmtV1) return;
  const on = state.isConnected, v1 = state.v1;
  $('v1Sample').disabled = !on || !v1.sample; if (v1.sample) $('v1Sample').value = v1.sample;
  $('v1Coinc').disabled = !on || !v1.coinc;   if (v1.coinc) $('v1Coinc').value = v1.coinc;
  $('btnV1Reset').disabled = !on;
  $('v1Info').textContent = v1.info || '';
}

function renderFeatures() {
  qsa('.switch[data-feature]').forEach(sw => {
    const v = state[FEATURE_KEYS[sw.dataset.feature]];
    sw.disabled = !state.isConnected;
    sw.setAttribute('aria-checked', v === true ? 'true' : 'false');
    if (state.isConnected && v == null) {
      sw.dataset.unknown = '';
      sw.title = t('feat.fetching');
    } else {
      delete sw.dataset.unknown;
      sw.title = state.isConnected ? t(v ? 'common.on' : 'common.off') : '';
    }
  });
  $('sdFailHint').hidden = !(state.isConnected && state.sdFail && state.sdEnabled !== false);
  renderGpsInfo();
}

// GPS の状態。スイッチが ON のときだけ見せる。
function renderGpsInfo() {
  renderGpsAux();
  const box = $('gpsBox'), info = $('gpsInfo'), btn = $('btnGpsToUpload');
  const on = state.isConnected && state.gpsEnabled === true;
  box.hidden = !on;
  if (!on) return;
  const g = state.gps;
  const hasPos = !!(g && g.valid && g.lat != null && g.lon != null);
  let msg;
  if (!g || g.nmea === undefined) msg = t('gps.waiting');
  else if (!g.nmea) msg = t('gps.noNmea');
  else if (!hasPos) msg = t('gps.searching', { sats: g.sats ?? 0 });
  else msg = t('gps.fixed', { sats: g.sats ?? '?', lat: g.lat.toFixed(6), lon: g.lon.toFixed(6), alt: g.alt != null ? g.alt.toFixed(1) : '?' });
  if (g && g.ppsCount !== undefined) {
    const ppsOk = g.ppsCount > 0 && g.ppsAgeMs != null && g.ppsAgeMs < 3000;
    msg += '\n' + t('gps.pps', { state: t(ppsOk ? 'gps.ppsOk' : 'gps.ppsNone'), sync: g.sync ?? 0, ok: g.linesOk ?? 0, bad: g.linesBad ?? 0 });
  } else if (!g) {
    msg += '\n' + t('gps.hint');
  }
  if (state.gpsRec.pps || state.gpsRec.pos) msg += '\n' + t('gps.rec', gpsRecParams());
  const cd = state.gpsRec.clockDiffMs;
  if (cd != null && (cd < -300 || cd > 1500)) msg += '\n' + t('gps.clockOff', { sec: (cd / 1000).toFixed(1) });
  info.textContent = msg;
  btn.hidden = !hasPos;
}

const gpsRecParams = () => {
  const r = state.gpsRec;
  return { pps: r.pps, pos: r.pos, utc: r.lastPpsUtc != null ? new Date(r.lastPpsUtc * 1000).toISOString().replace('.000Z', 'Z') : '--' };
};

// 測定画面の「GPS」欄。スイッチが ON の間だけ出し、記録した PPS の件数を添える。
function renderGpsAux() {
  const on = state.isConnected && state.gpsEnabled === true;
  $('gpsAux').hidden = !on;
  if (!on) return;
  const g = state.gps, r = state.gpsRec;
  const hasPos = !!(g && g.valid && g.lat != null && g.lon != null);
  let head;
  if (!g || g.nmea === undefined) head = t('gps.auxWait');
  else if (!g.nmea) head = t('gps.auxNoNmea');
  else if (!hasPos) head = t('gps.auxSearching');
  else head = t('gps.auxFixed', { sats: g.sats ?? '?' });
  $('gpsAuxVal').textContent = r.pps ? head + ' · ' + t('gps.auxRec', { pps: r.pps }) : head;
  $('gpsAuxVal').title = t('gps.auxTitle', gpsRecParams());
}

// ON の間、機能のドロワーが開いていれば状態を取り直す (位置の行は 60 秒に 1 回しか出ないので)。
function pollGps() {
  if (!state.isConnected || state.gpsEnabled !== true) return;
  const drawer = $('adv-features');
  if (drawer && drawer.open) sendCommand('GET_GPS');
}

function renderBleNameInfo() {
  const el = $('bleNameInfo');
  el.style.whiteSpace = 'pre-line';
  if (busy.rename) { el.textContent = t('conn.bleNameSaving', { name: busy.rename }); return; }
  el.textContent = state.bleName
    ? t('conn.bleNameCurrent', { name: state.bleName }) + '\n' + t('conn.bleNameHint')
    : t('conn.bleNameHint');
}

function renderDeviceControls() {
  const on = state.isConnected;
  ['btnSetThresh', 'btnGetThresh', 'btnGetPwm', 'btnSetBleName', 'btnSetBeep', 'btnTestBeep', 'btnSetVib']
    .forEach(id => { $(id).disabled = !on; });
  $('btnAutoThresh').disabled = !on || busy.autoThresh;
  $('btnAutoPwm').disabled = !on || state.pwmCalibrating;
  $('btnSetPwm').disabled = !on || state.pwmCalibrating;
  $('btnTestVib').disabled = !on || busy.testVib;
  // The baud rate applies to the next USB connection.
  $('advBaudRate').disabled = on && state.connectionType === 'usb';
  $('drawerOffline').hidden = on;
  renderModeButtons();
  renderFeatures();
  renderRing();
}

function renderDeviceAll() {
  renderThreshInfo();
  renderPwmInfo();
  renderBeepInfo();
  renderVibInfo();
  renderModeInfo();
  renderHv();
  renderV21();
  renderRing();
  renderBleNameInfo();
  renderDeviceControls();
}

// Inline message under a field group instead of alert(); cleared on the next edit.
function fieldMsg(id, text) {
  const el = $(id);
  el.textContent = text;
  el.hidden = false;
  const group = el.closest('.group') || el.parentElement;
  const clear = () => { el.hidden = true; group.removeEventListener('input', clear); };
  group.addEventListener('input', clear);
}

// ========== Numbers under the graphs ==========
function updateStats() {
  const s = state.stats;
  const n = s.n;   // every event received, including any dropped from memory at the cap
  $('statTotalEvents').textContent = n.toLocaleString(uiLocale());
  $('ds_total').textContent = n;

  if (n === 0) {
    $('statRate').textContent = '0.000';
    $('statRateErr').textContent = '—';
    $('statAdc').textContent = '--';
    $('statDeadtime').textContent = '--';
    $('statElapsed').textContent = '00:00:00';
    ['ds_elapsed', 'ds_rate', 'ds_rateStd', 'ds_devCounts', 'ds_liveTime', 'ds_deadtime', 'ds_adcMean', 'ds_adcMax',
     'ds_temp', 'ds_tempStd', 'ds_tempRange', 'ds_hum', 'ds_humRange', 'ds_press', 'ds_pressRange', 'ds_digRate', 'ds_anaMean',
     'ds_coinc', 'ds_coincAcc', 'ds_flagLowBase', 'ds_flagPile', 'ds_flagSat']
      .forEach(id => { $(id).textContent = '--'; });
    renderCoinc(null);
    return;
  }

  const r = rateSummary();
  const elapsedStr = formatTime(r.elapsedUs / 1000); // formatTime expects ms
  $('statElapsed').textContent = elapsedStr;
  $('ds_elapsed').textContent = elapsedStr + ` (${(r.elapsedUs / 1e6).toFixed(1)} s)`;

  $('statRate').textContent = r.rate.toFixed(3);
  $('statRateErr').textContent = r.rateStd.toFixed(3);
  $('ds_rate').textContent = r.rate.toFixed(4) + ' ' + t('unit.cps');
  $('ds_rateStd').textContent = r.rateStd.toFixed(4) + ' ' + t('unit.cps');
  $('ds_devCounts').textContent = r.counts;
  $('ds_liveTime').textContent = formatTime(Math.max(0, r.liveUs) / 1000) + ` (${(r.liveUs / 1e6).toFixed(1)} s)`;

  // Deadtime of this session only (the board's counter runs from boot / RESET).
  const deadSec = r.deadUs / 1e6;
  $('statDeadtime').textContent = deadSec.toFixed(3);
  $('ds_deadtime').textContent = deadSec.toFixed(3) + ' s';

  const avgAdc = s.sumAdc / n;
  $('statAdc').textContent = avgAdc.toFixed(0);
  $('ds_adcMean').textContent = avgAdc.toFixed(1);
  $('ds_adcMax').textContent = s.maxAdc;

  // Each BME280 field is divided by its own count of valid readings; with no
  // sensor the firmware prints "nan" and there is nothing to average (R-12).
  if (s.nTemp > 0) {
    const avgTemp = s.sumTemp / s.nTemp;
    const tempStd = Math.sqrt(Math.max(0, s.sumTemp2 / s.nTemp - avgTemp * avgTemp));
    $('ds_temp').textContent = avgTemp.toFixed(2) + ' °C';
    $('ds_tempStd').textContent = tempStd.toFixed(2) + ' °C';
    $('ds_tempRange').textContent = `${s.maxTemp.toFixed(1)} / ${s.minTemp.toFixed(1)} °C`;
  } else {
    $('ds_temp').textContent = $('ds_tempStd').textContent = $('ds_tempRange').textContent = '--';
  }
  if (s.nHum > 0) {
    $('ds_hum').textContent = (s.sumHum / s.nHum).toFixed(2) + ' %';
    $('ds_humRange').textContent = `${s.maxHum.toFixed(1)} / ${s.minHum.toFixed(1)} %`;
  } else {
    $('ds_hum').textContent = $('ds_humRange').textContent = '--';
  }
  if (s.nPress > 0) {
    $('ds_press').textContent = (s.sumPress / s.nPress).toFixed(2) + ' hPa';
    $('ds_pressRange').textContent = `${s.maxPress.toFixed(1)} / ${s.minPress.toFixed(1)} hPa`;
  } else {
    $('ds_press').textContent = $('ds_pressRange').textContent = '--';
  }

  $('ds_digRate').textContent = s.digHits.map(h => ((h / n) * 100).toFixed(1) + '%').join(' / ');
  $('ds_anaMean').textContent = s.sumAna.map(a => (a / n).toFixed(0)).join(' / ');
  renderCoinc(coincSummary());

  // v2.1: Flags の内訳（FMT:3 のイベントのうち、その印が付いた割合）
  const pct = k => s.nFmt3 ? `${(100 * k / s.nFmt3).toFixed(1)} % (${k})` : '--';
  $('ds_flagLowBase').textContent = pct(s.flagLowBase);
  $('ds_flagPile').textContent = pct(s.flagPile);
  $('ds_flagSat').textContent = pct(s.flagSat);
}

// 同時計数（外部検出器 1〜3 のどれかと同時だったイベント）の率と、偶然に重なる分の目安。
// 計測画面の下の行には、外部検出器が ON のとき（または同時が 1 件でもあったとき）だけ出す。
function renderCoinc(c) {
  const perHour = v => (v * 3600 < 10 ? (v * 3600).toFixed(1) : Math.round(v * 3600).toString());
  const show = !!c && (state.extEnabled === true || c.count > 0);
  $('coincAux').hidden = !show;
  if (!c) return;
  const digits = c.rate >= 0.1 ? 3 : 4;
  $('coincRate').textContent = c.rate.toFixed(digits);
  $('coincErr').textContent = c.rateStd.toFixed(digits);
  const accTitle = t('coinc.accTitle', { acc: perHour(c.accidental), w: c.windowUs, k: c.inputs });
  $('coincAux').title = t('coinc.auxTitle', { n: c.count, h: perHour(c.rate) }) + '\n' + accTitle;
  $('ds_coinc').textContent = `${c.rate.toFixed(4)} ± ${c.rateStd.toFixed(4)} ${t('unit.cps')} (${t('coinc.perHour', { h: perHour(c.rate) })}, ${t('coinc.count', { n: c.count })})`;
  $('ds_coincAcc').textContent = `${c.accidental.toPrecision(2)} ${t('unit.cps')} (${t('coinc.perHour', { h: perHour(c.accidental) })})`;
  $('ds_coincAcc').title = accTitle;
}

function updateEnvCards() {
  const n = state.events.length;
  const last = n > 0 ? state.events[n - 1] : null;
  const f = v => (last && !isNaN(v)) ? v.toFixed(1) : '--';
  $('envTemp').textContent  = f(last && last.temp_c);
  $('envHum').textContent   = f(last && last.hum_pct);
  $('envPress').textContent = f(last && last.press_hpa);
}

function updateExtGrid() {
  const n = state.events.length;
  const last = n > 0 ? state.events[n - 1] : null;
  let html = '<span class="ext-list">';
  for (let i = 1; i <= 3; i++) {
    const d = last ? last['d' + i] : null;
    const a = last ? last['a' + i] : '--';
    const title = t('ext.cellTitle', { n: i, d: last ? d : '--', a });
    html += `<span class="ext" title="${esc(title)}"><span class="ext-n">${i}</span>` +
            `<span class="ext-dot${d === 1 ? ' on' : ''}"></span>${esc(a)}</span>`;
  }
  $('extGrid').innerHTML = html + '</span>';
}

function updateTable() {
  const tbody = $('dataTableBody');
  const events = state.events;
  const maxRows = 100;
  // Only the newest maxRows can survive the trim below, so don't build the rest.
  const from = Math.max(lastTableLength, events.length - maxRows);
  const fmt = (v, d = 1) => (isNaN(v) ? '--' : v.toFixed(d));
  for (let i = from; i < events.length; i++) {
    const ev = events[i];
    const row = tbody.insertRow(0);
    // Local time on screen (R-13); saved files keep UTC with a trailing Z.
    if (ev.sipm_mv !== undefined) {   // V1: # / PC 時刻 / 時刻 [ms] / ADC / デッドタイム [ms] / 温度 / 電圧 [mV] / モード
      row.innerHTML = `<td>${ev.count}</td><td>${formatLocalTimestamp(ev.pc_timestamp)}</td><td>${ev.timestamp_ms}</td><td>${ev.adc}</td>
        <td>${ev.deadtime_ms}</td><td>${fmt(ev.temp_c, 1)}</td><td>${ev.sipm_mv.toFixed(2)}</td><td>${ev.mode_flag ? 'Slave' : 'Master'}</td>`;
      continue;
    }
    row.innerHTML = `<td>${ev.count}</td>
      <td>${formatLocalTimestamp(ev.pc_timestamp)}</td>
      <td>${ev.timestamp_us}</td>
      <td>${ev.adc}</td>
      <td>${ev.deadtime_us}</td>
      <td>${fmt(ev.temp_c, 1)}</td>
      <td>${fmt(ev.hum_pct, 1)}</td>
      <td>${fmt(ev.press_hpa, 1)}</td>
      <td>${ev.d1}</td><td>${ev.d2}</td><td>${ev.d3}</td>
      <td>${ev.a1}</td><td>${ev.a2}</td><td>${ev.a3}</td>
      <td>${modelProfile.fmt3 ? (ev.flags ?? '--') : (eventUtcString(ev).slice(11, -1) || '--')}</td>`;   // v2.1: Flags（GPS は無い）
  }
  lastTableLength = events.length;
  while (tbody.rows.length > maxRows) tbody.deleteRow(tbody.rows.length - 1);
}

function updateRawDisplay() {
  const el = $('rawDataDisplay');
  el.textContent = state.rawLines.length ? state.rawLines.join('\n') : t('raw.waiting');
  el.scrollTop = el.scrollHeight;
}

function renderExportButtons() {
  const off = exporting || state.events.length === 0;
  $('btnExportDat').disabled = off;
  $('btnExportCsv').disabled = off;
}

function showMemWarningUI() {
  const el = $('memWarning');
  el.hidden = !memWarned;
  if (memWarned) el.textContent = t('warn.memCap', { n: MAX_EVENTS.toLocaleString() });
}

function updateUIBatch() {
  if (!uiDirty) return;
  uiDirty = false;
  updateTable();
  updateEnvCards();
  updateExtGrid();
  renderGpsInfo();
  updateRawDisplay();
  $('noDataMsg').hidden = state.events.length > 0;
  renderExportButtons();
  renderDemoBand();
}

function updateStatsBatch() {
  if (!statsDirty) return;
  statsDirty = false;
  updateStats();
  if (measTimer.active) renderTimer();
  renderMeasureNote();
}

// ========== Graphs ==========
function redrawCharts() {
  if (document.body.dataset.view !== 'measure') return;
  drawHistogram($('histogramChart'));
  drawHitOverlay($('histOverlay'), performance.now());
  drawRate($('rateChart'));
  $('rateDataCount').textContent = state.rateHistory.length;
}

// One rate point per refresh, from the board's counters (core). The histogram
// is redrawn on the same beat; the hit highlight runs on its own.
function refreshCharts() {
  if (document.body.dataset.view === 'measure') drawHistogram($('histogramChart'));
  updateRateChart();
}

let chartRefreshMode = '3000';  // '1000' | '3000' | '10000' | 'manual'
let chartRefreshTimer = null;

function applyChartRefreshMode(mode) {
  chartRefreshMode = mode;
  if (chartRefreshTimer) { clearInterval(chartRefreshTimer); chartRefreshTimer = null; }
  $('refreshSelect').querySelectorAll('button').forEach(b => {
    b.classList.toggle('active', b.dataset.interval === mode);
  });
  if (mode === 'manual') {
    $('btnRefreshNow').disabled = false;
  } else {
    $('btnRefreshNow').disabled = true;
    chartRefreshTimer = setInterval(refreshCharts, parseInt(mode));
  }
}

// Bins hit in the last moment glow; the loop runs only while something glows.
let hitLoopOn = false;
function startHitLoop() {
  if (hitLoopOn || reducedMotion || document.body.dataset.view !== 'measure') return;
  hitLoopOn = true;
  requestAnimationFrame(hitFrame);
}
function hitFrame() {
  const active = drawHitOverlay($('histOverlay'), performance.now());
  if (active && document.body.dataset.view === 'measure' && !document.hidden) requestAnimationFrame(hitFrame);
  else hitLoopOn = false;
}

// PNG of a graph. The canvas is transparent, so paint it white first, or the
// axes vanish in viewers with a dark background. Saved at displayed size x DPR.
function saveChartPng(canvasId, baseName) {
  const src = $(canvasId);
  if (!src || !src.width || !src.height) return;
  const out = document.createElement('canvas');
  out.width = src.width;
  out.height = src.height;
  const ctx = out.getContext('2d');
  ctx.fillStyle = '#ffffff';
  ctx.fillRect(0, 0, out.width, out.height);
  ctx.drawImage(src, 0, 0);
  const name = `${getFilePrefix()}_${baseName}_${formatDateForFile()}.png`;
  out.toBlob(blob => { if (blob) downloadBlob(name, blob); }, 'image/png');
}

// ========== Save rail ==========
let lastAutoSaveErr = '';
function updateAutoSaveUI() {
  const as = state.autoSave;
  const enabled = !!(as.enabled && as.dirHandle);
  const st = $('autoSaveStatus');
  $('autoSaveIntro').hidden = enabled;
  $('selectFolderLabel').textContent = t(enabled ? 'autosave.change' : 'autosave.selectFolder');
  $('btnSelectFolder').className = 'btn ' + (enabled ? 'btn-line' : 'btn-primary');
  $('btnPreFolder').hidden = enabled;
  $('preFolderInfo').hidden = !enabled;
  $('fabDot').classList.toggle('on', enabled && !as.lastError);
  // 保存状態は「自動保存オフ／オン／書き込みエラー」の 3 つ。オフは手動保存の有無と関係ない
  const chip = $('autoSaveChip');
  const chipKind = enabled ? (as.lastError ? 'err' : 'on') : 'off';
  const chipText = t({ off: 'autosave.chipOff', on: 'autosave.chipOn', err: 'autosave.chipErr' }[chipKind]);
  if (chip.textContent !== chipText) chip.textContent = chipText;   // role=status: 変わったときだけ書き換える
  const chipCls = 'save-chip ' + chipKind;
  if (chip.className !== chipCls) chip.className = chipCls;
  const errNow = enabled ? (as.lastError || '') : '';
  if (errNow !== lastAutoSaveErr) { lastAutoSaveErr = errNow; renderMessages(); }
  if (!enabled) { st.hidden = true; return; }

  const format = settings.autoSaveFormat;
  const main = format === 'csv' ? 'csv' : 'dat';
  const ext = format === 'both' ? '.dat / .csv' : '.' + format;
  // The file actually written last, or the one the next write will start.
  const stem = as.lastFile[main]
    ? as.lastFile[main].replace(/\.(dat|csv)$/, '')
    : `${demo.on ? 'DEMO_' : ''}${as.prefix || getFileBase()}_${formatLocalDate(new Date())}`;
  const pending = autoSavePendingCount();
  const parts = [
    `<div class="as-head">${esc(t('autosave.saving'))}</div>`,
    `<div class="as-file">${esc(stem + ext)}</div>`,
    `<div class="as-count">${esc(t('autosave.written', { n: as.written[main].toLocaleString(uiLocale()) }))}</div>`,
    `<div class="as-note">${esc(t('autosave.since'))}</div>`,
  ];
  if (as.intervalMs >= 2 * AUTOSAVE_MIN_INTERVAL_MS) {
    parts.push(`<div class="as-note">${esc(t('autosave.slow', { sec: Math.round(as.intervalMs / 1000) }))}</div>`);
  }
  // Events that would be lost if the tab closed right now (N-15).
  if (pending > 0 && (as.intervalMs >= 2 * AUTOSAVE_MIN_INTERVAL_MS || as.lastError)) {
    parts.push(`<div class="as-note">${esc(t('autosave.pending', { n: pending }))}</div>`);
  }
  if (as.lastError) parts.push(`<div class="as-err">${esc(t('autosave.writeError', { msg: as.lastError }))}</div>`);
  st.className = 'autosave-status' + (as.lastError ? ' as-error' : '');
  st.innerHTML = parts.join('');
  st.hidden = false;
}

// The band stays while synthetic data is on screen, even after the demo stops.
function renderDemoBand() {
  const n = state.events.length;
  const synthetic = demo.on || (n > 0 && state.events[n - 1].demo);
  if ($('demoBanner').hidden === !synthetic) return;
  $('demoBanner').hidden = !synthetic;
  syncHeights();
}

function renderDemoUI() {
  $('demoSection').hidden = !demo.on;
  $('btnOpenDemoSet').hidden = !demo.on;
  renderDemoBand();
  renderMeasureNote();
  $('demoRateLabel').textContent = t('demo.rate', { r: demoFmtRate(demo.rate) });
  $('demoScenarioInfo').textContent = t('demo.sc.' + demo.scenario);
  $('demoScenario').querySelectorAll('button').forEach(b => {
    b.classList.toggle('active', b.dataset.scenario === demo.scenario);
  });
  renderDemoInfo();
}

function renderDemoInfo() {
  const el = $('demoInfo');
  if (!demo.on) { el.textContent = ''; return; }
  const now = performance.now();
  const lines = [t('demo.info', {
    lam: demoFmtRate(demoRate(now)),
    n: demo.count.toLocaleString(uiLocale()),
    // OKOME のイベントの温度は、環境温度 + 6 のチップ温度（core.js の demoMakeEvent と同じ）
    temp: (demo.env.temp + (modelProfile.id === 'okome' ? 6 : 0)).toFixed(1),
    press: demo.env.press.toFixed(1),
  })];
  if (demo.scope.on) lines.push(t('demo.infoScope'));
  else if (now < demo.burstUntilMs) lines.push(t('demo.infoBurst'));
  el.textContent = lines.join('\n');
}

// ========== Server upload (Advanced drawer) ==========
function uploadSetButtons() {
  const u = state.upload;
  const loggedIn = !!u.token;
  $('btnUploadLogin').disabled  = u.loggingIn || u.enabled;
  $('btnUploadStart').disabled  = !loggedIn || u.enabled || u.loggingIn || demo.on;
  $('btnUploadStop').disabled   = !u.enabled;
  $('btnUploadResend').disabled = !loggedIn || !u.enabled;
  $('btnUploadLogout').disabled = !loggedIn || u.enabled;
  // Locking the identity fields while running avoids silently switching streams
  // mid-run; everything else stays editable.
  ['uploadStationId', 'uploadPassword'].forEach(id => { $(id).disabled = u.enabled; });
}

function updateUploadUI() {
  const u = state.upload;
  const el = $('uploadStatus');
  const counters = $('uploadCounters');
  uploadSetButtons();
  const queued = u.queue.length;
  let cls = 'idle', text;
  if (u.loggingIn) {
    text = t('upload.stLoggingIn');
  } else if (u.authError) {
    cls = 'error'; text = u.lastError || t('upload.stAuthError');
  } else if (!u.serverUrl || !u.stationId || !u.token) {
    text = t('upload.stNotConfigured');
  } else if (!u.enabled) {
    text = t('upload.stReady', { id: u.stationId });
  } else if (navigator.onLine === false) {
    cls = 'warn'; text = t('upload.stOffline', { queued });
  } else if (u.attempt > 0) {
    const sec = Math.max(0, Math.ceil((u.nextAttemptMs - Date.now()) / 1000));
    cls = 'warn'; text = t('upload.stRetrying', { attempt: u.attempt, sec, msg: u.lastError || '' });
  } else if (queued > UPLOAD_QUEUE_SOFT) {
    cls = 'warn'; text = t('upload.stBacklog', { queued });
  } else {
    cls = 'active'; text = t('upload.stActive', { mode: u.apiMode, sent: u.sent, queued });
  }
  el.className = 'upload-status ' + cls;
  el.textContent = text;

  // Losses and refusals are always visible, never folded into the main line.
  const extra = [];
  if (u.dropped > 0) extra.push(t('upload.stDropped', { n: u.dropped }));
  if (u.rejected.length > 0) extra.push(t('upload.stRejected', { n: u.rejected.length }));
  if (u.enabled && u.apiMode === 'legacy') extra.push(t('upload.legacyMode'));
  if (isInsecureServerUrl(u.serverUrl)) extra.push(t('upload.insecure'));
  counters.textContent =
    t('upload.counters', { sent: u.sent, queued, skipped: u.skipped, dropped: u.dropped, rejected: u.rejected.length }) +
    (extra.length ? '\n' + extra.join('\n') : '');
}

Hooks.readUploadForm = () => {
  const u = state.upload;
  u.serverUrl   = UPLOAD_SERVER_URL;   // fixed; the box only shows it
  u.stationId   = $('uploadStationId').value.trim();
  u.deviceLabel = $('uploadDeviceLabel').value.trim();
  u.lat         = $('uploadLat').value.trim();
  u.lon         = $('uploadLon').value.trim();
  u.decimate    = Math.max(1, parseInt($('uploadDecimate').value) || 1);
  u.remember    = $('uploadRemember').checked;
  uploadPassword = $('uploadPassword').value;
};

function fillUploadForm() {
  const u = state.upload;
  $('uploadServer').value      = u.serverUrl;
  $('uploadStationId').value   = u.stationId;
  $('uploadDeviceLabel').value = u.deviceLabel;
  $('uploadLat').value         = u.lat;
  $('uploadLon').value         = u.lon;
  $('uploadDecimate').value    = String(u.decimate);
  $('uploadRemember').checked  = u.remember;
  $('uploadPassword').value    = uploadPassword;
  $('uploadRememberWarn').hidden = !u.remember;
}

// ========== Oscilloscope view ==========
function scopeStats() {
  const last = scope.traces[scope.traces.length - 1];
  // With several inputs the numbers are listed in the legend's order (own, ext 1, 2, 3), separated by " / ".
  $('scopePeak').textContent  = last ? last.chans.map(c => Math.round(c.peak)).join(' / ') : '--';
  $('scopeTPeak').textContent = last ? last.chans.map(c => c.tPeak.toFixed(1)).join(' / ') : '--';
  $('scopeCount').textContent = scope.count;
  $('scopeBad').textContent   = scope.bad;
  const now = Date.now();
  $('scopeFps').textContent = (scope.stamps.filter(s => now - s < 5000).length / 5).toFixed(1);
}

// Scope left on by an earlier page while this one is not showing it.
function renderScopeBadge() {
  const el = $('scopeBadge');
  // v2.1 はオシロ中も計数が止まらないので、残っていても知らせることはない（core が OFF にする）
  const on = scope.deviceOn && state.isConnected && !scope.active && scopePauses();
  el.hidden = !on;
  if (!on) return;
  const since = scope.deviceOnSinceMs ? formatTime(Date.now() - scope.deviceOnSinceMs) : '';
  el.textContent = t('scope.countingPausedFor', { time: since });
  el.title = t('scope.chipTitle');
}

// In the scope view the top bar says, all the time, that counting is stopped.
function renderScopeState() {
  const el = $('scopeState');
  if (!scope.active) { el.textContent = ''; return; }
  if (!state.isConnected) {
    el.innerHTML = `<span class="mode-text">${esc(t('scope.title'))} · ${esc(t('common.notConnected'))}</span>`;
  } else if (scope.deviceOn && !scopePauses()) {
    // v2.1, and v2 from firmware 2026-12-26 on its own input: the DMA keeps running, so counting goes on while the scope is open
    el.innerHTML = `<span class="mode-text">${esc(t('scope.title'))} · ${esc(t('scope.countingGoesOn'))}</span>`;
  } else if (scope.deviceOn) {
    const since = scope.deviceOnSinceMs ? formatTime(Date.now() - scope.deviceOnSinceMs) : '';
    el.innerHTML = `<span class="stop-mark"></span>` +
      `<span class="stop-text">${esc(t('scope.countingPausedFor', { time: since }))}</span>` +
      `<span class="mode-text">${esc(t('scope.title'))}</span>`;
  } else {
    el.innerHTML = `<span class="mode-text">${esc(t('scope.preparing'))}</span>`;
  }
}

// The trigger buttons and the re-arm box follow the settings (which the board's replies also set).
// Free-run has no trigger, so there is nothing to re-arm.
function renderScopeTrig() {
  const free = settings.scopeTrig === 'FREE';
  document.querySelectorAll('#scopeTrig button').forEach(b => {
    const on = b.dataset.trig === (free ? 'FREE' : 'NORMAL');
    b.classList.toggle('active', on);
    b.setAttribute('aria-pressed', on ? 'true' : 'false');
  });
  $('scopeRearm').value = settings.scopeRearm;
  $('scopeRearm').disabled = free;
  $('scopeRearmBox').classList.toggle('muted', free);
}

// 入力の選択（自分 / 外部 1〜3）。複数を同時に選べる（切り替えボタン。最後の 1 つは外せない）。
// 外部の入力には、それぞれしきい値の線（トリガー水準）がある。
function renderScopeCh() {
  const list = scopeChList();
  document.querySelectorAll('#scopeCh button').forEach(b => {
    const n = parseInt(b.dataset.ch);
    if (modelProfile.fmtV1) {
      // V1: A〜D の「トリガーする検出器」。つないでいる基板だけ出し、押すと トリガー ⇄ 連続 が変わる
      const here = list.includes(n);
      const on = here && v1Trig.on[n];
      b.hidden = !here;
      b.classList.toggle('active', on);
      b.setAttribute('aria-pressed', on ? 'true' : 'false');
      b.textContent = scopeChName(n);
      return;
    }
    const on = list.includes(n);
    b.classList.toggle('active', on);
    b.setAttribute('aria-pressed', on ? 'true' : 'false');
    if (n > 0) b.textContent = t('scope.chExt', { n });
  });
  // V1: 追加した検出器が無いうちは、選ぶものが無いので行ごと隠す（CSS の .no-links）
  $('scopeChBox').classList.toggle('no-links', modelProfile.fmtV1 && list.length < 2);
  $('scopeCanvas').setAttribute('aria-label', t(list.length > 1 ? 'scope.multiThreshAria' : scopeExtActive() ? 'scope.extThreshAria' : 'scope.threshAria'));
}

function renderScopeControls() {
  renderScopeCh();
  renderScopeTrig();
  $('scopeBleWarn').hidden = state.connectionType !== 'ble';
  $('scopeFreezeLabel').textContent = t(scope.frozen ? 'scope.unfreeze' : 'scope.freeze');
  $('scopeFreeze').querySelector('use').setAttribute('href', scope.frozen ? '#i-play' : '#i-pause');
}

async function openScope() {
  if (scope.active || !state.isConnected) return;
  if (lsGet('consoleScopeNoConfirm') !== '1') {
    const ok = await askConfirm({
      title: t('scope.confirmTitle'),
      body: t(modelProfile.scopePausesCount && !scopePauses() ? 'scope.confirmBodyGoesOn' : 'scope.confirmBody'),
      ok: t('scope.confirmOk'),
      skipKey: 'consoleScopeNoConfirm',
    });
    if (!ok || scope.active || !state.isConnected) return;
  }
  closeDrawer();
  closePop();
  scopeEnter();   // SET_SCOPE_RATE + SET_SCOPE:ON through the command queue
  renderView();
  renderScopeControls();
  scopeStats();
}

// Leaving always turns the scope off, or counting would stay stopped.
function closeScope() {
  if (!scope.active) return;
  scopeLeave();
  renderView();
  renderScopeBadge();
}
Hooks.closeScope = closeScope;

// ========== Save rail (on narrow screens a sheet opened from the 保存 button) ==========
const railMQ = window.matchMedia('(max-width: 820px)');
let railReturnFocus = null;
// detailsId: 開きたい項目（終了条件・デモの設定）。無ければ先頭（保存）を見せる。
function openRail(detailsId) {
  const rail = $('rail');
  if (railMQ.matches && !document.body.classList.contains('rail-open')) {
    railReturnFocus = document.activeElement;
    document.body.classList.add('rail-open');
    $('btnSaveFab').setAttribute('aria-expanded', 'true');
  }
  const det = detailsId ? $(detailsId) : null;
  if (det) det.open = true;
  // 以前にいちばん下までスクロールしていても、開いた直後は目的の場所から見せる
  // 狭い画面では上の帯（閉じるボタン）の下に項目の見出しが来るように、帯の高さ分だけ余白を足す
  rail.scrollTop = det ? Math.max(0, det.offsetTop - 8 - $('btnCloseRail').parentElement.offsetHeight) : 0;
  const target = det ? det.querySelector('summary') : $('railTitle');
  target.focus({ preventScroll: true });
}
function closeRail(restoreFocus) {
  if (!document.body.classList.contains('rail-open')) return;
  document.body.classList.remove('rail-open');
  $('btnSaveFab').setAttribute('aria-expanded', 'false');
  const back = railReturnFocus && railReturnFocus !== document.body && document.contains(railReturnFocus) ? railReturnFocus : $('btnSaveFab');
  railReturnFocus = null;
  if (restoreFocus !== false && back) back.focus({ preventScroll: true });
}

// ========== Advanced drawer ==========
let drawerReturnFocus = null;
// 目次は、移動先の項目が表示されているときだけ出す（機種や V1 の基板で項目が隠れるので、表示状態を見て決める）
function syncDrawerNav() {
  qsa('#drawerNav a').forEach(a => {
    const sec = document.querySelector(a.getAttribute('href'));
    a.hidden = !sec || getComputedStyle(sec).display === 'none';
  });
}

function openDrawer() {
  const d = $('drawer');
  if (d.classList.contains('open')) return;
  syncDrawerNav();
  drawerReturnFocus = document.activeElement;
  d.classList.add('open');
  d.setAttribute('aria-hidden', 'false');
  $('btnOpenAdvanced').setAttribute('aria-expanded', 'true');
  $('btnCloseDrawer').focus({ preventScroll: true });
}
function closeDrawer() {
  const d = $('drawer');
  if (!d.classList.contains('open')) return;
  d.classList.remove('open');
  d.setAttribute('aria-hidden', 'true');
  $('btnOpenAdvanced').setAttribute('aria-expanded', 'false');
  closePop();
  if (drawerReturnFocus && document.contains(drawerReturnFocus)) drawerReturnFocus.focus({ preventScroll: true });
}

// ========== Confirmation dialog ==========
function askConfirm({ title, body, ok, danger, skipKey, alt }) {
  const dlg = $('dlg');
  if (typeof dlg.showModal !== 'function') return Promise.resolve(window.confirm(title + '\n\n' + body));
  return new Promise(resolve => {
    $('dlgTitle').textContent = title;
    $('dlgBody').textContent = body;
    $('dlgOk').textContent = ok || t('common.ok');
    $('dlgOk').className = 'btn btn-primary' + (danger ? ' dlg-ok-danger' : '');
    $('dlgSkipWrap').hidden = !skipKey;
    $('dlgSkip').checked = false;
    $('dlgAlt').hidden = !alt;
    $('dlgAlt').textContent = alt ? alt.label : '';
    dlg.returnValue = '';
    // Resolve from the buttons themselves: Chrome delays the dialog's 'close'
    // event while the page is in the background, which left the answer pending.
    let done = false;
    const finish = yes => {
      if (done) return;
      done = true;
      $('dlgOk').removeEventListener('click', onOk);
      $('dlgCancel').removeEventListener('click', onCancel);
      $('dlgAlt').removeEventListener('click', onAlt);
      dlg.removeEventListener('close', onClose);
      if (dlg.open) dlg.close(yes ? 'ok' : 'cancel');
      if (yes && skipKey && $('dlgSkip').checked) lsSet(skipKey, '1');
      resolve(yes);
    };
    const onOk = e => { e.preventDefault(); finish(true); };
    const onCancel = e => { e.preventDefault(); finish(false); };
    const onClose = () => finish(dlg.returnValue === 'ok');   // Esc and anything else
    // 2 つ目の操作はクリックの中でそのまま呼ぶ（保存先の画面はユーザーの操作からしか開けない）
    const onAlt = e => { e.preventDefault(); finish(false); if (alt) alt.onClick(); };
    $('dlgOk').addEventListener('click', onOk);
    $('dlgCancel').addEventListener('click', onCancel);
    $('dlgAlt').addEventListener('click', onAlt);
    dlg.addEventListener('close', onClose);
    dlg.showModal();
    (danger ? $('dlgCancel') : $('dlgOk')).focus();
  });
}

// 「保存してから消去」。書き終えたと分かるときだけ消す。ダウンロードは確かめられないので消さない
function saveThenClear(format) {
  const n = state.events.length;
  Promise.resolve(format === 'dat' ? exportDat() : exportCsv()).then(result => {
    if (result === 'file') {
      clearAllData();
      showNotice('notice.savedCleared', { n: n.toLocaleString(uiLocale()) });
    } else if (result === 'download') {
      showNotice('notice.notCleared');
    }
  });
}

// ========== Glossary popover ==========
let popFor = null;
function openPop(btn) {
  const [title, body] = glossary(btn.dataset.term);
  $('popTitle').textContent = title;
  $('popBody').textContent = body;
  const pop = $('pop');
  pop.hidden = false;
  const r = btn.getBoundingClientRect();
  const pw = pop.offsetWidth, ph = pop.offsetHeight;
  const x = Math.min(Math.max(8, r.left + r.width / 2 - pw / 2), window.innerWidth - pw - 8);
  let y = r.bottom + 8;
  if (y + ph > window.innerHeight - 8) y = Math.max(8, r.top - ph - 8);
  pop.style.left = x + 'px';
  pop.style.top = y + 'px';
  if (popFor && popFor !== btn) popFor.setAttribute('aria-expanded', 'false');
  popFor = btn;
  btn.setAttribute('aria-expanded', 'true');
}
function closePop() {
  $('pop').hidden = true;
  if (popFor) popFor.setAttribute('aria-expanded', 'false');
  popFor = null;
}

// ========== Language ==========
function setLanguage(lang) {
  currentLang = (lang === 'ja') ? 'ja' : 'en';
  lsSet('uiLang', currentLang);
  applyLanguage();
}

function applyLanguage() {
  document.documentElement.lang = currentLang;
  document.title = t('app.title');
  qsa('[data-i18n]').forEach(el => { el.textContent = t(el.dataset.i18n); });
  qsa('[data-i18n-placeholder]').forEach(el => { el.placeholder = t(el.dataset.i18nPlaceholder); });
  qsa('[data-i18n-title]').forEach(el => {
    const s = t(el.dataset.i18nTitle);
    el.title = s;
    el.setAttribute('aria-label', s);
  });
  qsa('[data-i18n-aria]').forEach(el => { el.setAttribute('aria-label', t(el.dataset.i18nAria)); });
  qsa('.term').forEach(el => {
    const s = t('gloss.label', { term: glossary(el.dataset.term)[0] });
    el.title = s;
    el.setAttribute('aria-label', s);
  });
  qsa('.lang button').forEach(b => {
    b.classList.toggle('active', b.dataset.lang === currentLang);
    b.setAttribute('aria-pressed', b.dataset.lang === currentLang ? 'true' : 'false');
  });
  if (popFor) openPop(popFor);
  renderEverything();
}

// ========== Timed measurement (B-2) and PC sound (D-1) ==========
function fmtLeft(sec) {
  sec = Math.max(0, Math.ceil(sec));
  const h = Math.floor(sec / 3600), m = Math.floor((sec % 3600) / 60), s = sec % 60;
  const p = v => String(v).padStart(2, '0');
  return h ? `${h}:${p(m)}:${p(s)}` : `${p(m)}:${p(s)}`;
}

function renderTimer() {
  const st = timerStatus();
  const el = $('timerStatus');
  $('btnTimerStart').hidden = !!st;
  $('btnTimerCancel').hidden = !st;
  $('btnTimerStart').disabled = !state.isConnected;
  $('timerMode').disabled = $('timerAmount').disabled = !!st;
  $('timerAmount').step = $('timerMode').value === 'counts' ? '1' : 'any';
  if (st) {
    const what = timerTargetText(st.mode, st.target);
    el.hidden = false;
    const left = st.mode === 'counts' ? t('timer.nEvents', { n: Math.ceil(st.remaining).toLocaleString() }) : fmtLeft(st.remaining);
    if (measTimer.base == null) el.textContent = t('timer.waiting', { what });
    else el.textContent = t('timer.left', { what, left });
    $('endCondLabel').textContent = t(measTimer.base == null ? 'timer.openLinkWait' : 'timer.openLinkOn', { left });
  } else if (measTimer.done) {
    el.hidden = false;
    el.textContent = t('timer.finished', { time: formatLocalTimestamp(measTimer.done.atMs).slice(11, 19),
                                           what: timerTargetText(measTimer.done.mode, measTimer.done.target) });
  } else {
    el.hidden = true;
  }
  if (!st) $('endCondLabel').textContent = t('timer.openLink');
  renderMeasureNote();
}

// ========== SD logs over USB (C-4) ==========
function fmtBytes(n) {
  return n >= 1048576 ? (n / 1048576).toFixed(1) + ' MB' : n >= 1024 ? (n / 1024).toFixed(1) + ' KB' : n + ' B';
}

function renderSd() {
  const avail = sdTransferAvailable();
  $('btnSdList').disabled = !avail || sdx.busy;
  const st = $('sdState');
  let msg = '';
  if (state.isConnected && state.connectionType === 'ble') msg = t('sdx.usbOnly');
  else if (sdx.error) msg = t('sdx.error', { msg: sdx.error === 'old firmware' ? t('sdx.oldFw') : sdx.error });
  else if (sdx.progress && !sdx.progress.finishedMs) {
    const p = sdx.progress;
    const sec = (Date.now() - p.startMs) / 1000;
    msg = t('sdx.progress', { name: p.name, done: fmtBytes(p.done), size: fmtBytes(p.size),
                              pct: p.size ? Math.floor(100 * p.done / p.size) : 100, rate: sec > 0 ? fmtBytes(p.done / sec) : '-' });
  } else if (sdx.progress && sdx.progress.finishedMs) {
    msg = t('sdx.saved', { name: sdx.progress.name, sec: ((sdx.progress.finishedMs - sdx.progress.startMs) / 1000).toFixed(1) });
  } else if (sdx.busy) msg = t('sdx.listing');
  else if (sdx.files && !sdx.files.length) msg = t('sdx.empty');
  st.hidden = !msg;
  st.textContent = msg;
  const ul = $('sdFiles');
  ul.textContent = '';
  if (!sdx.files || !avail) return;
  for (const f of sdx.files) {
    const li = document.createElement('li');
    const left = document.createElement('span');
    left.className = 'sd-name';
    left.textContent = f.name;
    const size = document.createElement('span');
    size.className = 'sd-size';
    size.textContent = fmtBytes(f.size);
    left.appendChild(size);
    if (f.name === sdx.current) {
      const cur = document.createElement('span');
      cur.className = 'sd-cur';
      cur.textContent = t('sdx.current');
      left.appendChild(cur);
    }
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'btn btn-line btn-sm';
    btn.textContent = t('sdx.save');
    btn.disabled = sdx.busy || f.size === 0;
    btn.addEventListener('click', () => sdDownloadFile(f.name, f.size));
    li.append(left, btn);
    ul.appendChild(li);
  }
}

function renderPcSound() {
  $('pcSound').checked = pcSound.on;
  $('demoSound').checked = pcSound.on;
}

function renderEverything() {
  renderView();
  renderStatus();
  renderMessages();
  renderConnectAvailability();
  renderConnectHero();
  renderModelZoomLabels();
  renderDeviceAll();
  renderConnDetail();
  renderScopeBadge();
  renderScopeState();
  renderScopeControls();
  renderDemoUI();
  updateAutoSaveUI();
  updateUploadUI();
  updateStats();
  renderTimer();
  renderPcSound();
  renderSd();
  syncDrawerNav();
  updateEnvCards();
  updateExtGrid();
  updateRawDisplay();
  showMemWarningUI();
  renderExportButtons();
  scopeStats();
  redrawCharts();
  if (scope.active) drawScope($('scopeCanvas'));
}

// ========== Core notifications ==========
Bus.on('status', renderStatus);
Bus.on('connDetail', renderConnDetail);
Bus.on('messages', renderMessages);
Bus.on('alert', a => { uiAlert = a; renderMessages(); });
// "Clear the demo data first" has done its job once the data is cleared.
Bus.on('cleared', () => { if (uiAlert && /^demo\.mixed/.test(uiAlert.key)) { uiAlert = null; renderMessages(); } });
Bus.on('paused', () => { renderTopActions(); renderStatus(); });
Bus.on('timer', renderTimer);
Bus.on('sd', renderSd);
Bus.on('pcSound', renderPcSound);

Bus.on('conn', connected => {
  if (!connected) {
    busy.autoThresh = false;
    busy.testVib = false;
    busy.modeSwitch = null;
    busy.hv = null;
    // v2.1: 途中で切れた較正・掃引・NOISE の「実行中」を戻す
    Object.assign(state.v21, { vthCal: false, vthSweep: null, cal: null, noiseBusy: false });
  }
  // 予約が終わったあとの「記録を再開してください」は、切断すると押せるボタンが無くなるので消す
  if (!connected && pageNoticeMsg && pageNoticeMsg.key === 'notice.timerDone') clearNotice();
  renderView();
  renderStatus();
  renderMessages();
  renderDeviceAll();
  renderConnDetail();
  renderScopeBadge();
  renderScopeControls();
  renderDemoUI();
  updateUploadUI();
  renderTimer();
  renderSd();
});

function renderLink2() {
  if (!modelProfile.fmtV1) return;
  const n = openLinkChs().length;
  $('btnLink2').querySelector('span').textContent = t('v1.link2Open');
  $('btnLink2').disabled = !state.isConnected || n >= 3;
  $('btnLink2Close').hidden = n === 0;
  // 同時トリガー: 追加した検出器があるときだけ出す
  $('scopeSyncBox').style.display = n ? '' : 'none';
  $('scopeSyncTerm').style.display = n ? '' : 'none';
  $('scopeSync').checked = v1Sync.on;
  $('link2Info').textContent = linkInfo();
  renderScopeCh();
}
Bus.on('link2', () => { renderLink2(); if (scope.active) drawScope($('scopeCanvas')); });
Bus.on('conn', renderLink2);

Bus.on('device', key => {
  switch (key) {
    case 'thresh':
      $('threshSignal').value = settings.threshSignal;
      if (modelProfile.fmtV1 && state.v1.thrRst != null) $('threshReset').value = state.v1.thrRst;
      busy.autoThresh = false;
      renderThreshInfo();
      renderDeviceControls();
      if (scope.active) drawScope($('scopeCanvas'));
      break;
    case 'pwm':
      $('pwmDuty').value = state.pwmDuty;
      renderThreshInfo();
      renderPwmInfo();
      break;
    case 'pwmCal':
      renderPwmInfo();
      renderDeviceControls();
      break;
    case 'mode':
      busy.modeSwitch = null;
      renderModeInfo();
      renderModeButtons();
      renderV1Mode();
      break;
    case 'v1board':
    case 'adcmax':
      renderV1Board();
      renderThreshInfo();
      break;
    case 'v1opts':
      renderV1Opts();
      break;
    case 'margin':
      $('autoMargin').value = state.autoMargin;
      break;
    case 'v21':
      renderV21();
      renderThreshInfo();
      break;
    case 'ring':
      renderRing();
      break;
    case 'hv':
      // 切り替えた直後の応答なら、ゲインが動いたので自動校正を勧める
      if (busy.hv != null && state.hv !== busy.hvPrev) $('hvAfter').hidden = false;
      busy.hv = null;
      renderHv();
      break;
    case 'beep':
      $('beepMin').value = state.beepMin;
      $('beepMax').value = state.beepMax;
      $('beepMs').value = state.beepMs;
      renderBeepInfo();
      break;
    case 'vib':
      $('vibMin').value = state.vibMin;
      $('vibMax').value = state.vibMax;
      renderVibInfo();
      break;
    case 'blename':
      $('bleName').value = settings.bleName;
      $('advBleName').value = settings.bleName;
      busy.rename = null;
      renderBleNameInfo();
      renderStatus();
      break;
    case 'feature':
      renderFeatures();
      if (state.gpsEnabled === true && !state.gps) sendCommand('GET_GPS');
      break;
    case 'gps':
      renderGpsInfo();
      break;
    case 'scopeRate':
      $('scopeRate').value = settings.scopeRate;
      break;
    case 'scopeRearm':
    case 'scopeTrig':
      renderScopeTrig();
      if (scope.active) drawScope($('scopeCanvas'));
      break;
    case 'scopeCh':
    case 'scopeExtThr':
      renderScopeCh();
      if (scope.active) drawScope($('scopeCanvas'));
      break;
  }
});

Bus.on('hit', () => { pingLiveDot(); startHitLoop(); });
Bus.on('hist', () => {
  if (document.body.dataset.view !== 'measure') return;
  drawHistogram($('histogramChart'));
  drawHitOverlay($('histOverlay'), performance.now());
});
Bus.on('rate', () => {
  $('rateDataCount').textContent = state.rateHistory.length;
  if (document.body.dataset.view === 'measure') drawRate($('rateChart'));
});

Bus.on('autosave', updateAutoSaveUI);
Bus.on('upload', updateUploadUI);
Bus.on('uploadForm', fillUploadForm);
Bus.on('uploadPasswordCleared', () => { $('uploadPassword').value = ''; });
Bus.on('memwarn', showMemWarningUI);

let exportHideTimer = null;
Bus.on('export', d => {
  const el = $('exportStatus');
  if (d.busy !== undefined) { renderExportButtons(); return; }
  el.hidden = false;
  if (d.error) {
    el.className = 'warn-text';
    el.textContent = t('export.error', { msg: d.error });
    return;
  }
  el.className = 'hint';
  if (d.finished) {
    renderUnsaved();
    // ダウンロードは「始めた」だけ。保存できたかどうかはブラウザ側のことなので、書き出した、とは言わない
    el.textContent = t(d.via === 'download' ? 'export.downloaded' : 'export.saved', { n: d.total.toLocaleString(uiLocale()) });
    clearTimeout(exportHideTimer);
    exportHideTimer = setTimeout(() => { if (!exporting) el.hidden = true; }, 8000);
  } else {
    el.textContent = t('export.progress', { done: d.done.toLocaleString(uiLocale()), total: d.total.toLocaleString(uiLocale()) });
  }
});

Bus.on('scopeDevice', () => { renderScopeBadge(); renderScopeState(); });
Bus.on('scopeMode', () => { renderView(); renderScopeControls(); });
Bus.on('scopeStats', scopeStats);
Bus.on('scopeDraw', () => { if (scope.active) drawScope($('scopeCanvas')); });

Bus.on('demo', renderDemoUI);
Bus.on('demoInfo', renderDemoInfo);

Bus.on('cleared', () => {
  renderTimer();
  $('dataTableBody').innerHTML = '';
  $('noDataMsg').hidden = false;
  $('exportStatus').hidden = true;
  $('rateDataCount').textContent = 0;
  updateRawDisplay();
  showMemWarningUI();
  renderExportButtons();
  updateStats();
  updateEnvCards();
  updateExtGrid();
  renderGpsInfo();
  renderDemoBand();
  renderView();
  redrawCharts();
  renderUnsaved();
});

// ========== Controls ==========
function bindControls() {
  // --- language
  qsa('.lang button').forEach(btn => btn.addEventListener('click', () => setLanguage(btn.dataset.lang)));

  // --- detector model
  qsa('.model[data-model]').forEach(card => card.addEventListener('click', () => chooseModel(card.dataset.model)));
  qsa('.model-zoom[data-zoom]').forEach(b => b.addEventListener('click', () => openPhoto(b.dataset.zoom)));
  $('btnClosePhoto').addEventListener('click', () => $('dlgPhoto').close());
  // 外側（暗い背景）を押しても閉じる
  $('dlgPhoto').addEventListener('click', e => { if (e.target === $('dlgPhoto')) $('dlgPhoto').close(); });
  $('btnChangeModel').addEventListener('click', showModelChooser);

  // --- connect (user activation: call straight through)
  $('btnConnectUSB').addEventListener('click', connectUSB);
  $('btnConnectBLE').addEventListener('click', connectBLE);
  $('btnConnectDemo').addEventListener('click', connectDemo);
  $('btnQuickUSB').addEventListener('click', connectUSB);
  $('btnQuickBLE').addEventListener('click', connectBLE);
  $('btnQuickDemo').addEventListener('click', connectDemo);
  $('btnDisconnect').addEventListener('click', disconnect);
  // 「記録を再開」を押したら、前の「終わりました」は古い情報になる（切断・再接続では消さない）
  $('btnPauseLog').addEventListener('click', () => {
    if (state.paused && measTimer.done) measTimer.done = null;
    if (state.paused && pageNoticeMsg && pageNoticeMsg.key === 'notice.timerDone') clearNotice();   // 再開したら「再開してください」は用済み
    toggleLogging();
    renderTimer();
  });
  $('btnPreFolder').addEventListener('click', selectSaveFolder);

  // Both name boxes are the same setting (the Bluetooth name filter).
  ['bleName', 'advBleName'].forEach(id => {
    $(id).addEventListener('input', () => {
      settings.bleName = $(id).value;
      const other = id === 'bleName' ? 'advBleName' : 'bleName';
      $(other).value = $(id).value;
    });
  });
  ['baudRate', 'advBaudRate'].forEach(id => {
    $(id).addEventListener('change', () => {
      settings.baudRate = parseInt($(id).value) || 9600;
      $('baudRate').value = $('advBaudRate').value = String(settings.baudRate);
    });
  });

  // --- top bar
  $('btnOpenScope').addEventListener('click', openScope);
  $('btnCloseScope').addEventListener('click', closeScope);
  $('btnOpenAdvanced').addEventListener('click', () => {
    if ($('drawer').classList.contains('open')) closeDrawer(); else openDrawer();
  });
  $('btnCloseDrawer').addEventListener('click', closeDrawer);

  // --- graphs
  $('binWidth').addEventListener('change', () => {
    settings.binWidth = parseInt($('binWidth').value);
    rebuildHistogram();
    uiDirty = true;
  });
  $('histLogScale').addEventListener('change', () => {
    settings.histLog = $('histLogScale').checked;
    if (document.body.dataset.view === 'measure') {
      drawHistogram($('histogramChart'));
      drawHitOverlay($('histOverlay'), performance.now());
    }
  });
  $('btnSaveHistPng').addEventListener('click', () => saveChartPng('histogramChart', 'histogram'));
  $('btnSaveRatePng').addEventListener('click', () => saveChartPng('rateChart', 'rate'));
  $('refreshSelect').querySelectorAll('button').forEach(btn => {
    btn.addEventListener('click', () => applyChartRefreshMode(btn.dataset.interval));
  });
  $('btnRefreshNow').addEventListener('click', refreshCharts);

  // --- data tabs
  qsa('.data-tabs button').forEach(btn => {
    btn.addEventListener('click', () => {
      qsa('.data-tabs button').forEach(b => b.setAttribute('aria-selected', b === btn ? 'true' : 'false'));
      qsa('.dpanel').forEach(p => { p.hidden = p.id !== 'dtab-' + btn.dataset.dtab; });
    });
  });

  // --- save rail
  $('btnSelectFolder').addEventListener('click', selectSaveFolder);
  $('autoSaveFormat').addEventListener('change', () => {
    settings.autoSaveFormat = $('autoSaveFormat').value;
    updateAutoSaveUI();
  });
  $('fileComment').addEventListener('input', () => { settings.fileComment = $('fileComment').value; });
  $('btnExportDat').addEventListener('click', exportDat);
  $('btnExportCsv').addEventListener('click', exportCsv);
  // Clears the page AND resets the board's counter (RESET). Ask whenever it
  // would do something irreversible: data on the page, or a board to reset.
  // 確認の文は、何が消えるかで変える: 実機につないでいる（画面と基板）／切断済み（画面だけ）／デモ（合成データ）
  $('btnClearData').addEventListener('click', async () => {
    if (state.events.length > 0 || state.isConnected) {
      const demoData = demoDataOnScreen();
      const real = state.isConnected && state.connectionType !== 'demo';
      const unsaved = demoData ? 0 : unsavedCount();
      const memo = String(settings.fileComment || '').trim();
      let body = t(demoData ? 'confirm.clearDemo' : real ? 'confirm.clear' : 'confirm.clearOff');
      if (unsaved) body += '\n\n' + t('confirm.unsaved', { n: unsaved.toLocaleString(uiLocale()) });
      const runs = typeof Compare !== 'undefined' ? Compare.rows().length + (Compare.state.run ? 1 : 0) : 0;
      if (runs) body += '\n\n' + t('confirm.compare', { n: runs });
      if (memo) body += '\n\n' + t('confirm.memoStays', { memo: memo.length > 40 ? memo.slice(0, 40) + '…' : memo });
      // OWAN の CSV にはメモが入らないので、メモがあるときは DAT で保存する
      const fmt = modelProfile.fmtV1 && memo ? 'dat' : 'csv';
      const ok = await askConfirm({
        title: t(demoData ? 'confirm.clearDemoTitle' : 'confirm.clearTitle'),
        body,
        ok: t('confirm.clearOk'), danger: true,
        alt: unsaved ? { label: t(fmt === 'dat' ? 'confirm.saveThenClearDat' : 'confirm.saveThenClearCsv'), onClick: () => saveThenClear(fmt) } : null,
      });
      if (!ok) return;
    }
    clearAllData();
  });
  $('btnSaveFab').addEventListener('click', () => { if (document.body.classList.contains('rail-open')) closeRail(); else openRail(); });
  $('btnCloseRail').addEventListener('click', () => closeRail());
  $('btnOpenEndCond').addEventListener('click', () => openRail('railEndCond'));
  $('btnOpenDemoSet').addEventListener('click', () => openRail('demoSection'));

  // --- demo
  $('demoScenario').querySelectorAll('button').forEach(btn => {
    btn.addEventListener('click', () => {
      demo.scenario = btn.dataset.scenario;
      demo.burstUntilMs = 0;
      demo.nextBurstMs = performance.now() + 4000;
      renderDemoUI();
    });
  });
  $('demoRate').addEventListener('input', () => {
    demo.rate = demoSliderToRate(parseInt($('demoRate').value) || 0);
    $('demoRateLabel').textContent = t('demo.rate', { r: demoFmtRate(demo.rate) });
  });
  $('btnDemoBurst').addEventListener('click', demoInjectBurst);
  // デモの「ブザー音を鳴らす」と保存の欄の「このパソコンで音を鳴らす」は同じスイッチ（pcSound）。
  // AudioContext はユーザーの操作の中でしか始められないので、ここ（change）で作る。
  $('demoSound').addEventListener('change', () => pcSoundEnable($('demoSound').checked));
  $('pcSound').addEventListener('change', () => pcSoundEnable($('pcSound').checked));
  // 開き直したあと ON のままのスイッチは、最初の操作で音を出せるようにする（ブラウザの決まり）
  document.addEventListener('pointerdown', pcSoundWake, true);
  document.addEventListener('keydown', pcSoundWake, true);
  $('btnTimerStart').addEventListener('click', () => {
    const mode = $('timerMode').value;
    const v = parseFloat($('timerAmount').value);
    if (!(v > 0)) return;
    timerStart(mode, mode === 'counts' ? Math.max(1, Math.round(v)) : v * 60);
    // 新しい条件が成立して記録が再開したら、前の「終了条件に届きました」だけを消す（保存エラーなど他の通知は残す）
    if (measTimer.active && pageNoticeMsg && pageNoticeMsg.key === 'notice.timerDone') clearNotice();
  });
  $('btnTimerCancel').addEventListener('click', timerCancel);

  // --- 診断レポートと設定の控え (C-2)
  const diagMsg = (key, params) => { const el = $('diagMsg'); el.hidden = !key; el.textContent = key ? t(key, params) : ''; };
  $('btnDiagReport').addEventListener('click', () => { exportDiagnosticReport($('diagPrivate').checked); diagMsg(null); });
  $('btnSettingsExport').addEventListener('click', () => {
    if (state.threshold == null) { diagMsg('diag.noSettings'); return; }
    exportSettingsBackup();
    diagMsg(null);
  });
  $('settingsImport').addEventListener('change', e => {
    const file = e.target.files[0];
    e.target.value = '';
    if (!file) return;
    if (!state.isConnected) { diagMsg('diag.needConn'); return; }
    const reader = new FileReader();
    reader.onload = async ev => {
      let plan;
      try { plan = settingsRestoreCommands(String(ev.target.result)); } catch (_) { diagMsg('diag.badFile'); return; }
      if (!plan.cmds.length) { diagMsg('diag.nothing'); return; }
      const from = plan.from;
      const ok = await askConfirm({
        title: t('diag.confirmTitle'),
        body: t('diag.confirmBody', { file: file.name, device: from.device || '-', model: from.model || '-', created: (from.created || '-').slice(0, 19).replace('T', ' ') }) +
              '\n\n' + plan.cmds.join('\n'),
        ok: t('diag.confirmOk'),
      });
      if (!ok) return;
      await sendRestoreCommands(plan.cmds);
      diagMsg('diag.sent', { n: plan.cmds.length });
    };
    reader.readAsText(file);
  });
  // 「分」と「件数」で値を持ち分ける（分の 10 が、そのまま 10 件にならないように）
  const timerAmounts = { elapsed: '10', live: '10', counts: '100' };
  let timerModeShown = $('timerMode').value;
  $('timerMode').addEventListener('change', () => {
    timerAmounts[timerModeShown] = $('timerAmount').value;
    timerModeShown = $('timerMode').value;
    $('timerAmount').value = timerAmounts[timerModeShown];
    renderTimer();
  });
  $('btnSdList').addEventListener('click', sdListFiles);

  // --- thresholds and trigger
  $('threshSignal').addEventListener('input', () => { settings.threshSignal = $('threshSignal').value; });
  $('btnSetThresh').addEventListener('click', () => {
    const sig = parseInt($('threshSignal').value);
    if (isNaN(sig) || sig < 0 || sig > ADC_MAX) { fieldMsg('threshMsg', t('alert.threshRange', { max: ADC_MAX })); return; }
    if (modelProfile.fmtV1) {   // V1 は信号としきい値とリセットしきい値の 2 つを一緒に送る（リセット < 信号）
      const rst = parseInt($('threshReset').value);
      if (isNaN(rst) || rst < 0 || rst >= sig) { fieldMsg('threshMsg', t('v1.resetRange')); return; }
      sendCommand(`SET_THRESH:${sig},${rst}`);
      return;
    }
    sendCommand(`SET_THRESH:${sig}`);
  });
  $('btnGetThresh').addEventListener('click', () => sendCommand('GET_THRESH'));
  $('btnAutoThresh').addEventListener('click', () => {
    const m = parseInt($('autoMargin').value);
    if (isNaN(m) || m < 0 || m > ADC_MAX) { fieldMsg('marginMsg', t('alert.marginRange', { max: ADC_MAX })); return; }
    busy.autoThresh = true;
    busy.autoThreshM = m;
    renderThreshInfo();
    renderDeviceControls();
    sendCommand(modelProfile.fmtV1 && state.v1.board !== 'ESP32S3' ? 'AUTO_THRESH' : `AUTO_THRESH:${m}`);   // Nano は引数なし
    setTimeout(() => { busy.autoThresh = false; renderThreshInfo(); renderDeviceControls(); }, 3000);
  });
  // Comparator threshold (D2 PWM), R-4.
  $('btnSetPwm').addEventListener('click', () => {
    // Number('') is 0, which would send SET_PWM:0 from an empty box
    const raw = $('pwmDuty').value.trim();
    const duty = raw === '' ? NaN : Number(raw);
    if (!Number.isInteger(duty) || duty < 0 || duty > 255) { fieldMsg('pwmMsg', t('alert.pwmRange')); return; }
    sendCommand(`SET_PWM:${duty}`);
  });
  $('btnGetPwm').addEventListener('click', () => sendCommand('GET_PWM'));
  $('btnAutoPwm').addEventListener('click', () => {
    const rawTarget = $('pwmTarget').value.trim();
    const target = rawTarget === '' ? NaN : Number(rawTarget);
    if (!Number.isInteger(target) || target < 0) { fieldMsg('pwmTargetMsg', t('alert.pwmTarget')); return; }
    pwmCalTarget = target;
    setPwmCalibrating(true);
    sendCommand(target === 50 ? 'AUTO_PWM' : `AUTO_PWM:${target}`);
  });
  $('modeSelect').querySelectorAll('button').forEach(btn => {
    btn.addEventListener('click', () => {
      if (!state.isConnected || btn.disabled) return;
      const m = btn.dataset.mode;
      if (!VALID_MODES.includes(m)) return;
      busy.modeSwitch = m;
      renderModeInfo();
      sendCommand(`SET_MODE:${m}`);
    });
  });

  // --- V1: 2 台目をオシロ専用につなぐ
  $('btnLink2').addEventListener('click', () => { connectLink(); });
  $('btnLink2Close').addEventListener('click', () => { closeLastLink(); });
  $('scopeSync').addEventListener('change', () => { v1SetSync($('scopeSync').checked); });
  // --- V1: Master / Slave と ESP32-S3 だけの項目
  $('v1ModeSelect').querySelectorAll('button').forEach(btn => {
    btn.addEventListener('click', () => {
      if (!state.isConnected || btn.disabled) return;
      sendCommand(`SET_MODE:${btn.dataset.v1mode}`);
    });
  });
  $('v1Sample').addEventListener('change', () => sendCommand(`SET_SAMPLE:${$('v1Sample').value}`));
  $('v1Coinc').addEventListener('change', () => sendCommand(`SET_COINC:${$('v1Coinc').value}`));
  $('btnV1Reset').addEventListener('click', async () => {
    const ok = await askConfirm({ title: t('v1.resetTitle'), body: t('v1.resetBody'), ok: t('v1.resetOk') });
    if (ok && state.isConnected) sendCommand('RESET');
  });

  // --- OTAMA: LED ring (RING-PROTOCOL.md). Every SET answers with a RINGCFG line, which core turns into state.ring.cfg;
  // the screen follows what the board reports (nothing is drawn ahead of the reply).
  $('ringOnSw').addEventListener('click', async () => {
    if (!state.isConnected || $('ringOnSw').disabled) return;
    const next = state.ring.on !== true;
    const ok = await askConfirm({ title: t(next ? 'ring.confirmOnTitle' : 'ring.confirmOffTitle'), body: t(next ? 'ring.confirmOnBody' : 'ring.confirmOffBody'), ok: t('common.set') });
    if (!ok || !state.isConnected) return;
    sendCommand(`SET_RING:${next ? 'ON' : 'OFF'}`);
  });
  $('ringBr').addEventListener('input', () => {
    $('ringBrVal').textContent = $('ringBr').value;
    clearTimeout(ringUi.brTimer);
    // つまみを動かしている間は送らず、止めて 0.25 秒後に 1 回だけ送る（NVS への保存が毎回走るため）
    ringUi.brTimer = setTimeout(() => {
      ringUi.brTimer = null;
      if (state.isConnected) sendCommand(`SET_RING_BR:${$('ringBr').value}`);
    }, 250);
  });
  for (const [id, cmd] of [['ringStyle', 'SET_RING_STYLE'], ['ringPal', 'SET_RING_PAL'], ['ringIdle', 'SET_RING_IDLE']]) {
    $(id).querySelectorAll('button').forEach(b => b.addEventListener('click', () => {
      if (!state.isConnected || b.disabled) return;
      sendCommand(`${cmd}:${b.dataset.v}`);
    }));
  }
  $('ringRareSw').addEventListener('click', () => {
    if (!state.isConnected || $('ringRareSw').disabled || !state.ring.cfg) return;
    sendCommand(`SET_RING_RARE:${state.ring.cfg.rare === 1 ? 0 : 1}`);
  });
  $('ringPrevX').addEventListener('input', () => { $('ringPrevVal').textContent = $('ringPrevX').value; });
  $('btnRingPreview').addEventListener('click', () => {
    if (!state.isConnected || $('btnRingPreview').disabled) return;
    sendCommand(`RING_PREVIEW:${$('ringPrevX').value}`);
  });
  // 配線テストは基板が約 5.6 秒止まる（その間は数えない）。終わるまでボタンを押せなくする
  $('btnRingWiring').addEventListener('click', () => {
    if (!state.isConnected || $('btnRingWiring').disabled) return;
    state.ring.msg = null;
    ringUi.wiringUntil = performance.now() + 6000;
    clearTimeout(ringUi.wiringTimer);
    ringUi.wiringTimer = setTimeout(renderRing, 6050);
    renderRing();
    sendCommand('RING_TEST');
  });

  // --- OKOME: SiPM bias (HV). The board answers "### HV: <v> V (...)", which core turns into state.hv.
  $('hvSelect').querySelectorAll('button').forEach(btn => {
    btn.addEventListener('click', () => {
      if (!state.isConnected || btn.disabled) return;
      busy.hv = btn.dataset.hv;
      busy.hvPrev = state.hv;
      renderHv();
      sendCommand(`SET_HV:${btn.dataset.hv}`);
      // 応答が来なかったときもボタンを戻す
      setTimeout(() => { if (busy.hv != null) { busy.hv = null; renderHv(); } }, 3000);
    });
  });
  $('btnHvAuto').addEventListener('click', () => $('btnAutoThresh').click());
  $('btnAutoThresh').addEventListener('click', () => { $('hvAfter').hidden = true; });

  // --- v2.1: comparator threshold VTH (MCP4728 ch A), baseline / calibration (ch C), HV monitor.
  // Every SET answers with the same line as its GET, which core turns into state.v21.
  const numIn = (id, lo, hi) => {
    const raw = $(id).value.trim();
    const x = raw === '' ? NaN : Number(raw);
    return Number.isFinite(x) && x >= lo && x <= hi ? x : NaN;
  };
  $('btnSetVth').addEventListener('click', () => {
    const mv = numIn('vthMv', 0, 2047.5);
    if (isNaN(mv)) { fieldMsg('vthMsg', t('alert.vthRange')); return; }
    sendCommand(`SET_VTH:${(Math.round(mv * 2) / 2).toFixed(1)}`);
  });
  $('btnGetVth').addEventListener('click', () => sendCommand('GET_VTH'));
  $('btnAutoVth').addEventListener('click', () => {
    const target = numIn('vthTarget', 1, 100000), margin = numIn('vthMargin', 0, 200);
    if (isNaN(target) || isNaN(margin) || !Number.isInteger(target)) { fieldMsg('vthAutoMsg', t('alert.vthAuto')); return; }
    Object.assign(state.v21, { vthCal: true, vthSweep: null, vthResult: null });
    v21Busy('vth', 25000);
    renderV21();
    sendCommand(target === 50 && margin === 4 ? 'AUTO_VTH' : `AUTO_VTH:${target},${margin}`);
  });
  $('btnCalibrate').addEventListener('click', async () => {
    if (!state.isConnected) return;
    const ok = await askConfirm({ title: t('cal.confirmTitle'), body: t('cal.confirmBody'), ok: t('cal.confirmOk') });
    if (!ok || !state.isConnected) return;
    Object.assign(state.v21, { cal: 'CALIBRATE', calMsg: null, vthResult: null, lastWarn: null });
    v21Busy('cal', 45000);
    renderV21();
    sendCommand('CALIBRATE');
  });
  $('btnAutoBase').addEventListener('click', () => {
    const lift = numIn('baseLift', 10, 300);
    if (isNaN(lift) || !Number.isInteger(lift)) { fieldMsg('baseMsg', t('alert.baseLift')); return; }
    Object.assign(state.v21, { cal: 'AUTO_BASE', calMsg: null, lastWarn: null });
    v21Busy('cal', 15000);
    renderV21();
    // ch C が変わると VTH の基準（TP2）も動くので、続けて AUTO_VTH を勧める（ヒントに書いてある）。
    // 値は必ず付けて送る（付けないとファームは基板に保存された lift を使う。既定は FW 2.1 で 90 mV）
    sendCommand(`AUTO_BASE:${lift}`);
  });
  $('btnGetBase').addEventListener('click', () => sendCommand('GET_BASE'));
  $('btnNoise').addEventListener('click', () => {
    const ms = parseInt($('noiseMs').value) || 2000;
    state.v21.noiseBusy = true;
    v21Busy('noise', ms + 5000);
    renderV21();
    sendCommand(`NOISE:${ms}`);
  });
  $('btnGetHvMon').addEventListener('click', () => sendCommand('GET_HV'));
  $('btnHvCal').addEventListener('click', async () => {
    const volts = numIn('hvCalV', 20, 40);
    if (isNaN(volts)) { fieldMsg('hvCalMsg', t('alert.hvCal')); return; }
    const ok = await askConfirm({ title: t('hvmon.calTitle'), body: t('hvmon.calBody', { v: volts.toFixed(2) }), ok: t('common.set') });
    if (!ok || !state.isConnected) return;
    sendCommand(`SET_HV_CAL:${volts.toFixed(2)}`);
  });

  // --- feature switches: send the opposite of what the board reported
  qsa('.switch[data-feature]').forEach(sw => {
    sw.addEventListener('click', () => {
      if (!state.isConnected || sw.disabled) return;
      const feat = sw.dataset.feature;
      const cur = state[FEATURE_KEYS[feat]];
      sendCommand(`SET_${feat}:${cur === true ? 'OFF' : 'ON'}`);
    });
  });

  // --- GPS
  $('btnGpsToUpload').addEventListener('click', () => {
    const g = state.gps;
    if (!g || g.lat == null || g.lon == null) return;
    $('uploadLat').value = g.lat.toFixed(6);
    $('uploadLon').value = g.lon.toFixed(6);
    readUploadForm();
    saveUploadConfig();
    updateUploadUI();
  });
  setInterval(pollGps, 10000);

  // --- beep / vibration
  $('btnSetBeep').addEventListener('click', () => {
    const mn = parseInt($('beepMin').value), mx = parseInt($('beepMax').value), ms = parseInt($('beepMs').value);
    if (isNaN(mn) || isNaN(mx) || isNaN(ms) || mn < 50 || mx <= mn || mx > 20000 || ms < 1 || ms > 500) {
      fieldMsg('beepMsg', t('beep.range'));
      return;
    }
    sendCommand(`SET_BEEP:${mn},${mx},${ms}`);
  });
  $('btnTestBeep').addEventListener('click', () => sendCommand('BEEP_TEST'));
  $('btnSetVib').addEventListener('click', () => {
    const mn = parseInt($('vibMin').value), mx = parseInt($('vibMax').value);
    if (isNaN(mn) || isNaN(mx) || mn < 1 || mx <= mn || mx > 500) { fieldMsg('vibMsg', t('vib.range')); return; }
    sendCommand(`SET_VIB_MS:${mn},${mx}`);
  });
  // VIB_TEST blocks the firmware while it vibrates three times.
  $('btnTestVib').addEventListener('click', () => {
    busy.testVib = true;
    renderDeviceControls();
    sendCommand('VIB_TEST');
    setTimeout(() => { busy.testVib = false; renderDeviceControls(); }, 2000);
  });

  // --- Bluetooth name. Saved locally only when the board answers BLENAME: (R-7).
  $('btnSetBleName').addEventListener('click', async () => {
    const name = ($('advBleName').value || '').trim();
    if (!/^[\x20-\x7E]{1,19}$/.test(name)) { fieldMsg('bleNameMsg', t('alert.bleName')); return; }
    const ok = await askConfirm({ title: t('confirm.renameTitle'), body: t('confirm.rename', { name }), ok: t('confirm.renameOk') });
    if (!ok) return;
    sendCommand(`SET_BLENAME:${name}`);
    busy.rename = name;
    renderBleNameInfo();
  });

  // --- server upload
  $('btnUploadLogin').addEventListener('click', () => { uploadLogin(); });
  $('btnUploadStart').addEventListener('click', uploadStart);
  $('btnUploadStop').addEventListener('click', () => { uploadStop(); });
  $('btnUploadLogout').addEventListener('click', uploadLogout);
  $('btnUploadResend').addEventListener('click', uploadResend);
  $('uploadRemember').addEventListener('change', () => {
    state.upload.remember = $('uploadRemember').checked;
    $('uploadRememberWarn').hidden = !state.upload.remember;
    uploadPassword = $('uploadPassword').value;
    saveUploadConfig();
  });
  ['uploadStationId', 'uploadDeviceLabel', 'uploadLat', 'uploadLon', 'uploadDecimate'].forEach(id => {
    $(id).addEventListener('change', () => {
      readUploadForm();
      saveUploadConfig();
      updateUploadUI();
    });
  });
  $('uploadPassword').addEventListener('change', () => {
    uploadPassword = $('uploadPassword').value;
    if (state.upload.remember) saveUploadConfig();
  });

  // --- oscilloscope controls
  $('scopeRate').addEventListener('change', () => {
    const v = Math.min(20, Math.max(1, parseInt($('scopeRate').value) || 3));
    $('scopeRate').value = v;
    settings.scopeRate = v;
    if (state.isConnected && scope.active) sendCommand('SET_SCOPE_RATE:' + v);
  });
  // Re-arm: how far below the threshold the signal has to fall before the next waveform is taken
  // (default 5). The line follows the threshold, also while it is dragged. An empty or unreadable
  // box goes back to the default. The board answers with SCOPE_REARM:, which settles the box.
  $('scopeRearm').addEventListener('change', () => {
    let v = parseInt($('scopeRearm').value);
    if (isNaN(v)) v = 5;
    v = Math.min(ADC_MAX, Math.max(0, v));
    settings.scopeRearm = String(v);
    $('scopeRearm').value = settings.scopeRearm;
    if (state.isConnected && scope.active) sendCommand('SET_SCOPE_REARM:' + v);
    drawScope($('scopeCanvas'));
  });
  // Trigger / free-run. The waveforms already on screen belong to the other kind: start over.
  document.querySelectorAll('#scopeTrig button').forEach(btn => btn.addEventListener('click', () => {
    const next = btn.dataset.trig === 'FREE' ? 'FREE' : 'NORMAL';
    if (next === settings.scopeTrig) return;
    settings.scopeTrig = next;
    scope.traces = [];
    renderScopeTrig();
    if (state.isConnected && scope.active) sendCommand('SET_SCOPE_TRIG:' + next);
    drawScope($('scopeCanvas'));
  }));
  // 見る入力: 自分の A0 / 外部検出器 1〜3
  document.querySelectorAll('#scopeCh button').forEach(btn => btn.addEventListener('click', () => {
    if (modelProfile.fmtV1) v1ToggleTrigBoard(parseInt(btn.dataset.ch)); else scopeToggleCh(parseInt(btn.dataset.ch));
    scopeStats();
    drawScope($('scopeCanvas'));
  }));
  $('scopePersist').addEventListener('change', () => {
    settings.scopePersist = $('scopePersist').value;
    drawScope($('scopeCanvas'));
  });
  $('scopeAutoY').addEventListener('change', () => {
    settings.scopeAutoY = $('scopeAutoY').checked;
    drawScope($('scopeCanvas'));
  });
  $('scopeFreeze').addEventListener('click', () => {
    scope.frozen = !scope.frozen;
    renderScopeControls();
  });
  $('scopeClear').addEventListener('click', () => {
    scope.traces = []; scope.raw = []; scope.count = 0; scope.bad = 0; scope.stamps = [];
    scopeStats();
    drawScope($('scopeCanvas'));
  });
  $('scopeSave').addEventListener('click', () => {
    if (!scope.raw.length) return;
    const hdr = modelProfile.fmt3
      ? `#WF ver=1 mode=DMA board_rev=v2.1 source=index.html thr=${settings.threshSignal} thr_rel=baseline`
      : (scopeExtActive()
          // 外部検出器の入力を含むとき: ch は撮っている入力（0 = 自分、1〜3 = 外部検出器の番号。複数なら M 行）、
          // thr は自分のしきい値、thr_ext は外部 1〜3 のトリガー水準
          ? `#WF ver=1 mode=DMA board_rev=v2 source=index.html ch=${scopeChList().join(',')} thr=${settings.threshSignal} thr_ext=${settings.scopeExtThr.join(',')}`
          : `#WF ver=1 mode=DMA board_rev=v2 source=index.html thr=${settings.threshSignal}`);
    const blob = new Blob([hdr + '\n' + scope.raw.join('\n') + '\n'], { type: 'text/plain' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `scope_${formatDateForFile()}.wfm`;
    a.click();
    URL.revokeObjectURL(a.href);
  });

  // --- threshold lines in the scope: grab one, pull it, let go
  // Each input shown has a line of its own: the board's threshold for its own A0 (SET_THRESH), a trigger level
  // for each external input (SET_SCOPE_THR:<ch>,<n>; the board's threshold is not theirs).
  // The new value goes to the board once, on release (arrow keys: shortly after the last press).
  // A command per pointer move would flood the serial / Bluetooth command queue.
  const scopeCv = $('scopeCanvas');
  // the input whose line is under the pointer (the nearest one), or null
  const thrNear = (x0, y0, touch) => {
    const p = scopeView.plot;
    if (!p || !p.thrs.length || !scope.active || !state.isConnected) return null;
    const r = scopeCv.getBoundingClientRect();
    const x = x0 - r.left, y = y0 - r.top;
    if (!(x >= p.padL - 6 && x <= p.padL + p.pw + 6)) return null;
    let best = null, bd = touch ? 18 : 10;
    for (const l of p.thrs) {
      // lines at the same height (equal levels) are told apart by the grip the pointer is nearest to
      const d = Math.abs(y - l.y) + Math.min(Math.abs(x - l.gx), 400) * 0.001;
      if (d <= bd) { best = l; bd = d; }
    }
    return best ? best.ch : null;
  };
  const thrApply = (ch, v) => {
    if (ch > 0) { settings.scopeExtThr[ch - 1] = v; return; }
    settings.threshSignal = v; $('threshSignal').value = v;
  };
  const thrHover = ch => {
    if (scopeView.hover === ch) return;
    scopeView.hover = ch;
    scopeCv.classList.toggle('thr-hot', ch != null);
    drawScope(scopeCv);
  };
  const thrEnd = (e, commit) => {
    const d = scopeView.drag;
    if (!d) return;
    scopeView.drag = null;
    scopeCv.classList.remove('thr-drag');
    if (commit && d.thr !== d.start) {
      thrApply(d.ch, d.thr);
      if (state.isConnected) scopeSendThr(d.ch, d.thr);
    } else {
      thrApply(d.ch, d.start);   // cancelled, or put back where it was
    }
    scopeView.hover = thrNear(e.clientX, e.clientY, e.pointerType === 'touch');
    scopeCv.classList.toggle('thr-hot', scopeView.hover != null);
    drawScope(scopeCv);
  };
  scopeCv.addEventListener('pointerdown', e => {
    if (e.button !== 0) return;
    const ch = thrNear(e.clientX, e.clientY, e.pointerType === 'touch');
    if (ch == null) return;
    const p = scopeView.plot, start = scopeThrOf(ch);
    const base = scopeThrBase();   // v2.1: the line is drawn this far up (threshold = height above the baseline)
    const ly = p.thrs.find(l => l.ch === ch).y;
    scopeView.kbCh = ch;
    scopeView.drag = { ch, thr: start, start, base, yLo: p.yLo, yHi: p.yHi, dy: e.clientY - scopeCv.getBoundingClientRect().top - ly };
    scopeCv.classList.add('thr-drag');
    try { scopeCv.setPointerCapture(e.pointerId); } catch (_) { /* the pointer is already gone */ }
    e.preventDefault();
    drawScope(scopeCv);
  });
  scopeCv.addEventListener('pointermove', e => {
    const d = scopeView.drag;
    if (!d) { thrHover(thrNear(e.clientX, e.clientY, e.pointerType === 'touch')); return; }
    const a = scopeValueAtY(e.clientY - scopeCv.getBoundingClientRect().top - d.dy, d.yLo, d.yHi);
    const v = Math.max((modelProfile.fmt3 || d.ch > 0) ? 1 : 0, a - (d.base || 0));   // v2.1 and the external trigger levels accept 1-4095
    if (v === d.thr) return;
    d.thr = v;
    thrApply(d.ch, v);
    drawScope(scopeCv);
  });
  scopeCv.addEventListener('pointerup', e => thrEnd(e, true));
  scopeCv.addEventListener('lostpointercapture', e => thrEnd(e, false));   // after pointerup this finds nothing to do
  scopeCv.addEventListener('pointerleave', () => { if (!scopeView.drag) thrHover(null); });
  // A touch that starts on a line must not scroll the page instead (touch-action cannot be switched per spot).
  scopeCv.addEventListener('touchstart', e => {
    const tp = e.touches[0];
    if (tp && thrNear(tp.clientX, tp.clientY, true) != null) e.preventDefault();
  }, { passive: false });
  // Arrow keys move one line; with several inputs Left / Right choose which one (the legend's order).
  let thrKeyTimer = null;
  scopeCv.addEventListener('keydown', e => {
    const list = scopeChList();
    if ((e.key === 'ArrowLeft' || e.key === 'ArrowRight') && list.length > 1) {
      e.preventDefault();
      const at = Math.max(0, list.indexOf(scopeView.kbCh));
      scopeView.kbCh = list[(at + (e.key === 'ArrowRight' ? 1 : list.length - 1)) % list.length];
      drawScope(scopeCv);
      return;
    }
    const step = { ArrowUp: 1, ArrowDown: -1, PageUp: 100, PageDown: -100 }[e.key];
    const ch = list.includes(scopeView.kbCh) ? scopeView.kbCh : list[0];
    const cur = scopeThrOf(ch);
    if (!step || isNaN(cur) || scopeView.drag || !scope.active || !state.isConnected) return;
    e.preventDefault();
    const v = Math.min(ADC_MAX, Math.max(ch > 0 ? 1 : 0, cur + (e.shiftKey && Math.abs(step) === 1 ? step * 10 : step)));
    thrApply(ch, v);
    drawScope(scopeCv);
    clearTimeout(thrKeyTimer);
    thrKeyTimer = setTimeout(() => { if (state.isConnected) scopeSendThr(ch, v); }, 400);
  });

  // --- drawer: section links, and each section remembers whether it was open
  qsa('#drawerNav a').forEach(a => {
    a.addEventListener('click', e => {
      e.preventDefault();
      const sec = document.querySelector(a.getAttribute('href'));
      if (!sec) return;
      sec.open = true;
      sec.scrollIntoView({ behavior: reducedMotion ? 'auto' : 'smooth', block: 'start' });
    });
  });
  qsa('details.adv').forEach(d => {
    const saved = lsGet('consoleAdv:' + d.id);
    if (saved === '1') d.open = true;
    if (saved === '0') d.open = false;
    d.addEventListener('toggle', () => lsSet('consoleAdv:' + d.id, d.open ? '1' : '0'));
  });

  // --- glossary
  qsa('.term').forEach(b => { b.innerHTML = svgIcon('help'); b.setAttribute('aria-expanded', 'false'); });
  document.addEventListener('click', e => {
    const term = e.target.closest('.term');
    if (term) {
      e.preventDefault();
      if (popFor === term) closePop(); else openPop(term);
      return;
    }
    if (!e.target.closest('#pop')) closePop();
    // 「その他」: 外を押すか、リンクを開いたら閉じる
    if (!e.target.closest('#moreMenu') || e.target.closest('.more-link')) $('moreMenu').open = false;
  });
  window.addEventListener('scroll', closePop, { passive: true, capture: true });

  // --- keyboard: Esc closes the innermost thing that is open
  document.addEventListener('keydown', e => {
    if (e.key !== 'Escape' || $('dlg').open || $('dlgPhoto').open) return;
    if (!$('pop').hidden) { closePop(); return; }
    if ($('moreMenu').open) { $('moreMenu').open = false; $('btnMore').focus({ preventScroll: true }); return; }
    if ($('drawer').classList.contains('open')) { closeDrawer(); return; }
    if (document.body.classList.contains('rail-open')) { closeRail(); return; }
    if (scope.active) closeScope();
  });
}

// ========== Start ==========
document.addEventListener('DOMContentLoaded', () => {
  currentLang = detectLanguage();
  migrateOldModelName();
  const savedModel = lsGet(MODEL_KEY);
  if (savedModel === 'fourch' && !new URLSearchParams(location.search).has('choose')) { location.replace('fourch.html'); return; }
  const pageModels = ['v2', 'otama', 'okome', 'v21', 'v1'];   // このページで扱う機種
  modelChosen = pageModels.includes(savedModel) && !new URLSearchParams(location.search).has('choose');
  setModelProfile(pageModels.includes(savedModel) ? savedModel : 'v2');
  renderModelChooser();

  // Inputs -> settings, and the Bluetooth name remembered from the last board (kept per model).
  applyModel(true);
  settings.baudRate = parseInt($('baudRate').value) || 9600;
  settings.binWidth = parseInt($('binWidth').value);
  settings.histLog = $('histLogScale').checked;
  settings.autoSaveFormat = $('autoSaveFormat').value;
  settings.fileComment = $('fileComment').value;
  settings.threshSignal = $('threshSignal').value;
  settings.scopeRate = parseInt($('scopeRate').value) || 3;
  settings.scopePersist = $('scopePersist').value;
  settings.scopeAutoY = $('scopeAutoY').checked;

  bindControls();
  loadUploadConfig();
  demo.rate = demoSliderToRate(parseInt($('demoRate').value) || 50);
  rebuildHistogram();
  applyLanguage();

  if (typeof ResizeObserver !== 'undefined') {
    new ResizeObserver(syncHeights).observe($('topbar'));
    new ResizeObserver(syncHeights).observe($('msgs'));
    let pending = false;
    new ResizeObserver(() => {
      if (pending) return;
      pending = true;
      requestAnimationFrame(() => { pending = false; redrawCharts(); });
    }).observe($('histBox'));
    new ResizeObserver(() => { if (document.body.dataset.view === 'measure') drawRate($('rateChart')); }).observe($('rateBox'));
    new ResizeObserver(() => { if (scope.active) drawScope($('scopeCanvas')); }).observe($('scopeWrap'));
  }
  window.addEventListener('resize', syncHeights);
  // Fonts arrive after the first paint; redraw the canvases with them.
  if (document.fonts && document.fonts.ready) document.fonts.ready.then(() => { syncHeights(); redrawCharts(); });

  setInterval(updateUIBatch, UI_UPDATE_INTERVAL);
  setInterval(quietTick, 1000);
  setInterval(updateStatsBatch, STATS_UPDATE_INTERVAL);
  // Keeps the "not yet written" count in the auto-save status current (N-15).
  setInterval(() => { if (state.autoSave.enabled) updateAutoSaveUI(); }, 1000);
  applyChartRefreshMode(chartRefreshMode);
  coreStart();
});
