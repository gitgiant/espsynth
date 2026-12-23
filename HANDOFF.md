# ESP32 web synth (espsynth): Handoff

_Updated 2026-12-22 23:09, giantbook. Last trimmed 2026-12-21. Full history: git log of this file (before commit "Handoff trimmed"), PLAN.md._

## Rules for this file
- **Keep it under about 150 lines / 20 KB.** It is read at the start of every session.
- **One entry per piece of work, at most 5 short lines:** what it is, its state (flashed? pushed? heard by the user?), what to ask the user, and a pointer (PLAN.md section, files). Designs, decisions and measurements go in PLAN.md, not here.
- **Prune when you write:** replace your own entry, do not stack "Latest" notes. Delete entries that are done and confirmed by the user, or more than about a week old with nothing open; move a lasting lesson into "Good to know" in one line.
- Shared with other sessions: edit only your own entries; pull first, commit by path.

## Standing instructions from the user
- Commit and push straight to main: espsynth, and the submodules `keychron/` (gitgiant/k0max-fw) and `eink/` (gitgiant/eink). Push submodules first. `secrets.h` stays out of git.
- **Tests must be silent:** no `--loud`, no board reset over serial (start-up chime), send `MSG_SILENT` before notes in new tools.
- **Keep the context small:** long runs to a log file, show failures only (`grep -v "^  ok" log | tail -20`); `tail -3` of builds; read files in parts; at most one or two screenshots; plans go in PLAN.md, the chat gets a few lines.
- Design questions: a grilling session, one AskUserQuestion per question, recommended answer first.
- The eink repo stays a generic terminal (knows nothing of the synth); the numpad firmware stays a general controller.
- **Two sessions in one checkout:** commit only your own files by path (never `git add -A`), pull before committing, tell the other before flashing or board tests. When another session is active, build in a worktree (`~/workspace/espsynth-wt/`), merge, push.
- Stop only processes you started. Never by name.

## Where things stand (newest first)

**One board: synth on the CrowPanel's own ESP32-S3 (2026-12-23, VM, branch `one-board`): works, DAC wired, not heard yet.** The test firmware (`tools/one_board/`: real engine and `audio.cpp`, real panel driver, no page, MIDI or files) is on the panel (MAC 7c:4f:ad:28:b8:b4, 8 MB). 24 three-saw voices, 0 late buffers with the screen idle, partial or full, Wi-Fi off or on, and in 3 minutes of changing chords with the screen never at rest. Audio core 43% + 31% on the other, the same as on the synth; the screen adds about 30 points to core 0, none to the audio core. With all audio on one core: 71%, heavy patches lose voices. Table: PLAN.md "One board".
**DAC on the 2x10 header:** BCK 15, LCK 16, DIN 17, XSMT 18, VIN 3V3, SCK and GND to GND. Left: 3, 8, 9 knobs, 19, 20 USB host, 14, 21, 38 free (no room for the matrix, OLED and number displays together).
**Restore the panel's old firmware** (backup verified): `esptool --port /dev/ttyUSB0 --baud 230400 write-flash 0 ~/esp-backups/crowpanel-7c4fad28b8b4-20261222-full8M.bin`
**Full synth on it (2026-12-23): builds, starts, 24 notes with 0 late buffers, menus on the screen.** `tools/one_board/full/build.sh PORT`; figures with `full/watch.py` (it restarts the board). Own network ESP32-Synth, http://192.168.4.1; a `secrets.h` gives it home Wi-Fi. DAC wired by the user; the chord test is back on the panel. **Ask:** is it clean, crackly or silent?
**Next:** the full synth with its menus redrawing (`watch.py 30 notes stir`) and the page open on a phone; USB MIDI, SD card and keys on it are untried.

**Teensy 4.1 test enclosure (2026-12-22, giantbook): ready to print, not printed.** `case/teensy.py` writes `case/out/teensy41.3mf`: base, snap-on lid (button tongue, LED window, card notch), tray over the pins. Pins down and free under the base for jumpers. Four ears for M3 heat-set inserts (`MOUNT`, 57 x 29 mm apart, holes right through) to screw it into a case from either side. Slices in Bambu Studio's CLI: 45 min, 17 g, no supports generated.
**Ask after the print:** does the board drop in, does the lid snap (`SNAP`, `FIT`), does the button click, does the USB plug seat. Pin tails (1.5), card socket and LED place are nominal.

