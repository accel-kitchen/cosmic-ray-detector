"""PEAK vs DMA blocks on the test board, with the reference board's rate over the same wall-clock intervals.

usage: python v1_eval_analyze.py <dir> <test port> <ref port>
Block wall-clock span = from the SET_SAMPLE reply of this block to the next '#BLOCK' echo (host time).
Rates are corrected for the board's own dead time (deadtime_ms column of the last event) and carry Poisson errors.
"""
import sys, re, numpy as np
d, tp, rp = sys.argv[1], sys.argv[2], sys.argv[3]; PFX = sys.argv[4] if len(sys.argv) > 4 else "eval"
ev = re.compile(r"^(\d+) (\d+) (\d+) ([\d.]+) (\d+) ([\d.]+) (\d)$")
lines = [(float(l.split(" ", 1)[0]), l.split(" ", 1)[1].rstrip("\n")) for l in open(f"{d}/{PFX}_{tp}.log", encoding="utf-8") if " " in l]
blocks = []
for t, r in lines:
    if r.startswith(">> #BLOCK"):
        blocks.append({"mode": r.split()[2], "t0": t, "ev": [], "dbg": [], "stat": []})
    elif blocks:
        b = blocks[-1]
        m = ev.match(r)
        if m: b["ev"].append((t,) + tuple(float(x) for x in m.groups()))
        elif r.startswith("DMAEV,"): b["dbg"].append([float(x) for x in r.split(",")[1:]])
        elif r.startswith("DMASTAT:"): b["stat"].append(r)
for i, b in enumerate(blocks):
    b["t1"] = blocks[i + 1]["t0"] if i + 1 < len(blocks) else lines[-1][0]
ref = []
for l in open(f"{d}/{PFX}_{rp}.log", encoding="utf-8"):
    t, _, r = l.rstrip("\n").partition(" ")
    m = ev.match(r)
    if m: ref.append((float(t), float(m.group(3))))
ref = np.array(ref)
CUTS = (140, 200, 300, 500, 1000)
print("block mode  secs  n   dead%   rate/s(live)  | n>=" + " n>=".join(map(str, CUTS)) + " | ref n/s same span")
agg = {}
for i, b in enumerate(blocks):
    # the first 2 s after the mode switch are skipped (RESET / settle)
    t0 = b["t0"] + 2.0; t1 = b["t1"] - 0.7
    e = np.array([x for x in b["ev"] if t0 <= x[0] <= t1])
    span = t1 - t0
    if len(e) < 2: continue
    dead = (e[-1, 5] - e[0, 5]) / 1000.0 / (e[-1, 2] - e[0, 2]) * 1000.0 if e[-1, 2] > e[0, 2] else 0
    live = span * (1 - dead)
    adc = e[:, 3]
    cnt = [(adc >= c).sum() for c in CUTS]
    rr = ref[(ref[:, 0] >= t0) & (ref[:, 0] <= t1)]
    print(i, b["mode"], "%.0f" % span, len(e), "%.3f" % (dead * 100), "%.3f" % (len(e) / live),
          "|", " ".join(str(c) for c in cnt), "| %.3f" % (len(rr) / span))
    a = agg.setdefault(b["mode"], {"live": 0, "cnt": np.zeros(len(CUTS)), "adc": [], "ref": 0, "span": 0})
    a["live"] += live; a["cnt"] += cnt; a["adc"].append(adc); a["ref"] += len(rr); a["span"] += span
print()
for m, a in agg.items():
    print(m, "live %.0f s; rate above cut [per s +- poisson]:" % a["live"],
          ", ".join("%d: %.4f+-%.4f" % (c, n / a["live"], np.sqrt(max(n, 1)) / a["live"]) for c, n in zip(CUTS, a["cnt"])),
          "| ref %.4f/s" % (a["ref"] / a["span"]))
if "SINGLE" in agg:
    a = agg["SINGLE"]; print("SINGLE: rate/s(live) per cut", ", ".join("%d: %.4f" % (c, n / a["live"]) for c, n in zip(CUTS, a["cnt"])))
if "PEAK" in agg and "DMA" in agg:
    print("\nDMA / PEAK ratio of rates above cut (error from Poisson only):")
    for k, c in enumerate(CUTS):
        p, q = agg["PEAK"], agg["DMA"]
        rp_, rq = p["cnt"][k] / p["live"], q["cnt"][k] / q["live"]
        err = rq / rp_ * np.sqrt(1 / max(p["cnt"][k], 1) + 1 / max(q["cnt"][k], 1))
        print("  >= %4d: %.3f +- %.3f   (n %d / %d)" % (c, rq / rp_, err, p["cnt"][k], q["cnt"][k]))
    # normalise to the reference board over the same intervals
    print("with reference-board normalisation (ref rate over the same blocks):")
    pn = agg["PEAK"]["cnt"] / agg["PEAK"]["live"] / (agg["PEAK"]["ref"] / agg["PEAK"]["span"])
    qn = agg["DMA"]["cnt"] / agg["DMA"]["live"] / (agg["DMA"]["ref"] / agg["DMA"]["span"])
    print("  ", ", ".join("%d: %.3f" % (c, q / p) for c, p, q in zip(CUTS, pn, qn)))
    # median ADC of events above a common cut
    for c in (200, 300, 500):
        pm = np.concatenate(agg["PEAK"]["adc"]); qm = np.concatenate(agg["DMA"]["adc"])
        print("  median ADC (events >= %d): PEAK %.1f  DMA %.1f" % (c, np.median(pm[pm >= c]), np.median(qm[qm >= c])))
# DMAEV: decay and first-sample check. fields: count, base, v[g-1], v[g], v[g+1] .. v[g+5]
dbg = np.array([x for b in blocks if b["mode"] == "DMA" for x in b["dbg"] if len(x) >= 9])
if len(dbg):
    base = dbg[:, 1]; vm1 = dbg[:, 2]; v = dbg[:, 3:9]
    ok = (base > 0) & (v[:, 0] - base > 300) & (v[:, 5] - base > 100)
    y = v[ok] - base[ok][:, None]
    tau = -12.0 / np.log(y[:, 1:] / y[:, :-1]).mean(axis=1)
    ratio01 = y[:, 0] / y[:, 1]
    print("\nDMAEV events %d (usable %d): decay tau median %.0f us (16-84%%: %.0f-%.0f)" % (len(dbg), ok.sum(), np.median(tau), *np.percentile(tau, [16, 84])))
    print("  (v[g]-base)/(v[g+1]-base): median %.3f, 5th pct %.3f; e^(12/tau_med) = %.3f" % (np.median(ratio01), np.percentile(ratio01, 5), np.exp(12 / np.median(tau))))
    print("  fraction with ratio01 < 1.0 (first sample on rising edge): %.3f" % (ratio01 < 1.0).mean())
    pred = y[:, 1] * np.exp(12 / np.median(tau))
    print("  v[g]/predicted-from-decay: median %.3f" % np.median(y[:, 0] / pred))
    # v[g] relative to the 'peak at onset' A = v[g]*exp(t0/tau), t0 uniform 0..12 => expected mean of v[g]/A = tau/12*(1-exp(-12/tau))
    t_ = np.median(tau); print("  model mean v[g]/A for uniform onset phase: %.3f" % (t_ / 12 * (1 - np.exp(-12 / t_))))
