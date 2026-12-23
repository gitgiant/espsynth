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

## Parts inventory (updated 2026-12-23)
**Have** = seen working, test-fitted or said by the user. **Unconfirmed** = ordered or only implied by the notes. Quantities marked "?" need a count. Move a line when a part arrives or is bought.

### Have
| Part | Qty | Role | Notes |
|---|---|---|---|
| ESP32-S3 N16R8 DevKitC-1 | 3, maybe more | Synth board, spares | Tray photo: three upside down with yellow headers (ESP32-S3 printed on the back), and a fourth face up, type not readable. Any board in use elsewhere is on top of these |
| Elecrow CrowPanel 5.79" e-ink (272×792, own ESP32-S3) | 1 | Screen; in case layout H also runs the synth | Battery socket SH1.0 2-pin |
| microSD card | 1 | Samples, in the e-ink's slot | Size not noted |
| Teensy 4.1 (with pins) | 1 | teensysynth | No PSRAM chip fitted |
| Keychron K0 Max (Retro, silent red, hot-swap) | 1 | Note grid, menu keys, encoder | Own 750 mAh battery; USB or Bluetooth LE |
| PCM5102(A) I2S DAC | 1 | Audio out | Suspected faulty (user, 2026-12-23), cause not found. espsynth and teensysynth both want one |
| NULLLAB NS4168 I2S amp + 3 W speaker | 2 sets | Built-in speaker | Both amps and one speaker seen in the tray photos. One set played through the e-ink board on 2026-12-23. One set planned for the case |
| MAX98357A I2S amp | 1 | Older mono amp | No SD pin; not wired now |
| WH148 potentiometer, B10K, 6 mm knurled shaft, with silver metal cap | 5 | Knobs | One photographed; the other four assumed the same, cap and plug included. Wires soldered on with heat-shrink, in order red, blue, yellow, into a white 3-pin plug that looks like JST-XH 2.54 mm (pitch not measured). Blue is on the middle leg = signal; yellow 3V3, red GND, so values rise clockwise (swap the two if they run backwards). Check each one before power. Cap diameter not measured (the case drawings assume 20 mm) |
| WWZMDiB 4-digit 7-segment (TM1637) | 5 | Page + knob values | Four in the tray photo, the fifth not seen. Colon kind (":" in the middle; display marked 3642BS-1). 3.3 V; pins on the right |
| HiLetgo MAX7219 4-in-1 dot matrix (32×8) | 1 | Envelope / step display | Run at 3.3 V: at 5 V it misreads the ESP32's signals |
| AITRIP 2.42" SSD1309 128×64 OLED, I2C | 2 (second probable) | Fast mono info/visuals | One seen working. The tray photo shows one with its film on and no header pins fitted, so probably the other |
| Thin-film FSR (box: "Film Pressure Sensor, 4PCS") | 4 | Velocity/pressure pads | Ordered as 0.4 mm, 20 g–2 kg. Each needs a 10k resistor |
| AITRIP 2.25" ST7789 76×284 SPI strip | 1 | Fast colour info strip | Test-fitted in its box, never powered; needs column offset |
| Panel-mount USB-C extension, 30 cm, black | 2 | Power socket (case_EP) | Socket on a flange with two threaded holes, USB-C plug on the other end. Flange 25 × 10 mm, about 5 thick. One test-fitted. Layout H does not need them |
| Flat USB-C ribbon (FPC) cable | 1 | Numpad cable inside case_EP | About 15 cm (user's estimate). Not needed while the numpad stays wireless |
| Power bank ("phone battery"), PWB363, 10,000 mAh | 1 | Portable power, use to be decided later | 68 wide × 141 tall × 17-18 thick mm. USB-C in: 5V/3A, 9V/2A, 12V/1.5A. USB-C in/out: the same. USB-A out: 4.5V/5A, 5V/4.5A, 5V/3A, 9V/2A, 12V/1.5A. Wireless out up to 15 W. May switch off at low load: untested. Too thick for layout H's 8 mm battery space |
| Kadrick heat-set insert kit, 520 pcs | 1 kit | Screw-together cases | Label counts, by length. M2: 2 mm ×80, 3 mm ×60, 4 mm ×60. M3: 3 mm ×50, 4 mm ×50, 5 mm ×50, 6 mm ×40, 8 mm ×40. M4: 8 mm ×30, 10 mm ×25. M5: 10 mm ×20, 12 mm ×15. Outer / lead-in diameter, mm: M2 3.0 / 2.7, M3 4.5 / 3.9, M4 5.5 / 5.0, M5 7.0 / 6.1. The case's M3 holes (4.0 × 6) suit the 3.9 lead-in on paper, for lengths up to 6; not tried in a print |
| Zuorery hex socket cap screw kit, 1230 pcs, 12.9 steel | 1 kit | Screw-together cases | Label counts, by length. M2: 4, 8, 12, 16 mm ×30 each; nuts ×140; washers ×150. M3: 6, 8, 12, 16 mm ×30 each; nuts ×140; washers ×150. M4: 8 mm ×20, 12 mm ×20, 16 mm ×15, 20 mm ×15; nuts ×80; washers ×90. M5: 8 mm ×15, 12 mm ×15, 16 mm ×10, 20 mm ×10; nuts ×55; washers ×65. Cap heads only, no countersunk; no M2.5 |
| Disc magnets, small, several diameters | Well over 100 (estimate) | Could hold the numpad in the case, undecided | Box of stacks. Diameters and thicknesses not measured |
| Disc magnets, large | At least 2 | None yet | Not measured |
| Breadboard, half size (30 rows) | 1 | Power rails for knobs and displays | |
| ELEGOO breadboard power module (MB102 type) | 1 | Separate 3.3 V rail | About 700 mA |
| Jumper wires, male to male | A bundle, 50 or more (estimate) | Wiring | |
| Male pin header strips, 2.54 mm | 2 loose, about 6 or more bagged (estimate) | Wiring | |
| Green double-sided perfboard, several sizes | At least 6 (approximate) | Shared knob wiring; a small one is enough | Sizes not readable in the photo |
| Screw terminals, green and blue, 2-pin and 3-pin | About 14 (approximate) | Wiring | Pin pitch not measured: check they fit the perfboard |
| Jumper caps, mixed colours | A small bag, not counted | Bridging header pins | Look like jumper caps, unconfirmed |

Small parts seen in the tray photos, not counted: resistors on tape (100K, and a strip whose label starts "10", unconfirmed as 10K), 5 mm LEDs in mixed colours, push buttons, ceramic capacitors, electrolytic capacitors, 2 buzzers, 1 blue trimmer potentiometer, 1 DIP chip and 1 white DIP part (types unknown), IR remote, finned SMA attenuator or dummy load, SMA leads, crocodile clip lead, what looks like desoldering braid.

Tools and gear: multimeter, LDK adjustable soldering iron (110 V, label looks like 60 W), Bambu Lab A1 printer, SMK-37 keyboard, EP-133 K.O. II, EP-136 Sidekick, M-VAVE FM-1.

### Unconfirmed: ordered or implied, not known to be here
| Part | Qty | Why it is listed |
|---|---|---|
| Two small boards with 7-pin headers | 2 | In the tray photo, not identified: could be amps, DACs or sensors |
| ST7789 240×240 LCD | 1 | teensysynth's `pins.h` assumes one; it may be the 2.25" strip instead |
| Countersunk M3 screws | ? | case_EP's back panel is drawn for them; the screw kit has cap heads only |
| PS5 controller | 1 | Listed under Inputs only |

### To buy
| Part | For | State |
|---|---|---|
| I2S DAC with a headphone amp, or a plain DAC plus a small headphone amp | Headphones; replaces the PCM5102 | Still needed, not bought. A plain PCM5102A is a line output, too weak for headphones by its rating |
| Panel-mount 3.5 mm stereo jack with a switch separate from the sound contacts | Automatic speaker / headphones | Still needed, not bought. An ordinary "normalled" jack will not do: PLAN.md "Automatic, Speaker, Headphones" |
| 3.7 V LiPo with protection, SH1.0 2-pin, up to 60 × 50 × 8 mm | Battery in layout H | Not bought. The Bluetooth test it waited for has passed; the power bank may do instead (undecided). Check polarity before plugging in |
| 74HC4051 (or an ADS1115) | Fourth knob in layout H | Not decided |
| JST-XH 2.54 mm 3-pin male headers, one a knob (5) | Knobs without cutting their plugs | Optional: try the plug on the plain 2.54 mm header strips first (it should push on, without a latch; not tried). Perfboard is here |

Considered, not bought: NeoTrellis 4×4 lit pad grid (elastomer order cancelled; needs driver PCB too), 2.8" 320×240 ST7789/ILI9341 (+XPT2046 touch), Hall-effect key build (sensor per key + CD74HC4067 mux), Raspberry Pi / Bela as next compute step, charger board with 5 V output (Adafruit 6106; dropped with the wireless numpad), second MAX98357A for stereo.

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
