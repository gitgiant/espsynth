# The older synth as a small LED matrix visualizer

_Plan, 2026-12-24. Nothing built. Kept apart from the one-board synth, which does not wait for it. Items marked (estimate) are not measured._

**Goal:** the older ESP32-S3 DevKit and its 32x8 MAX7219 matrix go in a small case, powered by the phone battery, and draw what the e-ink synth plays.

## The link: send what the picture needs, not the sound
The effects never look at the sound itself, only at `VizData` (`src/display/viz.h`), which `MatrixOutput` fills once a frame. That is the place to cut: the e-ink synth fills one and sends it, the matrix board draws from the received one.

| | Whole sound | Picture data (chosen) |
|---|---|---|
| Size | 176 KB/s (what the web page's Browser output sends today) | about 250 bytes, 40 a second = 10 KB/s |
| A lost packet | a gap | one frame repeats |
| Work on the e-ink board | copying | one 1024-point FFT a frame, to be measured |
| Radio | heavy; it is shared with the numpad's Bluetooth | light |

- **Packet:** version, counter, level, 32 bands, 128 scope samples (8 bit), 8 channel levels, new notes, playing, beat, tempo. The Steps grid (256 bytes) goes in a packet of its own, only when it changes.
- **Carrier:** UDP to the matrix board's address, not broadcast (access points hold broadcasts back). The matrix board says hello every 2 s; the synth sends only while it hears that, so it costs nothing when the matrix is off.
- **Finding each other:** by mDNS name, `eink-synth.local`.
- **Away from home:** both boards now fall back to a hotspot with the same name, `ESP32-Synth`. The matrix board must join the synth's instead of starting its own.
- **Beat:** the matrix board runs its own beat between packets, corrected by each one.
- **Delay:** under 50 ms from sound to light (estimate). The e-ink board's Wi-Fi power saving has to stay on with Bluetooth; it mostly delays receiving, not sending.
- **Not in the first version:** Peek (shapes of moved settings) and one channel as the source.

**Firmware:** the DevKit keeps the full synth firmware. New global setting, Matrix shows: This synth / The e-ink synth. Falls back to its own idle picture after 2 s without packets. All 17 modes, Shuffle and shades stay as they are, set from `synth.local`.

## The case
- **Size:** about 156 wide x 76 tall x 40 deep mm (estimate). The matrix board is 148 x 32.4; the phone battery (PWB363) is 141 x 68 x 18, so it fits flat behind it.
- **Front layer:** matrix window along the top (129.4 x 32.4, sizes already proven by a test print), DevKit below it. **Back layer:** the battery, slid in from one end so it can come out.
- Only the matrix's 3 signal wires, 3V3 and GND are needed. Matrix stays on 3V3, not 5V.
- Without the battery inside: about 156 x 76 x 22 (estimate), with a USB cable.
- Measure before drawing: where the battery's ports and button are, the DevKit with its USB plug, the matrix's depth behind its blocks.

## Power
- Battery's USB-A port to the DevKit's COM USB-C port, short A-to-C cable; the matrix is fed from the DevKit. Works (the user, 2026-12-24). It did not turn on with the first cable tried (type not confirmed, C-to-C suspected), so the case needs room for the USB-A plug.
- **Main risk:** the battery may switch off at a small load. Being tested: an hour with the picture idle.
- It has more than one USB output, so it could feed the e-ink synth too; whether both stay on together is untested.

## Order of work
1. Battery test (no code, no print).
2. Build the link; try it with the matrix where it is. Pass: 10 minutes of playing at 24 notes with the numpad connected, 0 late audio buffers, no missed keys.
3. Measure and draw the case, small test print of the battery end, then the case.
