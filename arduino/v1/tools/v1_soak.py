"""Long V1 test session on COM18 (DMA firmware) with COM15 (old firmware) as reference. Ports stay open all the time.

usage: python v1_soak.py <outdir> [soak_blocks]
Phases: A scope idle (no timeout), B hand-over paths in DMA mode, C coincidence (SLAVE then PAIR; cable connected),
D soak: alternating DMA / PEAK / SINGLE blocks of 10 min. Everything is logged with host time; a phase log
(phases.log) records the check results the script can decide by itself.
"""
import serial, time, sys, threading, re
out = sys.argv[1]; NB = int(sys.argv[2]) if len(sys.argv) > 2 else 12
T, R = "COM18", "COM15"
S = {p: serial.Serial(p, 115200, timeout=0.05) for p in (T, R)}
logs = {p: open(f"{out}/soak_{p}.log", "w", encoding="utf-8") for p in S}
plog = open(f"{out}/phases.log", "w", encoding="utf-8")
stop = False
last = {p: [] for p in S}
lock = threading.Lock()
EV = re.compile(r"^(\d+) (\d+) (\d+) ([\d.]+) (\d+) ([\d.]+) (\d)$")
nev = {p: 0 for p in S}; boots = {p: 0 for p in S}


def reader(p):
    buf = b""
    while not stop:
        try:
            buf += S[p].read(65536)
        except Exception as e:
            logs[p].write("%.3f !! port error %r\n" % (time.time(), e)); plog.write("PORT ERROR %s %r\n" % (p, e)); plog.flush(); return
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            s = l.decode("utf-8", "replace").rstrip("\r")
            logs[p].write("%.3f %s\n" % (time.time(), s))
            with lock:
                last[p].append(s); last[p] = last[p][-400:]
                if EV.match(s): nev[p] += 1
                if "Booting v1-S3" in s: boots[p] += 1


for p in S: threading.Thread(target=reader, args=(p,), daemon=True).start()


def send(p, c, w=0.25):
    logs[p].write("%.3f >> %s\n" % (time.time(), c)); S[p].write((c + "\n").encode()); time.sleep(w)


def P(msg):
    plog.write("%s %s\n" % (time.strftime("%H:%M:%S"), msg)); plog.flush()


def grab(p, prefix, wait=1.0):
    send(p, prefix, wait)
    with lock:
        xs = [s for s in last[p] if s.startswith(prefix.split(":")[0].replace("GET_", "") if False else "")]
    return xs


def state(tag):
    for c in ("GET_THRESH", "GET_SAMPLE", "GET_MODE", "GET_COINC", "GET_DMASTAT", "GET_COINCSTAT"):
        send(T, c, 0.15)
    for c in ("GET_THRESH", "GET_MODE", "GET_COINC", "GET_COINCSTAT"):
        send(R, c, 0.15)
    time.sleep(0.5)
    with lock:
        t = [s for s in last[T][-30:] if re.match(r"(THRESH|SAMPLE|MODE|COINC|DMASTAT|COINCSTAT)", s)]
        r = [s for s in last[R][-30:] if re.match(r"(THRESH|MODE|COINC|COINCSTAT)", s)]
    P("[%s] COM18: %s | COM15: %s | boots %d/%d" % (tag, " ".join(t), " ".join(r), boots[T], boots[R]))


def events_in(p, secs):
    n0 = nev[p]; time.sleep(secs); return nev[p] - n0


# ---------- A: scope idle ----------
P("== A: scope idle test (firmware timeout removed): scope ON, no byte for 150 s")
send(T, "SET_SAMPLE:PEAK"); send(T, "SET_SCOPE_TRIG:NORMAL"); send(T, "SET_SCOPE_RATE:3")
state("A start")
send(T, "SET_SCOPE:ON", 1.0)
time.sleep(150)
send(T, "GET_SCOPE", 0.8)
with lock: sc = [s for s in last[T][-20:] if s.startswith("SCOPE:") or "no command" in s]
P("A result after 150 s idle: %s  (PASS if SCOPE:ON and no 'no command' line)" % sc)
send(T, "SET_SCOPE:OFF", 1.0)

# ---------- B: hand-over paths in DMA mode ----------
P("== B: hand-over paths in DMA mode")
send(T, "SET_SAMPLE:DMA", 1.0); send(T, "SET_SAMPLE_DBG:OFF")
for k in range(5):
    send(T, "SET_SCOPE:ON", 3.0); send(T, "SET_SCOPE:OFF", 0.5)
    n = events_in(T, 20)
    send(T, "GET_DMASTAT", 0.4)
    P("B scope cycle %d: events after OFF in 20 s = %d" % (k + 1, n))
send(T, "AUTO_THRESH", 6.0)
n = events_in(T, 20); send(T, "GET_THRESH", 0.3); send(T, "GET_DMASTAT", 0.4)
P("B AUTO_THRESH in DMA mode: events in the following 20 s = %d" % n); state("B after AUTO_THRESH")
for m in ("PEAK", "DMA", "SINGLE", "DMA", "PEAK", "DMA"):
    send(T, "SET_SAMPLE:" + m, 1.0)
    n = events_in(T, 25); P("B switch to %s: events in 25 s = %d" % (m, n))
send(T, "RESET", 1.0); n = events_in(T, 20); P("B RESET in DMA mode: events in 20 s = %d" % n)
with lock: errs = [s for s in last[T] if "ERROR" in s or "WARN" in s]
P("B ERROR/WARN lines so far on COM18: %s" % errs[-6:])
state("B end")

# ---------- C: coincidence with the cable (PEAK mode both) ----------
P("== C: coincidence, COM15 MASTER, COM18 SLAVE, both PEAK, 10 min (cable connected per user; stacking unknown)")
send(T, "SET_SAMPLE:PEAK", 0.5); send(T, "SET_MODE:1"); send(T, "SET_COINC:SLAVE"); send(R, "SET_MODE:0"); send(R, "SET_COINC:SLAVE")
send(T, "RESET"); send(R, "RESET", 1.0); state("C1 start")
time.sleep(600); state("C1 end")
P("== C2: both PAIR, 10 min")
send(T, "SET_MODE:0"); send(T, "SET_COINC:PAIR"); send(R, "SET_COINC:PAIR")
send(T, "RESET"); send(R, "RESET", 1.0); state("C2 start")
time.sleep(600); state("C2 end")
send(T, "SET_COINC:SLAVE"); send(R, "SET_COINC:SLAVE"); send(T, "SET_MODE:0"); send(R, "SET_MODE:0")
send(T, "RESET"); send(R, "RESET", 1.0); state("C restored")

# ---------- D: soak, alternating modes ----------
P("== D: soak %d blocks x 10 min, DMA / PEAK / SINGLE" % NB)
modes = ["DMA", "PEAK", "SINGLE"]
for i in range(NB):
    m = modes[i % 3]
    send(T, "#BLOCK %s %d" % (m, i), 0.1)
    send(T, "SET_SAMPLE:" + m, 0.5); send(T, "SET_SAMPLE_DBG:" + ("ON" if m == "DMA" else "OFF"))
    send(T, "RESET", 1.0); state("D%d %s start" % (i, m))
    time.sleep(600 - 5)
    state("D%d %s end" % (i, m))
send(T, "SET_SAMPLE:PEAK"); send(T, "SET_SAMPLE_DBG:OFF"); send(T, "SET_SCOPE:OFF"); send(T, "GET_SAMPLE", 0.5)
state("final")
P("DONE")
time.sleep(1); stop = True; time.sleep(0.3)
for p in S: logs[p].close(); S[p].close()
