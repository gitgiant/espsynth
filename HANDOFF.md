# espsynth: Handoff

_Updated 2026-12-26. **Keep this file under 4 KB** (the user's rule): present state only. Detail: `docs/STATUS.md`. Designs: `PLAN.md`. Parts: `docs/PRD.md`._

## Rules from the user
- Commit and push straight to main, submodules (`eink/`, `keychron/`) first. Pull first, commit your own files. `secrets.h` never in git.
- Tests silent, volume stays as set (0 % when the user is away): send `MSG_SILENT` before notes, no `--loud`. Opening its serial port resets it.
- Logs to files.
- Design questions one at a time. Mock-ups before screens.
- Every new 3MF is opened on GiantBook. Don't start prints.
- Numpad keys by their caps: ○ △ □ ✕, M1-M5.
- No need to ask before loading the e-ink board; say when it restarts. On the VM use the address, not `.local`.

## Now
- **In daily use:** the whole synth on the CrowPanel e-ink's own ESP32-S3, numpad over Bluetooth, NS4168 speaker on the DAC pins. `synth.local`: the older DevKit board, same sources.
- **Claude tab**: `web/claude.js` (key kept in the browser); `tools/ask.js`: from the VM.
- **Simulator** (`tools/simulator/`): the e-ink firmware as a page.
- **Numpad keys, seven gestures each**: `mkeys.h`.
- **Wired knobs** (IO3, 8, 9): open a setting, hold M2, turn the knob: assigned. On the e-ink, not tried.
- **Voice mode** (sings typed words, eSpeak NG, GPLv3): `sing.cpp`, `words.cpp`; on both synths, not heard. `docs/STATUS.md`.
- **Morph** (M2 again): 7-9 follow the last chord. **Live FX** (M3, page): `livefx.cpp`, `fxpad.cpp`. Not heard.
- **Takes on the beat, undo (□ + ✕), Keep (□ + M4):** `rec.cpp`, `history.cpp`. Not heard.
- **Web page**: `web/windows.js`. E-ink-only settings: `extras.cpp`.
- **Playlists** (□ twice > Playlists; page: Load, save): saved songs one after another (In order, Shuffle, Repeat). `playlists.cpp`. On the e-ink.
- **Songs on card samples:** five, in sample slots 2-14 of the e-ink (devvm `~/loop-samples/small`); flash nearly full.
- **SD card:** new songs go there; `tools/to_card.py` moves old ones. Simulator is a file too, `tools/simulator/put.py HOST`. Kits: `tools/card_kits.py`, `card_get.py HOST put DIR`; never into this repo.
- **Case:** `case/tall.py`, e-ink upright. Study: `case/thumb.py`, smaller, L-shaped, no speaker; its headphone corner is to print first.
- **Upright screens** (Setup > Display > Upright, off): `docs/STATUS.md`.
- **Ensemble** (two synths, one song; off, not heard) and **Matrix synth** (older board, e-ink's visuals; case next): `docs/MATRIX.md`.

## Build and check
- E-ink board: `SPEAKER=1 sh tools/one_board/full/build.sh 192.168.0.61` builds and sends over Wi-Fi (`ota.py`: waits for 10 s of silence, refuses the older board, checks the new build started). If a build does not start: `/dev/ttyUSB0` in place of the address. `/board`: the build it runs.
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
