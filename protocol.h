// WebSocket protocol between the page and the board (port 81, binary frames).
// Byte 0 is the message type. Numbers are little-endian. web/app.js mirrors this file;
// bump PROTOCOL_VERSION whenever a message changes shape.
// "channel" is a synth channel, 0..7. Global parameters ignore it.
#pragma once
#include <stdint.h>

const uint8_t PROTOCOL_VERSION = 31;

enum : uint8_t {
  // page -> board
  MSG_NOTE_ON      = 0x01,  // channel, note, velocity, then (optional) uint32 when it was played, in the
                            //   board's microseconds (see MSG_PING): the board takes the Wi-Fi lag off for recording
  MSG_NOTE_OFF     = 0x02,  // channel, note, then (optional) uint32 when, as MSG_NOTE_ON
  MSG_PARAMS       = 0x03,  // channel, then any number of { parameter id, float32 value }
                            //   also board -> page, to tell the other open pages about a change
  MSG_BEND         = 0x04,  // channel, int16 (-8192..8191 = -2..+2 semitones)
  MSG_PANIC        = 0x05,  // all notes off, every channel
  MSG_SCOPE        = 0x06,  // ask for a snapshot of the output (answered with MSG_SCOPE_DATA)
  MSG_SILENT       = 0x07,  // 1 or 0: send silence to the amp while everything else carries on (snapshots,
                            //   meters and CPU load are as if it played). For tests. It lasts until the
                            //   page that asked says 0 or disconnects.
  MSG_LISTEN       = 0x08,  // 1 or 0: send this page the sound (MSG_AUDIO) while the global parameter Browser is
                            //   on. It lasts until the page says 0 or disconnects.
  MSG_PATCH_SAVE   = 0x10,  // channel, then the patch name: save that channel's patch
  MSG_PATCH_LOAD   = 0x11,  // channel, then the patch name: load it into that channel
  MSG_PATCH_DELETE = 0x12,  // 0, then the patch name
  // Songs saved on the board (see store.h). A loaded song (and New) reaches every page as on connect:
  // MSG_HELLO, then every setting, pattern, the playlist and the automations.
  MSG_SONG_SAVE    = 0x13,  // 0, then the name: save the song and every setting under that name
  MSG_SONG_LOAD    = 0x14,  // 0, then the name: stop, and replace the song and every setting with it
  MSG_SONG_DELETE  = 0x15,  // 0, then the name
  MSG_SONG_NEW     = 0x16,  // 0: stop, and empty the patterns, playlist and automations (sounds stay)
  // The sequencer (see src/engine/song.h). A note on the wire is 10 bytes: uint16 start, uint16 length
  // (ticks, 96 to a beat), uint8 channel, key, velocity (1..127), flags (1 = slide note, 2 = muted: not played), int8 pan
  // (-100..100), fine pitch (cents, -100..100).
  MSG_SEQ_EDIT     = 0x20,  // pattern, then any number of { uint8 1 = add / 0 = delete, note }. A delete
                            //   names a note by channel, key and start; an add replaces a note with the same
                            //   three. Applied together, and passed on to the other pages as it came.
  MSG_SEQ_LENGTH   = 0x21,  // pattern, bars (1..64, of the time signature: the parameters sigBeats and
                            //   sigUnit). Also board -> page: to the other pages, and to every page for every
                            //   pattern after the time signature changed (patterns keep their bars)
  MSG_TRANSPORT    = 0x22,  // command (0 stop, 1 play the pattern, 2 pick the pattern, 3 play the song,
                            //   4 loop region: pattern, uint16 from, uint16 to; to <= from clears it),
                            //   pattern, then the start tick (play only; leave it out to start at 0): uint16
                            //   for the pattern, uint32 for the song. Every page sees the result in MSG_PLAYHEAD.
  // The playlist (see Clip in src/engine/song.h). A clip on the wire is 12 bytes: uint32 start, uint16
  // length (ticks), uint16 offset into its pattern, uint8 track (0..15), kind (0 = pattern, 1 = automation), pattern or automation, flags
  // (1 = muted).
  MSG_PL_EDIT      = 0x23,  // 0, then any number of { uint8 1 = add / 0 = delete, clip }. A delete names a clip
                            //   by track and start; an add replaces a clip on the same two. Passed on as it came.
  MSG_PL_MUTE      = 0x24,  // uint16 muted tracks (a bit each). Passed on to the other pages.
  MSG_AUTO         = 0x25,  // automation (0..31), channel, parameter id, uint16 length in ticks, then points
                            //   { uint16 tick, uint16 value 0..65535, int8 tension -100..100, uint8 shape 0..3 }
                            //   (the line to the next point: Song::bend()): replaces the whole automation (no points:
                            //   empty). Both ways: on connect the board sends every automation that has points;
                            //   a page's is passed on as it came (or, if refused, the board's goes back to it).
  MSG_RECORD       = 0x26,  // 0, then 1 or 0: the Record button (see src/engine/rec.h), or 2 held down and 3 let go:
                            //   held while something plays, it records only until then. Play while it is on
                            //   counts in a bar first. Every page sees it in MSG_PLAYHEAD.
  MSG_PING         = 0x27,  // 0, then uint32 anything: answered at once with MSG_PONG (the page's clock sync)
  // MIDI mappings (midimap.h). A mapping on the wire is 16 bytes: uint8 source (0 CC, 1 note), number,
  // MIDI channel (0..15, 255 any), kind (0 parameter, 1 action), parameter id or action, synth channel
  // (0..7, 255 the played channel), curve (0 linear, 1 log, 2 exp), 0, then float32 from, float32 to.
  MSG_MIDI_MAP     = 0x28,  // 0, then every mapping: replaces the table (saved on the board). Both ways: on
                            //   connect, and passed on to the other pages (or, if refused, the board's goes back)
  MSG_MIDI_LEARN   = 0x29,  // 0, then 1 or 0: this page is waiting for a control to be moved. While it waits,
                            //   CCs and note-ons from the board's MIDI ports go to it (MSG_MIDI_HEARD), not to
                            //   the synth. It lasts until it says 0 or disconnects.
  // The number pad on the USB port (k0.h).
  MSG_K0           = 0x2A,  // page -> board: what (k0.h: 0 profile, 1 layout, 2 scale, 3 root, 4 octave + 1,
                            //   5 MIDI channel, 6 keys, 7 chord, 8 chord quality, 9 to 14 the chord modifiers
                            //   7th, 9th, 11th, 13th, sub bass, bass note, 15 latch; 16 save the profile, 17 all
                            //   notes off), value.
                            //   board -> page: plugged in (0/1), firmware major, minor, the sixteen settings, then
                            //   the eight profiles' names, separated by '\n'   (on connect and when anything changes)