**2.42" OLED (2026-12-21, giantbook).** SSD1309 on I2C beside the matrix: SDA 8, SCL 6, VCC 3V3 (not 5V before its pull-ups are measured). Own task, found when plugged in; test card, then tempo, waveform, spectrum, channel levels; follows the matrix's Source and Idle after. 600 kHz (falls to 400), 60 fps cap. `/oled?demo=1` smoothness demo, `/oled?khz=400`, `/oled?fps=30`. Flashed, seen by the user.
**Open:** tearing on moving edges (panel refresh raised to its fastest: ask if better); load with notes playing not measured; the DAC's 3V3 was unplugged to power it: needs a 3V3 splice, then check the sound. Number displays read 0 of 5 found that day: ask if unplugged on purpose. Code `src/display/ssd1309.*`, `OledOutput` in `display.cpp`.

**Smaller proof-of-concept case (2026-12-22, giantbook): waiting on the user's pick.** The `case_EP` layout is not working for the user: they want just the ESP32, numpad, 2.42" OLED and what knobs / number displays fit, no longer EP-133 size. So the e-ink, speaker, amp and strip are out of this case, and the top strip question is dropped.
**Mockups:** https://claude.ai/artifact/EYaCWtVwYcnFdEYjP9o3d3 (front and inside). A 112 x 192, 2 knobs; B 128 x 216, 4 knobs, 2 numbers; C 184 x 136, 4 knobs (recommended); D 192 x 144, 3 knobs, 3 numbers. All 48 deep. Only a flat overlap check was done, depth not modelled.
**Matched to the user's M-VAVE FM-1 (161.5 x 96.5 x 28.6), same page, lower half:** E and F are exactly its size with the numpad outside (it is 99 x 116, too big); G is its width, 136 deep, numpad inside, OLED on end (recommended for the pair). Ours stays 48 tall, the mount lifts the FM-1 19.4. Its port positions are unknown: measure before drawing the mount.
**Next:** draw the pick in `case/panel.py`. Watch: the OLED holder's screws (39.5 either side of its middle) do not fit in any of them, put them above and below; TM1637 pins must be bent back. **Ask:** should the OLED take over the e-ink's menus and Favourites (new firmware)?
- **2.25" ST7789 strip test** on that header: `eink/apps/strip_test/`, compiles; not wired, flashed or run. **Uncommitted, only on giantbook.** Wiring in its first lines. Which socket row is 3V3 and which GND is unchecked: meter before connecting. Works with the e-ink out of the case. To flash, plug the panel into the Mac; put `apps/terminal` back after.

**Control mode (2026-12-21).** The numpad drives the synth and the e-ink panel with no laptop: Fn + knob press toggles Play / Control. Pads 1-9 = the channel's Favourites, knob turns; Tab = panel menu; M1/M2 channel, M3/M4 mute/solo; Del/Bksp presets (Esc undoes); Num play, `/` record, `*` song, -/+ tempo, `.` default; lights show state. Synth (`control.*`, `favs.*`, protocol 16), numpad 0.9, panel all flashed and pushed. **Not tried on hardware:** at the last check the synth did not see the numpad at all (`MSG_K0` present 0): replug it into the board's USB port, switch on cable. Checks: `tools/favs_check.py HOST`, `page_check.py HOST --only numpad`, `keychron/test.sh`. PLAN.md "Control mode".

**SD card samples on the panel (2026-12-21).** Menu, Samples, Card / Save to card; big folders list in parts. The card holds the user's 6,319 WAVs under `/samples`. Flashed and pushed. **Ask:** load and play one with the real dial; quicker way down long folders (by letter)?; should the slot list start on the channel's own slot? PLAN.md "SD card as sample storage".

