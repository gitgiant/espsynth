# ESP32 web synth (esp32synth): Handoff

_Last updated 2026-12-09_

A web-controlled synth on an ESP32-S3, on its way to an 8-channel groovebox (`PLAN.md`). This folder (`C:\Users\giant\Desktop\esp32synth`) is its own git repository on `main` with no remote; commit straight to main. It was split out of `Desktop\esp32` on 2026-12-09 (that folder is now only the voice assistant; the synth's earlier history came along). `secrets.h` is ignored and must stay out.

The user handed over ownership of the synth on 2026-12-09: make the technical decisions, keep `PLAN.md` current, flash and test after each step, commit to main. **Tests must be silent** (asked for on 2026-12-09): `device_test.py` is, by itself; do not pass `--loud`, do not reset the board over serial (that plays the start-up chime), and do not play notes from new tools without first sending `MSG_SILENT`.

## Start here (next session)

### Where things stand
**Phase 1d is done and on the board** (192.168.0.89): insert effects per channel (drive, EQ, compressor, chorus), a second audio thread on core 0, voice stealing by the clock, 24 voices. `device_test.py`, `page_check.py`, `engine_check.py` and `preset_check.py` all pass; the 10-minute soak (24 voices) was running when this was written: its result goes into PLAN.md "Measurements (phase 1d)"; if it is still "pending" there, rerun `timeout 1200 python.exe tools/device_test.py 192.168.0.89 --soak 600`. Figures and choices are in `PLAN.md` ("Measurements (phase 1d)", "Choices made in 1d").

What this session changed besides the firmware side (helper task `audio2`, protocol 4, meter fields):
- The governor had two faults, found on the board: a heavy block while nothing played (a preset arriving) cut the budget from 0 to the bottom, and preset bursts while voices released did the same from a few. It now leaves parameter work and note starts out of its figure, cuts by a sixteenth (was an eighth + 2), waits 24 blocks between cuts (was 12) and comes back 4 times faster.
- `device_test.py` checks the inserts from snapshots, 24 voices, the second core's share, all inserts on 8 channels, and the governor at a 40% limit; its sound checks wait for earlier tails to die away first (a note's echo had spoiled the first two). The soak is 24 voices now. `page_check.py` checks the effect boxes on the mixer.
- Sync preset: a saw under it (see PLAN).

### To do next
1. **Ask the user to listen.** Still nothing since phase 0 has been heard: presets, filter types, effects, and the inserts (Drive's level and the chorus were set by measurement only). Also the page on a real phone, and the second amp.
2. Phase 2: piano roll and the on-board sequencer (`PLAN.md`). First decide the song data layout in RAM (fixed arrays, swapped at a block boundary) and the pattern-edit messages.
3. Small things: the serial log after a settings save (file size and write time); the 229% block in the 1c soak (one block, no dropout, cause unknown); 5 dropouts seen once before the CPU section of a device test, on the build whose governor still counted parameter work, not seen again in 3 later runs.
4. Possible savings, if CPU gets tight: the inserts cost 3.9% a channel with all four on, all on the audio core (the chorus and EQ could move to the helper); a voice's ramps could be skipped when start and end are equal (1b note).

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
A second S3 (MAC c4:9e:7e:14:ae:b0, CH343 port = COM11, 16 MB flash, 8 MB octal PSRAM, both confirmed on the board), with a MAX98357A amp (BCLK -> GPIO 5, LRC -> GPIO 6, DIN -> GPIO 7, power from 3V3, GND). It runs this folder's sketch (Arduino, `esp32synth.ino`): 8 channels sharing up to 24 voices, rendered on both cores; each channel's patch has a Mode (Analog: 3 oscillators plus sub, noise, ring, sync, unison; FM: 4 operators; Pluck: a string; Wavetable: 16 morphing tables) into a filter per voice, 2 LFOs and a mod matrix, a mixer with insert effects (drive, EQ, compressor, chorus), shared echo and reverb, and patches saved on the board. It's played from a web page at **http://synth.local** (192.168.0.89) and over MIDI.

**Where it is going:** `PLAN.md` (an 8-channel groovebox). Phases 0 and 1 (1a to 1d) are built; phase 2 (piano roll, sequencer) is next.

**Build and flash** (from this folder, with the PC's Python, not WSL's):
```
python tools/build.py usb        # compile + flash over COM11
python tools/build.py ota        # compile + flash over Wi-Fi (http://synth.local/update, password in secrets.h)
python tools/device_test.py      # check a running board: page, sync, patches, sound, CPU (silent; --loud to hear it)
```
`build.py` first packs `web/` and the parameter table into `page_gz.h` (generated, not in git), so do not call `arduino-cli compile` on its own in a fresh checkout. Board settings are in `sketch.yaml` (TinyUSB for USB MIDI, OPI PSRAM, 16 MB flash); the flash layout is `partitions.csv` (two 3 MB firmware slots, 9.9 MB LittleFS for patches and settings). Needs the `WebSockets` library (installed).

**How the code is laid out**
- `src/engine/`: the synth, plain C++ with no Arduino includes (`engine.cpp`; `wavetables.cpp` works out the tables at start-up). `param_list.h` is the one list of parameters (`P` patch, `M` mixer strip, `G` global); the page, the protocol, MIDI CCs and saving all come from it. To add a control, add one line there and use it in `engine.cpp`. `platform.h` holds the three ESP-specific things (clock, PSRAM allocation, run-from-RAM markers).
- `audio.*` (I2S + audio task on core 1 + its helper task on core 0 + meter + the fade around flash writes), `midi.*`, `web.*` (page, WebSocket, Wi-Fi update), `store.*` (LittleFS: `/patches/<name>.txt`, `/state.txt`), `protocol.h` (binary WebSocket messages, port 81, version 4), `web/` (page source).
- The board holds the settings. A page that connects downloads them; a change on one page shows up on the others. Settings are written to flash 3 s after the last change once the synth is silent, and loaded at power-on. Files store parameters by name.
- The page shows a meter line (CPU of the audio core and of the second core, cost per voice, mixer, effects and inserts cost, dropouts) and a level meter per channel.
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
