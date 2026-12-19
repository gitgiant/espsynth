# ESP synth — hardware PRD

Status: parts ordered, v1 bench build next (Dec 18 2026). Repo: [gitgiant/espsynth](https://github.com/gitgiant/espsynth). Mock-ups: [front panel canvas](https://claude.ai/artifact/QGqQtm2qWSG2HmbA1gfE6K) (layouts A–D; D is current).

## Goal
A standalone desktop synth in the Teenage Engineering / cassette-futurism style, "basically a KO II with a screen". Generic, assignable controls; playable from a numpad, pressure pads and external controllers.

## Roadmap
| Version | Scope |
|---|---|
| v1 | No case. Breadboard / plug everything together. Numpad as scale-locked note grid. |
| v2 | Miniaturized 3D-printed case on the Bambu A1 (bed 256 mm). Boards held snug on standoffs/clips; roomy tolerances elsewhere. |
| v3 | Battery powered and efficient. Bare e-ink panel + SPI driver (no redundant MCU). |

## Architecture
- **Teensy 4.1 (with pins)** = sound engine. 600 MHz M7 + FPU, Teensy Audio Library, micro SD (samples, wavetables, presets), optional PSRAM pads. Two USB: device port (USB MIDI to laptop) + host port (numpad / PS5 controller).
- **PCM5102 I2S DAC** = audio out (no audio shield). Teensy 4.1: BCLK 21, LRCLK 20, DATA 7; tie DAC SCK to GND. Output only.
- **ESP32-S3** (DevKitC clone, or the CYD's own ESP32) = wireless + UI brain: BLE MIDI (SMK-37), screen, touch. Talks to the Teensy over UART.
- Daisy Seed was the first choice for DSP; out of stock (RAM shortage). Revisit if it returns.

## Inputs
- **4 generic knobs**, assignable by page (filter cutoff/res, filter env, amp env, …), MIDI-learn style. Currently pots → pickup/soft-takeover; moving to EC11 encoders (same 7 mm bushing, panel holes ~7.2 mm). Spacing ≥28 mm (large hands).
- **Keychron K0 Max** (QMK, BT 5.3 / 2.4 GHz / USB-C, encoder top-left), kept intact, docked in a case pocket. Wired USB to Teensy host for v1 (lowest latency; QMK can expose USB MIDI). BT = keyboard reports only (closed radio firmware). Knob alone can stand in for the 4 knobs in v1/v2: keys select param, knob edits. Printed cap to match other knobs (measure shaft; print a tolerance test ring).
- **4 thin-film FSRs** (0.4 mm, 20 g–2 kg): velocity (peak in first ms after threshold) + aftertouch. Divider: 3.3 V → FSR → pin, 10k to GND. Response curve in software; foam/TPU caps.
- **SMK-37** (custom firmware, BT host or device) over BLE MIDI via the S3.
- **PS5 controller** via Teensy USB host: sticks/triggers/touchpad/IMU as mod sources.
- Later/optional: capacitive touch pads/strips through the case (S3 GPIO1–14, or MPR121), SoftPot ribbon (100 mm, pull-down on wiper), Trill Bar/Square, MPU-6050 tilt, VL53L0X distance, thumbstick.

## Parts ordered (Dec 18 2026)
| Part | Role | Notes |
|---|---|---|
| Teensy 4.1 (with pins) | Sound engine | |
| ESP32-S3 N16R8 DevKitC-1 (2 pcs) | BLE MIDI / UI / spare | |
| Keychron K0 Max (Retro, silent red, hot-swap) | Note grid + menu keys + encoder | USB to Teensy host |
| 4× thin-film FSR, 0.4 mm, 20 g–2 kg | Velocity/pressure pads | |
| 5× WWZMDiB 4-digit 7-segment (TM1637) | Page + knob values | 3.3 V |
| HiLetgo MAX7219 4-in-1 dot matrix (32×8) | Envelope / step display | 5 V power; 3.3 V logic marginal → 74HCT125 if glitchy |
| AITRIP 2.25" ST7789 76×284 SPI strip | Fast colour info strip | Needs column offset; SPI on pins 11/13 |
| 2× AITRIP 2.42" SSD1309 128×64 OLED, I2C | Fast mono info/visuals | |
| Elecrow CrowPanel 5.79" e-ink (272×792, own ESP32-S3) | Calm status display; other projects | |
| PCM5102 I2S DAC | Audio out | Already owned |

Candidates, not bought: NeoTrellis 4×4 lit pad grid (elastomer order cancelled; needs driver PCB too), 2.8" 320×240 ST7789/ILI9341 (+XPT2046 touch), Hall-effect key build (sensor per key + CD74HC4067 mux), Raspberry Pi / Bela as next compute step.

## Display options
1. **5× 4-digit 7-segment (TM1637)** — bought. 1 page name + 1 value above each knob. Shared CLK, separate DIO (~6 pins). Power at 3.3 V (Teensy pins not 5 V tolerant).
2. **CYD 2.8"** — screen + touch XY pad + its own ESP32; touch too poor for menu navigation.
3. **Elecrow CrowPanel 5.79" e-ink** (has its own S3) — label/status only, no live graphics; keep for other projects. v3 uses bare panel + driver.
- Optional: MAX7219 8×8 LED grid, LED rings.

## Connectivity / ports
Right: USB-C device (laptop MIDI/power), USB host (numpad/PS5). Left: phones. Top: micro SD. Right-angle cables or FPC USB-C extensions inside; nothing loose.

## Enclosure (v2)
- Current layout D: portrait ~200 × 253 mm — page display top, 4 value displays over 4 knobs, 2×2 FSR pads, K0 Max pocket with cable notch (pops out for laptop use).
- Print the front panel first to check fit; then the box. Removable back panel. Exposed screws, flat slab, flush panel.

## Open questions
- Exact sizes: K0 Max, TM1637 boards, pots/encoders, FSR active area, Teensy/DAC mounting.
- K0 Max BLE vs classic BT, and USB port position (pocket notch side).
- Teensy↔S3 protocol (MIDI over UART is simplest).
- Note input mapping: scale/key lock, mode key for notes vs navigation.
- Power budget for v3.
