"""Extract the numbers the V1 report draws from data/2026-12-19/{eval,soak,sync20} (COM18 test, COM15 reference)."""
import re, json, sys, os, glob
import numpy as np
D = os.path.join(os.path.dirname(__file__), "..", "data", "2026-12-19")
EV = re.compile(r"^(\d+) (\d+) (\d+) ([\d.]+) (\d+) ([\d.]+) (\d)$")
CUTS = (140, 200, 300, 500, 1000)


def read(fn):
    return [(float(l.split(" ", 1)[0]), l.split(" ", 1)[1].rstrip("\n")) for l in open(fn, encoding="utf-8") if " " in l]


def blocks(sub, pfx, tp="COM18", rp="COM15"):
    lines = read(f"{D}/{sub}/{pfx}_{tp}.log")
    bl = []
    for t, r in lines:
        if r.startswith(">> #BLOCK"):
            bl.append({"mode": r.split()[2], "t0": t, "ev": [], "dbg": [], "stat": []})
        elif bl:
            b = bl[-1]; m = EV.match(r)
            if m: b["ev"].append((t,) + tuple(float(x) for x in m.groups()))
            elif r.startswith("DMAEV,"): b["dbg"].append([float(x) for x in r.split(",")[1:]])
            elif r.startswith("DMASTAT:"): b["stat"].append((t, r))
    for i, b in enumerate(bl):
        b["t1"] = bl[i + 1]["t0"] if i + 1 < len(bl) else lines[-1][0]
    ref = []
    for t, r in read(f"{D}/{sub}/{pfx}_{rp}.log"):
        if EV.match(r): ref.append(t)
    ref = np.array(ref)
    out = []
    for b in bl:
        t0 = b["t0"] + 2.0; t1 = b["t1"] - 0.7
        e = np.array([x for x in b["ev"] if t0 <= x[0] <= t1])
        span = t1 - t0
        dead = (e[-1, 5] - e[0, 5]) / (e[-1, 2] - e[0, 2]) if len(e) > 1 else 0.0
        out.append(dict(mode=b["mode"], span=span, n=len(e), dead=dead, live=span * (1 - dead), adc=e[:, 3],
                        ref=int(((ref >= t0) & (ref <= t1)).sum()), dbg=b["dbg"]))
    return out


def ratio_table(bl):
    agg = {}
    for b in bl:
        a = agg.setdefault(b["mode"], dict(live=0, cnt=np.zeros(len(CUTS)), adc=[]))
        a["live"] += b["live"]; a["cnt"] += [(b["adc"] >= c).sum() for c in CUTS]; a["adc"].append(b["adc"])
    return agg


def dbg_stats(bl):
    dbg = np.array([x for b in bl if b["mode"] == "DMA" for x in b["dbg"] if len(x) >= 9])
    base = dbg[:, 1]; v = dbg[:, 3:9]
    ok = (base > 0) & (v[:, 0] - base > 300) & (v[:, 5] - base > 100)
    y = v[ok] - base[ok][:, None]
    tau = -12.0 / np.log(y[:, 1:] / y[:, :-1]).mean(axis=1)
    return tau, y[:, 0] / y[:, 1], len(dbg), int(ok.sum())


def sync_d():
    res = {}
    for p in ("COM15", "COM18"):
        prev, ds = [], []
        for t, r in read(f"{D}/sync20/sync_{p}.log"):
            if r.startswith("SCOPE_SYNCD:"):
                v = [int(x) for x in r.split(":")[1].split(",") if x.strip()]
                k = 0
                for kk in range(min(len(prev), len(v)), 0, -1):
                    if prev[-kk:] == v[:kk]: k = kk; break
                ds += v[k:]; prev = v
        res[p] = ds
    return res


def soak_stats():
    pts = []
    for t, r in read(f"{D}/soak/soak_COM18.log"):
        if r.startswith("DMASTAT:"):
            f = [float(x) for x in r.split(":")[1].split(",")]
            if len(f) >= 10: pts.append((f[8], f[2], f[3], f[7], f[1]))   # uptime, gaps, gap_ms, min heap, ovf
    return sorted(set(pts))
