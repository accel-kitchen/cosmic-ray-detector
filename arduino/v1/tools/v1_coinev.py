import serial, time, sys
sec = float(sys.argv[1]); mode = sys.argv[2]
A = serial.Serial("COM18", 115200, timeout=0.05); time.sleep(9)
def cmd(c, w=0.4):
    A.write((c + "\n").encode()); t = time.time(); b = b""
    while time.time() - t < w: b += A.read(4096)
    return b.decode("utf-8", "replace").splitlines()
A.reset_input_buffer()
for c in (f"SET_SAMPLE:{mode}", "SET_COINC:PAIR", "SET_THRESH:145,125", "SET_BOOT_CAL:OFF", "SET_COIN_DBG:ON", "RESET"): cmd(c)
t = time.time(); buf = b""
while time.time() - t < sec: buf += A.read(8192)
out = buf.decode("utf-8", "replace").splitlines()
open("../data/2026-12-19/improve/coinev_%s.log" % mode, "w", encoding="utf-8").write("\n".join(out))
ev = [l for l in out if l.startswith("COINEV")]
print(len(ev), "COINEV lines")
for l in ev[:40]: print(l)
for c in ("SET_COIN_DBG:OFF", "SET_COINC:SLAVE", "SET_SAMPLE:PEAK"): cmd(c)
A.close()
