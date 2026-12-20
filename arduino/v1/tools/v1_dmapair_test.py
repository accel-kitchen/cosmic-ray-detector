"""Two V1 boards (both flashed with the 2026-12-19 (2) build), coincidence cable connected.
Runs one phase: SAMPLE:<mode> + COINC:PAIR on both, same fixed thresholds, RESET both together, N minutes,
COINCSTAT / DMASTAT every 60 s. Writes data/2026-12-19/improve/pair_<mode>_<COM>.log and prints a summary
(per board: singles, accepted, sent/late/overlap; matched events between boards).
usage: v1_dmapair_test.py DMA|PEAK MINUTES [sig rst]   (ports COM15 and COM18)"""
import serial, time, sys, re, os, statistics as st, threading
mode, minutes = sys.argv[1], float(sys.argv[2])
sig, rst = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (145, 125)
PORTS = ["COM15", "COM18"]
OUT = os.path.join(os.path.dirname(__file__), "..", "data", "2026-12-19", "improve"); os.makedirs(OUT, exist_ok=True)
sp = {p: serial.Serial(p, 115200, timeout=0.02) for p in PORTS}
time.sleep(9)
logs = {p: open(os.path.join(OUT, f"pair_{mode}{os.environ.get('PAIR_TAG', '')}_{p}.log"), "w", encoding="utf-8") for p in PORTS}
buf = {p: b"" for p in PORTS}
def pump(p, sec):
    t = time.time()
    while time.time() - t < sec:
        b = sp[p].read(4096)
        if b: buf[p] += b
def flush_lines(p):
    parts = buf[p].split(b"\n"); buf[p] = parts[-1]
    out = [x.decode("utf-8", "replace").strip() for x in parts[:-1]]
    for l in out: logs[p].write(f"{time.time():.3f} {l}\n")
    logs[p].flush(); return out
def send(p, c): sp[p].write((c + "\n").encode())
for p in PORTS:
    sp[p].reset_input_buffer()
    for c in ("SET_SAMPLE_DBG:OFF", f"SET_SAMPLE:{mode}", "SET_COINC:PAIR", "SET_BOOT_CAL:OFF", f"SET_THRESH:{sig},{rst}") + ((f"SET_WINDOW:{os.environ['WIN']}",) if os.environ.get("WIN") else ()) + (("SET_COIN_DBG:ON",) if os.environ.get("DBG") else ()) + ((f"SET_COIN_SLOT:{os.environ['SLOT'].split(',')[PORTS.index(p)]}",) if os.environ.get("SLOT") else ()):
        send(p, c); pump(p, 0.4)
    flush_lines(p)
for p in PORTS: send(p, "GET_THRESH"); send(p, "GET_SAMPLE"); send(p, "GET_COINC")
time.sleep(0.6)
for p in PORTS: pump(p, 0.3); print(p, [l for l in flush_lines(p) if re.match(r"(THRESH|SAMPLE|COINC)", l)])
for p in PORTS: send(p, "RESET")
t0 = time.time(); nextq = t0 + 60
events = {p: [] for p in PORTS}
while time.time() - t0 < minutes * 60:
    for p in PORTS:
        pump(p, 0.05)
        for l in flush_lines(p):
            m = re.match(r"^(\d+) (\d+) (\d+) [\d.]+ \d+ [\d.]+ \d+$", l)
            if m: events[p].append((int(m.group(2)), int(m.group(3))))
    if time.time() >= nextq:
        nextq += 60
        for p in PORTS: send(p, "GET_COINCSTAT"); send(p, "GET_DMASTAT")
final = {}
for p in PORTS: send(p, "GET_COINCSTAT"); send(p, "GET_DMASTAT")
for k in range(10):
    for p in PORTS:
        pump(p, 0.1)
        for l in flush_lines(p):
            m = re.match(r"^(\d+) (\d+) (\d+) [\d.]+ \d+ [\d.]+ \d+$", l)
            if m: events[p].append((int(m.group(2)), int(m.group(3))))
            if l.startswith(("COINCSTAT:", "DMASTAT:")): final[(p, l.split(":")[0])] = l
for p in PORTS: print(p, final.get((p, "COINCSTAT")), final.get((p, "DMASTAT")), "events", len(events[p]))
# match accepted events between boards: t(ms since RESET) should agree within a few ms
a, b = [e[0] for e in events["COM15"]], [e[0] for e in events["COM18"]]
best = None
for off in range(-300, 301):
    n = sum(1 for x in a if any(abs((x + off) - y) <= 2 for y in b))
    if best is None or n > best[0]: best = (n, off)
print("best offset COM18-COM15 [ms]:", best[1], "matches within 2 ms:", best[0], "of", len(a), "/", len(b))
d = []
for x in a:
    c = [y - x - best[1] for y in b if abs(y - x - best[1]) <= 5]
    if c: d.append(c[0])
if d: print("residual ms: mean %.2f sd %.2f n %d" % (st.mean(d), st.pstdev(d), len(d)))
for p in PORTS:   # these are saved settings: put them back
    for c in ("SET_SAMPLE:PEAK", "SET_COINC:SLAVE", "SET_BOOT_CAL:ON") + (("SET_WINDOW:500",) if os.environ.get("WIN") else ()) + (("SET_COIN_DBG:OFF",) if os.environ.get("DBG") else ()) + (("SET_COIN_SLOT:0",) if os.environ.get("SLOT") else ()): send(p, c); pump(p, 0.4)
for p in PORTS: sp[p].close()
