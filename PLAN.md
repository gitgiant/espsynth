# Synth v2 plan (agreed 2026-12-09, revised 2026-12-09)

A multi-channel groovebox on the ESP32-S3: 8 synth channels, an FL-style piano roll and playlist, played back by the board itself.

## Decisions
| Topic | Choice |
|---|---|
| Synthesis modes | One per channel patch: **Analog** (upgraded), **FM** (4 operators, selectable algorithms, an envelope per operator), **Wavetable**, **Pluck** (Karplus-Strong) |
| Oscillators | 3 per voice: wave, octave, semitone, fine, level, pan, pulse width. Unison 1-4 with detune/spread. Polyphony shrinks as unison grows |
| Analog extras | PWM, oscillator sync, ring mod, noise, sub oscillator |
| Modulation | Mod matrix: 2 LFOs, 2 mod envelopes, velocity, mod wheel. Any source to any destination, 8 slots |
| Channels | 8 channels, each with its own patch and pattern data. One shared voice pool, rendered on both cores |
| Mixer | FL-style: per-channel volume, pan, mute/solo, insert effects (drive, chorus, EQ, compressor), and sends to the shared reverb and delay |
| Wavetables | About 16 built-in generated tables, plus WAV import (single-cycle or Serum-style 2048-sample frames), stored in PSRAM |
| Sequencer | Runs **on the ESP32** with sample-accurate timing; the page uploads the data |
| Piano roll | FL mouse controls (left draw/move/resize, right-click delete, Ctrl-drag select, Alt bypasses snap, wheel scroll, Ctrl+wheel zoom), with touch equivalents (tool switcher, long-press delete, pinch zoom). Plus: velocity/pan/fine-pitch lane, slide notes and portamento, mono/legato mode, and a tools menu (quantize, swing, chop, arpeggiate, strum, randomize, ghost notes) |
| Playlist | Pattern clips and automation clips on tracks. Automation clips can control any mod-matrix destination or mixer control |
| Saving | Patches and songs in the board's flash (LittleFS). MIDI file import/export |
| Layout | Tabs: Channels / Synth / Piano Roll / Playlist / Mixer, with a transport bar always visible. The look is our own; only the controls follow FL |
| Devices | Computer (mouse) and phone/tablet (touch) |

## Revisions (2026-12-09 review)
These change or add to the decisions above. Where they conflict, this section wins.

| Topic | Change | Why |
|---|---|---|
| Stereo | The engine is mono per voice; pan happens once, at the channel mixer. Per-oscillator pan and unison spread are dropped until the board has stereo output | The single MAX98357A plays left+right summed to mono, so every pan control in the original plan is inaudible today, and stereo voices cost CPU. A second MAX98357A (about $3, shares the 3 I2S wires, SD pin picks the side) makes the mixer pan, chorus and reverb stereo with no firmware redesign |
| Filter | Each voice gets its own filter (low/band/high-pass, 12 dB, optional 24 dB low-pass), with a filter envelope and key tracking. Cutoff is a mod-matrix destination | The original plan never mentions a filter. Today's filter is one shared filter after all voices are mixed, which cannot work with 8 channels or per-note envelopes |
| Parameters | One parameter table (id, name, range, curve, default, smoothing) is the only definition of every control. The page UI, the wire protocol, mod-matrix destinations, automation, MIDI CC mapping and the save format are all driven from it | Today every parameter is hand-written in four places (`Params`, `setParam`, the page's `KNOBS`, the page's `state`). At about 80 parameters x 8 channels that does not scale |
| Source of truth | The board holds the state. A page that connects downloads it; edits are sent as small changes and echoed to other open pages | Today the page pushes its own defaults on connect (`sendAll`), so opening the page on a second device resets the sound. With songs stored on the board this would destroy work |
| Protocol | Binary WebSocket messages with a version byte: parameter set, note, pattern edit (add/move/delete note), transport, state dump, meter/playhead | `sscanf` text is too slow and loose for pattern data. Pattern edits go as diffs so editing during playback never re-uploads a whole pattern |
| Rendering | Block-based: each voice renders 32 samples at a time into a channel buffer; envelopes, LFOs and the mod matrix update once per block (about 1.4 kHz) with ramped gains | Per-sample modulation of 8 slots x every voice is the biggest avoidable CPU cost. Budget: about 5,400 CPU cycles per sample per core at 44.1 kHz |
| Two cores | Core 1 owns the block. Voices go on a shared list; a helper task on core 0 takes voices from the same list while core 1 also works through it | A fixed split stalls the whole block when Wi-Fi holds core 0. With a shared list, a busy core 0 just means core 1 does more |
| Drums | Phase 1 presets include synthesized drums (noise, pitch envelope via a mod envelope). Phase 3 adds a fifth mode, **Sampler** (one-shot WAVs in PSRAM), reusing the WAV import | A groovebox with no drum source. Sample playback is the cheapest voice type there is |
| Saving | Patch save/load moves to phase 1. The page can also download and upload patches and songs as files | A 4-mode patch editor with no way to keep a patch is painful to test, and files on the PC are the backup if the board is reflashed |
| Editing | Undo/redo, copy/paste and keyboard shortcuts in the piano roll and playlist (kept in the page) | Missing from the plan; a piano roll is not usable without them |
| MIDI routing | MIDI channels 1-8 play synth channels 1-8; the page keyboard plays the selected channel. Recording live playing into a pattern is phase 4a | Today the MIDI channel is ignored |
| Sequencer format | 96 ticks per quarter note. Patterns up to 64 bars. A song's notes and automation live in RAM as fixed arrays; a new version is built beside the old one and swapped in at a block boundary | Needed before phase 2 so the page and firmware agree, and so the audio task never reads half-written data |
| Playhead | The board sends position and CPU/voice meters about 20 times a second; the page animates between updates | |
| Code layout | Engine in plain C++ files with no Arduino includes (`engine/`), so it also builds on the PC to render WAV files and time the code. Page kept as separate `.html/.js/.css` and packed into a gzipped header by a script. Build settings in `sketch.yaml` | The single 409-line `.ino` and the raw-string page will not survive a 10x growth. PC builds let most DSP bugs be found without flashing |
| Build settings | FQBN must add `PSRAM=opi`, `FlashSize=16M` and a custom partition table (2 x 3 MB app slots for OTA, about 9 MB LittleFS). Add Wi-Fi OTA updates | The current build command leaves PSRAM off, so the wavetable/sample plan would fail at the first allocation. Verify PSRAM type on first boot (`ESP.getPsramSize()`) |
| Output | Master limiter before the soft clip; each channel has headroom of 12 dB | Eight channels into one soft clipper will distort constantly |

## Phases (flash and test after each)
Each phase ends with numbers, not just "it works".

0. **Foundations (no new sounds), done 2026-12-09:** git repository with `secrets.h` ignored; split files; `sketch.yaml` with PSRAM, 16 MB flash, partitions, OTA; page build script; parameter table; binary protocol with state download on connect; block rendering; CPU and underrun meter on the page. *Done when:* the current synth sounds the same, two pages stay in sync, and the meter shows the cost of one voice. That figure sets the polyphony targets for everything after.
1. **Engine**
   - 1a. **Done 2026-12-09.** 8 channels, per-voice filter and filter envelope, mixer volume/pan/mute/solo, reverb and delay sends, MIDI channel routing, patch save/load. *Done when:* 16 voices play under 60% CPU with the page open, with no underruns in 10 minutes. *Result:* 16 saw voices on 8 channels for 10 minutes: 32% average, 43% highest 0.1 s average, 0 dropouts (see Measurements).
   - 1b. **Done 2026-12-09.** Analog upgrade (3 oscillators, unison, PWM, sync, ring mod, noise, sub) and the mod matrix. *Result:* 16 three-saw voices at 51%; every sound check in `device_test.py` passes; the page is checked by `page_check.py`; 10-minute soak 52% average, 0 dropouts (see Measurements).
   - 1c. **Done 2026-12-09.** FM (4 operators, 8 algorithms, feedback, an envelope per operator), Pluck and Wavetable (16 built-in tables) modes, each with page controls and presets. *Result:* all checks pass on the PC (`engine_check.py`) and on the board (`device_test.py`, `page_check.py`); every case stays under 60% CPU (see Measurements). Nobody has listened to any of it yet.
   - 1d. **Done 2026-12-09.** Insert effects (drive, EQ, compressor, chorus) per channel, a second audio thread on core 0, and voice stealing by the clock. *Result:* 24 voices (was 16); 24 three-saw voices at 45.5% of the audio core plus 31% of the other; every check passes on the PC and the board; 10-minute soak with 24 voices: 46.4% average, 0 dropouts (see Measurements).
2. **Piano roll** and the on-board pattern sequencer (transport, tempo, loop, note lane, slides, tools, undo). *Done when:* a pattern loops for 10 minutes with zero timing drift against a metronome track and survives edits while playing. In three steps:
   - 2a. **Done 2026-12-09.** The sequencer on the board (16 patterns, tempo, play/stop, loop), the protocol for pattern edits, patterns saved in flash, the transport bar and a piano roll that draws, moves, stretches, selects and deletes notes with mouse and touch. *Done when:* the 10-minute check above passes (`device_test.py --seq-soak 600`), and a PC render shows no drift over two minutes. *Result:* both pass; 10 minutes with 120 edits while playing: ticks and samples never more than one tick apart, 0 dropouts (see Measurements). Nobody has listened yet.
   - 2b. **Done 2026-12-09.** The note lane (velocity, pan, fine pitch), slide notes, glide (portamento), and Mono / Legato play modes. *Result:* 18 new PC checks (pitch within a cent, slide and glide half way in pitch half way in time, mono and legato envelopes) and 5 new board checks pass, with the page check driving the lane and the Slide button; CPU figures unchanged; the 10-minute `--seq-soak 600` passes again (ticks within 1 of samples, 2662 notes against 2664, 0 dropouts). See Choices made in 2b. Nobody has listened yet.
   - 2c. **Done 2026-12-09.** Tools (quantize, swing, chop, arpeggiate, strum, randomize), undo/redo, copy/paste/duplicate, keyboard shortcuts, a Ghosts toggle. All in the page; the firmware and protocol did not change. *Result:* `page_check.py` drives every one of them with keys and the Tools panel on the board (19 new checks) and a reload shows the board holds what the page showed after undoing; `device_test.py` passes unchanged. See Choices made in 2c. **Phase 2 is done.** Nobody has listened yet.