  // Drum kit mode (Engine::KitPad): a channel's 16 pads, 8 bytes each: what it plays (sample slot 0..15,
  // 32 + a drum of drums.h, 255 nothing), int8 tune (semitones, -24..24), level (0..100 %), decay (0 the whole
  // sound, 1..127 shorter to longer), choke group (0 none, 1..4), and for a drum tone, snap and drive (0..100 %).
  MSG_KIT          = 0x2B,  // channel, the 16 pads, then the pads' sounds from the SD card, '\n' between them (hits.h; may be
                            //   left out: none): replaces the channel's kit. Both ways: on connect
                            //   (every channel), after a patch or song load, and passed on to the other pages
  // 0x2C was MSG_FAVS, up to protocol 26
  MSG_EXTRAS       = 0x2D,  // The settings that only the e-ink board has (extras.h). page -> board: 0, which, value.
                            //   board -> page: the numpad's battery in % (255: not known), how many settings, their
                            //   values, then the names of the chords on 1-9, separated by '\n'   (on connect and when
                            //   anything changes; never from a board without them)
  MSG_PLAYLISTS    = 0x31,  // The playlists of saved songs (playlists.h). page -> board: 0, then a letter and lines of text: P play
                            //   the chosen one, C name: choose ("" all songs), N name: a new one, D name: delete, R name, new
                            //   name: rename, S name, songs: what is in it, F the next song, B the one before, E playlist mode off. board -> page: the chosen one's name, then a line for
                            //   each playlist, "name\tsong\tsong..."   (on connect and when anything changes)
  MSG_VOTE         = 0x33,  // The open song's vote, kept in its file: 0 down, 1 none, 2 up. page -> board: 0, then the vote.
                            //   board -> page: the vote   (on connect, and after each MSG_SONG_LIST)
  MSG_LIVEFX       = 0x30,  // Live FX (fxpad.h). page -> board: 0, then 0 key (effect, 1 down / 0 up), 1 keep, 2 combo (0..2,
                            //   down), 3 put (what, effect, value: fxPut), 4 setting (which, value), 5 this page's window
                            //   is open (1 / 0), 6 everything off. board -> page, on connect and when it changes: flags (1 the
                            //   number pad is in FX mode), uint16 effects on, uint16 kept on, combos in use, combos held,
                            //   int8 target (-1 the mix), int8 the knob's effect (-1 none), int8 DJ filter, its resonance,
                            //   the settings, each effect's character, each effect's amount
  MSG_LIVEFX_NAMES = 0x8A,  // the effects, then the settings, a line each: "name\tchoice|choice..."   (on connect)
  MSG_WORDS        = 0x32,  // What a channel in Voice mode sings (words.h). page -> board: channel, then the words, a phrase a line.
                            //   board -> page: channel, how they stand (0 ready, 1 being worked out, 2 the voice data is
                            //   missing, 3 too long), uint16 syllables, then the words   (on connect and when anything changes)
  MSG_UNDONE       = 0x2E,  // page -> board: 0, then 1 undone or 0 done again: the e-ink panel says so
  MSG_HISTORY      = 0x2F,  // page -> board: 0, then 0 undo the song's last step, or if that was just undone do it again;
                            //   1 back, 2 forward; 3 keep what was just played (Recorder::keep). The board's own undo
                            //   (history.h) has every change, whoever made it. What changed comes back as it is now

