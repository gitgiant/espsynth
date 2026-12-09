# ESP32 web synth (esp32synth): Handoff

_Last updated 2026-12-09_

A web-controlled synth on an ESP32-S3, on its way to an 8-channel groovebox (`PLAN.md`). This folder (`C:\Users\giant\Desktop\esp32synth`) is its own git repository on `main` with no remote; commit straight to main. It was split out of `Desktop\esp32` on 2026-12-09 (that folder is now only the voice assistant; the synth's earlier history came along). `secrets.h` is ignored and must stay out.

The user handed over ownership of the synth on 2026-12-09: make the technical decisions, keep `PLAN.md` current, flash and test after each step, commit to main. **Tests must be silent** (asked for on 2026-12-09): `device_test.py` is, by itself; do not pass `--loud`, do not reset the board over serial (that plays the start-up chime), and do not play notes from new tools without first sending `MSG_SILENT`.

## Start here (next session)

### Where things stand
**Phase 1c is finished and on the board (192.168.0.89).** The board runs the commit "Synth phase 1c: Wavetable mode"; the one commit after it (the preset-change fix, item 1 below) is checked on the PC only and **not flashed**. All four modes (Analog, FM, Pluck, Wavetable) are built, on the page, measured on the PC and on the board, and every check passes: `engine_check.py` (PC), `preset_check.py` (PC, 20 presets), `device_test.py` and `page_check.py` (board). Figures are in PLAN.md under "Measurements (phase 1c)".

Done in the 2026-12-09 session that wrote this:
- **The split** into this repository; the sketch is now `esp32synth.ino` (arduino-cli wants the folder's name) and the firmware file `build/esp32synth.ino.bin`. The board is still called `synth` on the network.
- **Silent tests.** `MSG_SILENT` (protocol 3): the board sends silence to the amp while the engine, snapshots and meters carry on, until the page that asked disconnects (so a test that is killed cannot leave the board mute). No chime after a Wi-Fi update. `page_check.py` never played notes.
- **Pluck's "15 cents out of tune" was not tuning.** The string is within 1.5 cents; the check was measuring a steady offset left on the string by the pick's noise after a damped high note had faded. The noise now adds up to nothing, and the check looks for a leftover.
- **The page knows the modes:** the Oscillators page shows only the boxes and controls of the patch's Mode. New presets: EPiano, Slap, Chime (FM), Guitar, Harp (Pluck), Sweep, Vox, Glass (Wavetable).
- **Wavetable mode**, as sketched: 16 generated tables x 8 frames, about 1 MB in PSRAM, worked out at start-up in 2.8 s. The PSRAM worry is settled (PLAN.md, "Choices made in 1c").
- FM costs more in the voice budget than first guessed (2 + 2 per operator); FM and Pluck were turned up to match two-oscillator analog patches.
- The 10-minute soak of 1b that was running at the last handoff: 52% average, 0 dropouts. A 10-minute silent soak of the 1c firmware (`device_test.py --soak 600`, started from the session before this handoff) writes to `tools/out/soak.log`; the file is empty until the run ends, so read it first thing. If it is still empty the run was cut off: run it again.

### To do next
1. **Flash and check the preset-change fix** (committed, PC checks pass, not on the board). While the page check clicked through presets with no notes playing, the meter showed a worst block of 78% (idle is 9%). The likely cause: `updateChannel(steps = true)` redid every envelope's `expf`/`powf` (8 envelopes since FM) whenever any STEP parameter changed. Now each envelope, LFO rate and the Pluck decay is redone only when its own knobs moved (`seen` in `EnvCoefs`). `device_test.py` has a new check for it ("a preset change with 16 voices playing causes no dropout", which also prints the worst block). To do: `python.exe tools/build.py ota --host 192.168.0.89`, then `device_test.py` and `page_check.py`. If the worst block is still high, a preset that moves every envelope at once still does all the work in one block: spread it over a few blocks.
2. **Ask the user to listen.** Nothing made since phase 0 has been heard by anyone: every preset (the FM, Pluck and Wavetable ones were set by measurement and guesswork), the filter types, the effects, saving a patch while holding a chord. Also the page on a real phone, and whether to add the second amp (stereo). Fix what they report before 1d.
3. **Phase 1d:** insert effects and the second core (PLAN.md). Internal memory is down to 80 KB free at run time, so new buffers go to PSRAM.
4. Small things: read the serial log once after a settings save for the file size and write time (still not done); the first run after the very first silent flash showed 5 dropouts at idle that have not come back (0 in the runs since), cause unknown, probably the boot.

**Known gaps**
- A page that stops reading (not one that closes) can make the board's web loop wait on it until the heartbeat drops it after about 10 s. Audio is not affected (separate task); key presses from other pages could lag meanwhile. Seen only with test scripts.
- The page's Stop button does not clear notes held by a USB MIDI sustain pedal's bookkeeping in `midi.cpp` (the notes stop; the pedal list is not cleared).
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
A second S3 (MAC c4:9e:7e:14:ae:b0, CH343 port = COM11, 16 MB flash, 8 MB octal PSRAM, both confirmed on the board), with a MAX98357A amp (BCLK -> GPIO 5, LRC -> GPIO 6, DIN -> GPIO 7, power from 3V3, GND). It runs this folder's sketch (Arduino, `esp32synth.ino`): 8 channels sharing up to 16 voices; each channel's patch has a Mode (Analog: 3 oscillators plus sub, noise, ring, sync, unison; FM: 4 operators; Pluck: a string; Wavetable: 16 morphing tables) into a filter per voice, 2 LFOs and a mod matrix, a mixer, shared echo and reverb, and patches saved on the board. It's played from a web page at **http://synth.local** (192.168.0.89) and over MIDI.

**Where it is going:** `PLAN.md` (an 8-channel groovebox). Phases 0, 1a, 1b and 1c are built; 1d (insert effects, second core) is next.

**Build and flash** (from this folder, with the PC's Python, not WSL's):
```
python tools/build.py usb        # compile + flash over COM11
python tools/build.py ota        # compile + flash over Wi-Fi (http://synth.local/update, password in secrets.h)
python tools/device_test.py      # check a running board: page, sync, patches, sound, CPU (silent; --loud to hear it)
```
`build.py` first packs `web/` and the parameter table into `page_gz.h` (generated, not in git), so do not call `arduino-cli compile` on its own in a fresh checkout. Board settings are in `sketch.yaml` (TinyUSB for USB MIDI, OPI PSRAM, 16 MB flash); the flash layout is `partitions.csv` (two 3 MB firmware slots, 9.9 MB LittleFS for patches and settings). Needs the `WebSockets` library (installed).

**How the code is laid out**
- `src/engine/`: the synth, plain C++ with no Arduino includes (`engine.cpp`; `wavetables.cpp` works out the tables at start-up). `param_list.h` is the one list of parameters (`P` patch, `M` mixer strip, `G` global); the page, the protocol, MIDI CCs and saving all come from it. To add a control, add one line there and use it in `engine.cpp`. `platform.h` holds the three ESP-specific things (clock, PSRAM allocation, run-from-RAM markers).
- `audio.*` (I2S + audio task + meter + the fade around flash writes), `midi.*`, `web.*` (page, WebSocket, Wi-Fi update), `store.*` (LittleFS: `/patches/<name>.txt`, `/state.txt`), `protocol.h` (binary WebSocket messages, port 81, version 3), `web/` (page source).
- The board holds the settings. A page that connects downloads them; a change on one page shows up on the others. Settings are written to flash 3 s after the last change once the synth is silent, and loaded at power-on. Files store parameters by name.
- The page shows a meter line (CPU, cost per voice, mixer and effects cost, dropouts) and a level meter per channel.
- `tools/render.cpp` builds the engine on the PC and writes a WAV (`python tools/build.py render`, with zig). `tools/engine_check.py` and `tools/preset_check.py` measure what it renders; `tools/page_check.py` checks the page on the board.

**Good to know**
- Audio uses the IDF i2s_std driver directly with small DMA buffers (about 12 ms) because ESP_I2S's fixed buffers add about 45 ms.
- `secrets.h` holds the Wi-Fi credentials and the update password (private; see `secrets.example.h`). Wi-Fi can take about 25 s to join: the router sometimes rejects the first attempts with reason 2 (auth expire), and the sketch retries. If home Wi-Fi is down for more than 30 s, it opens an AP "ESP32-Synth" / synth1234 at 192.168.4.1 and keeps retrying home Wi-Fi.
- At most 5 pages can be connected at once. Pages that vanish are dropped after about 10 s. A page that closes releases only the notes it was holding.
- MIDI: over the native USB port (USB MIDI device "ESP32 Synth") and raw MIDI bytes at 115200 on the COM port, sent by `midi_bridge.py` (python-rtmidi; loopMIDI for DAWs); there, MIDI channels 1 to 8 play synth channels 1 to 8 and 9 to 16 are ignored. Also Web MIDI on the page, which plays the selected channel. Velocity, CC64 sustain, pitch bend +/-2, CC1 mod wheel (vibrato by default), CC74 cutoff, 71 resonance, 7 channel level, 10 pan, 73 attack, 72 release, 91 reverb send, 94 echo send. Browsers only allow Web MIDI on secure pages, so in Chrome/Edge add http://synth.local to `chrome://flags/#unsafely-treat-insecure-origin-as-secure`; Safari has no Web MIDI.
- On the page: keys A W S E D F ... play, Z / X change octave, 1 to 8 pick the channel, double-click a slider to reset it.
- Reading COM11 with pyserial needs `dtr=False, rts=False`, otherwise it resets the board.
- USB cable gotcha: several cables or ports gave "Device Descriptor Request Failed"; swapping the cable fixed it.

## Tools on this PC
Python 3.11 (`python.exe`; numpy, websockets, pyserial). `arduino-cli` 1.6.0 (winget) with `esp32:esp32` 4.0.0 and the `WebSockets` library. zig 0.17.1 (winget; the C++ compiler for the PC build of the engine). Chrome (used headless by the page check).

## About the user
New to electronics, has a multimeter. Remind them to measure on DC volts (not the beep mode) and to keep the red probe out of the 10A jack.
