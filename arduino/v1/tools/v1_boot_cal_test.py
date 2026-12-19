"""Open/close a V1 port N times (each close reboots the board) and print the boot calibration lines.
usage: v1_boot_cal_test.py COMx N"""
import serial, time, sys, re
port, n = sys.argv[1], int(sys.argv[2])
for i in range(n):
    s = serial.Serial(port, 115200, timeout=0.1)
    t = time.time(); buf = b""
    while time.time() - t < 7.0: buf += s.read(8192)
    txt = buf.decode("utf-8", "replace")
    m = re.findall(r"### Calib:.*", txt); r = re.findall(r"### Reset reason: (\d+)", txt)
    th = re.findall(r"### Signal threshold: (\d+)", txt)
    print(i, "reset", r[-1:] , "sig", th[-1:], (m[-1] if m else "no calib line")[:150], flush=True)
    s.close(); time.sleep(1.5)
