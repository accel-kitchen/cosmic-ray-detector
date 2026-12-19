# V1 (ESP32-S3) — `SET_SAMPLE:DMA` and the 2026-12-19 bench tests

Sketch: `COSMICRAY_DETECTOR_ESP32-S3-Nano/COSMICRAY_DETECTOR_ESP32-S3-Nano.ino` (uncommitted).
Original before this work: kept in the 4ch session's scratchpad (`v1_before_dma.ino`); `git diff` shows it.
Flash image of COM18 before the DMA build: `data/2026-12-19/backup/COM18_flash_before_dma.bin` (4 MB, read with
`esptool --no-stub`; 0xE9 at 0x10000, partition table magic at 0x8000). Restore: `esptool write_flash 0 <file>` (**untried**).

## What was added

* `SET_SAMPLE:DMA` (third mode, saved like PEAK / SINGLE; **default stays PEAK**). A is read by the scope's DMA
  engine at 12 us; trigger = first sample > SIGNAL threshold while armed, re-arm at <= RESET threshold (5 ms timeout,
  `resetTimeouts`). Height = max of the trigger sample and the next one, raw ADC (no baseline subtraction), so the event
  line is unchanged (`count time_ms ADC Vadc_mV deadtime_ms temp mode`).
* Dead time: trigger -> re-arm, plus measured gaps in the sample stream (DMA pause for the temperature read every 10 s
  ~2 ms, AUTO_THRESH ~1 s, overflow). The OLED redraw is **not** dead time in this mode (DMA keeps collecting).
* Coincidence in DMA mode: **only `COINC:PAIR` on both boards** (see "Improvements, round 2" below). With `COINC:SLAVE` every trigger is counted and a NOTE is printed.
* `SET_SAMPLE_DBG:ON` prints `DMAEV,<count>,<base>,<v[g-1]>,<v[g]>..<v[g+5]>` after each event (not saved).
  `GET_DMASTAT` -> `DMASTAT:<starts>,<overflows>,<gaps>,<gap_ms>,<reset_timeouts>,<period_us>,<free_heap>,<min_free_heap>,<uptime_s>,<reset_reason>`.
  The boot banner also prints `### Reset reason: n` (1 power-on, 3 sw, 4 panic, 5-7 watchdog, 9 brownout, 11 USB).
* Scope <-> DMA counting hand-over (scope ON stops DMA counting first; OFF resumes it); the temperature read and
  AUTO_THRESH pause DMA counting and the pause is counted as dead time.
