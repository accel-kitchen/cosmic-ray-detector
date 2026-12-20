"""Diagnosis: COM18 SAMPLE:DMA + COINC:PAIR alone (COM15 silent: COINC:OFF) -> every acceptance is false. Prints COINCSTAT/COINDBG."""
import serial, time, sys, re, os
SLOTA = os.environ.get("SLOTA")   # 1 or 2: COM18 uses that slot (partner silent -> every accept is false)
sec = float(sys.argv[1]); a_mode = sys.argv[2] if len(sys.argv) > 2 else "DMA"
A = serial.Serial("COM18", 115200, timeout=0.05); B = serial.Serial("COM15", 115200, timeout=0.05); time.sleep(9)
def cmd(s, c, w=0.5):
    s.write((c + "\n").encode()); t = time.time(); b = b""
    while time.time() - t < w: b += s.read(4096)
    return b.decode("utf-8", "replace").splitlines()
A.reset_input_buffer(); B.reset_input_buffer()
cmd(B, "SET_SAMPLE:PEAK"); cmd(B, "SET_COINC:OFF")
cmd(A, f"SET_SAMPLE:{a_mode}"); cmd(A, "SET_COINC:PAIR"); cmd(A, "SET_THRESH:145,125"); cmd(A, "SET_BOOT_CAL:OFF")
if SLOTA: cmd(A, f"SET_COIN_SLOT:{SLOTA}")
cmd(A, "RESET")
time.sleep(sec)
for c in ("GET_COINCSTAT", "GET_COINCDBG"):
    print([l for l in cmd(A, c, 1.0) if l.startswith(("COINCSTAT", "COINDBG"))])
cmd(A, "SET_COINC:SLAVE"); cmd(A, "SET_SAMPLE:PEAK"); cmd(A, "SET_BOOT_CAL:ON")
if SLOTA: cmd(A, "SET_COIN_SLOT:0"); cmd(B, "SET_COINC:SLAVE")
A.close(); B.close()
