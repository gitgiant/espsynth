// What the number keys of the numpad play when it sends plain key presses (Bluetooth): single notes, or the
// numpad's own chord mode, by its firmware's engine (engine.c, copied in by build.sh). No Arduino in here:
// padplay_test.cpp runs it on a computer. Not for two tasks at once: blepad.cpp holds a lock.
#pragma once
#include <stdint.h>

void padBegin();
// The keys that are down now (USB key codes, 0 = none). channel: 0-7.
void padKeys(const uint8_t *now, uint8_t channel, uint32_t ms);
void padTick(uint32_t ms);        // often: . held switches between notes and chords
void padRelease();                // the numpad has gone: everything off
void padSilence();                // stops the notes; keys still down do nothing more

// Settings. Scale, chord type and quality are numbered as in the numpad's engine.h (built-in ones only), the octave as
// it is + 1; the chord's notes start in it, single notes an octave above. Values out of range are left alone.
enum : uint8_t { PAD_SCALE, PAD_ROOT, PAD_OCTAVE, PAD_CHORD, PAD_CHORDS /* 0 notes, 1 chords */,
                 PAD_QUALITY /* 0 the scale's own, major, minor, sus4, sus2, dim */, PAD_7, PAD_9, PAD_11, PAD_13, PAD_SUB, PAD_BASS,
                 PAD_SMOOTH /* 1: a chord is turned to lie close to the one before it */,
                 PAD_KEY_CHANGE /* padKeyStep(): by fifths, semitones, major thirds, or to the relative scale */,
                 PAD_MORPH /* 1: chords, and what some keys play goes with the chord played last */, PAD_MORPH_KEYS /* which, and how: MORPH_ */,
                 PAD_PARTNER = 32 /* + a scale: the one + held swaps it for, as 1 + scale; 0 none */ };
// Morph, a mode of its own beside notes and chords, with all that chords have. Top row (after INK Synth's chord grid, whose
// plain chords stay while the richer ones move): 1-6 stay, 7-9 are a step up, a fifth down and a third down from the last
// chord, each a step richer than the chord type (7ths). Num / * above them, in every way, are the other way round: a step
// down, a fifth up, a third up, richer still: 9ths, or 7sus4 where the scale's 9th would grate (a semitone over the root,
// as INK does), or only the 7th where that has no perfect 5th (Bm7b5). So they shape no chords in Morph, and come here as PAD_ABOVE and the next two. The other ways: 5 is the last one again, and the keys around it lie so
// many steps of the scale from it. They move when all of them are let go, so that keys held together keep their places,
// and stay in the octave set. A new way is one row of MORPHS (padplay.cpp).
enum : uint8_t { MORPH_TOP, MORPH_STEPS /* the scale, up and down */, MORPH_THIRDS, MORPH_FIFTHS /* 4 and 6 a step, 2 and 8 a fifth */, MORPH_WAYS };
const int PAD_COUNT = 9;          // chords: 1-9
const int PAD_MORPHS = PAD_COUNT + 3;   // and Num / * in Morph
const uint8_t PAD_ABOVE = 0x74;   // the key codes of those three, which are no keyboard's here
// With * held it steps from its 7th to the 9th, 11th and 13th, then through them an octave higher; back, an octave lower.
// The knob, `by` clicks clockwise, with `pressed` if it is held down: bends the chord that is held (turned: its
// voicing; pressed and turned: its colour or how rich it is) until it is let go. False if none is held.
bool padBend(int by, bool pressed, uint32_t ms);
// The knob while 0 or - is held: the bass or the lead walks along the scale, with the chord's own notes. With both held
// it is the one pressed last, and with the knob pressed the other one. The lead alone, pressed: along the chord's notes. False if this is not for them.
bool padWalk(int by, bool pressed, uint32_t ms);
// The knob while + is held: a brighter scale clockwise, a darker one back, until + is let go. False if + is not held.
bool padScaleStep(int by, uint32_t ms);
// And pressed and turned: another key, up clockwise, down back, by PAD_KEY_CHANGE. It stays.
bool padKeyStep(int by, uint32_t ms);
const char *padChord();           // the name of the chord struck last, as it is now; "" before one and for notes
const char *padName(int i);       // and of the ones on 1-9, and in Morph on Num / *, with nothing held
// How dark (0) or bright the scale is, 7 for Dorian, with the chord held: flipped, bent or with + held.
const int PAD_TONE_MAX = 14;
int padTone();
// A sliced sample is played: 1-9 are its first slices, then 0 . Enter + - * / (SLICE_KEYS in all), and Num goes on to
// the next of them. `first`: the first slice's note, `count`: how many there are; count 0: notes and chords again.
const int SLICE_KEYS = 16;
void padSlices(int first, int count, bool drums = false);   // drums: the Drum synth's twelve, in the order of DRUM_KEYS
int padSlicePage();               // the slice on 1, less one
int padSliceLast();               // the slice played last, -1: none yet
int padGet(int what);
void padSet(int what, int value);
void padText(char *to, int size); // for the panel: the root, the scale, the chord type and what shapes it now
void padNotes(char *to, int size);   // the last notes
void padSend(uint8_t a, uint8_t b, uint8_t c);   // provided by blepad.cpp (or the test): a MIDI message
void padSlide(uint8_t channel, uint8_t from, uint8_t to);   // the same: one held note glides to another, the rest stay
void padDrop(uint8_t channel, uint8_t note);               // the same: a note slid onto one that a chord has, and one of the two ends
