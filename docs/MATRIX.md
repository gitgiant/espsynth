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
- **Measured (2026-12-24):** no late audio buffers on either, about 2 ms of work a frame on the e-ink synth (`/link`). Still open: 102 of about 4,100 frames missed once, cause unknown; the delay from sound to light (estimate: under 50 ms).

## Ensemble (runs on both boards, not heard yet; off until the matrix synth has its speaker)
Both synths play one song. The e-ink synth is the host; the channels picked for the "Second synth" (`ensCh`, saved with the song) are played by the other board, with `ensOn` on for both (Setup, Synth link; a board's own setting). The user picked the matrix synth, with a speaker, as the second one (2026-12-24). The split by channel was Claude's choice.
- **What is sent** (`src/engine/ensemble.*`; Wi-Fi and task in `ensemblelink.cpp`, UDP 4211): notes with the moment each is due, and every setting of those channels, the FX channels, the master and the reverb, so the guest sounds as the host would, volume too. The guest's own settings come back when it ends, and are not overwritten in flash meanwhile (`storeHold`).
- **Silent check:** `python tools/ensemble_test.py HOST GUEST`, both on one firmware; passed 2026-12-24 with 16 single notes, none late.
- **In time:** the host's sequencer runs those channels 40 ms ahead (`Engine::setAway`, `seqAhead`), so play starts 40 ms after the key. A key played live on such a channel is late by the way over Wi-Fi (about 10 ms in the PC check).
- **Stays on the host:** Drum kit, Sampler, Granular and imported wavetables, because the guest may not have the sounds. Sending samples over is the next step if drums should go.
- If the guest goes away for 2 s, the host plays its channels itself. Both boards need the same parameter table (the state says so if not): load both from one commit.
- The matrix's lights show the host's mix, without the guest's channels (their notes do show).
- `python3 tools/build.py enscheck`: two engines, 10 % loss, late answers: notes at most 3 ms apart. After a tempo jump, notes already sent are off by up to 50 ms.
- On the boards (`tools/ensemble_test.py HOST GUEST`, silent, 2026-12-24): 16 single notes on one channel, none late, no late audio buffers, 361 us of work each 5 ms on the host. **Still to try:** a whole song, and by ear.

## The case
The matrix alone on the face, centred, no other screens; the speaker is back for ensemble and plays out of the top (the user, 2026-12-24: "The matrix synth, with a speaker"; the top is Claude's choice, it only makes the case 5 mm deeper). 156 x 80 x 59 mm, `case/matrix.py`, not printed yet.
- First two small tests: `matrix_bank_test_v1.3mf` (does the battery slide in, does the clip hold, do the plugs go in; 39 min) and `matrix_speaker_test_v1.3mf` (do the speaker's ears slide into the grooves, is there room for its wire). Then `matrix_synth_case_v2.3mf`: front, divider (the lid of the user's ESP32 holder and the amp's posts built in), battery tray, holder plate.
- Speaker: ears in two grooves, foam tape under them against rattling. Amp (NS4168) on the divider: two M3 x 3 inserts, M3 x 6 with washers.
- Screws: two M3 x 12 into M3 x 6 inserts, three M2 x 12 into M2 x 4 inserts (2.8 holes, not tried). Foam tape, about 2 mm, between the divider's pads and the matrix.
- Most room for plugs at the ESP32's 3V3-to-GND row. The other row is behind the matrix with 14 mm (estimate), so CLK may have to move from GPIO 21 to 12 (`pins.h`, XSMT the other way).
- **Third synth** (mock-up only): the third ESP32-S3 with only the 2.42" OLED, about 78 x 52 x 40, USB power; no speaker is left for it. The strip screen is in neither.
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
