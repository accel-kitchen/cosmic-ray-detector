  # CLAUDE.md
                                                                          
  This file provides guidance to Claude Code (claude.ai/code) when working
   with code in this repository.

  ## Scope of this directory

  This directory holds the **ESP32-S3-Nano firmware** (a single `.ino`
  sketch) for the v2 cosmic ray detector PCB. The surrounding
  `cosmic-ray-detector-v2/` tree is a KiCad project; the `.kicad_sch`
  files copied into this folder are reference schematics the firmware must
   match, not files to edit here.

  - `COSMICRAY_DETECTOR_ESP32-S3-Nano.ino` — current sketch, written for
  the **old** schematic (`aaa.kicad_sch`).
  - `cosmic-ray-detector.kicad_sch` — **target** (v2) schematic the
  firmware is being ported to.
  - `aaa.kicad_sch` — original schematic, kept so diffs between the two
  boards can be resolved.
  - `plan.md` — the porting spec (Japanese). Source of truth for *what*
  must change; see "Porting task" below.

  ## Build / flash

  No build scripts in-tree. The sketch is built with the **Arduino IDE**
  or `arduino-cli` targeting the **ESP32-S3-Nano** (ESP32 Arduino Core).
  Required libraries: `Adafruit SSD1306`, `Adafruit GFX`. BLE and
  `Preferences` come from the core. A shared Arduino libraries folder
  lives at `E:\Document\Programming\arduino-detector\libraries` — use it
  rather than installing duplicates.

  No tests, no lint, no CI. Verification is manual: flash, open Serial at
  9600 baud, and/or connect to BLE service `CosmicRay` (Nordic UART UUIDs
  in the sketch).

  ## Firmware architecture

  Single-file `loop()`-based design.

  - **Signal path**: SiPM analog input (`SELF_SIG_IN = A0`) is polled in
  `loop()`. Crossing `SIGNAL_THRESHOLD` starts an event; the loop then
  blocks until the signal falls below `RESET_THRESHOLD`. Thresholds
  auto-calibrate on first boot and persist via `Preferences` under
  namespace `"cosmic"`.
  - **Coincidence**: `COIN_PIN` doubles as Master/Slave role discovery at
  boot (pull-up read) and as the inter-board coincidence line at runtime.
  Master pulses it; Slave samples it.
  - **ADC → voltage**: `get_sipm_voltage()` applies an 11th-order
  Horner-method polynomial (`cal[]`). Coefficients are
  highest-degree-first — don't reorder.
  - **Output**: `dualPrint` / `dualPrintln` mirror everything to USB
  Serial and BLE TX (Nordic UART). BLE notify is chunked at 20 bytes with
  a 3 ms gap — preserve this when extending.
  - **Command channel**: `executeCommand()` handles
  `SET_THRESH:<sig>,<rst>`, `GET_THRESH`, `AUTO_THRESH` from Serial or BLE
   RX. Both paths share the same 32-byte line buffer pattern.
  - **Display**: Optional SSD1306 128×64 via I²C, refreshed every
  `DISPLAY_INTERVAL_MS` (2 s). OLED update deadtime is added back into
  `total_deadtime` so rate stays honest.
  - **ADC resolution**: `analogReadResolution(10)` is set at boot, so
  thresholds and `cal[]` assume 0–1023. Changing the resolution requires
  re-fitting the polynomial.

  ## Porting task (from plan.md)

  When modifying the sketch to target `cosmic-ray-detector.kicad_sch`:

  1. **Trigger restructure** — PWM out on pin 5 feeds a comparator whose
  output enters pin 2 as the trigger; each pin-2 trigger pulses pin 11 to
  reset the peak-hold. Replaces the current "poll `SELF_SIG_IN` against
  `SIGNAL_THRESHOLD`" pattern.
  2. **New outputs** — buzzer on pin 1; audio connector exposes a digital
  Coincidence Out and an analog Analog Out.
  3. **Three external detectors** — digital inputs DigIn1–3 and analog
  inputs AnalogIn1–3 replace the single Master/Slave line.
  4. **Log format** — append the three detectors' digital + analog
  readings to each event line (keep existing fields first for parser
  compatibility).

  Cross-check pin assignments against `cosmic-ray-detector.kicad_sch`
  before committing — the plan lists intent, the schematic is
  authoritative.