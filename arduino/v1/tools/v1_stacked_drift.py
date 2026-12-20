"""Re-match the stacked-pair events with a linear clock model (offset + drift) between the two boards.
usage: python v1_stacked_drift.py <tag> ...   (same logs as v1_stacked_analyze.py)"""
import sys, numpy as np
sys.argv, args = [sys.argv[0]], sys.argv[1:]
import importlib.util, os
spec = importlib.util.spec_from_file_location("sa", os.path.join(os.path.dirname(os.path.abspath(__file__)), "v1_stacked_analyze.py"))
src = open(spec.origin, encoding="utf-8").read().replace("for t in sys.argv[1:]: run(t)", "")
ns = {"__file__": spec.origin, "__name__": "sa"}; exec(compile(src, spec.origin, "exec"), ns)
load = ns["load"]
W = 500e-6
for tag in args:
    a, sa, ta = load(tag, "COM15"); b, sb, tb = load(tag, "COM18")
    T = (ta[1] - ta[0] + tb[1] - tb[0]) / 2
    at = np.array([x[0] for x in a], float); bt = np.array([x[0] for x in b], float)
    ah = np.array([x[1] for x in a], float); bh = np.array([x[1] for x in b], float)
    # coarse: best constant offset with +-6 ms
    best = max(((np.sum([np.any(np.abs(bt - (x + o)) <= 6) for x in at]), o) for o in range(-400, 401)))[1]
    # residual to the nearest b event within +-30 ms of the coarse offset, linear fit on those within 8 ms
    res = []
    for x, h in zip(at, ah):
        d = bt - (x + best); i = np.argmin(np.abs(d))
        if abs(d[i]) <= 30: res.append((x, d[i]))
    res = np.array(res)
    sel = np.abs(res[:, 1] - np.median(res[:, 1])) <= 8
    for _ in range(3):
        p = np.polyfit(res[sel, 0], res[sel, 1], 1)
        sel = np.abs(res[:, 1] - np.polyval(p, res[:, 0])) <= 4
    print(f"== {tag}: {T/60:.1f} min  clock drift COM18 vs COM15: {p[0]*1e6:.1f} ppm (offset at start {np.polyval(p, 0):.1f} ms, at end {np.polyval(p, at.max()):.1f} ms)")
    for tol in (2, 3):
        n = 0; pairs = []
        for x, h in zip(at, ah):
            pred = x + best + np.polyval(p, x)
            i = np.where(np.abs(bt - pred) <= tol)[0]
            if len(i): n += 1; pairs.append((h, bh[i[0]]))
        print(f"   tol +-{tol} ms after linear fit: matched {n} of {len(at)} / {len(bt)}  -> {n/T*3600:.1f} /h")
    ra = res[np.abs(res[:,1]-np.polyval(p,res[:,0]))<=4]
    print(f"   residual after fit: sd {np.std(res[sel,1]-np.polyval(p,res[sel,0])):.2f} ms (n {sel.sum()})")
