import serial, time
for p in ("COM15", "COM18"):
    s = serial.Serial(p, 115200, timeout=0.05); time.sleep(9); s.reset_input_buffer()
    for c in ("SET_SAMPLE:PEAK", "SET_COINC:SLAVE", "SET_BOOT_CAL:ON", "SET_DMA_HEIGHT:RAW", "SET_WINDOW:500", "SET_COIN_SLOT:0", "SET_COIN_DBG:OFF", "SET_SAMPLE_DBG:OFF"):
        s.write((c + "\n").encode()); time.sleep(0.4)
    s.close()
time.sleep(2)
