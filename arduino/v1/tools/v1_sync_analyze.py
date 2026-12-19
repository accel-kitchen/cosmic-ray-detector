"""Remote-minus-own time differences from the two-board scope sync logs (SCOPE_SYNCD lines, last 24 per board).

usage: python v1_sync_analyze.py <dir>
Each GET_SCOPE_SYNCSTAT prints SCOPE_SYNCD:<d1>,<d2>,... (us, remote trigger time - own trigger time, |d| <= 3 ms,
a ring of the last 24). SYNCSTAT fields: sent, late, busy, recv, dup, old, emit, period_ns, nomatch. New SYNCD entries = the part of
the list after its overlap with the previous list.
"""
import sys, glob, os, re
import numpy as np
for fn in sorted(glob.glob(os.path.join(sys.argv[1], "sync_*.log"))):
    lines = [l.split(" ", 1)[1].rstrip("\n") for l in open(fn, encoding="utf-8") if " " in l]
    prev = []; ds = []; stat = None
    for i, l in enumerate(lines):
        if l.startswith("SCOPE_SYNCSTAT:"):
            stat = [int(x) for x in l.split(":")[1].split(",")]
        if l.startswith("SCOPE_SYNCD:"):
            v = [int(x) for x in l.split(":")[1].split(",") if x.strip()]
            k = 0
            for kk in range(min(len(prev), len(v)), 0, -1):
                if prev[-kk:] == v[:kk]:
                    k = kk; break
            ds += v[k:]
            prev = v
    wf = sum(1 for l in lines if l.startswith("WF,"))
    ds = np.array(ds)
    print(os.path.basename(fn), "last SYNCSTAT", stat, "WF windows", wf, "diffs", len(ds))
    if len(ds):
        core = ds[np.abs(ds) <= 200]
        print("  all:", np.sort(ds)[:60])
        if len(core):
            print("  |d|<=200 us: n %d, median %.1f, mean %.1f, sd %.1f, min %d, max %d" % (len(core), np.median(core), core.mean(), core.std(), core.min(), core.max()))
