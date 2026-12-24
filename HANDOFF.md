# espsynth: Handoff

_Updated 2026-12-24. **Keep this file under 4 KB** (the user's rule): the present state only. Detail on each piece of work: `docs/STATUS.md` (search it, don't read it whole). Designs and measurements: `PLAN.md`. Product and parts: `docs/PRD.md`._

## Rules from the user
- Commit and push straight to main, submodules (`eink/`, `keychron/`) first. Pull first, commit your own files by path. `secrets.h` stays out of git.
- Tests are silent: send `MSG_SILENT` before notes, no `--loud`. Opening the synth board's serial port resets it (chime).
- Keep output short: logs to files, show failures only.
- Design questions one at a time, a recommended answer first. Mock-ups before screens are rebuilt.
- Every new 3MF is opened on GiantBook. Don't start prints.
- Numpad keys by their caps: ○ △ □ ✕, M1-M5.
- No need to ask before loading the e-ink board; say when it restarts and is back.

## Now
- **In daily use:** the whole synth on the CrowPanel e-ink's own ESP32-S3, numpad over Bluetooth, NS4168 speaker on the DAC pins. http://eink-synth.local. `synth.local` is the older DevKit board: same sources, its own displays.
- **Mixer with effect chains** (protocol 17) is on the board; the user is trying it.
- **Cleanup (2026-12-24):** a dozen bug fixes, buffers moved to PSRAM, `build.sh` and `build.py` check themselves. Presets render the same, screens draw the same, both boards compile (e-ink: 6 KB less static RAM, the older one 22 KB). On the e-ink board (3e00420): starts clean, song and settings kept, 33 KB RAM at the lowest without notes. **Not tested on it:** the numpad link, notes. Not on the older board. Next, waiting on the user: real switches in the sources in place of `build.sh`'s text edits; is the panel's 27 KB canvas in internal RAM (`esp_ptr_external_ram`)?
- **Case:** layout H, mock-up A (182 mm). Next print `onebox_test_bottom`; `docs/STATUS.md`, "One-board case".

## Build and check
- E-ink board: `SPEAKER=1 BLEPAD=1 sh tools/one_board/full/build.sh [PORT]`. It copies the sources to `tools/out/one_board_full` and **edits them by text** (`edit`); each edit stops the build if its place is gone. After touching `terminal.cpp`, `web.cpp`, `midi.cpp`, `audio.cpp` or the .ino run `screens.sh`.
- Older board: `python3 tools/build.py compile | usb | ota --host IP`.
- No board needed: `tools/one_board/full/screens.sh` (screens and keys, draws them), `padplay_test.sh`, `tools/engine_check.py [section]`, `tools/build.py reccheck | synccheck`.
- On a board: `tools/one_board/full/watch.py` (figures; restarts it), `tools/fx_cost.py`, `tools/device_test.py HOST`, `tools/page_check.py HOST`.

## Where things are
- `src/engine/` the synth, no Arduino (`mix.cpp` effects, `voice.cpp`, `seq.cpp`, `rec.cpp`). `param_list.h`: a control is one line; its order is part of the protocol.
- `web/` the page. `build.py` stops if its copies of `protocol.h`, `k0_names.h` or the limits differ.
- `terminal.*` menus for the e-ink; `tools/one_board/full/`: `tabs.inc`, `mixer.inc`, `entry.inc` its screens, `blepad.cpp` the numpad, `padplay.cpp` chords.

## Good to know
- Internal RAM is the tight spot (lowest about 25 KB): big buffers go through `engineBig<T>()` (`platform.h`).
- `ParamId` is one byte: 38 numbers left.
- USB SysEx from the synth: at most 48 bytes, 16 queued. The K0 Max needs `chooseConfiguration` in `usb_midi_host.cpp`.
- Test scripts must keep reading their WebSocket.