3. **Playlist** (done 2026-12-09), automation clips, song saving, MIDI file import/export, WAV import, Sampler mode. In four steps:
   - 3a. **Done 2026-12-09. The playlist.** Pattern clips on 16 tracks, played by the board in Song mode (the transport's Pattern / Song switch). A clip plays its pattern from an offset for its length; a clip longer than its pattern repeats it (a 1-bar drum pattern drawn over 16 bars plays 16 times). Clips and tracks can be muted. The song loops at its end (the last clip's end, in whole bars). Edits while playing, saved in `/song.bin` with the patterns. The page: a Playlist tab with the piano roll's mouse, touch and keys (draw the selected pattern, move, stretch from either end, select, delete, copy and paste, undo), track mute, a ruler for where Song play starts. Double-clicking a clip opens its pattern in the piano roll. *Done when:* on the PC, a song of clips plays every note at the same samples as the same notes put in one pattern by hand (repeats, offsets, overlapping clips on several tracks, the song loop), and on the board 10 minutes of Song mode with a clip moved every 5 s keeps ticks within one of samples with 0 dropouts. *Result:* the PC check passes; on the board the soak was cut to 2 minutes at the user's request (`--song-soak 120`): 25,586 ticks in 5,302,464 samples (120.2 s on both clocks), 527 notes, 24 clip moves while playing, CPU 11.4%, 0 dropouts.
   - 3b. **Done 2026-12-09. Automation clips.** A clip on a track that moves one parameter (any patch, mixer or global control of a chosen channel) along a line of points, at block rate through the parameter's own smoothing. After a clip ends the parameter stays where the clip left it (as FL Studio). The page draws and edits the points in the playlist (a clip editor under the tracks). *Done when:* on the PC a cutoff ramp in a clip lands on the expected value at each point (within 1%), and on the board the page's knob follows the clip while it plays. *Result:* `engine_check.py automation`: the target follows the line to 0.00001 and the smoothed value lands within 1% at every point, repeats included; nothing moves before the clip; the value holds after it. On the board (`device_test.py` "Automation"): 30 knob values in 3 s, rising, within 0.008 of the line; the cutoff stays put after Stop. `page_check.py`: the editor's mouse controls, Draw, and channel 8's Cutoff knob following on the page.
   - 3c. **Done 2026-12-09. Songs as files.** A song is the patterns, the playlist, the automation, the tempo and all 8 channels' patches and mixer settings. Named songs saved on the board (New / Save / Load / Delete), and downloading and uploading songs and patches as files to the PC. MIDI files: import (each MIDI track or channel becomes a channel's notes in a pattern, or clips in the playlist for a long file) and export (a pattern, or the whole song). Mostly page work. *Done when:* a song saved, loaded back and played renders the same notes; a MIDI file exported and imported again gives the same notes; a MIDI file from another program (a DAW export) imports with the right timing. *Result:* on the board (`device_test.py` "Songs and files", `--only files` runs just that): a song saved, New, loaded back downloads byte for byte the same as before it was saved (patterns, playlist, automation, tempo, patches, mixer), so it plays the same notes; uploads are checked (cut short, not a song, bad name: refused); patch files download and upload. In the page (`page_check.py`): 300 notes on three channels written as a MIDI file and read back are the same notes and tempo; Windows' own `town.mid` (format 1, 384 ticks a beat, 11 tracks) reads with all 2121 notes at the tick, length, key and velocity an independent reader (`tools/smf.py`) gives; imported for real it reaches the board and stays across a reload; `onestop.mid` (4 minutes, tempo changes) goes into 2 patterns with 2 clips that play every one of its notes at the right place.
   - 3d. **Samples. Done 2026-12-09.** WAV upload to the board (stored in LittleFS, played from PSRAM): 16-bit or 8/24/32-bit, mono or stereo, any rate (resampled on the board). A fifth patch Mode, **Sampler**: the sample, its root key, start and end, loop on or off, one-shot or held. Imported wavetables (single-cycle or 2048-sample frames) alongside the 16 built-in ones. *Done when:* a sample played at its root key comes out sample for sample as it went in (scope snapshot), other keys are in tune within a cent, and the cost of a sampler voice is measured (expected well under an analog voice). *Result:* on the PC (`engine_check.py sampler`, `imported`): the output at the root key is the WAV file sample for sample (residual -72 dB after a gain, the limit of 16-bit output), A2 to A6 in tune to 0.00 cents, 8/16/24/32-bit, float, stereo and 22.05 to 96 kHz files all play at their own pitch and level. On the board (`device_test.py --only samples`): a scope snapshot is the uploaded noise sample for sample (residual -70.7 dB), in tune to 0.00 cents, a download gives back the same samples, a sound survives a restart; a sampler voice costs 1.23% of the core against 1.58% for a one-saw analog voice (24 voices: 29.5% against 33.5%). Imported tables: a 64-frame file gives the right 8 frames; no aliasing (-49 dB, the built-in tables' limit is -45). An imported table survives a restart (serial log "Wavetable User 3", and it plays a saw's harmonics after the restart). `page_check.py` drives the Wavetable box's Import and Clear (148 checks, all passing).
4. **Recording and FL-style piano roll** (planned 2026-12-09 with the user, by questions; personal use, solo). Recording first, then the roll in small page-only steps.
   - 4a. **Done 2026-12-09, on the board** (protocol 10). `device_test.py` 178 checks pass, `--only rec --rec-soak 120`: MIDI notes land -0.6..+1.3 ms from where they were sent, each within 0.9 ms of that; page notes sent up to 80 ms late land within 0.2 ms; 2-minute overdub 242 notes, none lost, 0 dropouts, 61 groups in 60 passes; knob sweep plays back in both modes; Song-mode take gets a new pattern and a clip cut to its bars. `page_check.py` passes (three runs in a row). Fixed on the board: the board now keeps a page's stamp up to 100 ms ahead of its own clock (it used "now", which put notes early by the page's clock-sync error); a page's own unsent knob change is no longer overwritten by an automation move crossing it (that sent the stale value back to the board); "bpm" is hidden on phones (Rec made the row 2 px too wide). See Choices made in 4a. **Recording.** A Record button (and key) next to Play. Sources: USB MIDI on the board (and `midi_bridge.py`), the page keyboard (A W S E D ... and the on-screen keys), and knob moves. The board records: a MIDI note is stamped at the sample it arrived; a page note carries the page's time so the board can take off the Wi-Fi lag (work out how: the page knows the playhead it was sent, about 10 a second). **Overdub**, the loop keeps going, each pass adds on top; one pass is one undo step in the page. **Raw timing** (no quantize while recording; Ctrl+Q and the Tools panel afterwards). **Metronome** click on each beat while recording, made by the board into the master output only (not saved; obeys MSG_SILENT so the checks stay quiet). **One-bar count-in** with clicks before capture starts. **Pattern mode:** notes go into the shown pattern, on the selected channel. **Song mode:** recording makes a new pattern and places it as a clip covering the recorded time, on the first free track at that point (FL's playlist recording). **Knob moves** become automations (one per knob, 3b's kind) with clips on the playlist under the pattern / at the recorded time; and **automation clips now also play in Pattern mode** when a clip sits under the playing pattern on the playlist (today they do nothing there), so recorded knob moves are heard. Held notes at loop end: cut at the loop end and continue as a new note from the start (decide in 4a). *Done when:* a MIDI note played on the board's USB lands within 1 ms of where it was played (a test sends timed notes over the serial MIDI port and compares), page notes within 10 ms; a 2-minute overdub loop with notes added each pass loses nothing; metronome and count-in are silent under MSG_SILENT; a recorded knob sweep plays back in Pattern and Song mode.
   - 4b. **Done 2026-12-09, on the board** (protocol 11). `page_check.py` drives every part with the mouse (12 new checks, `tools/pc_roll4b.py`), `engine_check.py record` has a Loop region section (5 checks), `device_test.py` passes unchanged. See Choices made in 4b. **Hearing and moving around the roll.** Alt + right-drag scrubs: every note under the pointer plays as it passes, and the play marker follows. A note sounds when added, clicked, or dragged to a new key. The key strip at the left plays notes on click and drag. Clicking the bar numbers moves the play marker (also while playing); dragging there sets a loop region. Zoom as in FL: Ctrl + wheel sideways (have), Alt + wheel up and down (new; Alt + wheel is the FL vertical zoom per RouteNote's list, check it).
   - 4c. **Done 2026-12-09, on the board** (page only; firmware and protocol unchanged, still 11). `page_check.py` drives every part with the mouse and keys (23 new checks, `tools/pc_roll4c.py`; `page_check.py HOST --only 4c` runs just those); the full `page_check.py` (193) and `device_test.py` pass. See Choices made in 4c. **Editing.** Shift + drag on a note copies it (or the selection) and leaves the originals. Shift + left-drag on empty space paints notes, one per grid step. Slice tool (FL: C picks it; drag a line across notes to cut them). New notes take the length and velocity of the last note touched. Double-click a note: a properties box (start, length, key, velocity, pan, fine pitch, typed). Chord stamp (pick a chord; a click places all of it). Humanize in the Tools panel, next to Quantize (small random timing and velocity changes; a named preset of Randomize).
   - 4d. **Done 2026-12-10, on the board** (protocol still 11: the note flags byte already carried unknown bits). `engine_check.py notes` (2 new checks), `page_check.py` (29 new checks, `tools/pc_roll4d.py`; `--only 4d`), `device_test.py`. See Choices made in 4d. **Seeing more.** Ghost notes tinted in their channel's color; double-click one to jump to its channel. Scale highlight: a root and scale, rows outside it shaded, an option to lock new notes to it. Note names on notes wide enough, and brightness from velocity. Muted notes (a note flag: drawn grey, not played; FL's mute tool is T, check it).
   *Not wanted (asked):* Legato / Flip / Limit keys. *Check before building 4b-4d:* FL's exact mouse and keys for each, from Image-Line's manual (keyboard and mouse shortcuts page, piano roll page) so they match FL.

## Measurements (phase 0, 2026-12-09)
From the board's own meter, as a share of one core at 44.1 kHz. Run `python tools/device_test.py` to repeat.

| What | Cost |
|---|---|
| Effects on the mix (filter, echo, reverb, clip) | 13% |
| One voice (2 oscillators), sine | 0.7% |
| One voice, triangle | 0.75% |
| One voice, saw | 1.6% |
| One voice, square | 2.8% |
| 12 square voices, total | 47% average, 87% worst block, no dropouts |

What this means for phase 1:
- A saw or square oscillator computed with PolyBLEP costs 2 to 4 times a table lookup (about 0.8% and 1.4% each, against 0.35% for sine). **Analog saw, square and pulse should read band-limited tables** (the wavetable oscillator), keeping PolyBLEP only for oscillator sync. A 3-oscillator voice then costs about 1.5 to 2% with its filter, so the 1a target of 16 voices under 60% fits on one core.
- The reverb is most of the 13%. It runs once for the whole synth, so it does not grow with channels.
- Worst blocks run about twice the average (interrupts and Wi-Fi land inside them). Budget voices against 50% average, not 100%.

## Measurements (phase 1a, 2026-12-09)
Same meter, 16 voices, 8 channels, filter per voice. Run `python tools/device_test.py <ip> --soak 600` to repeat.

| What | Cost |
|---|---|
| Idle (mixer, echo, reverb, limiter) | 7% |
| Mixer and effects with all 8 channels sounding | 10.5% |
| One voice (2 oscillators + 12 dB filter): triangle / sine / saw / square | 1.0% / 1.3% / 1.3% / 2.0% |
| One voice, square with the 24 dB filter | 2.4% |
| 16 saw voices, total | 32% average, 35% worst block in a normal second |
| 16 square voices, total | 42% (24 dB filter: 49%) |
| 10-minute soak, 16 saw voices, chord changed every 4 s | 32% average, 43% highest 0.1 s, one block at 85%, 0 dropouts |
| Saving a patch (255 bytes) / all settings (2.8 KB) | 65 ms / 55 to 120 ms of faded-out sound; the settings write was late for 4 audio buffers once |

