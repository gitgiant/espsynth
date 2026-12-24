# The older synth as a small LED matrix visualizer

_2026-12-24: the link runs on both boards: the matrix synth (fa84165) reports "showing the e-ink synth", 40 frames a second, 1 lost in 2036, 73 KB internal memory free (lowest 70). The mix is taken before the master volume, so the lights move at volume 0 (needs the next load on the e-ink synth). The user has not judged the lights yet. The case is modelled, not printed. Items marked (estimate) are not measured._

The user calls the older board the **matrix synth**. Its firmware is `main`, so both synths get the same features.

**Goal:** the older ESP32-S3 DevKit and its 32x8 MAX7219 matrix go in a small case, powered by the phone battery, and draw what the e-ink synth plays.

## The link: send what the picture needs, not the sound
The effects never look at the sound itself, only at `VizData` (`src/display/viz.h`), which `MatrixOutput` fills once a frame. That is the place to cut: the e-ink synth fills one and sends it, the matrix board draws from the received one.

| | Whole sound | Picture data (chosen) |
|---|---|---|
| Size | 176 KB/s (what the web page's Browser output sends today) | about 250 bytes, 40 a second = 10 KB/s |
| A lost packet | a gap | one frame repeats |
| Work on the e-ink board | copying | one 1024-point FFT a frame, to be measured |
| Radio | heavy; it is shared with the numpad's Bluetooth | light |

- **Code:** `matrixlink.cpp` (both ends, one a board), `src/display/vizlink.*` (the messages; `python3 tools/build.py linkcheck`), `vizsource.cpp` (notes, beat and Steps grid of the engine, shared with `display.cpp`).
- **Finding each other:** UDP port 4210. The matrix synth calls out to the whole network every 2 s until it is answered, then to the e-ink synth only; that sends while it is called, so it costs nothing otherwise.
- **Frame:** 210 bytes: level, 32 bands, 128 scope samples, channel levels, new notes, beat, tempo. The Steps grid goes apart, when it changes. Source (the mix or a channel) is asked for by the matrix synth.
- **Setting:** Synth link, Off / On, on both (`linkOn`), with the role and whether the other is there: Setup on the page and on the e-ink. The e-ink synth is the host, the matrix synth the listener. `/link` on either has the figures.
- Without frames for 2 s, or with the link off, the matrix shows its own synth. Peek (shapes of moved settings) works only then.
- **Away from home:** the matrix synth takes turns trying the home Wi-Fi and `ESP32-Synth`, the e-ink synth's own network. Its own is now called `ESP32-Matrix`.
- **To measure:** late audio buffers and the work of a frame on the e-ink synth (`/link`), frames lost, delay from sound to light (estimate: under 50 ms).

## Ensemble (wanted, not built)
Both synths play one piece together, over the same link, MIDI-style. Asked, not answered: which split (recommended: the matrix synth plays the channels you pick). It needs a speaker on the matrix synth: the second NS4168 set.

## The case
Just the matrix on the face, centred, no speaker or other screens (the user, 2026-12-24: it has no inputs). 156 x 80 x 54 mm, `case/matrix.py`, not printed yet.
- `matrix_bank_test_v1.3mf` first (18 cm3): does the battery slide in, does the clip hold it, do the plugs go in? Then `matrix_synth_case_v1.3mf`: front, divider (the lid of the user's ESP32 holder built in), battery tray, holder plate. About 160 cm3 and the plate.
- Screws: two M3 x 12 into M3 x 6 inserts, three M2 x 12 into M2 x 4 inserts (2.8 holes, not tried). Foam tape, about 2 mm, between the divider's pads and the matrix.
- Room for plugs only at the ESP32's 3V3-to-GND row, so CLK moves from GPIO 21 to 12 (`pins.h`, XSMT the other way) when it goes in the case.
- **Third synth** (mock-up only): the third ESP32-S3 with only the 2.42" OLED, about 78 x 52 x 40, USB power; the second speaker is free for it now. The strip screen is in neither.
- Battery ports, on one short end (from the user's photo, about 1 mm): USB-A 15.6 from one edge, USB-C in/out in the middle (charge here), the other USB-C 16.7 from the far edge, its plastic cracked: unused. A short USB-A to C cable loops outside.
- (estimate) The matrix's depth, 15. The OLED's window failed its first test fit.

## Power
- Battery's USB-A port to the DevKit's COM USB-C port, short A-to-C cable; the matrix is fed from the DevKit. Works (the user, 2026-12-24). It did not turn on with the first cable tried (type not confirmed, C-to-C suspected), so the case needs room for the USB-A plug.
- **Main risk:** the battery may switch off at a small load. Being tested: an hour with the picture idle.
- It has more than one USB output, so it could feed the e-ink synth too; whether both stay on together is untested.

## Order of work
1. Battery test (no code, no print).
2. Load the link on both; try it with the matrix where it is. Pass: 10 minutes of playing at 24 notes with the numpad connected, 0 late audio buffers, no missed keys.
3. Measure and draw the case, small test print of the battery end, then the case.
