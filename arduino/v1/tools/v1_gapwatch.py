"""Watch DMASTAT of a V1 board in SAMPLE:DMA for N seconds (poll every 2 s); print every jump of gap_ms > 20."""
import serial, time, sys, re
port, secs = sys.argv[1], int(sys.argv[2])
s = serial.Serial(port, 115200, timeout=0.05); time.sleep(9)   # a fresh open follows a close = a reboot (boot calibration ~1 s + OLED); wait it out
s.reset_input_buffer()
def cmd(c, w=0.5):
    s.write((c + "\n").encode()); t = time.time(); b = b""
    while time.time() - t < w: b += s.read(4096)
    return b.decode("utf-8", "replace").splitlines()
cmd("SET_SAMPLE:DMA"); time.sleep(1)
prev = None; t0 = time.time(); n = 0
while time.time() - t0 < secs:
    L = [l for l in cmd("GET_DMASTAT", 1.5) if l.startswith("DMASTAT:")]
    if L:
        v = [float(x) for x in L[-1].split(":")[1].split(",")]
        n += 1
        if prev and v[3] - prev[3] > 20: print(f"t={time.time()-t0:5.0f}s uptime {v[8]:.0f}: gap_ms {prev[3]:.0f}->{v[3]:.0f} gaps {prev[2]:.0f}->{v[2]:.0f} ovf {v[1]:.0f} starts {v[0]:.0f}", flush=True)
        prev = v
print("polls", n, "final", prev)
cmd("SET_SAMPLE:PEAK"); s.close()
