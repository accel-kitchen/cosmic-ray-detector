"""V1 PEAK vs DMA counting on one board (the other board logs as the reference rate).

usage: python v1_dma_eval.py <outdir> <test port> <ref port> <block minutes> <pairs>
Blocks alternate SET_SAMPLE:PEAK / SET_SAMPLE:DMA on the test port (DMA with SET_SAMPLE_DBG:ON); RESET at each
block start; GET_DMASTAT / GET_COINCSTAT at each block end. Restores SET_SAMPLE:PEAK and SET_SAMPLE_DBG:OFF.
"""
import serial, time, sys, threading
out, tp, rp, bmin, pairs = sys.argv[1], sys.argv[2], sys.argv[3], float(sys.argv[4]), int(sys.argv[5])
S = {p: serial.Serial(p, 115200, timeout=0.05) for p in (tp, rp)}
logs = {p: open(f"{out}/eval_{p}.log", "w", encoding="utf-8") for p in S}
stop = False


def reader(p):
    buf = b""
    while not stop:
        buf += S[p].read(65536)
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            logs[p].write("%.3f %s\n" % (time.time(), l.decode("utf-8", "replace").rstrip("\r")))


for p in S:
    threading.Thread(target=reader, args=(p,), daemon=True).start()


def send(p, c):
    logs[p].write("%.3f >> %s\n" % (time.time(), c)); S[p].write((c + "\n").encode()); time.sleep(0.2)


send(rp, "RESET")
for i in range(pairs):
    for mode in ("PEAK", "DMA"):
        send(tp, "#BLOCK %s %d" % (mode, i))
        send(tp, "SET_SAMPLE:" + mode)
        send(tp, "SET_SAMPLE_DBG:" + ("ON" if mode == "DMA" else "OFF"))
        time.sleep(1.0)
        send(tp, "RESET")
        send(tp, "GET_DMASTAT")
        time.sleep(bmin * 60)
        send(tp, "GET_DMASTAT"); send(tp, "GET_COINCSTAT")
        send(rp, "GET_COINCSTAT")
send(tp, "SET_SAMPLE:PEAK"); send(tp, "SET_SAMPLE_DBG:OFF"); send(tp, "GET_SAMPLE")
time.sleep(1.5); stop = True; time.sleep(0.3)
for p in S:
    logs[p].close(); S[p].close()
print("done")
