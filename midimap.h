// MIDI mappings: which controller knob, fader, pad or key moves which parameter or does which
// action. One table for the whole synth, kept in /midimap.txt. The board applies it to MIDI on its
// USB port and COM port; the page gets a copy and applies it to Web MIDI (web/midimap.js), so the
// two must agree: the rules below are the same in both.
//
// A mapping listens to a controller (CC) or a note on one MIDI channel (or any). Many mappings may
// listen to the same control (one knob, several parameters) and many controls may move one parameter.
// - A CC sets a parameter: its 0..127 goes through the curve (linear, log, exp), then across
//   from..to (stored values: 0..1 knob positions, or choice numbers, rounded). from > to inverts it.
// - A note-on toggles a parameter: choices step from `from` towards `to` and wrap; other
//   parameters flip between from and to. A mapped note does not play (its note-off is dropped too).
// - Actions (play/stop, record, presets, channel) fire on a note-on or when a CC rises past 64;
//   Channel (pick) follows a CC across its travel instead. The page does them (the board only has
//   play/stop and record, for when no page is open).
// - `ch` is the synth channel a channel's parameter (or preset action) belongs to, or PLAYED: the
//   channel the controller plays (the MIDI channel here; the selected channel for Web MIDI, and the
//   panel's channel for a knob wired to the board).
// The parameter table's last column (param_list.h) gives the defaults.
#pragma once
#include <Arduino.h>

namespace MidiMap {
enum : uint8_t { SRC_CC = 0, SRC_NOTE = 1 };
enum : uint8_t { KIND_PARAM = 0, KIND_ACTION = 1 };
enum : uint8_t { ACT_PLAY = 0, ACT_RECORD, ACT_PRESET_PREV, ACT_PRESET_NEXT, ACT_CHAN_NEXT, ACT_CHAN_PREV, ACT_CHAN_PICK, ACT_COUNT,
                 ACT_OWN_SPOT = ACT_COUNT };   // not for a control: a song has opened, the player goes to channel `value` (web.cpp, ownSpot)
enum : uint8_t { CURVE_LIN = 0, CURVE_LOG, CURVE_EXP };
const uint8_t ANY = 255, PLAYED = 255;
const int MAX = 128;
const int WIRE = 16;   // bytes of one mapping on the wire (protocol.h MSG_MIDI_MAP)

struct Map {
  uint8_t src, num, midiCh, kind, target, ch, curve;
  float from, to;
};
}

void midimapLoad();                               // from flash (the defaults if there is no file); storeStart calls it
bool midimapLearnable(int param);                 // a parameter that can be mapped (-1: no)
// The whole travel of a CC to one parameter, in place of all that it did. False: the table is full.
bool midimapAssign(uint8_t cc, uint8_t midiCh, int param, uint8_t ch);
uint32_t midimapChanges();                        // counts changes, for storeLoop
bool midimapSave();                               // to flash
// The whole table on the wire (protocol.h MSG_MIDI_MAP, after the type byte and the 0), and back.
size_t midimapToWire(uint8_t *out, size_t room);
bool midimapFromWire(const uint8_t *p, size_t len);   // false: refused (too many or not valid)
// One MIDI message from the USB or COM port. True if the mappings took it (do not play it).
// `heard` is when it was heard (for recording).
bool midimapHandle(uint8_t type, int midiCh, uint8_t d1, uint8_t d2, int64_t heard);