  // board -> page
  MSG_EXTRA_NAMES  = 0x89,  // what MSG_EXTRAS counts: a line for each, "group\tname\tchoice|choice..." (extras.h)   (on connect,
                            //   before the first MSG_EXTRAS)
  MSG_HELLO        = 0x80,  // protocol version, parameter count, channel count   (sent on connect)
  MSG_STATE        = 0x81,  // channel, then one float32 per parameter            (on connect, one per
                            //   channel; again for a channel after a patch is loaded into it)
  MSG_PATCH_LIST   = 0x82,  // the saved patch names, separated by '\n'    (on connect and when it changes)
  MSG_SONG_LIST    = 0x86,  // the current song's name ("" if none), then the saved song names, all separated
                            //   by '\n'   (on connect and when either changes)
  MSG_SAMPLE_LIST  = 0x87,  // uint32 room (samples a new sound may have), then for each slot with a sound:
                            //   uint8 slot (0..15), uint32 length (samples), uint32 sample rate, uint16
                            //   the loop's tempo in 0.01 bpm (0: not a loop), uint8 its length in beats,
                            //   uint8 name length, the name   (on connect and when a slot changes; see samples.h)
  MSG_TABLE_LIST   = 0x88,  // for each imported wavetable that is not empty: uint8 table (0..3 = User 1..4),
                            //   uint8 name length, the name   (with MSG_SAMPLE_LIST)
  MSG_NOTICE       = 0x83,  // 0 = info or 1 = problem, then a line of text to show the user
  MSG_PLAYLIST     = 0x85,  // flags (as MSG_PATTERN), uint16 muted tracks, then clips. On connect, in parts of at
                            //   most 200 clips; again after an edit the board refused.
  MSG_PATTERN      = 0x84,  // pattern, uint16 length in ticks, flags (1 = first part: forget the notes you
                            //   have; 2 = last part), then notes. On connect, every pattern, in parts of
                            //   at most 200 notes; again for a pattern after an edit the board refused.
  MSG_METER        = 0x90,  // uint16 cpu, peak, perVoice, effects (each in 0.01 % of one core),
                            //   uint8 voices, uint8 max voices, uint32 dropouts,
                            //   then one uint8 level per channel,
                            //   then uint16 inserts, second core (0.01 % of one core)   (10 times a second)
  MSG_SCOPE_DATA   = 0x91,  // uint16 sample rate / 10, then 4096 int16 samples of the output (left side)
  MSG_PLAYHEAD     = 0x92,  // playing (0/1), pattern, uint32 position in 1/256 tick (in the pattern, or in Song
                            //   mode in the song), then since play started: uint32 ticks, uint32 samples, uint32
                            //   notes started, then uint8 Song mode (0/1), then uint8 recording flags (1 Record is
                            //   on, 2 counting in, 4 a take is recording), then the loop region: uint8 pattern (255: none), uint16 from,
                            //   uint16 to   (with the meter while playing; when
                            //   stopped once a second, and when it changes)
  MSG_PONG         = 0x93,  // the ping's uint32, the board's microseconds (uint32) when it answered, then the
                            //   position heard then (int32, 1/256 tick in the pattern or song; -1 if stopped)
  MSG_MIDI_HEARD   = 0x95,  // source (0 CC, 1 note), number, MIDI channel, value, then 1 = to the page learning
                            //   (not applied) or 0 = a mapped control moved (for its blink; at most every 80 ms)
  MSG_MIDI_ACTION  = 0x96,  // action (midimap.h ACT_*), synth channel (255: the page's own), value (0..127):
                            //   do it. To the page that sent something last.
  MSG_AUDIO        = 0x97,  // 0, uint16 sample rate / 10, uint32 the first frame's count since the board started
                            //   (a jump means frames were left out), then 512 frames of the sound as it goes to
                            //   the outputs: int16 left, int16 right   (86 a second, to the pages that asked)
  MSG_REC_NOTES    = 0x94,  // pattern, uint16 group, int32 the first note's start before rounding (1/256 tick),
                            //   then notes: recorded, already in the pattern (an add, as MSG_SEQ_EDIT's). Notes
                            //   of one group are one pass of the loop: one undo step.
};
