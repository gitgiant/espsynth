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
| MIDI routing | MIDI channels 1-8 play synth channels 1-8; the page keyboard plays the selected channel. Recording live playing into a pattern is phase 4 (not planned in detail) | Today the MIDI channel is ignored |
| Sequencer format | 96 ticks per quarter note. Patterns up to 64 bars. A song's notes and automation live in RAM as fixed arrays; a new version is built beside the old one and swapped in at a block boundary | Needed before phase 2 so the page and firmware agree, and so the audio task never reads half-written data |
| Playhead | The board sends position and CPU/voice meters about 20 times a second; the page animates between updates | |
| Code layout | Engine in plain C++ files with no Arduino includes (`engine/`), so it also builds on the PC to render WAV files and time the code. Page kept as separate `.html/.js/.css` and packed into a gzipped header by a script. Build settings in `sketch.yaml` | The single 409-line `.ino` and the raw-string page will not survive a 10x growth. PC builds let most DSP bugs be found without flashing |
| Build settings | FQBN must add `PSRAM=opi`, `FlashSize=16M` and a custom partition table (2 x 3 MB app slots for OTA, about 9 MB LittleFS). Add Wi-Fi OTA updates | The current build command leaves PSRAM off, so the wavetable/sample plan would fail at the first allocation. Verify PSRAM type on first boot (`ESP.getPsramSize()`) |
| Output | Master limiter before the soft clip; each channel has headroom of 12 dB | Eight channels into one soft clipper will distort constantly |

## Phases (flash and test after each)
Each phase ends with numbers, not just "it works".

0. **Foundations (no new sounds), done 2026-12-09:** git repository with `secrets.h` ignored; split files; `sketch.yaml` with PSRAM, 16 MB flash, partitions, OTA; page build script; parameter table; binary protocol with state download on connect; block rendering; CPU and underrun meter on the page. *Done when:* the current synth sounds the same, two pages stay in sync, and the meter shows the cost of one voice. That figure sets the polyphony targets for everything after.
1. **Engine**
   - 1a. 8 channels, per-voice filter and filter envelope, mixer volume/pan/mute/solo, reverb and delay sends, MIDI channel routing, patch save/load. *Done when:* 16 voices play under 60% CPU with the page open, with no underruns in 10 minutes.
   - 1b. Analog upgrade (3 oscillators, unison, PWM, sync, ring mod, noise, sub) and the mod matrix.
   - 1c. FM, Wavetable (built-in tables only) and Pluck modes.
   - 1d. Insert effects and the second core, with voice stealing against the measured CPU budget.
2. **Piano roll** and the on-board pattern sequencer (transport, tempo, loop, note lane, slides, tools, undo). *Done when:* a pattern loops for 10 minutes with zero timing drift against a metronome track and survives edits while playing.
3. **Playlist**, automation clips, song saving, MIDI file import/export, WAV import, Sampler mode.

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

## Risks to watch
- **CPU:** FM or wavetable with unison 4, plus 8 insert chains, can exceed both cores. Plan: count voices against a CPU budget (measured by the meter) and steal voices when it runs out. Insert effects are skipped while their channel is silent. If the phase 0 figure is poor, drop to 32 kHz before cutting features (about 38% more headroom; the small speaker will not show the difference).
- **Core 0 also runs Wi-Fi.** Handled by the shared voice list above.
- **Saving to flash stops the audio.** While a flash sector is erased, both cores pause code that is not in RAM, for tens of milliseconds, far longer than the 12 ms audio buffer. Plan: save only while the transport is stopped, or fade the master out for the write. Test this in 1a.
- **PSRAM is slower than internal RAM.** Keep voice state, filter state and delay lines in internal RAM where they fit; put wavetables, samples and song data in PSRAM, and measure wavetable playback from PSRAM in 1c.
- **Flash size:** checked 2026-12-09 with `esptool flash_id`: **16 MB**, quad. Resolved.
- **The page grows to about 150 KB or more.** Serve it gzipped (build script, phase 0).
- **Web MIDI needs a secure page** (already documented in HANDOFF.md); USB MIDI is the dependable route.
