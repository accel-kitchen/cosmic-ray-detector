"""Two V1 boards, scope sync AND: log WF windows and the remote-minus-own time differences (GET_SCOPE_SYNCSTAT)."""
import serial, time, sys, threading
out, minutes = sys.argv[1], float(sys.argv[2])
ports = {"COM15": "AND0", "COM18": "AND1"}
S = {p: serial.Serial(p, 115200, timeout=0.05) for p in ports}
time.sleep(10)   # opening the port reboots the board (wait for boot + calibration)
logs = {p: open(f"{out}/sync_{p}.log", "w", encoding="utf-8") for p in ports}
stop = False
def reader(p):
    buf = b""
    while not stop:
        buf += S[p].read(65536)
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            logs[p].write("%.3f %s\n" % (time.time(), l.decode("utf-8", "replace").rstrip("\r")))
th = [threading.Thread(target=reader, args=(p,), daemon=True) for p in ports]
[t.start() for t in th]
def send(p, c):
    logs[p].write("%.3f >> %s\n" % (time.time(), c)); S[p].write((c + "\n").encode()); time.sleep(0.15)
for p, tr in ports.items():
    for c in ("SET_SCOPE_SYNC:ON", "SET_SCOPE_TRIG:" + tr, "SET_SCOPE_RATE:20", "SET_SCOPE:ON"):
        send(p, c)
t0 = time.time(); k = 0
while time.time() - t0 < minutes * 60:
    time.sleep(1); k += 1
    if k % 15 == 0:
        for p in ports: send(p, "GET_SCOPE_SYNCSTAT")
for p in ports: send(p, "GET_SCOPE_SYNCSTAT")
time.sleep(1)
for p in ports:
    for c in ("SET_SCOPE:OFF", "SET_SCOPE_SYNC:OFF", "SET_SCOPE_TRIG:NORMAL", "SET_SCOPE_RATE:3", "GET_SCOPE", "GET_SCOPE_TRIG"):
        send(p, c)
time.sleep(2); stop = True; time.sleep(0.3)
for p in ports: logs[p].close(); S[p].close()
print("done")
