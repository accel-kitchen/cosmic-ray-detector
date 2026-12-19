"""Tests of the 2026-12-19 (2) V1 changes on one board (port stays open, a close reboots the board).
usage: v1_improve_test.py COMx a   # AUTO_THRESH in DMA mode: counting continues, no big gap
       v1_improve_test.py COMx b   # DMA_HEIGHT RAW vs CORR: DMAEV check of the formula + rates/spectra
"""
import serial, time, sys, re, math, os
port, which = sys.argv[1], sys.argv[2]
OUT = os.path.join(os.path.dirname(__file__), "..", "data", "2026-12-19", "improve"); os.makedirs(OUT, exist_ok=True)
s = serial.Serial(port, 115200, timeout=0.05); time.sleep(9)   # a fresh open follows a close = a reboot (boot calibration ~1 s + OLED); wait it out
s.reset_input_buffer()
log = open(os.path.join(OUT, f"improve_{which}_{port}.log"), "w", encoding="utf-8")
def drain(sec):
    t = time.time(); buf = b""
    while time.time() - t < sec: buf += s.read(8192)
    txt = buf.decode("utf-8", "replace"); log.write(txt); log.flush()
    return [l.strip() for l in txt.splitlines() if l.strip()]
def cmd(c, wait=0.6):
    s.write((c + "\n").encode()); return drain(wait)
def get(prefix, c, wait=0.6):
    r = [l for l in cmd(c, wait) if l.startswith(prefix)]
    return r[-1] if r else None
def dmastat():
    v = get("DMASTAT:", "GET_DMASTAT")
    return [float(x) for x in v.split(":")[1].split(",")] if v else None
cmd("SET_SAMPLE_DBG:OFF"); cmd("SET_SAMPLE:DMA"); drain(2)
if which == "a":
    for k in range(3):
        d0 = dmastat(); th0 = get("THRESH:", "GET_THRESH")
        t0 = time.time(); lines = cmd("AUTO_THRESH", 4.0)
        d1 = dmastat(); th1 = get("THRESH:", "GET_THRESH")
        ev = [l for l in lines if re.match(r"^\d+ \d+ \d+ ", l)]
        cal = [l for l in lines if "Calib" in l]
        print(f"run {k}: thresh {th0} -> {th1}; gaps {d0[2]:.0f}->{d1[2]:.0f}  gap_ms {d0[3]:.0f}->{d1[3]:.0f}; events during 4 s: {len(ev)}")
        print("   ", cal[-1][:150] if cal else "no calib line", "| lines:", [l[:70] for l in lines if l.startswith('THRESH') or 'DMA stream' in l][:3])
        drain(3)
elif which == "b":
    cmd("SET_SAMPLE_DBG:ON")
    # formula check on DMAEV lines in CORR mode
    cmd("SET_DMA_HEIGHT:CORR")
    cm = None
    lines = cmd("AUTO_THRESH", 3.0)
    for l in lines:
        m = re.search(r"mean=([\d.]+)", l)
        if m: cm = float(m.group(1))
    print("calibMean from calib line:", cm, "| sets", get("THRESH:", "GET_THRESH"))
    evs = []; t = time.time()
    while time.time() - t < 420 and len(evs) < 200:
        L = drain(5)
        pend = None
        for l in L:
            if l.startswith("DMAEV,"):
                f = l.split(","); pend = f
            elif pend and re.match(r"^\d+ \d+ \d+ ", l):
                evs.append((pend, int(l.split()[2]))); pend = None
    ok = 0; diffs = []
    for f, adc in evs:
        base = float(f[2]); v = [int(x) for x in f[3:]]   # v[0]=g-1, v[1]=g, v[2]=g+1
        if base < 0 or len(v) < 3: continue
        peak = max(v[1], v[2]); pred = cm + 1.0312 * (peak - base)
        diffs.append(adc - pred)
    import statistics as st
    print(f"CORR formula check: {len(diffs)} events, ADC - predicted: mean {st.mean(diffs):.2f}, sd {st.pstdev(diffs):.2f}, max|d| {max(abs(x) for x in diffs):.2f}")
cmd("SET_SAMPLE_DBG:OFF"); cmd("SET_DMA_HEIGHT:RAW"); cmd("SET_SAMPLE:PEAK")
s.close()