**Speaker and amp, test enclosure (2026-12-22, giantbook).** NS4168 kit (NULLLAB), one speaker and one amp in a closed box, 82 x 74 x 29, all on M3 heat-set inserts: `case/out/test_speaker_box.3mf`. The amp alone, 40 x 74 x 25: `case/out/test_amp_box.3mf` (maker's sizes, can be printed now). The speaker box came out a little too big for the speaker (user). Speaker sizes are estimates from a photo (`SPK` in `case/panel.py`: 29 x 32.2, 0.8 clear each side); the user's rough ones are 30 x 27 to 30. First fit plate printed (`case/speaker_fit.py`): opening 30.4 x 28.9 sits firmly, 30.4 right, small gap on the short side; 31 x 28 almost perfect, slightly loose, likely on the 31. **Now to print:** `case/out/test_speaker_fit2.3mf`, openings 30.4 x 28.3 and 30.4 x 28.6 (final, nothing to add). **Then** put the one that fits in `SPK` (body + 2 x `fit`; the case has the ears on the 29 sides, ask which sides they are on), with his exact depth and ear sizes; box again, then the case. Both are in `case_EP` now (`SPK_IN_CASE`), speaker top right, amp behind the e-ink: do not print the case before this box fits.
**Ask:** is the speaker's wire long enough to reach the amp (about 100 mm); which seat fits; after the new box, do the ears meet the posts and does it pull tight; amp's holes and rest. **Not done:** firmware mono mix for the speaker (at 3.3 V the amp plays left only), its 3.3 V supply. PLAN.md "Speaker and amp in the case".

**Case `case_EP` (2026-12-21, Windows PC session).** EP-133 outline, 176 x 240: speaker top right, e-ink in a slide-in band, ESP32 in the user's own holder (lid built into the face), K0 upright bottom right with an FPC USB-C inside, panel-mount USB-C power bottom left, PCM5102 jack. Not printed. Test print `case/out/test_eink_k0.3mf`: ask how it fits. **USB socket (2026-12-22): good fit for now** (user): the socket sits in the third `test_usb_in` block and stands out a little, as the flat keeper needs. **Waiting on M3 heat-set inserts (the user has none yet)**, so it cannot be assembled. Then: `usb_in_keeper.3mf` (flat, no feet; not known to be printed), two M3 x 8. **Ask then:** is the socket held tight, do plugs seat; and the inserts' real size before printing the case (holes 4.0 x 6 assumed, `INSERT`). E-ink power plan: synth 5V to the panel's P2 pad (no 5V on its header); data synth 38 → panel 18, 9 → 17, GND. Code `case/panel.py` (`layout_ep()`, `EP`); build `tools/out/cadvenv/bin/python case/panel.py`, then `git checkout` the 3MFs that did not change. PLAN.md "Case".
**Rig, risers, back panel (12-21):** walls 45 + a 3 mm back panel = 48 (6 grid units). The ESP32 moved from the face to the back panel (`back_panel()`, `case/out/case_EP_back.3mf`; its lid flush with the outside, 35 mm clear in front of its pins for the dupont wires); the back screws on with 6 M3 countersunk into heat-set inserts in short posts. Boxes join side to side with M3 into heat-set inserts (`EP["join"]`): risers `riser_EP.3mf` (EP-133, 176, with an 8 mm cheek up its left side: LEGO pins into its side holes; prints open side down) and `riser_SK.3mf` (Sidekick, 88: it is 240 x 88 x 16), case_EP's left wall. Rig 440 wide. Mockup `case/out/rig_mockup.png`. Not printed. **Ask:** insert size (holes 4.0 x 6 assumed, from `INSERT`), how the EP-133s sit on the risers, the cheeks' 168.5 gap (print `case/ref/ep133_cheek_*.stl`, not committed: license unchecked).

**Display enclosures, test prints (updated 2026-12-21 18:54, giantbook, commit 01ef5b0).** Boxes for the 2.42" OLED and 2.25" ST7789 strip, to go into case_EP's face later. v1 printed: windows and fit right (keep the openings, the border hides the boards; no glass flush in the face), click-in backs flimsy, boards loose. v2 `case/out/test_displays_v2.3mf`, pushed, **not printed or sliced**: same fronts, pocket 0.2 clear, 3 mm back on four M3 (x 8 or 10) into heat-set inserts beside the board (the OLED's own holes are too near its glass). Code `case/panel.py` `DISPLAYS`, `display_boxes()`; PLAN.md "Case".
**Next:** user pulls on the desktop and prints v2; if it holds, put the shell's block on the back of case_EP's face (about 61 mm free left of the K0: either display only fits on end, or something moves). **Ask:** insert size (M3, hole 4.0, up to 6 long assumed, `INSERT`); do the boards drop in and sit tight?
**giantbook access:** `ssh desktop` refuses this Mac's key (user must add `id_ed25519.pub` there), so files go by git. Over SSH the keychain is locked and https pushes fail: `git push git@github.com:gitgiant/espsynth.git main` works. `display.cpp` has uncommitted changes here from before this session, not ours: leave them.

**Drum kit and tempo sync (2026-12-20).** Flashed, protocol 15; nobody has heard it. **Ask:** drum kit (levels, decay, choke), Swing and 3/4 or 7/8 by ear, LFO and echo Sync, MIDI clock both ways with their gear (clock out never checked). PLAN.md "Drum kit and tempo sync".

**Number pad settings on page and panel (2026-12-19/20).** Numpad and Chords rows on the page, Number pad menu on the panel (`k0.cpp`, `web/k0.js`). Checked on the real numpad. **Ask:** how the menus feel with the real dial.

**E-ink terminal (2026-12-19).** The synth (`terminal.cpp`) describes its menus to the panel; presets load from the panel. The cable is not wired: development runs through the relay (below). **Ask:** press each key on the panel; wire the three data wires, then drop the relay. PLAN.md "E-ink terminal".

