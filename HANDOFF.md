# espsynth: Handoff

_Updated 2027-01-01. **Under 4 KB** (the user's rule): now only. More: `docs/STATUS.md`. Designs: `PLAN.md`. Parts: `docs/PRD.md`_

## Rules from the user
- Commit and push straight to main, submodules (`eink/`, `keychron/`) first. Pull first. No `secrets.h` in git.
- Logs to files.
- Tests silent, volume stays as set: send `MSG_SILENT` before notes, no `--loud`. Opening its serial port resets it.
- One design question at a time, mock-ups first.
- Every new 3MF is opened on GiantBook. Don't start prints.
- Numpad keys by their caps: ○ △ □ ✕, M1-M5.
- No need to ask before loading the e-ink board; say when it restarts. On the VM use the address, not `.local`.

## Now
- **New SD card**: 128 GB, untried.
- **In daily use:** the whole synth on the CrowPanel e-ink's own ESP32-S3, numpad over Bluetooth, NS4168 speaker on the DAC pins. `synth.local`: the older DevKit board, same sources.
- **Away from home** (`newbuild.cpp`): a phone's hotspot as second Wi-Fi; Setup > System > Update fetches songs (`songs/update/`) and firmware from the `builds` branch, which has no passwords. Hotspot untried.
- **Claude tab**: `web/claude.js` (key kept in the browser); `tools/ask.js`: from the VM.
- **Simulator** (`tools/simulator/`): the e-ink firmware as a page.
- **Numpad keys, seven gestures each**: `mkeys.h`. **Wired knobs** (IO3, 8, 9): open a setting, hold M2, turn.
- **Drum kit**: a pad is a synth drum (`drums.cpp`), a sample slot or a WAV on the card (`hits.cpp`).
- **Jam**, the 9th channel: the player's own; a song opens on it (`webOwnSpot`). Protocol 31.
- **Voice mode** (sings words, GPLv3): `sing.cpp`, `words.cpp`. **Morph** (M2 again). **Live FX** (M3, page): `livefx.cpp`, `fxpad.cpp`. Not heard.
- **Takes on the beat, undo (□ + ✕), Keep (□ + M4):** `rec.cpp`, `history.cpp`. Not heard.
- **Votes for songs** (□ + knob click up, 2 down; page: thumbs): `voteSave` in `store.cpp`; `ask.js HOST votes`.
- **Playlists** (□ twice > Playlists): `playlists.cpp`. M1 previous, M2 next, M4 play/stop.
- **SD card:** new songs go there; `tools/to_card.py` moves the old. Kits: `tools/card_kits.py`, `card_get.py HOST put DIR`, `to_card.sh` (reader); not into this repo.
- **Upright wallpapers**: `wallpaper_tall.inc`.
- **Case:** `case/tall.py`, e-ink upright. L-shaped: `thumb.py`. CYD synth: `case/cyd.py` (print `cyd_test` first).
- **Ensemble** (two synths, one song; off) and **Matrix synth** (older board): `docs/MATRIX.md`.

## Build and check
- E-ink board: `SPEAKER=1 sh tools/one_board/full/build.sh 192.168.0.135` builds and sends over Wi-Fi (`ota.py`: waits for 10 s of silence, refuses the older board, checks the new build started). `/board`: the build it runs.
- `build.sh publish`: builds without passwords, for Update to find (`tools/publish.py`).
- Older board: `python3 tools/build.py compile | usb | ota --host IP`.
- No board needed: `node tools/simulator/check.js`; `tools/one_board/full/screens.sh` (screens and keys), `padplay_test.sh`, `tools/engine_check.py [section]`, `tools/build.py linkcheck | enscheck | fxcheck`.
- On a board: `tools/one_board/full/watch.py` (restarts it), `tools/fx_cost.py`, `livefx_cost.py`, `mode_cost.py`, `tools/device_test.py HOST`, `tools/page_check.py HOST`.

## Where things are
- `src/engine/` the synth, no Arduino (`mix.cpp` effects, `voice.cpp`, `modes.cpp`, `seq.cpp`, `rec.cpp`). `param_list.h`: a control is one line; its order is part of the protocol.
- `web/` the page; its looks (Studio, E-ink dark / light): `skin.js`.
- `terminal.*` menus for the e-ink; `tools/one_board/full/`: `tabs.inc`, `mixer.inc`, `songs.inc`, `slicer.inc`, `help.inc`, `entry.inc` screens, `blepad.cpp` numpad, `padplay.cpp` chords.

## Good to know
- Read `/crash` before a load.
- Internal RAM is the tight spot (lowest about 25 KB): big buffers go through `engineBig<T>()` (`platform.h`).
- `ParamId` is one byte: 9 numbers left, and one Spare place; new ones go at the end of `param_list.h`.
- USB SysEx from the synth: at most 48 bytes, 16 queued. The K0 Max needs `chooseConfiguration` in `usb_midi_host.cpp`.