* **Scope idle timeout removed** (all V1/v2 sketches, `SCOPE_IDLE_TIMEOUT_MS = 0`; 60000 restores the old 60 s). The console's
  10-minute return to Analysis is off too (`SCOPE_IDLE_RETURN_MS = 0` in `v2/console/assets/js/core.js`; an exception to the
  "no core.js changes" rule, done on the user's request). The scope now stays on (counting paused) until `SET_SCOPE:OFF` or a reset.

## Bench results (COM18 test board with DMA build, COM15 old firmware as reference; 2026-12-19)

Data: `data/2026-12-19/{eval,soak,sync20}`; scripts in `tools/` (`v1_dma_eval.py`, `v1_soak.py`, `v1_sync_test.py`,
analysers `v1_eval_analyze.py` / `v1_soak_analyze.py` / `v1_sync_analyze.py`, helpers `v1_cmd.py` / `v1_query.py`; hard-coded COM15 / COM18).

* **Pulse shape** (DMAEV, 3394 events): decay tau median 193 us (16-84 %: 187-202), as PULSE_REPORT (199 us). The first
  sample above threshold lies on the decay, not on the rising edge: `(v[g]-base)/(v[g+1]-base)` median 1.064 =
  e^(12/193); only 1.2 % of events have a ratio < 1. So the DMA height is the peak times 0.93-1.00 (mean 0.970 for a
  uniform onset phase: the 97 % of the model).
* **Rate / dead time** (10 min blocks, same thresholds in a run): PEAK dead time 1.42 % (OLED redraws), DMA 0.075 %.
  Rates above a common offline cut, live-time corrected, DMA / PEAK: 1.01 +- 0.03 (>= 140) ... 1.08 +- 0.04 (>= 500)
  in the 2.5 h soak (thresholds 160/140); 1.08-1.16 in the first 30 min run (144/124). Statistics do not resolve a few %.
  SINGLE reads clearly lower at large pulses (rate above ADC 1000: 0.24 /s vs PEAK 0.37 /s).
* **The 92 % vs 97 % claim** (PULSE_REPORT, model) is neither confirmed nor refuted: the observed DMA/PEAK ratios are
  compatible with a ~3-5 % height difference but with large error bars; it stays a 見積もり.
* **Stability**: 2.5 h soak, 12 x 10 min alternating DMA / PEAK / SINGLE, 0 reboots, 0 DMA overflows, 0 reset timeouts,
  273 sample-stream gaps (1598 ms in total, 1038 ms of it one AUTO_THRESH), heap flat (min free 196420 B). Event time
  column vs PC clock: slope 1.0000 in both modes. Events within the first 10 samples after a DMA restart: 0 of 1332 (only that window was checked).
  **One unexplained event:** the first 75 s watch in DMA mode (before the heap/uptime fields existed) ended with a USB error
  at ~70 s and the board had rebooted when the port was opened next; not reproduced in 150 s + 30 min + 2.5 h, and its cause
  (crash vs USB glitch) is unknown.
* **Hand-over** (DMA mode): 5 scope ON/OFF cycles, AUTO_THRESH, PEAK <-> DMA <-> SINGLE switches and RESET all
  resumed counting within the next 20-25 s (24-44 events each), no ADC errors.
* **Scope idle**: scope ON with no byte from the host for 150 s -> still `SCOPE:ON` (old firmware: off at 60 s).
* **Two boards, coincidence cable connected** (stacking not confirmed; **COM15 ran at threshold 321/301 in this phase**, its boot
  calibration had caught a pulse - normally 139/119 - so its singles were about half): SLAVE gate 10 min: 839 singles, 3 accepted
  (accidentals expected ~0.3); PAIR 10 min: 850 / 2 (COM18) and 401 / 2 (COM15) - both ends agree. So the link works; the
  true-coincidence rate is ~0.2-0.3 per minute at those thresholds, which looks low for a stack (to be asked).
* **Scope sync AND** (20 min): 8 coincident entries per board with |d| <= 26 us (median 2-5 us, sd ~9 us); 17 others
  are accidental pairs a few ms apart. Both boards show a small positive median, i.e. probably a common handshake bias
  rather than an offset between the boards; n = 8, so "within about one sample (12 us)", nothing finer.

## Traps found

* **Closing the serial port reboots the board** (DTR/RTS drop -> reset reason 11; measured: COM18 uptime 536 s in the open
  session, 8 s on the next open after an 8 s close; opening alone did not reboot it). Every boot recalibrates the
  thresholds from the noise at that moment (an existing firmware weakness, not changed: COM15 139/119, 321/301, 139/119;
  COM18 140, 144, 142, 200 across boots). Compare blocks only within one open session; log `GET_THRESH`. Settings that are
  not saved (e.g. `SET_MODE`) are lost at each close. The thresholds the boards have *now* are whatever the last close's
  boot gave; only saved settings (SAMPLE, COINC) persist.
* The console silently ignores `SAMPLE:DMA` (`core.js` accepts only PEAK / SINGLE); use the serial command.
* COM18 runs this DMA build (flashed from the final source, 2026-12-19 evening); COM15 still runs its old firmware.
* Build / flash: `arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=default`;
  `esptool read_flash` with the stub failed on this board ("Packet content transfer stopped"), `--no-stub` works (5 min for 4 MB).


## Improvements, round 2 (2026-12-19 night / 12-20; same sketch, both boards flashed with it, web image rebuilt)

Backups: `data/2026-12-19/backup/COM15_flash_before_dma.bin` (COM15's original firmware; 4 MB, `--no-stub`; restore untried) and the
sketch before this round in the 4ch session's scratchpad (`v1_before_improve.ino`; `git diff` shows it). Tests: `tools/v1_boot_cal_test.py`,
`v1_improve_test.py` (a/b), `v1_gapwatch.py`, `v1_dmapair_test.py`, `v1_dmapair_diag.py`, `v1_coinev.py`; data `data/2026-12-19/improve/`.

* **Boot calibration is robust** (`calibApply`): samples above median + max(8 sigma_MAD, 30) are dropped before the max is taken
  (the line prints `pulses dropped=` and `cut=`). 12 reboots of COM18: 142-160 (one run dropped a pulse), where the old code gave
  321/301 once on COM15. `SET_BOOT_CAL:OFF` (saved) keeps the saved thresholds at boot (reproducible comparisons: set the thresholds, switch it OFF).
  The remaining spread (142-160) is real noise-tail variation of the baseline maximum, not pulses.
* **`GET_BOOTLOG`** = `BOOTLOG:<boots>,<power-on>,<external>,<sw>,<panic>,<int-wdt>,<task-wdt>,<other-wdt>,<brownout>,<usb>,<other>,<last>` (NVS,
  one count per boot by `esp_reset_reason()`), `CLEAR_BOOTLOG`; the boot banner prints the number of unexpected resets (panic / wdt / brownout).
  A close of the port counts as `usb` (normal). At the end of this round: COM18 33 boots, COM15 9 boots (counted since this build), all `usb`, 0 unexpected.
* **`SET_DMA_HEIGHT:CORR`** (saved, default `RAW`): height = calibMean + 1.0312 x (max(v[g], v[g+1]) - mean(v[g-10..g-3])), clamped to 0..4095.
  1.0312 = 1 / 0.9697 = the model mean of the first sample for a uniformly distributed onset phase at 12 us / tau 193 us
  (**estimate**, not checked against true heights; there is no injected reference). The formula itself checks: 246 of 248 events within +-1 count of the prediction
  (the other two: events before the switch, and a saturated one). The ADC scale stays that of RAW (baseline added back = last calibration mean, saved in NVS).
* **AUTO_THRESH in DMA mode does not stop counting**: it takes every 833rd sample of the stream (10 ms apart, as before) for ~1 s, then applies the
  same robust calibration. Checked: thresholds updated, 4-7 events during the 4 s, no gap. (One unexplained 5.6 s gap in the very first test session
  (DMASTAT `gap_ms` 4 -> 5646 between two polls); not seen again in 3 more AUTO_THRESH runs and an 8 min watch (`v1_gapwatch.py`: 50 gaps, 106 ms in total).
  If a gap like that ever shows in a long run it is in `GET_DMASTAT` `gap_ms`, and it is counted as dead time.)
* **Coincidence in DMA mode (`SAMPLE:DMA` + `COINC:PAIR` on both boards)**: each board sends its 160 us pulse **60 ms after its own trigger time Tg**
  (esp_timer, final busy-wait, same machinery as the scope sync; Tg from the DMA sample number, 12 us steps) and accepts when the other board's edge
  lies within +-W of `own Tg + 60 ms`. The delay is fixed, so a detection that comes late (OLED redraw ~30 ms) does not matter; a trigger detected
  after the 60 ms is *late* (no pulse is sent; `COINCSTAT` field 6, ~0.7 % of triggers at 1.3-1.6 /s). `COINCSTAT:<singles>,<accepted>,<window>,<reset_timeouts>,<sent>,<late>,<overlap>`.
  Both boards must be in DMA (a PEAK board's pulse comes at its trigger, not 60 ms later). `SET_COIN_DBG:ON` prints one `COINEV,<accepted>,<via>,<edge offsets>` per decision (+ `COINLVL` for level accepts).
  **Bug found and fixed on the way**: the level-check safety net (line HIGH between Tg+60 ms and +W) started at the instant the timer task raised our *own* pulse, so a read could see
  our own pulse (race between the loop on one core and the timer task on the other): 23-29 % false acceptances (`COINCSTAT` 570/1868, 632/2179 in 25 min, only 10 matched on both boards).
  Fixed by starting the level check after our own pulse (+180 us) and re-checking `coinSelfDriving` after the read; then 0 false accepts on one board alone (90 s) and:
  **30 min, both boards DMA + PAIR, fixed thresholds 145/125: COM15 2320 singles / 13 accepted, COM18 2816 / 10; 9 events agree on both boards within 2 ms** (residual mean 0.7 ms, sd 0.7 ms,
  that is the 1 ms resolution of the event time column and the RESET offset, not the matching precision). Expected accidental pairs for W = 500 us at these rates: 2 W r1 r2 T = ~3.6 (**estimate**), so about 5 of the 9 are
  beyond chance; the 4 + 1 one-sided acceptances are not explained (candidates: |dt| at the window edge with 12 us quantisation, an overlap of the pulses, late/dropped pulses: 18 / 19 late, 3 / 4 overlap). The detectors are not stacked.
* **Web flasher image** `v2/console/firmware/cosmicray-v1-esp32s3.bin` rebuilt from this sketch (bootloader + partitions + boot_app0 + app, flash header e9 03 02 2f as before, 766880 bytes) and `manifest-v1.json` version 2026-12-20.
  The v2 / v21 images are not rebuilt (the v2 scope-sync patch and the timeout change were compiled but never run on a v2 board). `desktop/dist` is a stale build.
* v2 console: `SAMPLE:DMA` is accepted and offered as a third choice ("12 us continuous (DMA)"); `muon_fob.ino` / `muon_nano.ino` (sibling repos `cosmic-ray-detector-keyholder`, `-nano`): scope idle timeout constant set to 0, both compile.

**Not done / needs hardware**: heights against a known pulse (injected or a generator) to confirm 97 % vs 92 % and the 1.0312 factor; stacked coincidence (true muons); the unexplained first-run reboot is still only
bounded by the boot log (nothing unexpected since); v2 / 4ch boards: scope timeout and scope-sync patches not run.

**Test-script trap (fixed)**: `v1_dmapair_test.py` left both boards in `COINC:PAIR` and `BOOT_CAL:OFF` (saved settings!); the next 16 min PEAK/DMA regression
(`data/2026-12-19/regress`) therefore ran with PAIR against a partner in another mode, so its accepted counts are meaningless; only its singles are usable
(4 min blocks: PEAK 351 / 319, DMA 348 / 388 singles, DMA gaps 25 per 4 min = 55 ms in total, 0 overflows, DMA `late` 1-3 of ~350). The script now restores `COINC:SLAVE`,
`BOOT_CAL:ON`, `SAMPLE:PEAK`; `tools/v1_restore.py` did that for both boards (checked: COINC:SLAVE, SAMPLE:PEAK, BOOT_CAL:ON, DMA_HEIGHT:RAW).
