"""Builds ../report/index.html (Japanese report, inline SVG charts) from the 2026-12-19 V1 bench data."""
import os, math, html
import numpy as np
import report_data as R

HERE = os.path.dirname(__file__)
OUT = os.path.join(HERE, "..", "report", "index.html")
soak = R.blocks("soak", "soak"); evl = R.blocks("eval", "eval")
tau, ratio01, n_dbg, n_use = R.dbg_stats(soak + evl)
sync = R.sync_d(); stat = R.soak_stats()
agg_s = R.ratio_table(soak); agg_e = R.ratio_table(evl)
CUTS = R.CUTS

# ---------------------------------------------------------------- svg helpers
def esc(s): return html.escape(str(s))

class Ax:
    def __init__(s, w, h, ml, mr, mt, mb, xlim, ylim, xlog=False, ylog=False):
        s.w, s.h, s.ml, s.mr, s.mt, s.mb = w, h, ml, mr, mt, mb
        s.xlim, s.ylim, s.xlog, s.ylog = xlim, ylim, xlog, ylog
        s.p = []
    def X(s, v):
        a, b = s.xlim
        if s.xlog: v, a, b = math.log10(v), math.log10(a), math.log10(b)
        return s.ml + (v - a) / (b - a) * (s.w - s.ml - s.mr)
    def Y(s, v):
        a, b = s.ylim
        if s.ylog: v, a, b = math.log10(max(v, 1e-12)), math.log10(a), math.log10(b)
        return s.h - s.mb - (v - a) / (b - a) * (s.h - s.mt - s.mb)
    def add(s, x): s.p.append(x)
    def frame(s, xt, yt, xl="", yl="", xfmt=str, yfmt=str, grid=True):
        for v in yt:
            y = s.Y(v)
            if grid: s.add(f'<line class="grid" x1="{s.ml}" x2="{s.w-s.mr}" y1="{y:.1f}" y2="{y:.1f}"/>')
            s.add(f'<text class="tick" x="{s.ml-6}" y="{y+4:.1f}" text-anchor="end">{esc(yfmt(v))}</text>')
        for v in xt:
            x = s.X(v)
            s.add(f'<line class="tickl" x1="{x:.1f}" x2="{x:.1f}" y1="{s.h-s.mb}" y2="{s.h-s.mb+4}"/>')
            s.add(f'<text class="tick" x="{x:.1f}" y="{s.h-s.mb+17}" text-anchor="middle">{esc(xfmt(v))}</text>')
        s.add(f'<line class="axis" x1="{s.ml}" x2="{s.w-s.mr}" y1="{s.h-s.mb}" y2="{s.h-s.mb}"/>')
        s.add(f'<line class="axis" x1="{s.ml}" x2="{s.ml}" y1="{s.mt}" y2="{s.h-s.mb}"/>')
        if xl: s.add(f'<text class="lab" x="{(s.ml+s.w-s.mr)/2:.1f}" y="{s.h-6}" text-anchor="middle">{esc(xl)}</text>')
        if yl: s.add(f'<text class="lab" transform="translate(13 {(s.mt+s.h-s.mb)/2:.1f}) rotate(-90)" text-anchor="middle">{esc(yl)}</text>')
    def svg(s, label):
        return f'<svg viewBox="0 0 {s.w} {s.h}" role="img" aria-label="{esc(label)}">' + "".join(s.p) + "</svg>"

def legend(items, x, y, step=96):
    out = []
    for i, (cls, name) in enumerate(items):
        out.append(f'<rect class="{cls}" x="{x+i*step}" y="{y-9}" width="12" height="12" rx="2"/><text class="tick" x="{x+i*step+17}" y="{y+1}">{esc(name)}</text>')
    return "".join(out)

def hist_steps(ax, edges, counts, cls):
    pts = []
    for i, c in enumerate(counts):
        pts.append((ax.X(edges[i]), ax.Y(c))); pts.append((ax.X(edges[i+1]), ax.Y(c)))
    d = "M" + " L".join(f"{x:.1f},{y:.1f}" for x, y in pts)
    base = ax.Y(ax.ylim[0] if not ax.ylog else ax.ylim[0])
    area = d + f" L{pts[-1][0]:.1f},{base:.1f} L{pts[0][0]:.1f},{base:.1f} Z"
    ax.add(f'<path class="{cls}-fill" d="{area}"/><path class="{cls}-line" d="{d}"/>')

