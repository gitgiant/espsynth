# ESP32 web synth (esp32synth): Handoff

_Last updated 2026-12-09 (phase 2c)_

A web-controlled synth on an ESP32-S3, on its way to an 8-channel groovebox (`PLAN.md`). This folder (`C:\Users\giant\Desktop\esp32synth`) is its own git repository on `main` with no remote; commit straight to main. It was split out of `Desktop\esp32` on 2026-12-09 (that folder is now only the voice assistant; the synth's earlier history came along). `secrets.h` is ignored and must stay out.

The user handed over ownership of the synth on 2026-12-09: make the technical decisions, keep `PLAN.md` current, flash and test after each step, commit to main. **Tests must be silent** (asked for on 2026-12-09): `device_test.py` is, by itself; do not pass `--loud`, do not reset the board over serial (that plays the start-up chime), and do not play notes from new tools without first sending `MSG_SILENT`.

## Start here (next session)

### Where things stand
**Phase 2 is done; 2c is on the board** (192.168.0.89): the piano roll has Undo / Redo (per pattern), a Tools panel (Quantize, Swing, Chop, Arpeggiate, Strum, Randomize), Copy / Cut / Paste (at the play marker) / Duplicate, keyboard shortcuts (listed at the end of `web/roll.js` and in PLAN "Choices made in 2c"), and a Ghosts toggle. Page only: firmware and protocol unchanged. `page_check.py` drives all of it (keys and panel) and passes; `device_test.py` passes.

2c's checks: `page_check.py`, function `editing` (19 checks, pattern 16 channel 8, emptied afterwards): draw, Ctrl+Z / Ctrl+Y, arrows and Shift+arrow, undo three times, copy and paste at the marker (and what is selected), Ctrl+B, Delete, Ctrl+X with nothing selected, paste back, Arpeggiate, undo then Strum, Ctrl+Q, Swing 67%, Chop at 1/32, Randomize within range, undo, then a reload to compare the board with the page. Keys are sent with CDP `Input.dispatchKeyEvent` (`key()` in `page_check.py`). The tools' `run` functions are pure (notes in, notes out), so they can also be tried without the board: cut the text from `function chords(` to `let toolName` out of `web/roll.js` and `eval` it in `node` (WSL has node), as was done for 2c.

**Phase 2b**: on top of 2a's sequencer and piano roll, each note's fine pitch is played, slide notes bend the channel's sounding notes, patches have Play (Poly / Mono / Legato) and Glide, and the roll has a note lane (velocity, pan, fine pitch) and a Slide button. Choices: PLAN.md "Choices made in 2b" (and 2a for the sequencer). Pan is stored and edited but not heard (mono amp).

2b's checks: `engine_check.py notes` (18 checks: fine pitch, slides, glide, mono, legato), `device_test.py` (a new page gets slide/pan/fine; on the board a slide bends A4 to A5, C5 + 50 cents plays at 538.6 Hz, Mono holds one voice), `page_check.py` (the lane sets velocity and fine pitch with the mouse, right click resets, a slide note is drawn, all kept across a reload). All pass; CPU figures unchanged from 1d.

2a's checks: `engine_check.py` (now 87 checks in all; its "Sequencer" section: two minutes of beats at 137.31 bpm, no drift, a long note cut at the loop, edits while playing, stop) and `page_check.py` (the roll with a mouse: add, move, stretch, keep across a reload, delete) pass. `device_test.py` has a "Sequencer" section (edits reach other pages, play, a snapshot on beat 2, ticks against samples, edits while playing, stop leaves hand-played notes, a full pattern is refused) and `--seq-soak 600` (the phase 2 goal: 10 minutes of looping with a note moved every 5 s). All pass on the board, `--seq-soak 600` included: 127,871 ticks in 26,499,712 samples, never more than one tick apart, 2661 notes against 2664 in the pattern (120 edits while playing), the board's clock 9 ppm from the PC's, 11% CPU, 0 dropouts.

The playhead goes to the pages 10 times a second while playing and once a second when stopped. A restart after a Wi-Fi flash loads `/song.bin` (serial: "Patterns loaded from flash").

### To do next
1. **Ask the user to listen and try the piano roll** (on a computer and a phone), now with the 2c tools. Still nothing since phase 0 has been heard: presets, filter types, effects, inserts, patterns. Their reaction may reorder everything below.
2. Phase 3: playlist, automation clips, song saving, MIDI file import/export, WAV import, Sampler mode (PLAN.md). Plan it in steps first, as phase 2 was.
3. Possible: notes that start part-way into a block (today up to 0.7 ms early; see PLAN "Choices made in 2a").
4. Small things: the serial log after a pattern save (`/song.bin`: size and write time); the 229% block in the 1c soak; the 5 dropouts seen once in 1d.
5. Possible savings, if CPU gets tight: the inserts cost 3.9% a channel with all four on, all on the audio core (the chorus and EQ could move to the helper); a voice's ramps could be skipped when start and end are equal (1b note).

**Known gaps**
- A page that stops reading (not one that closes) can make the board's web loop wait on it until the heartbeat drops it after about 10 s. Audio is not affected (separate task); key presses from other pages could lag meanwhile. Seen only with test scripts: in 2a, with the playhead added, a test page that was never read stalled the loop long enough that the test's other connection was dropped. Test scripts now connect with `max_queue=None` (the client keeps reading everything). The real fix would be the board skipping a page whose socket is full.
- The page's Stop button does not clear notes held by a USB MIDI sustain pedal's bookkeeping in `midi.cpp` (the notes stop; the pedal list is not cleared).
- Loading patterns after a restart has only been seen with empty patterns (the tests put pattern 16 back as it was): "Patterns loaded from flash: 0 notes".
- 2c: the Tools panel has not been looked at on a phone (`page_check.py` opens it only at computer width; on the phone the roll bar already takes three rows, so the panel squeezes the roll). Undo history lives in the page and is lost on reload. An undo can overwrite a spot another page changed since. If the board refuses an edit (pattern full; the page checks the 2048 limit first, so this should not happen), the undo step for it stays in the list; undoing it is harmless.
- Slide notes affect every held voice of their channel, including notes played by hand at the time.
- Presets live in the page (`PRESETS` in `web/app.js`); saved patches live on the board. Factory patches as files would unify them.

**Working from WSL (how the last sessions did it)**
- Run the Windows tools from the project folder: `python.exe tools/build.py ota --host 192.168.0.89`, `python.exe tools/device_test.py 192.168.0.89` (add `--soak 600` for the 10-minute run; silent unless `--loud`). `synth.local` may not resolve from every shell; the IP does. Put `timeout 300` in front of test runs so a hung script cannot block.
- A full compile takes about 2 minutes; give long timeouts. The first compile after a core change takes longer.
- To read the serial log without a sound: `python.exe tools/serial_log.py 400 tools/out/boot.log` (pyserial with `dtr=False, rts=False`, so it does not reset the board), started just before a Wi-Fi flash, catches the whole boot. Pulsing `rts` resets the board, which plays the start-up chime. Each flash write prints its time and how many audio buffers were late.
- `python.exe` started from WSL does not see newly installed Windows programs on PATH, and WSL's own Python has no numpy: run the tools with `python.exe`.
- To look at the page: `tools/page_check.py` does all of this now. By hand: headless Chrome on Windows (`chrome.exe --headless=new --remote-debugging-port=...`), driven over the debugging port with the PC's Python `websockets`; `Emulation.setDeviceMetricsOverride` gives a phone-sized view. Plain `--screenshot` cannot go narrower than about 500 px and does not wait for the WebSocket.
- Test scripts must keep reading their WebSocket: one that sleeps for 10 s without reading is dropped by the board's heartbeat, and unread meter messages pile up and look like stale readings.
- Never stop processes by name (`taskkill /IM python.exe`): the user has other Python programs running. Use the task's own stop, or one process id.
- A test script that is killed can leave WebSocket slots taken for about 10 s (5 slots in total).

## Reference
A second S3 (MAC c4:9e:7e:14:ae:b0, CH343 port = COM11, 16 MB flash, 8 MB octal PSRAM, both confirmed on the board), with a MAX98357A amp (BCLK -> GPIO 5, LRC -> GPIO 6, DIN -> GPIO 7, power from 3V3, GND). It runs this folder's sketch (Arduino, `esp32synth.ino`): 8 channels sharing up to 24 voices, rendered on both cores; each channel's patch has a Mode (Analog: 3 oscillators plus sub, noise, ring, sync, unison; FM: 4 operators; Pluck: a string; Wavetable: 16 morphing tables) into a filter per voice, 2 LFOs and a mod matrix, a mixer with insert effects (drive, EQ, compressor, chorus), shared echo and reverb, and patches saved on the board. It's played from a web page at **http://synth.local** (192.168.0.89) and over MIDI.

**Where it is going:** `PLAN.md` (an 8-channel groovebox). Phases 0, 1 and 2 are built; phase 3 (playlist) is next.

**Build and flash** (from this folder, with the PC's Python, not WSL's):
```
python tools/build.py usb        # compile + flash over COM11
python tools/build.py ota        # compile + flash over Wi-Fi (http://synth.local/update, password in secrets.h)
python tools/device_test.py      # check a running board: page, sync, patches, sound, CPU (silent; --loud to hear it)
```
`build.py` first packs `web/` and the parameter table into `page_gz.h` (generated, not in git), so do not call `arduino-cli compile` on its own in a fresh checkout. Board settings are in `sketch.yaml` (TinyUSB for USB MIDI, OPI PSRAM, 16 MB flash); the flash layout is `partitions.csv` (two 3 MB firmware slots, 9.9 MB LittleFS for patches and settings). Needs the `WebSockets` library (installed).

**How the code is laid out**
- `src/engine/`: the synth, plain C++ with no Arduino includes (`engine.cpp`; `wavetables.cpp` works out the tables at start-up). `param_list.h` is the one list of parameters (`P` patch, `M` mixer strip, `G` global); the page, the protocol, MIDI CCs and saving all come from it. To add a control, add one line there and use it in `engine.cpp`. `platform.h` holds the three ESP-specific things (clock, PSRAM allocation, run-from-RAM markers).
- `src/engine/song.*`: the patterns (edited by copying into a spare buffer and swapping a pointer); the sequencer that plays them is in `engine.cpp` (`seqBlock`).
- `audio.*` (I2S + audio task on core 1 + its helper task on core 0 + meter + the fade around flash writes), `midi.*`, `web.*` (page, WebSocket, Wi-Fi update), `store.*` (LittleFS: `/patches/<name>.txt`, `/state.txt`), `protocol.h` (binary WebSocket messages, port 81, version 5), `web/` (page source: `app.js`, then `roll.js` for the piano roll, then `start.js`).
- The board holds the settings. A page that connects downloads them; a change on one page shows up on the others. Settings are written to flash 3 s after the last change once the synth is silent, and loaded at power-on. Files store parameters by name.
- The page shows a meter line (CPU of the audio core and of the second core, cost per voice, mixer, effects and inserts cost, dropouts) and a level meter per channel.
- `tools/render.cpp` builds the engine on the PC and writes a WAV (`python tools/build.py render`, with zig). `tools/engine_check.py` and `tools/preset_check.py` measure what it renders; `tools/page_check.py` checks the page on the board.

**Good to know**
- Audio uses the IDF i2s_std driver directly with small DMA buffers (about 12 ms) because ESP_I2S's fixed buffers add about 45 ms.
- `secrets.h` holds the Wi-Fi credentials and the update password (private; see `secrets.example.h`). Wi-Fi can take about 25 s to join: the router sometimes rejects the first attempts with reason 2 (auth expire), and the sketch retries. If home Wi-Fi is down for more than 30 s, it opens an AP "ESP32-Synth" / synth1234 at 192.168.4.1 and keeps retrying home Wi-Fi.
- At most 5 pages can be connected at once. Pages that vanish are dropped after about 10 s. A page that closes releases only the notes it was holding.
- MIDI: over the native USB port (USB MIDI device "ESP32 Synth") and raw MIDI bytes at 115200 on the COM port, sent by `midi_bridge.py` (python-rtmidi; loopMIDI for DAWs); there, MIDI channels 1 to 8 play synth channels 1 to 8 and 9 to 16 are ignored. Also Web MIDI on the page, which plays the selected channel. Velocity, CC64 sustain, pitch bend +/-2, CC1 mod wheel (vibrato by default), CC74 cutoff, 71 resonance, 7 channel level, 10 pan, 73 attack, 72 release, 91 reverb send, 94 echo send. Browsers only allow Web MIDI on secure pages, so in Chrome/Edge add http://synth.local to `chrome://flags/#unsafely-treat-insecure-origin-as-secure`; Safari has no Web MIDI.
- On the page: keys A W S E D F ... play, Z / X change octave, 1 to 8 pick the channel, Space plays and stops the sequencer, double-click a slider to reset it. The piano roll's mouse and touch controls are listed at the top of `web/roll.js`, its keys at the end.
- Reading COM11 with pyserial needs `dtr=False, rts=False`, otherwise it resets the board.
- USB cable gotcha: several cables or ports gave "Device Descriptor Request Failed"; swapping the cable fixed it.

## Tools on this PC
Python 3.11 (`python.exe`; numpy, websockets, pyserial). `arduino-cli` 1.6.0 (winget) with `esp32:esp32` 4.0.0 and the `WebSockets` library. zig 0.17.1 (winget; the C++ compiler for the PC build of the engine). Chrome (used headless by the page check).

## About the user
New to electronics, has a multimeter. Remind them to measure on DC volts (not the beep mode) and to keep the red probe out of the 10A jack.
