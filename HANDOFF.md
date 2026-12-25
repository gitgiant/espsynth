# espsynth: Handoff

_Updated 2026-12-25. **Keep this file under 4 KB** (the user's rule): present state only. Detail: `docs/STATUS.md`. Designs: `PLAN.md`. Parts: `docs/PRD.md`._

## Rules from the user
- Commit and push straight to main, submodules (`eink/`, `keychron/`) first. Pull first, commit your own files by path. `secrets.h` stays out of git.
- Tests silent, volume stays as set (0 % when the user is away): send `MSG_SILENT` before notes, no `--loud`. Opening its serial port resets it.
- Logs to files; show failures only.
- Design questions one at a time, with a recommendation. Mock-ups before screens.
- Every new 3MF is opened on GiantBook. Don't start prints.
- Numpad keys by their caps: ○ △ □ ✕, M1-M5.
- No need to ask before loading the e-ink board; say when it restarts. On the VM use the address, not `.local`.

## Now
- **In daily use:** the whole synth on the CrowPanel e-ink's own ESP32-S3, numpad over Bluetooth, NS4168 speaker on the DAC pins. `synth.local`: the older DevKit board, same sources.
- **Claude tab** (`web/claude.js`): asks the Claude API from the browser (key kept there); `tools/ask.js`: from the VM, no key. Checks: `node tools/claude_check.js`, `windows_check.js`.
- **Simulator** (`tools/simulator/`): the e-ink firmware as a web page; rerun `build.sh web`.
- **Numpad keys, seven gestures each** (Setup > Buttons): `mkeys.h`. Loaded.
- **Morph** (M2 again): 7-9 follow the last chord. **Live FX** (M3, page): `livefx.cpp`, `fxpad.cpp`. Not heard.
- **Takes on the beat, undo (□ + ✕), Keep (□ + M4):** `rec.cpp`, `history.cpp`; `docs/STATUS.md`. Not heard.
- **Web page**: `web/windows.js`. E-ink-only settings: `extras.cpp`, for its menus and the page.
- **Playlists** (□ twice > Playlists; page: Load, save): saved songs one after another (In order, Shuffle, Repeat). `playlists.cpp`. On the e-ink.
- **Songs on card samples:** five, in sample slots 2-14 of the e-ink (devvm `~/loop-samples/small`); flash nearly full.
- **Songs on the SD card:** new ones go there, lists show both places (`store.cpp`, `eink/src/files/direct.cpp`). 303 and drum kits: `tools/card_kits.py`, `card_get.py HOST put DIR`; never into this public repo.
- **Case:** `case/tall.py`, e-ink upright. Print `tall_front`, then `tall_back`.
- **Upright screens** (Setup > Display > Upright, off): `docs/STATUS.md`.
- **Ensemble** (two synths, one song; off, not heard) and **Matrix synth** (older board, e-ink's visuals; case next): `docs/MATRIX.md`.

## Build and check
- E-ink board: `SPEAKER=1 sh tools/one_board/full/build.sh 192.168.0.61` builds and sends over Wi-Fi (`ota.py`: waits for 10 s of silence, refuses the older board, checks the new build started). If a build does not start: `/dev/ttyUSB0` in place of the address. `/board`: the build it runs. After menu changes: `screens.sh`.
- Older board: `python3 tools/build.py compile | usb | ota --host IP`.
- No board needed: `node tools/simulator/check.js`; `tools/one_board/full/screens.sh` (screens and keys), `padplay_test.sh`, `tools/engine_check.py [section]`, `tools/build.py linkcheck | enscheck | fxcheck`.
- On a board: `tools/one_board/full/watch.py` (restarts it), `tools/fx_cost.py`, `livefx_cost.py`, `mode_cost.py`, `tools/device_test.py HOST`, `tools/page_check.py HOST`. `/crash`: the last restarts and crash.

## Where things are
- `src/engine/` the synth, no Arduino (`mix.cpp` effects, `voice.cpp`, `modes.cpp`, `seq.cpp`, `rec.cpp`). `param_list.h`: a control is one line; its order is part of the protocol.
- `web/` the page. `build.py` stops if its copies of `protocol.h`, `k0_names.h` or the limits differ.
- `terminal.*` menus for the e-ink; `tools/one_board/full/`: `tabs.inc`, `mixer.inc`, `songs.inc`, `slicer.inc`, `help.inc`, `entry.inc` its screens, `blepad.cpp` the numpad, `padplay.cpp` chords.

## Good to know
- Read `/crash` before a load.
- Internal RAM is the tight spot (lowest about 25 KB): big buffers go through `engineBig<T>()` (`platform.h`).
- `ParamId` is one byte: 9 numbers left, and one Spare place; new ones go at the end of `param_list.h`.
- USB SysEx from the synth: at most 48 bytes, 16 queued. The K0 Max needs `chooseConfiguration` in `usb_midi_host.cpp`.
