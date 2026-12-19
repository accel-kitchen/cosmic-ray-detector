import serial, time, sys
cmds = sys.argv[2:]
s = serial.Serial(sys.argv[1], 115200, timeout=0.1); time.sleep(0.2); s.reset_input_buffer()
for c in cmds:
    s.write((c + "\n").encode()); time.sleep(0.4)
t = time.time(); buf = b""
while time.time() - t < 1.0: buf += s.read(8192)
for l in buf.decode("utf-8", "replace").splitlines():
    if l.strip() and not l[0].isdigit(): print(sys.argv[1], l[:200])
s.close()
