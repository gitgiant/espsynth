# espsynth: Handoff

_Updated 2026-12-24. **Keep this file under 4 KB** (the user's rule): the present state only. Detail on each piece of work: `docs/STATUS.md` (search it, don't read it whole). Designs and measurements: `PLAN.md`. Product and parts: `docs/PRD.md`._

## Rules from the user
- Commit and push straight to main, submodules (`eink/`, `keychron/`) first. Pull first, commit your own files by path. `secrets.h` stays out of git.
- Tests are silent: send `MSG_SILENT` before notes, no `--loud`. Opening the synth board's serial port resets it (chime).
- Keep output short: logs to files, show failures only.
- Design questions one at a time, a recommended answer first. Mock-ups before screens are rebuilt.
- Every new 3MF is opened on GiantBook. Don't start prints.
- Numpad keys by their caps: ○ △ □ ✕, M1-M5.
- No need to ask before loading the e-ink board; say when it restarts and is back. `.local` names do not resolve on the VM: use the address.

## Now
- **In daily use:** the whole synth on the CrowPanel e-ink's own ESP32-S3, numpad over Bluetooth, NS4168 speaker on the DAC pins. http://eink-synth.local. `synth.local` is the older DevKit board: same sources, its own displays.
- **Mixer with effect chains** (protocol 17) is on the board; the user is trying it.
- **Claude tab** (`web/claude.js`, on the synth's page): asks the Claude API from the browser (key kept in that browser, once per address), checks the answer, Apply / Undo (the last 10, also after a reload). Sounds, level, pan and sends on any channel, tempo, patterns, the playlist, whole songs. Check: `node tools/claude_check.js` (stand-ins). `tools/ask.js` does the same from a Claude session on the VM, no key: `now`, `check`, `apply`, `undo`. Next: firmware changes by asking (needs a compiler, so not in the page).
- **New sounds** (Formant, Modal, Granular, Fold; protocol 20): on the board, not heard yet; a faster version is on main, to load and measure with `tools/mode_cost.py`. New parameters go at the end of `param_list.h`. giant has a card open on four more settings. `docs/STATUS.md`, top.
- **Visualizer** (Setup > Display, off by default; loaded, not yet judged by the user): `spectro.cpp`; `docs/STATUS.md`, "Visualizer on the e-ink".
- **Not tested since the cleanup of 2026-12-24:** the older board. Open: is the panel's 27 KB canvas in internal RAM (`esp_ptr_external_ram`)?
- **Case:** layout H, mock-up A (now 194 mm, for the speaker's cable). Speaker corner fits; DAC holder fits; next prints `onebox_case` and `onebox_back`; `docs/STATUS.md`, "One-board case".

## Build and check
- E-ink board: `SPEAKER=1 BLEPAD=1 sh tools/one_board/full/build.sh 192.168.0.61` builds and sends over Wi-Fi (`ota.py`: waits for 60 s of silence, refuses the older board, checks the new build started). No USB cable needed; `/dev/ttyUSB0` in place of the address is the way back if a build does not start. `http://192.168.0.61/board`: the build it runs. Where the shared sources differ by board they say `#if BOARD_...` (`board.h`). Run `screens.sh` after touching `terminal.cpp` or the `.inc` files.
- Older board: `python3 tools/build.py compile | usb | ota --host IP`.
- No board needed: `tools/one_board/full/screens.sh` (screens and keys, draws them), `padplay_test.sh`, `tools/engine_check.py [section]`, `tools/build.py reccheck | synccheck`.
- On a board: `tools/one_board/full/watch.py` (figures; restarts it), `tools/fx_cost.py`, `tools/mode_cost.py`, `tools/device_test.py HOST`, `tools/page_check.py HOST`.

## Where things are
- `src/engine/` the synth, no Arduino (`mix.cpp` effects, `voice.cpp`, `modes.cpp`, `seq.cpp`, `rec.cpp`). `param_list.h`: a control is one line; its order is part of the protocol.
- `web/` the page. `build.py` stops if its copies of `protocol.h`, `k0_names.h` or the limits differ.
- `terminal.*` menus for the e-ink; `tools/one_board/full/`: `tabs.inc`, `mixer.inc`, `entry.inc` its screens, `blepad.cpp` the numpad, `padplay.cpp` chords.

## Good to know
- Internal RAM is the tight spot (lowest about 25 KB): big buffers go through `engineBig<T>()` (`platform.h`).
- `ParamId` is one byte: 18 numbers left.
- USB SysEx from the synth: at most 48 bytes, 16 queued. The K0 Max needs `chooseConfiguration` in `usb_midi_host.cpp`.
- Test scripts must keep reading their WebSocket.
