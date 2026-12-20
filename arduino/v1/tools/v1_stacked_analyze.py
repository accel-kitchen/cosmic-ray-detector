"""Analyse the stacked-pair runs: python v1_stacked_analyze.py <tag> ... (e.g. DMA_stacked PEAK_stacked DMA_stacked2 PEAK_stacked2).
Per run: singles / accepted per board from the last COINCSTAT, events matched between boards (time in ms since RESET, +-2 ms after the best offset),
chance expectation N_A * r_B * 2W (r_B = singles of B per second, W = 500 us), height correlation of the matched pairs."""
import re, sys, os, math
import numpy as np
D = os.path.join(os.path.dirname(__file__), "..", "data", "2026-12-19", "improve")
EV = re.compile(r"^(\d+) (\d+) (\d+) ([\d.]+) (\d+) ([\d.]+) (\d)$")
def load(tag, p):
    ev, st, ts = [], None, []
    for l in open(f"{D}/pair_{tag}_{p}.log", encoding="utf-8"):
        t, r = l.split(" ", 1); r = r.strip(); t = float(t)
        m = EV.match(r)
        if m: ev.append((int(m.group(1)), int(m.group(2)), int(m.group(3))))
        if r.startswith("COINCSTAT:"): st = [int(x) for x in r.split(":")[1].split(",")]; ts.append(t)
    k = max([i for i, e in enumerate(ev) if e[0] == 1] or [0])      # events of the run start at count 1 (RESET)
    return [(e[1], e[2]) for e in ev[k:]], st, (ts[0] - 60, ts[-1])
def run(tag, W=500e-6):
    a, sa, ta = load(tag, "COM15"); b, sb, tb = load(tag, "COM18")
    if not a and not b: return
    T = (ta[1] - ta[0] + tb[1] - tb[0]) / 2
    bt = np.array([x[0] for x in b]); best = (0, 0)
    for off in range(-400, 401):
        n = sum(1 for x in a if np.any(np.abs(bt - (x[0] + off)) <= 2))
        if n > best[0]: best = (n, off)
    off = best[1]
    pairs = []
    for x in a:
        i = np.where(np.abs(bt - (x[0] + off)) <= 2)[0]
        if len(i): pairs.append((x[1], b[i[0]][1]))
    ra, rb = sa[0] / T, sb[0] / T
    chance = sa[0] * rb * 2 * W
    print(f"== {tag}: {T/60:.1f} min  singles COM15 {sa[0]} ({ra:.2f}/s) COM18 {sb[0]} ({rb:.2f}/s)  accepted {sa[1]} / {sb[1]}  sent {sa[4]} / {sb[4]}  late {sa[5]} / {sb[5]}  overlap {sa[6]} / {sb[6]}")
    print(f"   matched on both boards (offset {off} ms): {len(pairs)}  -> {len(pairs)/T*3600:.1f} /h;  chance for one board's singles: {chance:.1f}  ({chance/T*3600:.1f} /h)")
    if len(pairs) > 3:
        x = np.array(pairs, float)
        print(f"   heights of matched pairs: COM15 median {np.median(x[:,0]):.0f}, COM18 median {np.median(x[:,1]):.0f}, correlation {np.corrcoef(x[:,0], x[:,1])[0,1]:.2f}")
    ea = np.array([x[1] for x in a], float); eb = np.array([x[1] for x in b], float)
    print(f"   accepted-event heights: COM15 median {np.median(ea) if len(ea) else 0:.0f} (n {len(ea)}), COM18 median {np.median(eb) if len(eb) else 0:.0f} (n {len(eb)})")
for t in sys.argv[1:]: run(t)