What was learned:
- **Run the render code from RAM.** Code normally runs from flash through a small cache, and the web server on the same core pushes the audio code out of it between blocks. Marking the render functions `ENGINE_HOT` (IRAM) cut the worst block from about twice the average to a few points above it, and every figure by 2 to 3 points. New hot loops must be `ENGINE_HOT` or `ENGINE_INLINE` (see `platform.h`). This replaces the phase 0 rule "budget against 50%": the average can now go to about 70%.
- **No divisions and no `fminf`/`fmaxf` in per-sample code.** The FPU has no divide, and those two are real function calls. Removing them from the clipper and the echo, and running the reverb one delay line at a time over a block, took idle from 17% to 7%.
- A voice costs more than phase 0 guessed: about 1.3% with 2 oscillators and a filter, of which a table oscillator is about 0.3% and the filter about 0.5%. A 3-oscillator voice (1b) will be about 1.7%, or 2.7% with all three on square. Square is two saw reads (ready for pulse width in 1b); a separate square table would halve it if needed.
- Internal RAM was the tight resource (76% used by globals before the 72 KB echo line moved to PSRAM; now 54%, about 105 KB free at run time). Delay lines read in order are fine in PSRAM.
- Flash writes do stall the audio now and then (4 late buffers in one of five writes), so every write goes through `audioQuietBegin/End`, which fades the sound out for the write. Settings save themselves only after 3 s of silence.

Choices made in 1a that later phases should know:
- Parameters have three kinds in `param_list.h`: `P` patch (per channel, saved in patches), `M` mixer strip (per channel), `G` global. Echo and reverb are shared; channels have send levels.
- Pan keeps left + right constant, so it is inaudible on the single mono amp. Revisit the pan law when a second amp arrives (hard left is +6 dB on that side today).
- Limiter threshold is full scale, release 150 ms, then a cubic soft clip.
- USB/serial MIDI channel n plays synth channel n (1 to 8). A controller on the page (Web MIDI) plays the selected channel.

## Measurements (phase 1b, 2026-12-09)
Same meter. `python tools/device_test.py <ip>` repeats all of it. The sound itself is checked from snapshots of the board's output (message `MSG_SCOPE`, 4096 samples), so the checks need nobody listening.

| What | Cost |
|---|---|
| Idle | 7% |
| One voice, 2 oscillators: triangle / sine / saw / pulse | 1.7% / 2.05% / 2.05% / 2.65% (1a: 1.0 / 1.3 / 1.3 / 2.0) |
| 16 voices, 2 x saw / 2 x pulse | 44% / 53% |
| 16 voices, 3 x saw | 51% average, 54% worst block |
| 3 x saw with the 24 dB filter, 16 voices | 59% |
| 3 x saw with all 8 matrix slots used, 16 voices | 55% |
| Saw + synced saw, 16 voices | 48% |
| 2 x saw + ring, 16 voices | 51% |
| 3 x pulse (budget leaves 12 voices) | 52% |
| 3 x saw, unison 4 (budget leaves 6 voices) | 52% |
| 3 x pulse, unison 4 (budget leaves 3 voices) | 40% |

Sound checks that pass: pitch (octave, semitone, fine) within a cent; saw harmonics 1/n with everything off the harmonics 53 dB down; pulse at 50% and 25% has the right harmonics missing; triangle; sub at half the pitch; noise flat; ring gives the sum and difference; a synced saw, pulse and sine repeat at oscillator 1's pitch with 41 to 48 dB of cleanliness; unison spreads the fundamental; matrix routes from velocity, wheel, envelope and LFO to pitch, oscillator 2 pitch, volume, cutoff and pulse width land where the arithmetic says.

