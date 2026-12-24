# espsynth: Handoff

_Updated 2026-12-24. **Keep this file under 4 KB** (the user's rule): present state only. Detail: `docs/STATUS.md` (search it, don't read it whole). Designs and measurements: `PLAN.md`. Product and parts: `docs/PRD.md`._

## Rules from the user
- Commit and push straight to main, submodules (`eink/`, `keychron/`) first. Pull first, commit your own files by path. `secrets.h` stays out of git.
- Tests silent, volume stays as set (0 % when the user is away): send `MSG_SILENT` before notes, no `--loud`. Opening the synth board's serial port resets it (chime).
- Short output: logs to files, show failures only.
- Design questions one at a time, a recommended answer first. Mock-ups before screens are rebuilt.
- Every new 3MF is opened on GiantBook. Don't start prints.
- Numpad keys by their caps: ○ △ □ ✕, M1-M5.
- No need to ask before loading the e-ink board; say when it restarts. On the VM use the address, not `.local`.

## Now
- **In daily use:** the whole synth on the CrowPanel e-ink's own ESP32-S3, numpad over Bluetooth, NS4168 speaker on the DAC pins. `synth.local`: the older DevKit board, same sources.
- **Claude tab** (`web/claude.js`, on the synth's page): asks the Claude API from the browser (key kept there), checks the answer, Apply / Undo. Checks: `node tools/claude_check.js`, `node tools/windows_check.js`. `tools/ask.js`: the same from a VM session, no key.
- **Simulator** (`tools/simulator/`): the e-ink firmware as a web page, and a window of the synth's page. Rerun `build.sh web` when these change.
- **Sample loops in time, slicer** (`loopfind.cpp`, `sampler.cpp`, `slicer.inc`; `PLAN.md`, "Loops in time", "Slices"). Slicer not heard yet.
- **New sounds** (Formant, Modal, Granular, Fold): not heard yet.
- **Web page**: windows, FL Studio style (`web/windows.js`, `rack.js`). Settings only the e-ink board has: one list, `extras.cpp`, feeds its menus and the page.
- **Case:** layout H, mock-up A (now 194 mm, for the speaker's cable). Speaker corner fits; DAC holder fits; next prints `onebox_case` and `onebox_back`.
- **Ensemble** (two synths, one song): on both boards, off, not heard: waits for the speaker. `docs/MATRIX.md`.
- **Matrix synth** (the older board): e-ink's visuals; link works. Case: print next. `docs/MATRIX.md`.

## Build and check
- E-ink board: `SPEAKER=1 BLEPAD=1 sh tools/one_board/full/build.sh 192.168.0.61` builds and sends over Wi-Fi (`ota.py`: waits for 10 s of silence, refuses the older board, checks the new build started). If a build does not start: `/dev/ttyUSB0` in place of the address. `http://192.168.0.61/board`: the build it runs. Run `screens.sh` after touching `terminal.cpp` or the `.inc` files.
- Older board: `python3 tools/build.py compile | usb | ota --host IP`.
- No board needed: `node tools/simulator/check.js` (whole firmware, 1 s); `tools/one_board/full/screens.sh` (screens and keys, draws them), `padplay_test.sh`, `tools/engine_check.py [section]`, `tools/build.py reccheck | synccheck | linkcheck | enscheck`.
- On a board: `tools/one_board/full/watch.py` (restarts it), `tools/fx_cost.py`, `tools/mode_cost.py`, `tools/device_test.py HOST`, `tools/page_check.py HOST`. `/crash`: the last restarts and crash.

## Where things are
- `src/engine/` the synth, no Arduino (`mix.cpp` effects, `voice.cpp`, `modes.cpp`, `seq.cpp`, `rec.cpp`). `param_list.h`: a control is one line; its order is part of the protocol.
- `web/` the page. `build.py` stops if its copies of `protocol.h`, `k0_names.h` or the limits differ.
- `terminal.*` menus for the e-ink; `tools/one_board/full/`: `tabs.inc`, `mixer.inc`, `songs.inc`, `slicer.inc`, `help.inc`, `entry.inc` its screens, `blepad.cpp` the numpad, `padplay.cpp` chords.

## Good to know
- Restarted alone once (2026-12-24 04:31 PST, likely power): read `/crash` before a load.
- Internal RAM is the tight spot (lowest about 25 KB): big buffers go through `engineBig<T>()` (`platform.h`).
- `ParamId` is one byte: 10 numbers left; new ones go at the end of `param_list.h`.
- USB SysEx from the synth: at most 48 bytes, 16 queued. The K0 Max needs `chooseConfiguration` in `usb_midi_host.cpp`.
- Test scripts keep reading their WebSocket.