# ---------------------------------------------------------------- figures
figs = {}

# F1 pulse sampling sketch (model, tau from data)
t0 = float(np.median(tau))
ax = Ax(600, 290, 46, 14, 34, 40, (-12, 108), (0, 1.08))
ax.frame([0, 24, 48, 72, 96], [0, .25, .5, .75, 1.0], "オンセットからの時間 [µs]", "ピークに対する比", lambda v: f"{v:g}", lambda v: f"{v:g}")
ts = np.linspace(0, 108, 200)
d = "M" + " L".join(f"{ax.X(t):.1f},{ax.Y(math.exp(-t/t0)):.1f}" for t in ts)
ax.add(f'<path class="pulse" d="{d}"/><line class="rise" x1="{ax.X(0)}" x2="{ax.X(0)}" y1="{ax.Y(0)}" y2="{ax.Y(1)}"/>')
phi = 5.0
for k in range(9):
    t = phi + 12 * k
    ax.add(f'<line class="dmaS" x1="{ax.X(t):.1f}" x2="{ax.X(t):.1f}" y1="{ax.Y(0)}" y2="{ax.Y(1.04)}"/><circle class="dmaD" cx="{ax.X(t):.1f}" cy="{ax.Y(math.exp(-t/t0)):.1f}" r="4"/>')
phi2 = 19.0
for k in range(4):
    t = phi2 + 32.3 * k
    if t < 108:
        ax.add(f'<circle class="peakD" cx="{ax.X(t):.1f}" cy="{ax.Y(math.exp(-t/t0)):.1f}" r="5"/>')
ax.add(f'<text class="ann" x="{ax.X(6):.1f}" y="{ax.Y(1.0)-8:.1f}">立ち上がり 0.7 µs</text>')
ax.add(f'<text class="ann" x="{ax.X(60):.1f}" y="{ax.Y(.52):.1f}">減衰 τ = {t0:.0f} µs（実測の中央値）</text>')
ax.add(legend([("dma", "DMA: 12 µs ごと"), ("peak", "PEAK: 約 32 µs ごとの analogRead")], 60, 16, 150))
figs["sketch"] = ax.svg("パルスの減衰曲線と、DMA と analogRead のサンプル位置の例")