What was learned and chosen:
- **A voice costs about 0.75% more than in 1a before any new feature is used** (2 saws: 1.3% to 2.05%). That is the price of the per-voice matrix, two more envelopes, and pitch, level and width all ramping across the block. Not yet looked at for savings; the first thing to try is skipping the ramps when start and end are equal.
- **Voice count is set by a budget, not a fixed number** (`OSC_BUDGET` = 96 in `engine.cpp`). A voice costs 2 plus 1 per table read per sample (pulse and a synced oscillator count 2; unison multiplies). Over budget, voices already releasing are faded out first (4 ms), then the oldest. With today's figures the budget holds every case at 40 to 59%, so it could be raised to about 110; left alone until the soak has run.
- Unison stacks the oscillators inside one voice (one filter), not several voices. Copies start at random phases, except the first, which starts at 0 so drums are the same every hit.
- Sync is oscillator 2 only, worked out directly with PolyBLEP steps (its output runs one sample late). Everything else reads tables.
- LFOs are per channel when "Restart: Never" (a chord's vibrato moves together) and per voice when "Each note".
- Matrix amounts: pitch is squared (10% = half a semitone, 50% = one octave, 100% = four octaves); cutoff +/-8 octaves; pulse width +/-50%; levels and volume +/-100%. Source "LFO 1 x Wheel" exists so the wheel can bring vibrato in; slot 1 does that by default.
- The mod wheel is a parameter (`modWheel`, CC1, per channel), shown as a slider on the page and not saved. CC1 no longer moves the cutoff.
- `updateChannel` runs on the audio thread in every block while a knob glides, so it is split: STEP parameters (which need `expf`/`powf`) are redone only when one changed; the SMOOTH part uses `fastExp2` and plain arithmetic.
- Names starting `DST_` clash with a system header (`sys/time.h`); the matrix enums are `MS_` / `MD_`.
- The settings file stores only values that differ from the default (88 parameters x 8 channels would be 11 KB). Patch files store everything. Old files' `wave` and `detune` lines are still read.
- Globals now use 59% of internal RAM (1a: 54%).

## Measurements (phase 1c, 2026-12-09)
Same meter (`python tools/device_test.py <ip>`, which is silent now). The 1b figures are unchanged.

| What | Cost |
|---|---|
| FM, 2 operators, 16 voices | 56% (2.8% a voice) |
| FM, 4 operators in a row with feedback (budget leaves 9 voices) | 59% (5.3% a voice) |
| FM, 4 carriers (9 voices) | 46% (3.8% a voice) |
| Pluck, 16 voices | 41% (1.8% a voice) |
| Wavetable, 3 oscillators, position at rest on a frame (12 voices) | 45% (2.8% a voice) |
| Wavetable, 3 oscillators, between two frames (12 voices) | 55% (3.7% a voice) |
| Wavetable, 8 channels each sweeping a different table (12 voices) | 58% average, one block at 94%, 0 dropouts |
| Working out the wavetables at start-up | 2.8 s (the board answers that much later after power-on) |
| Internal memory free at run time | 80 KB (1b: about 105 KB); globals 60% |
| 10-minute soak of 1b's engine (16 three-saw voices) | 52% average, 53% highest 0.1 s, one block at 96%, 0 dropouts |

Sound checks that pass on the PC: FM sidebands match the Bessel figures within 2%, every algorithm's carriers and routes, feedback, operator envelopes; a plucked string is within 1.5 cents from E1 to E7 at any damping, fades in the time the Decay knob says for any note, and leaves nothing behind; wavetable frames are in tune within 0.1 cent, within a factor 1.4 of each other in loudness, blend between frames, sweep without clicks and alias no more than the analog saw. On the board a snapshot check for each mode agrees.

## Choices made in 1c (2026-12-09)
- A patch has a **Mode** (Analog, FM, Pluck, Wavetable). The mode only replaces where the sound comes from: the filter, amp envelope, matrix, LFOs and mixer are the same for all of them. A voice keeps the mode it started with; if the patch's mode changes under it, it is faded out. The page's Oscillators page shows only the boxes and controls the mode uses.
- FM: operators run 4, 3, 2, 1; an operator's level is squared; a modulator at 100% swings the phase 2 cycles each way (`FM_DEPTH`); only operator 4 has feedback; pitch is Ratio (0.5, 1 to 16) times Fine (1 to 2). Matrix destination "FM amount" scales all modulation from 0 to twice. One carrier is 1.5 times one analog oscillator, so that FM patches are about as loud as two-oscillator analog ones. Budget cost: 2 + 2 per operator in use (measured: about 1.2% of the core per operator).
- Pluck: a delay line per voice (2048 samples, in PSRAM), an all-pass for fine tuning, a two-point filter for damping; Decay is the time to fade and is the same for every note; oscillator 1's Octave, Semitone and Fine tune the string. **The pick's noise is made to add up to nothing** (its average is worked out when the note starts and left out): otherwise a steady offset goes round the string for the whole Decay time, long after the note is gone. That offset, not the tuning, was the "16 cents out of tune" of the first half. Budget cost 4.
- Wavetable: Analog with the three oscillators' waves replaced by a table (`wavetables.cpp`). 16 tables x 8 frames; the Position knob (and matrix destination "Table position") moves through the frames, blending two neighbours; within one block the position stays between the same two frames. Unison, sub, noise and ring work as in Analog; sync does not apply. Each frame is kept with 1, 2, 4 ... 256 harmonics, and the versions with few harmonics are short (16 samples per harmonic, at most 1024), about 1 MB in all, in PSRAM. A frame is stored at a size that cannot overflow and has its own gain, which brings every frame to a saw's average power (peaks capped at twice a saw's). Tables are made from lists of harmonics, or from a wave shape whose harmonics are measured first (Sync, Fold, Phase, Crush). Budget cost: an oscillator counts as two reads.
- **PSRAM is fast enough for the tables, because few of them are in use at once.** Only what is in the chip's 32 KB data cache is fast; one frame at one pitch range is 2 KB or less, and voices of a channel share it. The worst case measured (8 different tables, all sweeping) raises the average by 3 points and the worst block to 94%, without dropouts.
- Silent tests: message `MSG_SILENT` (protocol 3) makes the board send silence to the amp while the engine, the snapshots and the meters carry on; it ends when the page that asked disconnects. `device_test.py` uses it unless `--loud` is given. The start-up chime is skipped after a Wi-Fi update.
- Tools: zig compiles the engine for the PC, so sound is checked there first (`engine_check.py`, `preset_check.py`), and on the board afterwards (`device_test.py`, `page_check.py`).
- `OSC_BUDGET` stays at 96: the soak's average would allow more, but single blocks already reach 95%.

## Measurements (phase 1d, 2026-12-09)
Same meter; `cpu` is the audio core (core 1), "second core" is the helper's voice work on core 0, both in % of one core. `python tools/device_test.py <ip>` repeats all of it.

| What | Cost |
|---|---|
| Idle | 7% (unchanged) |
| 16 voices, 3 x saw | 35% + 21% on the second core (1c, one core: 51%) |
| **24 voices, 3 x saw** | 45.5% + 31% |
| 16 voices, 2 x saw / 2 x pulse | 31% / 36% |
| 3 x saw, unison 4 (budget leaves 11 voices) | 56% + 36% |
| 3 x pulse, unison 4 (6 voices) | 44% + 32% |
| FM, 4 operators in a row with feedback, 16 voices | 58% + 44% (the heaviest case) |
| Wavetable, 8 tables all sweeping, 16 voices | 47.5% + 32% |
| All four inserts on 8 channels, 16 three-saw voices | 67% (the inserts: 31%, 3.9% a channel) + 22% |
| A preset change on 8 channels with 24 voices playing | worst block 136 to 170%, 0 dropouts |
| Globals / internal memory free at run time | 63% / 64 KB (1c: 60% / 80 KB) |
| 10-minute soak, 24 three-saw voices | 46.4% average, 49.2% highest 0.1 s, one block at 130%, 0 dropouts |

Sound checks that pass on the board: Drive at 100% gives odd harmonics only (3rd at 0.28); EQ mid at -15 dB is -15.0 dB at its centre; the compressor at 4:1 turns 7.1 dB into 1.8 dB; the chorus spreads a pure tone. On the PC: two threads give the same sound as one (within 1 step of 16 bits), and every insert check in `engine_check.py`.

## Choices made in 1d (2026-12-09)
- **Insert effects** are mixer parameters (loading a patch leaves them alone), in the order Drive, EQ, Compressor, Chorus, the chorus last so it can go stereo when a second amp arrives. They run on the audio core only, and only on channels with sound (and for 40 blocks after a channel's last voice).
  - Drive: up to 30 dB into the cubic soft clip, half of it (in dB) taken off after, then a 6 dB low-pass (Tone). No oversampling.
  - EQ: shelves at 200 Hz and 4 kHz are 6 dB filters whose corner moves with the gain (a cut is the exact opposite of a boost); the mid band is a state-variable bell, Q 0.8, 200 Hz to 6 kHz. A band at 0 dB is skipped.
  - Compressor: works once per block on the block's peak, in powers of two, hard knee, gain ramped across the block.
  - Chorus: two taps at 9 and 14 ms, each moved up to 4 ms by a sine a quarter cycle apart; 16-bit lines in PSRAM.
- **Second core**: a task on core 0 (`audio2`, priority `configMAX_PRIORITIES - 1`, above Wi-Fi) is woken by a task notification each block that has at least 2 voices and a budget load of 12 (`HELPER_FROM`). Both cores take voices from one list; the audio core then waits for the voice the helper is on. Measured: the helper does about 45% of the voice work.
- **`NUM_VOICES` = 24, `OSC_BUDGET` = 160** (1c: 16 and 96). With these, every case above stays under 60% on the audio core without the governor, which leaves about 20 points for inserts before the default CPU limit (80%).
- **Voice stealing by the clock** (the governor, `cpuLimit`, default 80%): when the audio core's block time, averaged over about 8 blocks, passes the limit, the budget drops by a sixteenth of what is playing, which fades out the oldest voices; it judges again 24 blocks later, and comes back by 1 every 6 ms while the load is under 85% of the limit. Parameter changes and note starts are left out of the figure: they come in bursts (a preset is one block of up to 170%) that the output buffer rides out, and counting them dropped the budget to the bottom. Measured with the limit at 40%: 24 notes of the heaviest FM patch settle at 8 voices and 35% (adding notes one by one also gives 8); at 60%, 14 voices at 52%.
- A voice's Random LFO takes its numbers from the voice's own noise generator, because voices now run on two threads.
- Protocol 4: `MSG_METER` ends with the inserts' cost and the second core's work.
- The Sync preset got a plain saw underneath (oscillator 3 at 70%): with oscillator 1 silent it peaked at -27 dB, under the preset check's floor, once the renderer let the knobs settle before the note.

## Reverb on the second core (2026-12-17)
The user saw the audio core at 50% with the second core at 5%. Measured on the board while a song played (Space reverb, about 5 voices): audio core 26%, second core 7%, and 15 of the 26 were "mixer and effects", nearly all of it the reverb, which only the audio core could do. The voices were already shared about evenly.

- **The reverb is a job that either core takes** (`reverbJob`, `revJob` in `engine.h`). The helper does it first when it is woken, then joins the voices; the audio core leaves it until just before the final mix and does it itself if the helper has not come.
- **For that the reverb runs one block (0.7 ms) behind the mixer**: it works on the last block's sends (`revWork`) while this block's voices are rendered. The pre-delay is a block shorter to make up for it, so Room, Cathedral, Space sound exactly as before (bit-identical on the PC); Small room, Hall and Plate, which have no pre-delay, come 0.7 ms later; Shimmer's feedback loop is 0.7 ms shorter (not bit-identical, same character and decay). It is one block late on one thread too, so one and two threads still give the same sound.
- **The reverb sleeps** when nothing was sent to it and its output stayed under 1e-6 for 600 blocks (0.44 s, longer than its delay lines): it then costs nothing on either core. A note after a sleep sounds as the first did (checked on the PC against the old engine).
- The helper is woken for the reverb only while voices sound (with none, the audio core would reach the reverb first anyway).
- Meter: "second core" now includes the reverb when the helper did it; "mixer and effects" is the audio core's own time outside voices.

Measured on the board (Space reverb, the patches as they were, silent, `tools/out/load_now.py`, not in git):

| What | Audio core | Second core | Mixer and effects (audio core) |
|---|---|---|---|
| Idle, reverb asleep | 4.4% | 0 | 4.4% (before: about 14% with the reverb always running) |
| Idle, reverb tail ringing | 10.8% | 0 | 10.8% |
| 1 voice | 11.8% | 6.1% | 8.8% |
| 12 voices | 27.4% | 14.5% | 8.7% |
| 18 voices, held 60 s | 34.1% (worst block 46%) | 20.6% | 8.8%, 0 dropouts |

Not done: the insert effects still run on the audio core only (3.9% a channel with all four on); they could become jobs the same way. `OSC_BUDGET` is unchanged, though the audio core now has more room.

## Measurements (phase 2a, 2026-12-09)
`python tools/device_test.py <ip> --seq-soak 600` repeats the board figures; `python tools/engine_check.py sequencer` the PC ones.

| What | Result |
|---|---|
| PC: a beat at 137.31 bpm for 2 minutes (a beat is 19270.26 samples) | every beat there; starts 28 samples early to 4 late; trend -0.13 samples over 2 minutes |
| Board: 10 minutes of a 2-bar pattern on 4 channels at 133 bpm, a note moved every 5 s | 127,871 ticks in 26,499,712 samples, never more than 1 tick apart; 2661 notes played against 2664 in the pattern (moved notes can be skipped or played twice in the loop they move in); board clock 9 ppm slow against the PC; 11% CPU; 0 dropouts |
| The figures of 1d | unchanged (24 three-saw voices 45.5% + 31%) |
| Internal memory free at run time | 59 KB (1d: 64 KB); globals 64% |
| Firmware | 1.30 MB of the 3 MB slot |

## Choices made in 2a (2026-12-09)
- **Patterns** (`src/engine/song.h`): 16 patterns of 1 to 64 bars (4/4), each holding notes for all 8 channels, as in FL Studio. A note is 10 bytes (start, length in ticks, channel, key, velocity, and flags, pan and fine kept for 2b), the same bytes on the wire and in the file. At most 2048 notes a pattern. Notes are kept sorted by start.
- **Edits are never made in place.** A pattern is copied into a spare buffer, changed, and published with one atomic pointer swap; the audio thread picks up the new version at the start of a block and finds its place again (a binary search on its position). The old buffer is reused only after two more blocks, so the audio thread never reads a buffer being written. 17 buffers of 20 KB in PSRAM. An edit is a list of deletes and adds applied together; a note is named by channel, key and start (an add on the same spot replaces it), so pages need no note ids and every page applies an edit the same way.
- **Timing:** the position is a 32.32 fixed-point tick count, advanced by a fixed step per 32-sample block worked out from the tempo (in 0.01 bpm). Nothing accumulates, so there is no drift: over two minutes on the PC the error stays within the block and the trend is -0.13 samples. A note starts at the beginning of the block it falls in, so up to 31 samples (0.7 ms) early. That is less than MIDI's own jitter, and the envelopes already move once per block; truly sample-accurate starts would need a voice to begin part-way into a block (possible later: silence the first samples of its first block).
- Notes are cut at the pattern's end. The sequencer remembers the notes it started (up to 64) and ends them itself, so deleting or moving a note while it sounds never leaves it stuck; Stop ends only its own notes, not ones played by hand. Muted channels start no notes.
- **Tempo** is a global parameter (`tempo`, 20 to 300 bpm), so it is saved with the settings and every page sees a change. Play, stop and the pattern are not parameters: `MSG_TRANSPORT`; where the sequencer is comes back in `MSG_PLAYHEAD` with every meter (10 a second), and the page moves its line in between. The board's pattern choice is shared: picking a pattern on one page shows it on the others.
- Patterns are saved to `/song.bin` like the settings: 3 s after the last edit, once the synth has been silent for 3 s and the transport is stopped.
- The page: a "Piano roll" tab (it takes the on-screen keyboard's place) and a transport bar in the header (Play, pattern, tempo; Space plays and stops). Other channels' notes show faintly behind the selected channel's.

## Choices made in 2b (2026-12-09)
- **Play** (Poly / Mono / Legato) and **Glide** are patch parameters in the Voice box. Glide is 10 ms to 2 s (MIDI CC5), and its knob at 0 means off (the page shows "Off"). A glide is a straight line in semitones, updated once per block and ramped inside it like any pitch change; it takes the same time for any interval.
- Poly glides each new note from the channel's last note (also after a gap). Mono has one voice per channel: a new key takes it over (no click, phases kept) and starts the envelopes again, gliding from the last note. Legato is Mono without the restart when a key is already held, and it glides only between keys held together (the 303 way). Letting go of the top key goes back to the newest key still held (up to 8 kept per channel), with no restart. Changing Play forgets the held keys.
- **Fine pitch** is in cents, -100 to +100 (clamped when played). **Pan** is kept on the note and edited in the lane, but not heard: voices are mono until a second amp arrives (see Revisions).
- **Slide notes** (flag bit 0) start no voice. At their start, every voice of the channel whose key is still down glides by the step from the newest one's pitch to the slide note's, arriving at the slide's end (its length in ticks turned into blocks at the tempo of the moment). A chord keeps its intervals; a slide with nothing sounding does nothing; the voices stay where the slide left them until they end. Slides in a block are applied after the notes that start in it, so a slide on its note's first tick works. Slides do not count as notes started.
- A voice now carries its pitch as a number of semitones (`pitch`) apart from its key (`note`, which still names it for note-offs); key tracking follows the pitch.
- The wire format and `/song.bin` did not change shape (the 10-byte note already had flags, pan and fine), so the protocol stays at 5; the page and firmware still have to match because the parameter count changed.
- The page: a lane under the piano roll shows velocity, pan or fine pitch (the Lane list, or click its name); dragging across it sets the notes the pointer passes (only selected notes if there are any), right-drag sets the default. The Slide button makes new notes slide notes, and with notes selected turns them into slides or back. Slide notes are drawn hollow with a wedge. A new preset, Acid, is Legato with an 80 ms glide.

## Choices made in 2c (2026-12-09)
- Everything is in the page (`web/roll.js`); the board sees ordinary edits.
- **Undo** is per pattern and per page: each edit is one step, holding for every spot it touched the note before and after, so undo and redo are edits too (other pages see them). 200 steps a pattern, lost on reload. Another page's edits are not undone, but an undo can overwrite a spot that page changed since.
- **Tools** work on the selection, or on all of the channel's notes in the pattern when nothing is selected (as FL Studio), and use the Snap as their grid (1/16 when Snap is Off). Slide notes are left alone by Chop, Arpeggiate and Strum.
  - Quantize: starts (and ends, if Ends is on) pulled to the nearest grid line by Strength.
  - Swing: 50 to 70% in the MPC sense (50% straight, 67% a triplet feel); a note at most 0.4 of a step after an odd step is put at that step plus the swing, so applying it again sets the new amount instead of adding to it. 70% is the top so that a swung note is still found.
  - Chop: pieces of one grid step. Arpeggiate: chords (2 or more notes starting together) become one key per grid step, Up / Down / Up and down, with a Gate, for the chord's longest note. Strum: each key of a chord starts Ticks later than the one before (from low or high), keeping its end. Randomize: velocity, start and fine pitch, each up to a +/- amount.
- **Copy** keeps notes apart from their channel, counted from the beat the first one is in, and stays in the browser (localStorage), so it works across patterns, channels, pages and reloads. **Paste** puts them on the selected channel, selected: straight after the notes copied (where they were, after a cut), each paste moving on past the last, or where the ruler was last clicked. (Until 3a it pasted at the play marker, which left a copy on top of its notes when the marker had not moved, so paste seemed to do nothing.) **Duplicate** (Ctrl+B) repeats the notes straight after themselves, in whole beats.
- Keys on the roll: Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z, Ctrl+C / X / V, Ctrl+B, Ctrl+Q (quantize with the panel's settings), Ctrl+A, Delete, Escape, arrows (a key or a grid step; with Shift an octave or a bar). No single-letter tool keys: the letters play notes. The phone has Undo / Redo buttons and Copy, Cut, Paste, Duplicate in the Tools panel.
- An edit that would take a pattern past 2048 notes is refused in the page with a notice.

## Choices made in 3a (2026-12-09)
- **Clips** (`Clip` in `src/engine/song.h`, 12 bytes on the wire and in the file): start (ticks, 32-bit), length and offset (16-bit), track, kind (pattern now; automation in 3b), pattern, flags (muted). At most 512 clips on 16 tracks, ending by bar 999. A clip is named by track and start, as a note is by channel, key and start. The playlist is edited the way patterns are: a copy in a spare buffer, published with one pointer swap.
- A clip longer than its pattern **repeats** it (unlike FL Studio, where the rest stays empty): in a groovebox a 1-bar drum pattern drawn over 16 bars is the common case. Trimming a clip's left end moves its offset, wrapping round the pattern. Notes are cut at the clip's end and where the pattern starts again (as Pattern mode cuts them at the pattern's end).
- **Song mode** plays every clip whose track and clip are not muted; the song loops at its end (the last clip's end, in whole bars). The sequencer no longer keeps a cursor per pattern: each block it finds the notes in the block by a binary search in each playing clip's pattern (Pattern mode is one clip, from 0, as long as the pattern), so edits, moves and pattern changes need no bookkeeping. Pattern mode plays exactly as before (all 2a/2b checks unchanged, to the sample).
- The transport has a Pattern / Song button. Opening the piano roll or the playlist while stopped picks the mode that goes with it. A page that sees another page start the other mode follows it. Song play starts where the playlist's ruler was clicked (a bar line).
- Protocol 6: `MSG_TRANSPORT` command 3 (play the song, uint32 start), `MSG_PL_EDIT`, `MSG_PL_MUTE`, `MSG_PLAYLIST`; the playhead is now in 1/256 tick (the song can be longer than 65536 ticks) with a Song mode byte at the end. `/song.bin` is "SYNSONG2" (patterns, then the playlist); "SYNSONG1" files still load.
- The page: a Playlist tab with the piano roll's mouse, touch and keys. Clicking a clip picks its pattern (the header's pattern list), which is what Draw puts down next; double-click (double tap) opens it in the piano roll. Clips show their pattern's notes small, coloured by pattern, with a line where the pattern repeats. Undo is per page, as in the roll. Clip mute (the flag) has no control on the page yet.

## Choices made in 3b (2026-12-09)
- **Automations** (`Song::Auto` in `src/engine/song.h`): 32, each one parameter of one channel (globals: any channel) with up to 128 points `{uint16 tick, uint16 value}`, the value 0..65535 over the parameter's whole range (an enum's steps spread evenly), and a length in ticks. Straight lines between points; before the first point the first value, after the last the last. Edited whole (a page sends all of it, `MSG_AUTO`), published by a pointer swap like patterns.
- **Automation clips** are clips of kind 1 whose index is the automation. They play it as a pattern clip plays a pattern: from an offset, repeating past its length. Only in Song mode.
- **How it moves the parameter:** each block the sequencer (`Engine::seqAuto` in `seq.cpp`) sets the parameter's target to the line's value at the start of the next block, so the value applies exactly where the block starts, and the parameter's own smoothing (or step) does the rest. After the clip ends the parameter stays where it was left (FL Studio). Two clips on one parameter: the later track wins. Automated changes count as changes, so the settings file saves the end value once the transport stops.
- **Knobs follow:** the engine marks each parameter it moved (a bit per parameter); the web loop sends the marked ones as ordinary `MSG_PARAMS` with each meter, about 10 a second. A knob dragged while its clip plays is overridden at the next block.
- Protocol 7 (`MSG_AUTO` both ways; on connect the board sends every automation that has points). `/song.bin` is "SYNSONG3": the automations follow the playlist, with the parameter stored **by name**, as patches are, so adding parameters does not break saved songs. "SYNSONG2" and "1" still load.
- The page (`web/auto.js`): "+ Automation" in the playlist bar makes one for the selected channel's parameter chosen in the editor, two points at the knob's value, 4 bars; Draw then puts it down. Clicking an automation clip opens it in the editor under the tracks (channel, parameter, Bars, Clear, Close): click adds a point, drag moves (snap 1/16, Alt free), right click or a long press deletes. Tempo, CPU limit and the mod wheel are left out of the list. Clips show their line.

## Choices made in 3c (2026-12-09)
- **A song file** (`.sng`, "SYNSONG4") is `/song.bin`'s layout (patterns, playlist, automations by parameter name) followed by the settings text (as `/state.txt`: tempo and every channel's patch and mixer, by name). One format for songs saved on the board (`/songs/<name>.sng`), downloads and uploads. Loading checks the whole file first, then replaces everything; parameters the file does not mention go to their defaults. Empty automations are written the same whatever they were set to, so equal songs give equal files (the board check compares bytes).
- **The board does the saving and loading** (`MSG_SONG_SAVE / LOAD / DELETE / NEW`, protocol 8): a load stops the transport and sends every page everything again as on connect (`MSG_HELLO` first; the page then forgets its automations and its undo steps). **New** empties the patterns, playlist and automations and keeps the channels' sounds, mixer and tempo. The board remembers the current song's name only until a restart. Saving is allowed while playing (the flash write fades the sound for its length).
- **Files to and from the PC** go over HTTP (`web_files.cpp`): `GET/POST /song.sng?name=` and `/patch.txt?name=` (form uploads, at most 512 KB, checked before they are written). Upload song saves the file on the board under its file name and loads it.
- **MIDI files are page work** (`web/midifile.js`): export writes format 1 at 96 ticks a beat, a track per synth channel on the MIDI channel of the same number; slide notes, pan and fine pitch are left out. Song export plays the clips out as the board does (repeats, offsets, cuts). Import groups notes by track and MIDI channel; groups keep their channel numbers when each is on its own MIDI channel 1 to 8 (so an exported file comes back the same), otherwise they get channels 1, 2, 3 ... in order; more than 8 groups: the rest are left out (the notice says so). Times are scaled to 96 ticks a beat; the tempo held longest sets the song's (one tempo per song: notes keep their places in beats). A file that fits one pattern goes into the first empty pattern; a longer one into 64-bar parts (halved while a part would hold more than 2048 notes) in empty patterns, with clips one after another on the first empty track from bar 1. Two notes of a channel on the same key overlapping, or doubled at one start, cannot both come through (MIDI cannot tell overlapping ones apart; a pattern holds one note per channel, key and start).
- The page: a **Song** tab (saved songs: Load, Delete, Download; Save as, New; Download song / Upload song; patch Download / Upload; Import MIDI file, Export pattern, Export song). Load, New and Upload ask first when the open song has notes.

## Choices made in 3d (2026-12-09)
- **The board reads the WAV files** (`src/engine/wav.cpp`, plain C++, so the PC render reads them the same way): PCM 8/16/24/32-bit or 32-bit float, any number of channels (averaged to mono), 1 to 192 kHz. Kept as **16-bit mono at the file's own rate**, not resampled: the step at the root key is the file's rate over 44.1 kHz, so a 44.1 kHz file plays back exactly. Interpolation is a straight line between samples.
- **16 sample slots** (`/samples/<n>.smp`: header with name, rate, length, then the samples), loaded into PSRAM at start-up. The upload is held in PSRAM (allocated once from the request's length), decoded in place, written to flash once with the sound faded out (a 1 s file takes about 0.5 s), then handed to the engine. Room: what PSRAM and flash both have, about 68 s at 44.1 kHz today.
- **Swapping a sound while it plays** (`Engine::setSample`): the new one is published with an atomic pointer; a voice whose sound has changed stops; the old memory is freed after the audio thread has finished two more blocks (`Song::waitBlocks`).
- **Sampler patch controls**: Sample (slot 1-16), Root key (shown as a note name, unit "key"), Start, End, Loop (Off/On), Loop from (a share of the way from Start to End), Plays (While held / To the end; To the end ignores the key coming up unless Loop is on). Oscillator 1's octave, semitone and fine tune it (the box is titled Tuning, as for Pluck). Positions are knob shares of whatever sound is in the slot.
- **Filter type Off** (a fifth choice): the voice skips the filter. Added so that a sample can come out unchanged; any mode can use it.
- **Imported wavetables are User 1 to User 4** after the 16 built-in tables (wtTable choices 16-19). A file is one cycle (up to 4096 samples) or cycles of 2048 one after another; 8 evenly spaced cycles become the frames. Each cycle is measured as 256 harmonics and built into the same 9 band-limited levels as the built-in tables (`wavetableImport`), so they do not alias. Saved built (`/tables/<n>.wtb`, 65 KB each), so start-up does no work for them. Replacing a table that is playing may click.
- **Protocol 9**: MSG_SAMPLE_LIST (0x87) and MSG_TABLE_LIST (0x88), on connect and after any change. HTTP: `/sample`, `/sample.clear`, `/sample.wav`, `/sample.peaks`, `/table`, `/table.clear` (`samples.h`).
- **Not in songs**: a song file names slots and tables by number; the sounds themselves are not in `.sng` files.

## Choices made in 4a (2026-12-09)
- **The board records** (`src/engine/rec.*`, class `Recorder`, control thread; plain C++ so `tools/rec_check.cpp` tests it on the PC). Every input is stamped with the engine sample *heard* at that moment; the engine publishes its sequencer clock each block (`Engine::seqClock`, a sequence lock: sample, position, ticks a block, loop length, total ticks, count-in end, loops), and the recorder turns a stamp into a position and a pass by extrapolating from it.
- **Board clock** (`audio.cpp`, `audioHeardSample(micros)`): before each render the audio task notes engine samples vs `esp_timer`; the largest over about a second (the render that came soonest) gives the mapping; minus `LATENCY` = 4 x 128 + 32 samples (the DMA queue). The absolute latency figure is an estimate; nothing measures it acoustically.
- **MIDI** is read by its own task (`midi.cpp`, priority 3, core 1, every 1 ms) that stamps each message and queues it; `loop()` plays it (still the one thread that talks to the engine).
- **Page notes** carry the board's microseconds (uint32 after MSG_NOTE_ON / OFF). The page pings once a second (MSG_PING / MSG_PONG, protocol 10) and uses the offset from the quickest of the last 10 round trips. Notes without a stamp, or more than 2 s old, are taken at arrival.
- Notes are recorded **on the channel they played on** (the page plays the selected channel; MIDI channel n plays channel n). Raw timing: nearest tick (96 a beat, so up to half a tick, 2.6 ms at 120 bpm, from where it was heard). `MSG_REC_NOTES` carries the exact start in 1/256 tick for checks.
- **Count-in**: one bar, a whole number of blocks (`seqCountIn`, EV_COUNT); only when Play is pressed while Record is on and stopped. A note within a quarter beat before the count-in ends goes at the start; earlier ones are dropped. Record pressed while playing starts at once.
- **Metronome**: a 12 ms decaying sine (G6 on the bar, C6 on beats), into the master before the volume and limiter, while Record is on and playing; a count-in always clicks. MSG_SILENT silences it with everything else.
- **Pattern mode**: into the playing pattern; overdub; each pass a new group (the page merges a group's notes into one undo step). Notes held over the loop end are cut there and go on from the start (at most a loop in all). Switching pattern ends the take.
- **Song mode**: first pattern that is empty and on no clip; a clip at the take's starting bar on the first track free from there on (else free for a bar). The song does not loop while recording (`setSongRecording`); the clip grows a bar at a time (max 64 bars); at the end it is cut to the bars with notes, or removed if nothing was recorded.
- **Knobs**: a MSG_PARAMS with exactly one parameter, or a MIDI CC, while recording. One automation per knob a take (at most 8), in an automation no clip uses; points at least 12 ticks apart (a move sooner changes the last point); a later pass overwrites between its points. Pattern mode: under the pattern's first unmuted clip (one is made at the song's end if there is none). Automations being recorded are not played back during the take (`setAutoSkip`).
- **Pattern-mode automation playback** (`seqAutoPattern`): the pattern's first unmuted clip on the playlist gives the song position; any automation clip there plays.

## Choices made in 4b (2026-12-09)
- **Checked against Image-Line's manual** (piano roll page and the shortcuts page): Alt + right-click in draw mode scrubs, as planned. **Alt + wheel is not a zoom in FL**: over a note it changes the note's property (velocity), Ctrl + Alt + wheel fine pitch; we do the same (one undo step per go, the lane switches to what changes). Away from a note, Alt + wheel zooms vertically round the key under the pointer (the user's wish; FL leaves it unused there). FL's vertical zoom is a **middle-drag up/down on the keyboard**, round the key pressed: done that way. The manual also lists the tool keys for 4c/4d: Paint B, Slice C, Mute T, Playback (scrub) Y; Shift + left-drag on a note clones it.
- **Scrub**: the notes whose start the pointer passes (either way) play for their length, at most 0.4 s; the selected channel's and, with Ghosts on, the others'. Not sent while a take records. The play marker follows (snapped) when stopped.
- **Loop region**: dragged on the ruler (snapped, at least one grid step), right click clears it; one region on the board for one pattern (`Engine::setLoop`, MSG_TRANSPORT command 4; every page sees it in MSG_PLAYHEAD). Pattern mode only. Play goes on from where it is until the region's end, then loops the region (FL-like); cut to the pattern's length; not saved. The recorder follows it (SeqClock `start`): overdub in the region, a note over its end goes on from its start.
- Already there from 2a: a note sounds when added, clicked or dragged to a new key; the key strip plays on click and drag; a ruler click moves the play marker (to the beat; while playing, play jumps there).

## Choices made in 4c (2026-12-09)
- **Tools:** Paint and Slice joined Draw / Select / Erase (buttons, so they work by touch too). Keys on the roll: **B** Paint, **C** Slice, as FL; pressing the key again goes back to Draw (there is no free key for Draw: P plays a note). Ctrl + C is still Copy.
- **Clone:** Shift + drag on a note (any tool but Erase and Slice) drags copies of it, or of the selection if it is in it; the originals stay; the copies end up selected; one undo step. Shift + drag on a note's right end still just stretches.
- **Paint:** Shift + drag on empty space (Draw tool) or any drag on empty space with the Paint tool: one note on every grid step the pointer passes, counted from where the drag began (snapped; Alt: free), at the key under the pointer; going back over a step moves its note to the new key. Steps are the grid or the note length if that is longer (so painted notes never overlap). One undo step for the whole drag. With a chord picked, each step gets the chord.
- **Slice:** drag a line; each of the channel's notes whose row it crosses is cut where it crosses that row (the nearest grid line; Alt: to the tick). A click cuts the note under the pointer there. Both pieces keep everything else; one undo step a slice.
- **New notes** take the length and velocity of the last note clicked, dragged or stretched (FL). Changing Snap still sets the length to the snap.
- **Note properties** (double-click a note; not the note the double-click's first click just added): Start as FL's bar:step:tick (a step is a 1/16, 24 ticks; counted from 1), Length as bars:steps:ticks (from 0; "0:4" is a beat), Key as a name (C4, F#3, Bb2; 60 is C4) or a number, Velocity, Pan, Fine pitch, Slide. Enter / OK applies as one undo step, Escape / Cancel leaves it; a bad value is named and not applied. The box edits only that note, even if it is in a selection. Touch has no double-tap for it yet.
- **Chord stamp:** the Chord list in the roll bar (No chord, Major, Minor, 7, Maj7, Min7, Sus2, Sus4, Dim, Aug, Add9, Min9, Power, Octave): a click places the whole chord, the clicked key as root, selected so the drag moves it together; Paint paints chords.
- **Humanize** is the second tool in the Tools panel, after Quantize: Randomize's code with gentle defaults (start ±3 ticks, velocity ±10, no pitch).

## Choices made in 4d (2026-12-10)
- **Checked against Image-Line's manual** (piano roll, its menu, the shortcuts page): Mute tool T ("left-click notes to mute them, left-click and drag mutes multiple notes"), Alt + M mute selection, Alt + Shift + M unmute selection; ghosts are "Ghost channels", and **double right-click** a ghost swaps to its channel (not double left-click as planned); Snap to scale (a tonic and scale; "dragged notes will snap to the scale", notes already there are left alone until moved); scale highlighting shades the lanes. FL draws ghosts grey and has no velocity colouring or names on notes by default: those are ours.
- **Muted notes:** note flag 2 (`NOTE_MUTED`): kept, drawn grey, never played (a muted slide bends nothing), left out of scrubbing, MIDI export and the playlist's clip pictures. The **Mute** tool button: a click toggles the note; a drag gives every note it passes the state the first note was turned to; one undo step. T plays a note here, so the tool has no letter key; **Alt + M / Alt + Shift + M** mute / unmute the selection (no selection: the channel's notes). The note box has a Muted tick.
- **Ghosts** are tinted with their channel's colour (`chHue`: each channel button carries the colour as a stripe along its top); muted ghosts stay grey. Double right-click (two right presses within 0.45 s) on a ghost goes to its channel. A single right click there still erases (nothing, as no own note is there).
- **Scale:** root and scale lists plus Lock in the roll bar, kept in the browser (localStorage), not in the song. Rows outside the scale darker, root rows lighter (in place of the black-key shading). Lock: a new note, a painted note and the grabbed note of a drag go to the nearest key in the scale (the lower if two are as near); the rest of a dragged group keeps its intervals; chord stamps put each chord key on the scale (so Major on D in A minor gives D F A).
- **Names** on notes at least 24 px wide and 10 px tall. **Brightness from velocity** was already there; its range is now wider (alpha 0.3 to 1).

## Two outputs: speaker and headphones (2026-12-10)
- The MAX98357A amp board in use has no SD pin, so the ESP cannot switch it off. Each output gets its own I2S unit instead: the PCM5102A DAC (headphones / line out) on I2S 0, GPIO 15/16/17, and the amp on I2S 1, GPIO 41/40/39 (until 2026-12-17: 5/6/7 and 9/10/11; moved so that GPIO 1-10, the analog inputs that work with Wi-Fi on, are free for knobs). One audio task writes the same block to both; each has its own 1.5 ms fade, so switching does not click. Only the DAC's driver counts late buffers (both are written by the same task).
- A global parameter **Output** (Master box): Speaker / Headphones / Both, default Both. It is saved in `/state.txt` like Volume but not in songs (a song does not choose the speaker; loading one keeps it), and it cannot be automated.
- Headphone detection: not wired. The DAC module's jack may have a switch pin; if so, GPIO 8 could read it and add an Auto choice.

## Three outputs, each with its own switch; the browser as an output (2026-12-18)
Asked for by the user: sound in the browser, for a board with nothing plugged in, and Speaker, Headphones and Browser as separate switches.
- The one **Output** choice (Speaker / Headphones / Both) became three global On / Off parameters in an **Output** box on the Mixer tab: `outSpeaker` (default Off: the amp is not wired), `outPhones` (default On), `outBrowser` (default Off). Like the old one they are the board's: saved in `/state.txt`, not in songs, not automatable, not MIDI-learnable. An old `output=` line in `/state.txt` is ignored.
- **Browser**: the audio task copies each block it renders into a ring in PSRAM (8192 frames) while a page wants it; `web.cpp` sends it in `MSG_AUDIO` messages of 512 stereo 16-bit frames (86 a second, 176 KB a second for each page) to the pages that asked with `MSG_LISTEN`. Protocol 14. Plain samples, not compressed: the Wi-Fi carries it, and nothing has to be decoded. A page asks whenever the setting is on, so every open page plays; test scripts never ask and get nothing. In Silent mode (tests) the frames are zeros.
- The page (`web/listen.js`) plays it from a ring through a ScriptProcessorNode. An AudioWorklet would be the modern way, but browsers only allow those on secure pages, and `http://synth.local` is not one. It starts once 93 ms are waiting (more after each time it runs dry, up to 186 ms) and leans its reading speed up to 0.2 % to follow the board's sample clock (cubic interpolation, so the treble does not waver). It is heard about 0.15 s after the board's outputs; the playhead and recording keep the board's time, so playing along in the browser feels late. A browser plays nothing until the page has had a click or a key press (the page says so).
- A stall of the board's web loop longer than the 0.14 s the ring hands out leaves a gap in the browser's sound rather than making it later for good. The one seen in the checks: the settings save, 3 s after a change once the synth is silent (about 0.25 s; what is lost is silence, but the page runs dry once and then waits for 12 ms more).
- Not done: compression (ADPCM would quarter the data), a volume of its own for the browser, a per-device switch (today it is one setting for every page).

## Preset picker (2026-12-11)
- Decided with the user: one drop-down on the Patch page with previous / next buttons, presets grouped by sound (Keys, Pads, Strings & Brass, Bass, Leads, Plucks, Bells & Mallets, Drums & Perc, FX), then a **Saved** group with the board's patches. Picking an entry (or stepping to it) applies it at once. Save and Delete sit on the same row; Save asks for a name in a prompt (a preset's name plus a number, or the saved patch's own name) and asks before replacing; Delete is only for saved patches. Each preset has a one-line hint under the row.
- **Effects in patches:** a preset or a saved patch sets the channel's patch and its insert effects (drive, EQ, compressor, chorus) and the Echo and Reverb sends; anything it does not list goes to the default. Level, pan, mute, solo and the wheel are never touched, nor the global echo time / feedback / reverb size. The list is `inPatchFile` in store.cpp and `PATCH_IDS` in app.js. Patch files say "synth patch 2"; a "synth patch 1" file loads with its effects at their defaults.
- **Edited:** after any change to one of those parameters (here, from another page, MIDI or an automation), the drop-down shows "Name *" and the hint says "(edited)"; picking the entry again restores it; changing the values back clears the mark. Each channel remembers its source for the page's lifetime only.
- **The presets** (55; the old 22 kept, touched up with effects, wheel jobs and hints) aim to use every engine feature at least once while staying playable sounds: all four sound modes (no Sampler presets: they would depend on the user's samples), all eight FM algorithms and feedback, 10 of the 16 built-in wavetables, every filter type and a negative filter envelope, every LFO wave and per-note restart, both mod envelopes, every matrix source and nearly every destination, Poly / Mono / Legato and glide, sync, ring, both sub waves, noise, 2-4 voice unison, and each insert effect. Matrix slot 1 (the wheel) does something other than vibrato where that shows the sound off better; the hint says what.
- A letter key while the drop-down has the focus plays its note instead of jumping to a preset (the drop-down's type-ahead is turned off); the arrow keys still move through it.

## MIDI learn (2026-12-11)
Asked for by the user: right click (a long press on a touch screen) on anything MIDI can move, then move a knob on the controller; a popup to assign and edit by hand. Choices, settled with the user one question at a time:
- **One table on the board** (`midimap.*`, `/midimap.txt`, a global device setting, not per song or patch). The board applies it to its USB and COM ports; the page gets a copy and applies it to Web MIDI (`web/midimap.js`), with the same rules. Protocol 12: `MSG_MIDI_MAP`, `MSG_MIDI_LEARN`, `MSG_MIDI_HEARD`, `MSG_MIDI_ACTION`.
- **The old CC column of `param_list.h` is the default table**: editable and deletable, "Reset to defaults" in the list. Those defaults follow the played channel (as before); learned mappings are **pinned** to the channel shown when learned.
- A mapping matches a **CC or a note** and a **MIDI channel or Any**. **Many-to-many**: learning adds, one knob can drive several parameters, each with its own **From / To** (From above To inverts; choices span a range) and **curve** (Linear, Log, Exp). **Jump**, no pickup.
- A mapped **note toggles** (choices step from From towards To and wrap; others flip between From and To) and no longer plays.
- **Actions** too: Play / stop, Record, Previous / next preset, Next / previous channel, Channel (pick with a knob); Tempo is a parameter. They fire on a note-on or a CC rising past 64, and go to the page last used (the presets and the selected channel live in the page); with no page open the board plays, stops and records by itself.
- Learning takes the **first** control moved, then stops ("+ Learn another"). While a page learns, the board sends it CCs and note-ons instead of acting on them.
- Mapped controls show a blue **dot** that blinks when their MIDI arrives (the board says so at most every 80 ms per control), name the control in their tooltip, and a slider shows a band for each part-range mapping. The **Mappings** button (Patch page, MIDI row) lists every mapping with its target.
- Not learnable: CPU limit and Output (the board's, not for playing).
- Learned on the way: 5 KB more internal RAM made the board take in WebSocket messages noticeably more slowly on its backup network (the page check's matrix reload failed every time); the table and buffers now live in PSRAM.
- Checks: `device_test.py --only midimap` (MIDI bytes on the COM port: ranges, curves, MIDI channel, pad toggle, learn, actions, the blink message, saving; 24 checks), `page_check.py --only midi` (right click, learn, dot, band, range edit, Web MIDI, long press, the list, at both widths).

## Displays (2026-12-19)
Decided with the user (a grilling session; the user's "ESP synth front panel" canvas also has 7-segment and strip displays to come).
- **First display:** HiLetgo MAX7219 4-in-1 (32 x 8). VCC on **3V3**, not 5V: at 5 V the chips misread the ESP's 3.3 V clock (the chip nearest DIN, which keeps only the last 16 bits shifted, was right; the other three went to test mode, solid red). DIN 13, CS 14, CLK 21 (freed by the DAC's soldered pads). Its chip nearest DIN is on the right. SPI at 1 MHz, weakest pin drive, setup registers re-sent every second.
- **Modular, three layers** (`src/display/`, `display.cpp`): VizData (level, 32 log bands 50 Hz-16 kHz from a 1024-point FFT, scope window, sound/no sound); effects on a generic canvas (`Canvas`, byte a pixel so grey can come later), timed in seconds; outputs (drivers) in a list in `display.cpp`. Adding a display: driver, Output class, OUTPUTS entry, pins in `pins.h`, "dsp" params.
- **Settings are global parameters whose id starts "dsp"**, one group per display: the page's **Display tab** is built from them, MIDI learn works on them, they save in `/state.txt`, songs do not carry them and loading a song keeps them (`boardsOwn` in store.cpp). Matrix: Mode (Off/Spectrum/Scope), Source (Mix or Ch 1-8), Brightness 0-15, Idle after (Never/30 s/60 s/5 min), Mounted (Upright/Upside down), FPS (15/30/60).
- **Source:** the mix comes from a 2048-sample mono tap in `audio.cpp`; a channel comes from a tap in the engine's mixer (after the fader, before the shared echo and reverb; one channel at a time). A Meters mode (8 channel bars) was tried and dropped by the user for Spectrum of one channel.
- **Boot and idle:** the address and synth.local scroll once Wi-Fi decides; after the idle time with no sound, a wandering dot at brightness 0.
- **Task:** core 1, priority 1 (below audio and MIDI), ticks at 60 Hz, each output draws at its own FPS. Analysis buffers in PSRAM. 0.5 ms a frame (Pins tab shows it).
- **Pins:** `pins.h` is the one pin table (DAC, amp, matrix, knobs); `pins.cpp` serves it with reserved pins (strapping, PSRAM, USB, UART, LED) and live states at `/pins`. The **Pins tab** draws the DevKitC-1 headers, colours pins by part, and a part's button shows its wires (power ones included). Pins are never set from the page (a bad pin can stop the board booting).
- **Step 2 (2026-12-19, on the board; Cubes and Terrain seen and approved by the user):** Mode is now Off / Spectrum / Scope / **Cubes / Stars / Terrain / Balls / Rain** (a drop-down on the page: over 20 letters of choices). Animations in `src/display/animations.cpp`. Cubes (made one cube at the user's ask, same day): one wireframe cube over the whole 32x8, perspective; zoom follows the level (fits the 8 rows when quiet, zooming starts above -17 dB and reaches a half-edge of about 14 px, cut at the top and bottom); the bottom quarter of the spectrum turns it about the vertical axis, the top quarter about the horizontal, the level a slow roll; notes throw extra spin and a pulse; the beat, or the level jumping 0.15 above its slow average, pulses it; it sways across the width (less when zoomed in). Stars: a starfield, faster with the level, a burst on each note, near stars streak. Terrain (reworked the same day at the user's ask, "like Unknown Pleasures"): stacked ridge lines, no perspective; the newest line at the bottom, older ones 2 px higher each (1 px apart merged into a solid block), 4 lines a second; the spectrum (lows left) across the middle two thirds under a bell, flat ends, smoothed over 5 columns into round hills up to 7 px; each ridge hides the lines behind it (floating horizon). Older lines carry a fading grey value for later. Balls: a ball thrown up from each note's key (C2 left, C7 right), higher for harder notes, bouncing then rolling. Rain: a drop falls from each note's key, faster for harder notes, splashing on the bottom row. A new tempo shows in the middle for 1.5 s over any mode. **Notes** come from the engine: `noteStart` (keys, page, MIDI, sequencer) writes a 32-entry ring (`Engine::noteCount()`/`note(i)`), the display reads it each frame, filtered by Source; the **beat** is `seqClock().total / TPQ`. Each animation takes 0.4-0.7 ms a frame at 60 fps. Left: song or patch name on change (no per-channel patch name in the engine; the song name is a String another task changes: needs a safe copy first), and the fake grey experiment.

- **Fake grey (2026-12-19, experiment, on the board; not yet seen by the user):** the MAX7219 has only on/off pixels and one brightness for the whole panel, so a new setting **Shades** (Off / 4 / 8) fakes grey by time: the display task now ticks 500 times a second, and with shades on every tick sends a sub-frame of the last frame drawn (3 or 7 sub-frames a cycle, so a cycle is 167 or 71 Hz); a pixel is lit in value/255 of them, each pixel starting at its own place in the cycle (`(sub + x + 2y) % steps`) so a grey area does not blink as one. SPI went from 1 to 4 MHz and a row is sent in one `writeBytes`. Effects use it when `Canvas::grey` is set: Spectrum lights the top pixel of a bar as far as the bar reaches into it and dims the peak dot; Cubes dims its far edges; Stars dims far stars; Terrain's older lines fade (255, 140, 70, 35); Rain's tails fade. With shades off everything looks as before (lines now keep the brighter pixel where they cross). Cost on core 1: about 2% of a core without shades, 6% with (either count), 0 dropouts, audio core unchanged (measured silent). Open: whether it flickers to the eye or on camera, the MAX7219's own 800 Hz scan beating with the sub-frames, and whether 4 MHz holds on the wires. If it flickers: try 7 sub-frames at a higher tick, or drop to 4 shades. **Sweep** (a ninth Mode, made at the user's ask to show the shades): a sine gradient band, 16 px a band, squared so most of it is dark, moving faster with the level and pushed by notes and beats, its slant swaying; with shades off it is moving stripes. Seen twice: for the first minute or so after a restart the matrix's "% of a core" read 15-30% (and Terrain once stayed there until Shades was switched off and on), then 6%. The figure is wall time, so Wi-Fi and web work on core 1 inflate it; not looked into further.

## Case (2026-12-19)
- **Front panel first, layout A "Tall slab" (chosen by the user):** 236 x 250 mm, 3 mm thick, printed front face down on the Bambu A1 (bed 256). Top: matrix and one OLED; a 7-segment above each of five knobs (44 mm pitch); K0 Max pocket bottom left; second OLED, the ST7789 strip and a spare area (pads / speaker) bottom right. Mock-up page: https://claude.ai/artifact/GnqjrMfqSeQgtWuUgn8FKF
- **`case/panel.py`** draws the mock-up (SVG) and builds the print files (STL) from one set of numbers, into `case/out/`. Run it with `tools/out/cadvenv/bin/python` (manifold3d, trimesh, numpy, matplotlib). Solids are mirrored on the way out so the front face prints on the bed.
- **No part is measured yet:** every size in `PARTS` is from a listing or datasheet. Keychron's 99 x 116 mm for the K0 Max is doubtful (the key grid alone is about 100 x 119). The pot thread is unknown ("about 6 mm"): the gauge strip has holes from 6.2 to 12.6 mm.
- **More modes and effects (2026-12-19, on the board, not yet seen by the user):** Mode adds **Steps** (the sequencer: a row a channel, a column a step; a 1-bar pattern fills the width in 32nds, longer patterns and songs show 2 bars of 16ths paged; the playing column lit, held notes dim; with one channel as Source, rows are its keys), **Meters** (a row a channel, from `Engine::channelPeaks`, a peak dot that holds 1 s), **Waterfall** (time across at 14 px/s, 8 frequency rows), **Orbit** (the waveform against itself a quarter cycle later; the tap is mono, so not true stereo), **Fire**, **Plasma** (moves with the beat while playing), **Ripples** (rings on beats, kicks and notes), **Fireworks** (a rocket a note) and **Life** (a generation every 8th note; notes drop shapes; a stuck board starts again). New settings: **Shades: Smooth** (a running sum a pixel, sigma-delta, on a squared curve, at least 1 tick in 8 so nothing blinks under 62 Hz), **Pulse** (Off / Beat / Kick: the panel's brightness jumps on each and falls back to a quarter), **Peek** (On: turning a filter, amp envelope or wavetable setting on any channel shows its curve, envelope or wave for 1.5 s over any mode; automation moving one shows it too). Each 8x8 block now has its own MAX7219 brightness (`Canvas::block`): Ripples light the blocks a ring passes, Fireworks flash the block of a burst. A change of Mode fades over 0.5 s (dissolves without shades). With shades the start-up scroll glides between pixels. The new effects live in PSRAM (`views.cpp`, `motion.cpp`, made in `begin()`). Every mode 0.5-0.7 ms a frame, 7.5-9% of core 1 with shades. Not done: the song or patch name on change.
- **Knobs and number displays (2026-12-19, flashed, not yet wired):** to save pins, knobs take 3V3 and GND from shared wires (5 pins, was 13) and the five TM1637s share a clock (6 pins). One display above each knob shows its position, or (Show: Value) the real value of the parameter the knob is mapped to: decimals as they fit, thousands from 10000 up, a choice as its number. The TM1637 cannot be daisy-chained (no data out). Wiring page: https://claude.ai/artifact/HTikQpFCpNhCdMy41s4WZd
- **Test fits done (2026-12-19), fitting prototype `panel_P` made (decided in a grilling session):** pot hole 7.4 (7.0 too tight on the thread); tab slots tightened to 3.0 across (3.8 let the pot turn); matrix window 129.4 wide (128.8 bowed the blocks), and its lip's right wall open for 28 mm for the module's five header pins (`side_notch`); display window right, but the TM1637's 90-degree header lies flat on the panel's back: the user bends the pins to point back, a 1 mm relief sits under the header strip (`HEADER`), and the display's 3 mm lip is open on the right for 14 mm (`side_notch`); K0 pocket right. OLED and strip windows failed (OLED: a black bar along its bottom not counted; strip: a little short): left off, to be measured later. `layout_p`: 236 x 250, matrix centred on top, five displays over five knobs on shared columns at an even 44 mm pitch, K0 centred at the bottom, M3 in each corner. The K0's USB-C goes in its top edge: 30 mm (`USB_ROOM`) clear from there to the pot bodies. A 10 mm wall (1.6 thick) round the K0 pocket on the back, the middle 70 mm of the top wall open for the USB-C port and the switch (their positions not measured). K0 Max published size: 99 x 116 mm, 22 mm tall front, 24 mm rear (about 1 degree of tilt, ignored: under 0.2 mm over the wall). Page with mock-up and downloads: https://claude.ai/artifact/PEG6b7h1m3FRA6xdY7qCEN (assets uploaded by hand: re-upload after a rebuild).
- **Order (first plan):** print `test_*.stl` (gauge strip, a window per display, K0 frame), correct `PARTS` from the fits and caliper numbers, then print `panel_A.stl`. Not designed yet: how the boards are held (OLED and strip have no posts; hole spacings unknown), the box, the K0 tray.

## Risks to watch
- **CPU:** FM or wavetable with unison 4, plus 8 insert chains, can exceed both cores. Handled in 1d: voices are counted against a budget and, past the CPU limit, stolen by the clock. Insert effects are skipped while their channel is silent. If the phase 0 figure is poor, drop to 32 kHz before cutting features (about 38% more headroom; the small speaker will not show the difference).
- **Core 0 also runs Wi-Fi.** Handled by the shared voice list above.
- **Saving to flash stops the audio.** Tested in 1a: it does, sometimes. Every write fades the master out first (`audioQuietBegin/End`); phase 2 must not save while the transport runs.
- **PSRAM is slower than internal RAM.** Keep voice state, filter state and delay lines in internal RAM where they fit; put wavetables, samples and song data in PSRAM. Measured in 1c: wavetables play from PSRAM at little extra cost as long as few different ones are in use at once (see Choices made in 1c); samples (phase 3) are read in order, which is the easy case.
- **Flash size:** checked 2026-12-09 with `esptool flash_id`: **16 MB**, quad. Resolved.
- **The page grows to about 150 KB or more.** Serve it gzipped (build script, phase 0).
- **Web MIDI needs a secure page** (see HANDOFF.md); USB MIDI is the dependable route.

## E-ink terminal (2026-12-19)

Panel dashboard first, then the e-ink board hosts the web dashboard. Decided with the user in a grilling session.

### Goal
- A laptopless setup: synth, e-ink terminal and numpad work on their own, with no computer in the chain.
- The laptop link (e-ink on USB serial, a relay script on the Mac, the synth over its Wi-Fi WebSocket) is for development only.
- It is done when the relay script is gone: the synth itself speaks the link over the three-wire cable (step 2).

### Decided in the grilling
- Link: serial wire on its own pins (TX, RX, ground). Synth side GPIO 38 and 9 (free today); e-ink side from its header, to be confirmed on the board.
- The e-ink board is a generic terminal: it knows nothing about the synth at build time.
- Order: panel screens first, then the e-ink board hosts the web dashboard.
- The synth keeps its own Wi-Fi dashboard as a fallback for when no e-ink board is attached.
- Other displays stay as planned; the e-ink is an extra, added one by one with the rest.
- Power: the e-ink board's own USB cable for now.
- Editing: sound changes at once, the screen follows.
- Picture is clean with a faint ghost after 50 partial updates.

### Measured
- Full refresh 4.2 s; partial update 0.46 to 0.49 s whatever the size; whole screen partial 0.77 s.
- So: full refresh on screen change or after about 30 partials, never while a value is being turned.

### Step 0: the repo
- Create public `gitgiant/eink`; always commit and push to main there.
- Move `eink/poc` into it; replace espsynth's `eink/` folder with the submodule.
- Layout: `board/` (panel, dial, buttons, pins), `ui/` (lists, value editor, status page), `link/` (serial framing), `apps/terminal/` (the firmware), `apps/poc/`.
- Ignored: `secrets.h`, `backup/`, `build/`.

### Step 1: board basics (eink repo only)
- Confirm dial and button pins (Menu 2, Back 1, dial 6 / 4 / 5 are unverified).
- UI kit: scrolling list, value editor with a bar, status page, held-dial repeat that speeds up.
- Refresh policy from the measurements above.

### Step 2: the serial link
- Same binary messages as the WebSocket, in frames with a length, a check value and a page number, so one wire can carry several pages.
- Synth side: split `web.cpp` into "a page" and "how it is reached"; WebSocket and serial are two transports of one code path, nothing copied.
- Start at 921600 baud; measure errors and raise if clean.
- Synth sends on connect: its name, protocol version, the parameter table (names, groups, ranges, choices) and a description of the panel menus.

### Step 3: panel dashboard (all four chosen)
- Home and transport: song, channel, patch, tempo, Play, Stop, Record, Pattern or Song mode, pattern pick.
- Patches and songs: pick a preset or saved patch, load a song. Needs the 55 presets moved from the web page to the board, as one source both use.
- Mixer: level, pan, mute, solo, sends per channel.
- Sound parameters: every parameter by group, built from the table the synth sends.
- No piano roll, playlist, automation or MIDI learn on the panel.

### Step 4: e-ink board hosts the web dashboard
- The synth sends its page files over the wire; the e-ink board keeps them in flash by checksum and serves them.
- Each browser becomes a page number on the wire; songs, patches and WAV uploads are relayed.
- At start the synth asks the wire: if a host answers, its own Wi-Fi stays off; if not, Wi-Fi as today.
- The e-ink board takes the name `synth.local` while it hosts.
- Synth firmware updates are relayed over the wire into the existing updater.
- Browser audio last, only if 2 Mbaud holds; measured before promising it.

### Checks
- Each step flashed and tested, silently, on both boards; `page_check.py` must pass against the e-ink host unchanged.
- Measure the synth before and after its Wi-Fi goes off: CPU, dropouts, free memory.
- `tools/build.py usb` made to name the synth's port, now that two boards are plugged in.

### Risks
- The split of `web.cpp` touches the most-used code on the synth; done behind passing checks before anything new is added.
- Throughput for WAV uploads and browser audio over the wire is unproven.
- GPIO 9 is one of the last three analog pins; if a knob or pad needs it, the link moves to another pin.
- Another session shares the espsynth checkout (`display.cpp` has its uncommitted change): commit by path.

### Done so far (2026-12-19)
- Step 0, and the terminal side of steps 1 to 3 over the laptop link: `eink/` firmware (panel, keys, framed link, menus described by the host, screenshots) and `tools/eink_relay.py` standing in for the synth's side.
- Step 2, the synth's side: `terminal.cpp` describes the menus itself and is one more page to `web.cpp` (the split into "a page" and "how it is reached", for the terminal; browsers over the wire are step 4). The relay only carries frames now (TCP port 82 to the terminal's USB serial). `tools/terminal_check.py` checks it with no terminal.
- Found on the way: sending every value after each change held up the synth's main loop, so the synth sends only the open menu's values, and the terminal redraws only when a value it is told is new.
- Not as planned: the terminal's own messages stay JSON (the terminal is generic); the synth's binary messages will ride other channels of the same frames in step 4. The parameter table is not sent: the synth turns it into menus itself.
- The terminal listens for a host at its header too (GPIO 17 TX, 18 RX, 921600 baud; pins from Elecrow's schematic, which also agrees with the key pins). Unwired, so untested.
- Next: the user presses the keys and wires the cable (synth 38 to terminal 18, synth 9 to terminal 17, ground); then the relay goes; presets on the board.
- Still open for the cable: the whole menu tree is about 20 KB, sent in one go when the terminal says hello; at 921600 baud that holds the synth's main loop for about a quarter of a second. If that is heard or felt, send it in pieces from the loop.