**Displays (2026-12-19).** MAX7219 matrix: 17 modes, Shuffle, fake grey (Shades), Peek. **On hold:** first ask whether fake grey reads as grey (Sweep, 4 and 8 shades), then the new modes. Five TM1637 number displays and knobs: firmware done, nothing wired, dropped from the case. **Ask:** TM1637 dot kind or colon kind. PLAN.md "Displays".

**Older, waiting on the user's ears:** Browser output (Mixer, Output, Browser On), reverb types, MIDI learn with a real controller, the 55 presets, DAC sound since the pads were soldered, Sampler, Song tab, automation, recording, piano roll 4b-4d by hand.

## To do / known gaps
- `page_check.py` on this Mac fails a few known checks (automation put back, run dry, 8 shades, smooth shades CPU); not looked into.
- `device_test.py`: CPU section 70.5% against a 70% limit on this board; MIDI checks need a COM port (none from the Mac).
- Midi import: a one-pattern song gets no playlist clip. Songs do not carry samples. Current song name lost on restart.
- A page that stops reading can stall the web loop about 10 s (the board should skip a full socket).
- Possible CPU savings: inserts as jobs on either core.

## Running it (this Mac)
- Board: http://192.168.0.217 (synth.local may not resolve). Flash: `tools/build.py ota --host 192.168.0.217` (or `usb`). Python: `tools/out/venv/bin/python` (websockets, numpy).
- `display.cpp` holds the other session's ("ko") uncommitted tick readout, which is in the board's firmware: build with it, never commit it.
- Numpad: `cd keychron && ./build.sh flash` (plugged into the Mac); `.venv-tools/bin/python tools/k0.py identify`. If the build fails on stale deps: `rm -rf qmk_firmware/.build/obj_keychron_k0_max_midi`.
- E-ink panel: `/dev/cu.usbserial-1130`. Build `cd eink && arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB,UploadSpeed=230400 --library . --build-path build apps/terminal`; upload with the same fqbn and build path and `-p` (stop the relay first). Relay: `nohup tools/out/venv/bin/python tools/eink_relay.py 192.168.0.217 /dev/cu.usbserial-1130 &` (check `pgrep -f eink_relay`). `eink/tools/eink_host.py key|shot|log` while it runs. `tools/terminal_check.py HOST` needs the relay stopped.
- Pushing: if `gh` auth has expired, push over SSH (`git push git@github.com:gitgiant/<repo> main`).
- Opening the board's serial port resets it (chime): use `dtr=False, rts=False`.

## Running it (Windows PC, WSL)
- Folder `C:\Users\giant\Desktop\esp32\esp32synth`; use `python.exe` (Windows Python) for tools; board on COM12. CAD venv `tools/out/cadvenv`; Bambu Studio's CLI can slice a 3MF to check it (`--slice 1 --export-3mf`). Never `taskkill /IM python.exe`.

## Reference
- **Board:** ESP32-S3, 16 MB flash, 8 MB PSRAM, MAC 68:9d:d2:c3:1c:4c. USB-OTG pad bridged: the native port is a USB MIDI host (the numpad plugs in there); never power COM and plug the native port into a computer at once. COM port: flashing, logs, power.
- **Pins:** all in `pins.h` (the page's Pins tab draws them). DAC PCM5102A on 3V3: BCK 15, LCK 16, DIN 17, XSMT 12 (soft mute). Matrix MAX7219 on 3V3: DIN 13, CS 14, CLK 21. OLED on 3V3: SDA 8, SCL 6. Knobs: wipers 2, 3, 5, 10, 7. TM1637: CLK 42, DIO 11, 18, 47, 1, 4. Amp (not wired): 41, 40, 39. Panel link: TX 38, RX 9.
- **Code:** `src/engine/` (synth, no Arduino), `param_list.h` (every parameter; add a control with one line), `web.*`, `store.*`, `protocol.h` (bump `PROTOCOL` in `web/app.js` with it), `terminal.*` (panel host), `k0.*` (numpad), `control.*`, `favs.*`, `web/` (page, joined in the order in `tools/build.py`). Checks: `tools/engine_check.py`, `tools/device_test.py HOST`, `tools/page_check.py HOST [--only x]`.

## Good to know
- Keep new tables and buffers in PSRAM: internal RAM starves Wi-Fi intake.
- USB SysEx from the synth is limited to 48 bytes, the send queue to 16 messages.
- The K0 Max needs the `chooseConfiguration` callback in `usb_midi_host.cpp` to attach: keep it.
- Test scripts must keep reading their WebSocket (heartbeat drops a silent one after 10 s); at most 5 pages at once.
- Shimmer reverb feedback has little margin (0.12 runs away).

## About the user
New to electronics, has a multimeter: remind them to measure on DC volts and keep the red probe out of the 10A jack.
