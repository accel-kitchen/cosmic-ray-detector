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

## Stacked-pair coincidence test (2026-12-20 night; both V1 boards stacked, coincidence cable connected)

Setup: COM15 + COM18 stacked, `COINC:PAIR` on both, fixed thresholds 145 / 125, `BOOT_CAL:OFF`, W = 500 us, runs started with RESET on both, `COINCSTAT` / `DMASTAT` every 60 s
(`tools/stacked_chain.sh`, one run after the other; logs `data/2026-12-19/improve/pair_<mode>_stacked*_COM*.log`, scope-sync data `data/2026-12-19/stacked/sync/`).
Analysis: `tools/v1_stacked_analyze.py` (fixed offset, +-2 ms) and `tools/v1_stacked_drift.py` (offset + linear clock drift; **use this one** - the two boards' ms clocks drift 0.9-1.1 ppm against
each other, 6.5 ms in 2 h, so a fixed +-2 ms offset lost matches in the 120 min run). Event matching uses the event line's ms-since-RESET column; residual sd after the fit 0.4 ms.

| run | singles COM15 / COM18 | accepted | matched on both boards (drift fit) | per hour | accidental (estimate, 2 W r1 r2) |
|---|---|---|---|---|---|
| DMA 30 min | 2417 / 2890 | 89 / 92 | 66 | 132 | ~7.8 /h |
| PEAK 30 min | 2166 / 2756 | 137 / 132 | 128 | 256 | ~6.6 /h |
| DMA 120 min | 9286 / 11526 | 260 / 267 | 207 (155 with the fixed offset) | 103 | ~7.4 /h |
| PEAK 60 min | 4415 / 5414 | 246 / 242 | 230 | 230 | ~6.6 /h |
| DMA 20 min, W = 1500 us | 1593 / 1908 | 58 / 50 | 42 | 126 | ~23 /h (W x3) |

