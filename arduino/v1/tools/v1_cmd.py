import serial, time, sys
port, wait = sys.argv[1], float(sys.argv[2])
s = serial.Serial(port, 115200, timeout=0.1); time.sleep(0.2); s.reset_input_buffer()
for c in sys.argv[3:]:
    s.write((c + "\n").encode()); time.sleep(0.3)
t = time.time(); buf = b""
while time.time() - t < wait: buf += s.read(8192)
for l in buf.decode("utf-8", "replace").splitlines():
    if l.strip(): print(port, l[:220])
s.close()
