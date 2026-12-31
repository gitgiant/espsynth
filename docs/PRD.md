# ESP synth: PRD

Updated 2026-12-23. Repo: [gitgiant/espsynth](https://github.com/gitgiant/espsynth). What it should be and where each part stands; design detail is in `PLAN.md`, day-to-day state in `HANDOFF.md`.

**Built** = running on hardware; anything still unproven is said. **Planned** = decided, not built. **Idea** = wanted, not decided or designed.

## Goal
A standalone desktop synth in the Teenage Engineering / cassette-futurism style, "basically a KO II with a screen", in one slim case. Played from a wireless numpad, with four assignable knobs, later pressure pads and external controllers.

## Roadmap
| Step | Scope | State |
|---|---|---|
| 1. Bench | The whole synth on the e-ink panel's own chip, played by the numpad over Bluetooth, heard on the speaker | Built, on branches `one-board` and `ble-numpad`, not merged |
| 2. Case | Slim 182 mm case, four knobs, speaker, headphones | Top test piece ready to print; knobs and headphones planned |
| 3. Portable | Battery power | Planned, for later |

## Architecture
- **One board (built):** the Elecrow CrowPanel 5.79" e-ink's own ESP32-S3 (8 MB flash, 8 MB PSRAM) runs the engine, web page, menus and screen. 24 notes with the numpad and the page connected: no dropouts.
- **Engine (built):** 8 channels sharing 24 voices; subtractive, FM, wavetable, pluck, formant, modal, granular, sampler and drum kit; effects, sequencer, song mode and presets. Much of it still waits for the user's ears (`HANDOFF.md`).
- **Web page (built):** full editor over Wi-Fi, at `eink-synth.local` or on the synth's own network.
- **Older two-board setup (built, kept):** a separate ESP32-S3 DevKitC-1 with the LED matrix, OLED and a cabled numpad. `main` builds for it.
- **Separate project:** [teensysynth](https://github.com/gitgiant/teensysynth) runs this engine on a Teensy 4.1. It is not part of this synth.

## Inputs
| Input | State |
|---|---|
| Keychron K0 Max over Bluetooth LE: notes, knob, M4 play / stop / record | Built |
| Numpad works the e-ink: four tabs on its top row, the knob for the rows, every other key as set in Setup > Buttons | Built; not tried by the user yet |
| Chord mode: seven chords on 1 to 7, keys that shape them while held, the knob as a joystick, chord names on the home screen; scale, root and chord type under Song; "Smooth chords" to try out, off by default | Built; not tried by the user yet, more redesign to come |
| Wired MIDI controllers and the numpad on a cable (USB host) | Built on the older board; the one-board build has no USB host |
| 4 knobs, assignable, B10K pots | Planned. Firmware has three (pins 3, 8, 9), none wired; the fourth needs a 74HC4051 |
| 4 pressure pads (thin-film FSR): velocity and aftertouch | Idea. Sensors are here; no firmware, pins or place in the slim case |
| SMK-37 keyboard over Bluetooth MIDI | Idea. Test code on branch `ble-midi`, not in the synth |
| PS5 controller as a mod source | Idea. The ESP32-S3 has no classic Bluetooth, so it would need USB or another board |
| Tilt (MPU-6050), touch strips or pads, ribbon, distance sensor, thumbstick | Idea |

## Modes
- **None now (the user, 2026-12-24):** the numpad's top row and M keys work the screen, its middle always plays.
- **Later phases (user, 2026-12-24: noted, not to be built yet).** They will need a way to switch:
  - **Step sequencer:** the keys turn steps on and off in a loop.
  - **Arpeggiator:** holding a chord plays it as a pattern.
  - **Performance:** the keys fire effects (filter sweeps, stutter, pitch drops) while something plays.

## Screen
- **5.79" e-ink, 272×792 (built):** home screen, menus, what the numpad plays. Knob values will show here too (planned).
- **Not in the slim case:** number displays (dropped by the user, 2026-12-23), LED matrix, 2.42" OLED, 2.25" colour strip. The matrix and OLED run on the older board; the strip is untested.

## Sound out
- **Speaker (built):** NS4168 amp and 3 W speaker, mono, heard through the e-ink board.
- **Headphones (planned):** a stereo jack. Needs a working DAC; the PCM5102 is suspected faulty.
- **Switching (planned):** automatic by default (plugged in = headphones only), with a manual Speaker / Headphones setting.
- **Browser as an output (built):** its own switch.

## Case and ports
Layout H, version A: 182 × 206 × 34 mm, printed on the Bambu A1. Modelled; only test pieces are to be printed so far.
- E-ink on top. Its USB-C comes out of the top edge and is the only power input; SD card opening beside it. Its dial and side buttons are closed in, so the numpad must do everything.
- Numpad centred, lifts out of the front and charges on its own cable.
- Two knobs a side. Speaker bottom left, headphone jack bottom right (planned, not modelled).
- Room for a battery up to 60 × 50 × 8 mm behind the numpad. Back held by seven M3 × 8 screws into heat-set inserts.

## Open questions
- Battery inside, or the power bank outside? Some USB-C chargers reportedly will not start with a battery attached.
- Which DAC and headphone amp, and which switched jack?
- Knobs: stay with pots, or move to EC11 encoders as once planned?
- Where could the pressure pads go: a wider case, or a separate box?
- Magnets to hold the numpad in? A pinhole over the reset button, for a frozen synth on battery?
- When do `one-board` and `ble-numpad` go into `main`, and does the older board stay supported?
- Is the old idea of a bare e-ink panel with its own driver still wanted, now that the panel's chip runs everything?
- Key-to-sound delay over Bluetooth has not been measured. Is it good enough to play?

## Parts inventory (updated 2026-12-31)
**Have** = seen working, test-fitted or said by the user. **Unconfirmed** = ordered or only implied by the notes. Quantities marked "?" need a count. Move a line when a part arrives or is bought.

### Have
| Part | Qty | Role | Notes |
|---|---|---|---|
| ESP32-S3 N16R8 DevKitC-1 | 3, maybe more | Synth board, spares | Tray photo: three upside down with yellow headers (ESP32-S3 printed on the back), and a fourth face up, type not readable. Any board in use elsewhere is on top of these |
| Elecrow CrowPanel 5.79" e-ink (272×792, own ESP32-S3) | 1 | Screen; in case layout H also runs the synth | Battery socket SH1.0 2-pin |
| CYD ("Cheap Yellow Display"), ESP32 board with a touch screen | 1 | Touch screen of the planned CYD synth | Marked ESP32-2432S028, Guition, TF V1.3 (user's photo of the back, 2026-12-31): the version with USB-C and micro USB, 2.8", 320×240, board 86 × 50 mm (published). Colours are inverted compared with the micro USB one, and its USB-C needs a USB-A to C cable (community notes). Plugs open sideways at the board's edges: P1 (VIN, TX, RX, GND) on the USB end; CN1 (GND, IO22, IO27, 3.3V), P3 and the SD slot on one long edge, SPEAK on the other. Touch: yes (user). 11.2 mm thick from the glass to the tallest part (others' caliper figures for USB-C boards; plan 12). All sizes and sources: `case/ref/cyd_2432s028.md`; 3D model of the micro USB version: `case/ref/cyd_2432s028.step` |
| microSD card | 1 | Samples, in the e-ink's slot | Size not noted |
| Teensy 4.1 (with pins) | 1 | teensysynth | No PSRAM chip fitted |
| Keychron K0 Max (Retro, silent red, hot-swap) | 1 | Note grid, menu keys, encoder | Own 750 mAh battery; USB or Bluetooth LE |
| PCM5102(A) I2S DAC | 1 | Audio out | Suspected faulty (user, 2026-12-23), cause not found. espsynth and teensysynth both want one |
| NULLLAB NS4168 I2S amp + 3 W speaker | 2 sets | Built-in speaker | Both amps and one speaker seen in the tray photos. One set played through the e-ink board on 2026-12-23. One set planned for the case |
| MAX98357A I2S amp | 1 | Older mono amp | No SD pin; not wired now |
| WH148 potentiometer, B10K, 6 mm knurled shaft, with silver metal cap | 5 | Knobs | One photographed; the other four assumed the same, cap and plug included. Wires soldered on with heat-shrink, in order red, blue, yellow, into a white 3-pin plug that looks like JST-XH 2.54 mm (pitch not measured). Blue is on the middle leg = signal; yellow 3V3, red GND, so values rise clockwise (swap the two if they run backwards). Check each one before power. Cap diameter not measured (the case drawings assume 20 mm) |
| WWZMDiB 4-digit 7-segment (TM1637) | 5 | None: the firmware for them is out (2026-12-25) | Four in the tray photo, the fifth not seen. Colon kind (":" in the middle; display marked 3642BS-1). 3.3 V; pins on the right |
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
| Jumper wires with female ends | ? | Wiring inside the planned CYD synth | Said by the user, 2026-12-31. Count and kind (female to female or to male) not checked |
| Male pin header strips, 2.54 mm | 2 loose, about 6 or more bagged (estimate) | Wiring | |
| Angled (right-angle) male pin headers | ? | One row on the S3 of the planned CYD synth | Said by the user, 2026-12-31. Count and pitch not checked (2.54 mm needed) |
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