* Stacked, real coincidences are there: 230-256 /h in PEAK, far above the accidental level; unstacked it was ~20 /h (13 / 10 accepted in 30 min). Singles ~1.2-1.6 /s per board in all runs.
* **DMA + PAIR finds only about 45 % of the coincidences PEAK finds** (103-132 /h vs 230-256 /h, both measured twice with the same ratio) and a larger share of its accepts is one-sided
  (accepted but not matched on the other board: 20-26 % vs 6-7 % in PEAK; chance would explain ~3 %). **Cause found later the same morning (next section).** Checked and ruled out first: the window (W = 1500 us gives the same 126 /h; accidental
  pairs triple), clock drift between the boards (now corrected), late (0.5-0.8 % of triggers) and overlap (1.0-1.2 %) counts (too small). Not checked then: time walk (turned out irrelevant: the true pairs' trigger times differ by only a few us), the 2 ms DMA pause every 10 s (~0.02 % of time).
* Heights of matched pairs are uncorrelated between the boards (correlation -0.03 .. 0.18; medians COM15 850-1090, COM18 1120-1260 counts; DMA heights are baseline-subtracted RAW and not comparable with PEAK's):
  the two detectors are not the same size / not aligned, so no energy relation can be read from this.
* Scope sync, AND (20 min, `data/2026-12-19/stacked/sync`): 103 / 102 windows with SCOPE_SYNC on both boards, remote-minus-own trigger time (|d| <= 200 us): n 99, median 3.0 us (mean 3.4 / 2.5, sd 4.4 / 4.2 us) - the same
  as the earlier unstacked test, i.e. within a fraction of one 12 us sample.
* DMA stream: `DMASTAT` after 120 min: starts 722 on both boards (one restart every 10 s = the temperature read), gaps 742 / 796, gap_ms 1593 (COM15) / 10371 (COM18). COM18's gap_ms is 8.8 s of gap by the first poll, 89 s after boot
  (the same kind of one-off as the 5.6 s gap seen once before; not seen later in the run: +1.6 s in the following 2 h). Cause still unknown; the DMA never needed a restart (overflows 0, reset_timeouts 0).
* After all runs the boards were put back (`WINDOW:500`, `COINC:SLAVE`, `SAMPLE:PEAK`; thresholds 138,118 / 143,123 after their boot calibration); boot log COM15 17 boots, COM18 41, all reason `usb`, 0 unexpected.
* Limits: one run per condition and mode (the DMA-vs-PEAK ratio is reproduced in two pairs of runs on one night, not on different days), thresholds fixed at 145 / 125 (not the AUTO values), no
  known-height reference; chance numbers are estimates.

### Cause found: simultaneous pulses on the shared line (2026-12-20 morning) and the `SET_COIN_SLOT` fix

* Diagnosis run (`PAIR_TAG=_dbg DBG=1`, 15 min stacked, `SET_COIN_DBG:ON`, `tools/v1_coinev_pair.py DMA_dbg`): of 74 accepts, 42 came via a partner **edge** and 32 via the "overlap" path (`S`: the line was still HIGH 5 us after our own pulse ended).
  The partner edges of the 42 edge accepts lie at **-5..+5 us from the expected time for 37, within +-10 us for 40** (histogram in the report); 18 of 33 paired accepts were one-sided, and the rejecting board had seen **no edge at all** within +-3 ms.
  True coincidences make both boards fire their 160 us pulse at Tg + 60 ms with Tg differing only by the 12 us sampling phase (the scope-sync data show the same +-7 us spread), so the pulses overlap on the shared line:
  the later board's rising edge is dropped because the ISR ignores edges while `coinSelfDriving`, and the 5 us level check after release only catches the case where the partner's pulse ends > 5 us after ours. Within about +-5 us of simultaneity the pair is lost on one or both boards - exactly the zone where nearly all real coincidences fall. The unstacked tests (accidentals, up to 500 us apart) never exercised it.
  The scope-sync path already knew this (`SCOPE_SYNC_SLOT_US`, one board delays its pulse by 200 us).
* Fix (sketch, flashed to both boards 2026-12-20): `SET_COIN_SLOT:0|1|2` (`GET_COIN_SLOT` -> `COINSLOT:n`, saved in NVS key `coin_slot`, default 0 = old behaviour). Slot 2 delays its DMA pulse by `COIN_SLOT_US` = 200 us (> the 160 us pulse), slot 1 shifts its window centre by +200 us to expect the partner's late pulse. Set **1 on one board and 2 on the other**; with equal values or 0 nothing changes. Only the DMA + PAIR path; PEAK + PAIR is untouched.
* Check (13 min of a 15 min run, stopped when the detectors were taken away; slots 1 = COM15, 2 = COM18, `PAIR_TAG=_slot`): singles 1003 / 1240, accepted 54 / 54 at the last poll, **56 events matched on both boards of 56 / 56 (258 /h, no one-sided accept), overlap counter 0 / 0**, late 6 / 6; accidental pairs ~7 /h (estimate).
  That is the same level as PEAK + PAIR (230-256 /h) and 2-2.5x the old DMA + PAIR (103-132 /h). One run, not interleaved with a PEAK block, 13 minutes: the number has a Poisson error of about +-13 %.
* **Not yet done** (needs the boards): the false-accept check with the partner silent for the slot build (>= 150 decisions per slot, `SLOTA=1|2 python tools/v1_dmapair_diag.py 110`), a repeat of 30 min with a PEAK block the same hour, the V1 web-flasher image / manifest rebuilt with the slot (not done), the console has no slot control (set it by serial).
* **Boards were left in the test state**: the run was cut off by the disconnection, so both boards still have the saved `SAMPLE:DMA`, `COINC:PAIR`, `BOOT_CAL:OFF`, thresholds 145,125 and slots 1 (COM15) / 2 (COM18). `python tools/v1_restore.py` puts back `PEAK`, `SLAVE`, `BOOT_CAL:ON`, `WINDOW:500`, `COIN_SLOT:0` (run it when they are connected again; the thresholds get recalibrated at boot).
* New tools: `tools/v1_coinev_pair.py` (COINEV decisions of both boards, via mix, edge-offset histogram), `tools/v1_stacked_drift.py`; `v1_dmapair_test.py` takes the env `WIN` (window us), `DBG=1` (COIN_DBG), `SLOT=a,b` (slots for COM15,COM18).