# F2 tau histogram + ratio histogram
def mini_hist(vals, lo, hi, nb, vline=None, vlabel="", xl="", cls="dma", xt=None, fmt=lambda v: f"{v:g}", extra=None):
    e = np.linspace(lo, hi, nb + 1); c, _ = np.histogram(vals, e)
    ax = Ax(560, 250, 46, 14, 18, 42, (lo, hi), (0, c.max() * 1.15))
    yt = [int(c.max() * f // 10 * 10) for f in (0.0, 0.5, 1.0)] if c.max() > 40 else [0, c.max() // 2, c.max()]
    ax.frame(xt or np.linspace(lo, hi, 5), sorted(set(yt)), xl, "イベント数", fmt)
    hist_steps(ax, e, c, cls)
    for (v, lab, ccls, side, dy) in (extra or []):
        dx = 6 if side == "r" else -6
        ax.add(f'<line class="{ccls}" x1="{ax.X(v):.1f}" x2="{ax.X(v):.1f}" y1="{ax.mt}" y2="{ax.h-ax.mb}"/><text class="ann" x="{ax.X(v)+dx:.1f}" y="{ax.mt+12+dy}" text-anchor="{"start" if side == "r" else "end"}">{esc(lab)}</text>')
    return ax
a = mini_hist(tau, 140, 260, 40, xl="イベントごとの減衰時定数 τ [µs]", xt=[140, 170, 200, 230, 260],
              extra=[(float(np.median(tau)), f"中央値 {np.median(tau):.0f} µs", "vl", "l", 0), (199, "PULSE_REPORT 199 µs", "vl2", "r", 0)])
figs["tauh"] = a.svg("減衰時定数のヒストグラム")
a = mini_hist(ratio01, 0.95, 1.2, 50, xl="(v[g]−base) / (v[g+1]−base)", xt=[0.95, 1.0, 1.05, 1.1, 1.15, 1.2],
              extra=[(1.0, "1.0 未満＝立ち上がり中", "vl2", "l", 0), (math.exp(12 / t0), f"e^(12/τ) = {math.exp(12/t0):.3f}", "vl", "r", 0)])
figs["ratioh"] = a.svg("最初の2サンプルの比のヒストグラム")

# F3 model: fraction of peak read, DMA vs polling
rng = np.random.default_rng(1)
f_dma = np.exp(-rng.uniform(0, 12, 200000) / t0)
f_peak = np.exp(-rng.uniform(0, 32.3, 200000) / t0)
e = np.linspace(0.78, 1.0, 45)
cd, _ = np.histogram(f_dma, e, density=True); cp, _ = np.histogram(f_peak, e, density=True)
ax = Ax(560, 270, 46, 14, 40, 42, (0.78, 1.0), (0, max(cd.max(), cp.max()) * 1.15))
ax.frame([0.8, 0.85, 0.9, 0.95, 1.0], [], "読んだ波高 / 真のピーク", "確率密度（相対）", lambda v: f"{v*100:.0f} %")
hist_steps(ax, e, cp, "peak"); hist_steps(ax, e, cd, "dma")
ax.add(f'<text class="ann" x="{ax.X(f_peak.mean()):.1f}" y="{ax.mt+8}" text-anchor="middle">PEAK 平均 {f_peak.mean()*100:.1f} %</text>')
ax.add(f'<text class="ann" x="{ax.X(f_dma.mean()):.1f}" y="{ax.mt+22}" text-anchor="middle">DMA 平均 {f_dma.mean()*100:.1f} %</text>')
ax.add(legend([("peak", "PEAK（約 32 µs 間隔）"), ("dma", "DMA（12 µs 間隔）")], 70, 16, 190))
figs["model"] = ax.svg("サンプリング間隔による波高の読み落としのモデル")

# F4 per-block rate bars
ax = Ax(600, 290, 50, 14, 22, 48, (0, 12), (0, 1.8))
ax.frame([], [0, .5, 1.0, 1.5], "", "生き時間あたりの計数率 [/s]", lambda v: "", lambda v: f"{v:g}")
for i, b in enumerate(soak):
    r = b["n"] / b["live"]; er = math.sqrt(max(b["n"], 1)) / b["live"]
    x = ax.X(i) + 4; w = (ax.X(1) - ax.X(0)) - 8
    cls = {"DMA": "dma", "PEAK": "peak", "SINGLE": "single"}[b["mode"]]
    ax.add(f'<rect class="{cls}" x="{x:.1f}" y="{ax.Y(r):.1f}" width="{w:.1f}" height="{ax.Y(0)-ax.Y(r):.1f}" rx="2"/>')
    ax.add(f'<line class="err" x1="{x+w/2:.1f}" x2="{x+w/2:.1f}" y1="{ax.Y(r-er):.1f}" y2="{ax.Y(r+er):.1f}"/>')
    ax.add(f'<text class="tick" x="{x+w/2:.1f}" y="{ax.h-ax.mb+16}" text-anchor="middle">{i+1}</text>')
    ref = b["ref"] / b["span"]
    ax.add(f'<line class="refl" x1="{x-2:.1f}" x2="{x+w+2:.1f}" y1="{ax.Y(ref):.1f}" y2="{ax.Y(ref):.1f}"/>')
ax.add(f'<text class="lab" x="{(ax.ml+ax.w-ax.mr)/2:.1f}" y="{ax.h-6}" text-anchor="middle">ブロック番号（各 10 分、時間順）</text>')
ax.add(legend([("dma", "DMA"), ("peak", "PEAK"), ("single", "SINGLE")], 60, 14, 80) + '<line class="refl" x1="330" x2="350" y1="9" y2="9"/><text class="tick" x="355" y="13">参照基板 COM15（ただし閾値 321/301）</text>')
figs["blocks"] = ax.svg("ブロックごとの計数率")

# F5 dead time bars
ax = Ax(560, 190, 110, 40, 14, 38, (0, 1.7), (0, 3))
ax.frame([0, .5, 1.0, 1.5], [], "不感時間の割合 [%]", "", lambda v: f"{v:g}")
for i, (nm, cls, v) in enumerate([("PEAK", "peak", np.mean([b["dead"] for b in soak if b["mode"] == "PEAK"]) * 100),
                                   ("SINGLE", "single", np.mean([b["dead"] for b in soak if b["mode"] == "SINGLE"]) * 100),
                                   ("DMA", "dma", np.mean([b["dead"] for b in soak if b["mode"] == "DMA"]) * 100)]):
    y = 18 + i * 44
    ax.add(f'<text class="lab2" x="{ax.ml-10}" y="{y+19}" text-anchor="end">{nm}</text><rect class="{cls}" x="{ax.ml}" y="{y}" width="{ax.X(v)-ax.ml:.1f}" height="28" rx="2"/><text class="val" x="{ax.X(v)+8:.1f}" y="{y+19}">{v:.3f} %</text>')
figs["dead"] = ax.svg("モードごとの不感時間")

# F6 ratio vs cut with errors
def ratios(agg):
    p, q = agg["PEAK"], agg["DMA"]; out = []
    for k, c in enumerate(CUTS):
        a_, b_ = p["cnt"][k], q["cnt"][k]; r = (b_ / q["live"]) / (a_ / p["live"])
        out.append((c, r, r * math.sqrt(1 / a_ + 1 / b_)))
    return out
rs, re_ = ratios(agg_s), ratios(agg_e)
ax = Ax(560, 270, 50, 14, 20, 44, (0, 5), (0.85, 1.3))
ax.frame([], [0.9, 1.0, 1.1, 1.2, 1.3], "共通の波高カット（ADC カウント以上）", "DMA ÷ PEAK の計数率", lambda v: "", lambda v: f"{v:.1f}")
ax.add(f'<line class="one" x1="{ax.ml}" x2="{ax.w-ax.mr}" y1="{ax.Y(1.0):.1f}" y2="{ax.Y(1.0):.1f}"/>')
ax.add(f'<line class="mod" x1="{ax.ml}" x2="{ax.w-ax.mr}" y1="{ax.Y(1.0)-0:.1f}" y2="{ax.Y(1.0):.1f}"/>')
for i, c in enumerate(CUTS):
    ax.add(f'<text class="tick" x="{ax.X(i+0.5):.1f}" y="{ax.h-ax.mb+16}" text-anchor="middle">≥ {c}</text>')
for series, off, cls, nm in ((rs, 0.28, "dma", "2.5 時間 soak（閾値 160/140）"), (re_, 0.62, "peak", "最初の 30 分（閾値 144/124）")):
    for i, (c, r, er) in enumerate(series):
        x = ax.X(i + off)
        ax.add(f'<line class="err" x1="{x:.1f}" x2="{x:.1f}" y1="{ax.Y(r-er):.1f}" y2="{ax.Y(r+er):.1f}"/><circle class="{cls}D" cx="{x:.1f}" cy="{ax.Y(r):.1f}" r="5"/>')
ax.add(legend([("dma", "2.5 時間 soak（閾値 160/140）"), ("peak", "最初の 30 分（閾値 144/124）")], 60, 14, 230))
figs["ratios"] = ax.svg("DMA と PEAK の計数率の比")

# F7 spectra
edges = np.logspace(math.log10(160), math.log10(4096), 26)
ax = Ax(600, 300, 56, 14, 20, 44, (160, 4096), (3e-4, 0.3), xlog=True, ylog=True)
ax.frame([200, 300, 500, 1000, 2000, 4000], [1e-3, 1e-2, 1e-1], "パルス波高（ADC カウント）", "計数率 [/s/ビン]", lambda v: f"{v:g}", lambda v: f"{v:g}")
for mode, cls in (("SINGLE", "single"), ("PEAK", "peak"), ("DMA", "dma")):
    a = agg_s[mode]; adc = np.concatenate(a["adc"]); c, _ = np.histogram(adc, edges); rate = c / a["live"]
    pts = []
    for i, rr in enumerate(rate):
        rr = max(rr, 3.5e-4)
        pts += [(ax.X(edges[i]), ax.Y(rr)), (ax.X(edges[i+1]), ax.Y(rr))]
    ax.add(f'<path class="{cls}-line" d="M' + " L".join(f"{x:.1f},{y:.1f}" for x, y in pts) + '"/>')
ax.add(legend([("dma", "DMA"), ("peak", "PEAK"), ("single", "SINGLE")], 400, 36, 66))
figs["spectra"] = ax.svg("モードごとの波高スペクトル")

# F8 gaps timeline
up = np.array([p[0] for p in stat]); gm = np.array([p[2] for p in stat]); hp = np.array([p[3] for p in stat])
ax = Ax(600, 280, 56, 56, 40, 44, (0, 9000), (0, 1800))
ax.frame([0, 1800, 3600, 5400, 7200, 9000], [0, 600, 1200, 1800], "起動からの時間 [s]", "途切れの累計 [ms]", lambda v: f"{v:g}", lambda v: f"{v:g}")
pts = "M" + " L".join(f"{ax.X(u):.1f},{ax.Y(g):.1f}" for u, g in zip(up, gm))
ax.add(f'<path class="dma-line" d="{pts}"/>')
jump = [(u, g) for (u, g), (u0, g0) in zip(zip(up[1:], gm[1:]), zip(up[:-1], gm[:-1])) if g - g0 > 800]
for u, g in jump:
    ax.add(f'<circle class="dmaD" cx="{ax.X(u):.1f}" cy="{ax.Y(g):.1f}" r="4"/><text class="ann" x="{ax.X(u)+10:.1f}" y="{ax.Y(g)+16:.1f}" text-anchor="start">AUTO_THRESH の 1 回（約 1.04 s）</text>')
# heap on right axis (kB)
hk = hp / 1000.0
pts = "M" + " L".join(f"{ax.X(u):.1f},{ax.mt + (1 - (h - 150) / (250 - 150)) * (ax.h - ax.mt - ax.mb):.1f}" for u, h in zip(up, hk))
ax.add(f'<path class="peak-line" d="{pts}"/>')
for v in (150, 200, 250):
    y = ax.mt + (1 - (v - 150) / 100) * (ax.h - ax.mt - ax.mb)
    ax.add(f'<text class="tick" x="{ax.w-ax.mr+6}" y="{y+4:.1f}">{v}</text>')
ax.add(f'<text class="lab" transform="translate({ax.w-10} {(ax.mt+ax.h-ax.mb)/2:.1f}) rotate(90)" text-anchor="middle">空きヒープの最小値 [kB]</text>')
ax.add(legend([("dma", "DMA ストリームの途切れ（累計）"), ("peak", "空きヒープの最小値")], 70, 16, 230))
figs["gaps"] = ax.svg("soak 中の途切れの累計とヒープ")

# F9 coincidence bars
ax = Ax(560, 220, 150, 50, 14, 40, (0, 4), (0, 3))
ax.frame([0, 1, 2, 3, 4], [], "10 分あたりの一致数", "", lambda v: f"{v:g}")
rows = [("SLAVE ゲート (COM18)", 3, 0.31), ("PAIR (COM18)", 2, 0.35), ("PAIR (COM15)", 2, 0.35)]
for i, (nm, obs, exp) in enumerate(rows):
    y = 14 + i * 56
    ax.add(f'<text class="lab2" x="{ax.ml-10}" y="{y+30}" text-anchor="end">{nm}</text>')
    ax.add(f'<rect class="dma" x="{ax.ml}" y="{y}" width="{ax.X(obs)-ax.ml:.1f}" height="20" rx="2"/><text class="val" x="{ax.X(obs)+6:.1f}" y="{y+15}">観測 {obs}</text>')
    ax.add(f'<rect class="grey" x="{ax.ml}" y="{y+24}" width="{ax.X(exp)-ax.ml:.1f}" height="14" rx="2"/><text class="val" x="{ax.X(exp)+6:.1f}" y="{y+36}">偶然の見込み ≈ {exp}</text>')
figs["coinc"] = ax.svg("コインシデンスの観測数と偶然の見込み")

# F10 sync strips
def strip(ds, lim, ticks, w=600):
    ax = Ax(w, 150, 80, 14, 14, 38, (-lim, lim), (0, 2))
    ax.frame(ticks, [], "相手の合図の時刻 − 自分のトリガー時刻 [µs]", "", lambda v: f"{v:g}")
    for i, p in enumerate(("COM15", "COM18")):
        y = 40 + i * 48
        ax.add(f'<line class="grid" x1="{ax.ml}" x2="{ax.w-ax.mr}" y1="{y}" y2="{y}"/><text class="lab2" x="{ax.ml-8}" y="{y+4}" text-anchor="end">{p}</text>')
        for d in sync[p]:
            if abs(d) <= lim:
                ax.add(f'<circle class="{"dmaD" if abs(d) <= 30 else "greyD"}" cx="{ax.X(d):.1f}" cy="{y}" r="5" opacity=".85"/>')
    return ax.svg("同時トリガー合図の時刻差")
figs["sync_w"] = strip(sync, 3000, [-3000, -2000, -1000, 0, 1000, 2000, 3000])
figs["sync_z"] = strip(sync, 30, [-30, -20, -10, 0, 10, 20, 30])

# F11 scope timeout timeline
ax = Ax(600, 170, 96, 14, 14, 38, (0, 180), (0, 2))
ax.frame([0, 30, 60, 90, 120, 150, 180], [], "スコープ ON からの経過（ホストから何も送らない）[s]", "", lambda v: f"{v:g}")
ax.add(f'<text class="lab2" x="{ax.ml-8}" y="44" text-anchor="end">旧ファーム</text><text class="lab2" x="{ax.ml-8}" y="92" text-anchor="end">今回の版</text>')
ax.add(f'<rect class="peak" x="{ax.X(0):.1f}" y="30" width="{ax.X(60)-ax.X(0):.1f}" height="22" rx="2"/><text class="val" x="{ax.X(60)+8:.1f}" y="46">60 s で自動 OFF → 計数に戻る</text>')
ax.add(f'<rect class="dma" x="{ax.X(0):.1f}" y="78" width="{ax.X(150)-ax.X(0):.1f}" height="22" rx="2"/><text class="val" x="{ax.X(150)-8:.1f}" y="94" text-anchor="end" fill="#fff">150 s たっても ON</text>')
ax.add(f'<line class="vl" x1="{ax.X(60):.1f}" x2="{ax.X(60):.1f}" y1="20" y2="{ax.h-ax.mb}"/>')
figs["timeout"] = ax.svg("スコープの自動 OFF の有無")

# F12 mode diagram (static svg)
figs["modes"] = '''<svg viewBox="0 0 600 250" role="img" aria-label="V1 の読み出しモードと切り替えの流れ">
<defs><marker id="ar" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0 0L10 5L0 10z" class="arrowhead"/></marker></defs>
<rect class="box b-peak" x="14" y="18" width="170" height="92" rx="8"/><text class="bt" x="99" y="44" text-anchor="middle">PEAK（既定）</text><text class="bs" x="99" y="64" text-anchor="middle">loop() で analogRead</text><text class="bs" x="99" y="80" text-anchor="middle">トリガー点＋もう1点</text><text class="bs" x="99" y="96" text-anchor="middle">コインシデンス可</text>
<rect class="box b-peak" x="14" y="140" width="170" height="92" rx="8"/><text class="bt" x="99" y="166" text-anchor="middle">SINGLE</text><text class="bs" x="99" y="186" text-anchor="middle">トリガー点だけ</text><text class="bs" x="99" y="202" text-anchor="middle">コインシデンス可</text>
<rect class="box b-dma" x="214" y="68" width="190" height="112" rx="8"/><text class="bt" x="309" y="96" text-anchor="middle">DMA（今回追加）</text><text class="bs" x="309" y="116" text-anchor="middle">12 µs ごとに連続変換</text><text class="bs" x="309" y="132" text-anchor="middle">しきい値の次の点と合わせて波高</text><text class="bs" x="309" y="148" text-anchor="middle">コインシデンスの線は使わない</text><text class="bs" x="309" y="164" text-anchor="middle">OLED 描画は不感時間にならない</text>
<rect class="box b-scope" x="434" y="18" width="152" height="92" rx="8"/><text class="bt" x="510" y="44" text-anchor="middle">スコープ</text><text class="bs" x="510" y="64" text-anchor="middle">波形を送る（計数は停止）</text><text class="bs" x="510" y="80" text-anchor="middle">自動 OFF なし</text>
<rect class="box b-pause" x="434" y="140" width="152" height="92" rx="8"/><text class="bt" x="510" y="166" text-anchor="middle">一時停止</text><text class="bs" x="510" y="186" text-anchor="middle">温度の読み取り（≈ 2 ms）</text><text class="bs" x="510" y="202" text-anchor="middle">AUTO_THRESH（≈ 1 s）</text><text class="bs" x="510" y="218" text-anchor="middle">途切れは不感時間に加算</text>
<path class="arrow" d="M184 64 L214 98" marker-end="url(#ar)"/><path class="arrow" d="M184 186 L214 150" marker-end="url(#ar)"/>
<path class="arrow" d="M404 100 L434 70" marker-end="url(#ar)"/><path class="arrow" d="M404 150 L434 176" marker-end="url(#ar)"/><path class="arrow dash" d="M478 140 L478 112" marker-end="url(#ar)"/>
<text class="bs" x="199" y="48" text-anchor="middle">SET_SAMPLE</text><text class="bs" x="424" y="126" text-anchor="middle">SET_SCOPE</text>
</svg>'''


# F13 false-accept fraction of DMA + PAIR, before / after the fix (COINCSTAT of the 25 min and 30 min runs)
ax = Ax(600, 250, 190, 14, 16, 40, (0, 45), (0, 4))
ax.frame([0, 10, 20, 30, 40], [], "単独トリガーのうち「一致」と判定された割合 [%]", "", lambda v: f"{v:g}")
for i, (nm, cls, k, n) in enumerate([("修正前 COM15（25 分）", "peak", 570, 1868), ("修正前 COM18（25 分）", "peak", 632, 2179),
                                      ("修正後 COM15（30 分）", "dma", 13, 2320), ("修正後 COM18（30 分）", "dma", 10, 2816)]):
    y = 18 + i * 44; v = k / n * 100
    ax.add(f'<text class="lab2" x="{ax.ml-10}" y="{y+19}" text-anchor="end">{nm}</text><rect class="{cls}" x="{ax.ml}" y="{y}" width="{max(ax.X(v)-ax.ml, 2):.1f}" height="28" rx="2"/><text class="val" x="{ax.X(v)+8:.1f}" y="{y+19}">{v:.1f} %（{k} / {n}）</text>')
figs["falseacc"] = ax.svg("DMA と PAIR の一致判定の割合の、修正前と修正後")

# F14 timeline of the DMA-mode coincidence handshake (static)
figs["dmapair"] = '''<svg viewBox="0 0 600 270" role="img" aria-label="DMA モードのコインシデンスの時間の流れ">
<defs><marker id="ar2" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0 0L10 5L0 10z" class="arrowhead"/></marker></defs>
<text class="bt" x="14" y="20">基板 A（自分）</text>
<line class="axis" x1="14" x2="586" y1="88" y2="88"/>
<circle class="dmaD" cx="70" cy="88" r="6"/><text class="bs" x="14" y="40">Tg：しきい値を超えた</text><text class="bs" x="14" y="54">サンプルの時刻</text>
<rect class="grey" x="108" y="80" width="62" height="16" rx="2"/><text class="bs" x="139" y="73" text-anchor="start">検出が遅れる（OLED など）</text>
<path class="arrow dash" d="M70 94 Q 330 150 442 94" marker-end="url(#ar2)"/><text class="bs" x="230" y="146" text-anchor="middle">固定の 60 ms 後に合図（160 µs）を出す</text>
<rect class="dma" x="440" y="76" width="10" height="24" rx="2"/><text class="bs" x="445" y="64" text-anchor="middle">自分の合図</text>
<rect class="window" x="376" y="112" width="140" height="22" rx="3"/><text class="bs" x="446" y="127" text-anchor="middle">± W（500 µs）の窓</text>
<text class="bt" x="14" y="166">基板 B（相手）</text>
<line class="axis" x1="14" x2="586" y1="206" y2="206"/>
<circle class="peakD" cx="74" cy="206" r="6"/><text class="bs" x="74" y="190" text-anchor="middle">B の Tg'</text>
<rect class="peak" x="444" y="194" width="10" height="24" rx="2"/><text class="bs" x="449" y="232" text-anchor="middle">B の合図 = Tg' + 60 ms</text>
<text class="bs" x="300" y="258" text-anchor="middle">同じ粒子なら Tg ≒ Tg'。A の窓に B の合図の端が入れば一致。</text>
<path class="arrow" d="M451 134 L451 190" marker-end="url(#ar2)"/>
</svg>'''

# numbers for the text
def blk(mode): return [b for b in soak if b["mode"] == mode]
dead_peak = np.mean([b["dead"] for b in blk("PEAK")]) * 100
dead_dma = np.mean([b["dead"] for b in blk("DMA")]) * 100
n_dma_ev = sum(b["n"] for b in blk("DMA")); n_peak_ev = sum(b["n"] for b in blk("PEAK")); n_single_ev = sum(b["n"] for b in blk("SINGLE"))
core15 = [d for d in sync["COM15"] if abs(d) <= 30]; core18 = [d for d in sync["COM18"] if abs(d) <= 30]
ctx = dict(tau=t0, tau16=np.percentile(tau, 16), tau84=np.percentile(tau, 84), n_dbg=n_dbg, n_use=len(tau),
           frac_rise=(ratio01 < 1.0).mean() * 100, dead_peak=dead_peak, dead_dma=dead_dma, med15=np.median(core15), med18=np.median(core18),
           sd15=np.std(core15), sd18=np.std(core18), n15=len(core15), n18=len(core18), ex=math.exp(12 / t0),
           s_ratio=" / ".join(f"{r:.2f}" for c, r, e_ in rs), e_ratio=" / ".join(f"{r:.2f}" for c, r, e_ in re_),
           n_dma=n_dma_ev, n_peak=n_peak_ev, n_single=n_single_ev)

def rate(m): return sum(b["n"] for b in blk(m)) / sum(b["live"] for b in blk(m))
ctx.update(tau=f"{t0:.0f}", tau16=f"{np.percentile(tau,16):.0f}", tau84=f"{np.percentile(tau,84):.0f}", n_dbg=f"{n_dbg}", n_use=f"{len(tau)}",
           frac_rise=f"{(ratio01<1.0).mean()*100:.1f}", ex=f"{math.exp(12/t0):.3f}", med15=f"{np.median(core15):.0f}", med18=f"{np.median(core18):.0f}",
           n15=f"{len(core15)}", n18=f"{len(core18)}", dma_rate=f"{rate('DMA'):.2f}", peak_rate=f"{rate('PEAK'):.2f}", single_rate=f"{rate('SINGLE'):.2f}")
TEMPLATE = open(os.path.join(HERE, "report_template.html"), encoding="utf-8").read()
page = TEMPLATE
for k, v in figs.items(): page = page.replace(f"@@{k}@@", v)
for k, v in ctx.items():
    page = page.replace(f"@@{k}@@", v if isinstance(v, str) else (f"{v:.3f}" if abs(v) < 5 else f"{v:.1f}" if abs(v) < 1000 else f"{v:.0f}"))
os.makedirs(os.path.dirname(OUT), exist_ok=True)
open(OUT, "w", encoding="utf-8").write(page)
left = [x for x in __import__("re").findall(r"@@\w+@@", page)]
print("written", OUT, len(page), "unresolved:", left)
