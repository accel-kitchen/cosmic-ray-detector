"""Analyse a stacked DMA+PAIR run recorded with SET_COIN_DBG:ON: python v1_coinev_pair.py <tag> [tol_ms]
Each COINEV,<accepted>,<via E/S/L/F/->,<edge offsets us> is one decision (offsets: partner edges within +-3 ms, relative to the window centre = own Tg + 60 ms [+ slot shift]).
Decisions of the two boards are paired by PC arrival time (best constant offset, then +-tol_ms); prints the 2x2 table of accepted flags, the 'via' mix and the histogram of the
partner-edge offsets of edge accepts. A coincidence lost on both boards cannot be told from two unrelated singles, so the 0/0 cell is only an upper bound."""
import sys, os, re, collections
import numpy as np
D = os.path.join(os.path.dirname(__file__), "..", "data", "2026-12-19", "improve")
tag = sys.argv[1]; tol = float(sys.argv[2]) if len(sys.argv) > 2 else 4.0
def load(p):
    out = []
    for l in open(f"{D}/pair_{tag}_{p}.log", encoding="utf-8"):
        t, r = l.split(" ", 1); r = r.strip()
        if r.startswith("COINEV,"):
            f = r.split(","); out.append((float(t) * 1000.0, int(f[1]), f[2], [int(x) for x in f[3:]]))
    return out
a, b = load("COM15"), load("COM18")
ta = np.array([x[0] for x in a]); tb = np.array([x[0] for x in b])
print(f"decisions COM15 {len(a)} COM18 {len(b)}; accepted {sum(x[1] for x in a)} / {sum(x[1] for x in b)}")
for nm, ev in (("COM15", a), ("COM18", b)):
    c = collections.Counter((x[1], x[2]) for x in ev)
    print(nm, "accepted/via:", dict(sorted(c.items())))
# pair by arrival time: best constant offset over the accepted ones (they are mostly true pairs)
acc_a = np.array([x[0] for x in a if x[1]]); acc_b = np.array([x[0] for x in b if x[1]])
best = max(((np.sum([np.any(np.abs(acc_b - (x + o)) <= tol) for x in acc_a]), o) for o in np.arange(-300, 300.5, 1.0)))
off = best[1]; print(f"best arrival-time offset {off:+.0f} ms ({best[0]} accepted pairs within +-{tol} ms)")
tab = collections.Counter(); pairs = []
for x in a:
    i = np.where(np.abs(tb - (x[0] + off)) <= tol)[0]
    if len(i): tab[(x[1], b[i[0]][1])] += 1; pairs.append((x, b[i[0]]))
T = (ta.max() - ta.min()) / 1000.0
chance = len(a) * (len(b) / T) * 2 * tol / 1000.0
print(f"paired decisions (a decision of each board within +-{tol} ms): {len(pairs)}  (random expectation ~{chance:.0f})")
print("  acc15/acc18  1/1:", tab[(1, 1)], " 1/0:", tab[(1, 0)], " 0/1:", tab[(0, 1)], " 0/0:", tab[(0, 0)])
print("  one-sided accepts:", tab[(1, 0)] + tab[(0, 1)], "of", tab[(1, 1)] + tab[(1, 0)] + tab[(0, 1)])
# partner-edge offsets of accepts via edge (own Tg + 60 ms = 0)
for nm, ev in (("COM15", a), ("COM18", b)):
    d = [o for x in ev if x[1] and x[2] == "E" for o in x[3] if abs(o) <= 600]
    if d:
        h, e = np.histogram(d, bins=[-600, -300, -100, -50, -20, -10, -5, 0, 5, 10, 20, 50, 100, 300, 600])
        print(nm, "edge-accept offsets [us] histogram:", " ".join(f"[{int(e[i])},{int(e[i+1])}):{h[i]}" for i in range(len(h))))
# accepted on one board, the partner decision of the same moment rejected: what edges did the partner see?
for (x, y) in pairs:
    if x[1] != y[1]:
        r, nm = (y, "COM18 rejected") if x[1] else (x, "COM15 rejected")
        print(" one-sided:", nm, "| accepted via", (x if x[1] else y)[2], (x if x[1] else y)[3][:4], "| rejected board edges", r[3][:6])
