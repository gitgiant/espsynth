// The numpad over Bluetooth Low Energy (blepad.cpp).
#pragma once
#include <Arduino.h>
void blepadStart();
String blepadText();   // for the bar: key, scale, chord type
String blepadNotes();  // the last notes
void blepadLoop();       // from loop(): does what M1-M4 asked for
void blepadLock(bool on);   // around every call of padplay.h
enum : int { HELP_NOTES, HELP_CHORDS, HELP_NO_NUMPAD, HELP_SILENT /* joined, but no key has come yet */, HELP_SLICES, HELP_DRUMS };
void blepadSlices(int first, int count, bool drums);   // the channel's sample is sliced, or it is a drum kit (padSlices); count 0: neither
int blepadSlicePage();
int blepadSliceLast();
int partnerGet();        // the partner of the scale set (PAD_PARTNER): 0 none, or 1 + scale; up to partnerMax(); from k0_ble.cpp
int partnerMax();
void partnerSet(int v);
String partnerText(int v);
int morphGet();          // Morph is on (PAD_MORPH)
void morphSet(int v);
int morphKeysGet();      // which keys move, and how (PAD_MORPH_KEYS), 0-3
void morphKeysSet(int v);
String morphKeysText(int v);
int keyChangeGet();      // how + and the knob pressed change the key (PAD_KEY_CHANGE), 0-3
void keyChangeSet(int v);
String keyChangeText(int v);
const int SLIDE_MOST = 7;
int slideGet();          // how long the bass slides (0 held, knob pressed), 0-SLIDE_MOST
void slideSet(int v);
String slideText(int v);
// The effects of the numpad's key lights: which for what (LIGHT_ROWS of them, in the menu's order), as in its firmware.
const int LIGHT_ROWS = 10, LIGHT_EFFECTS = 16;
bool lightsOnGet();              // all of the numpad's lights: off saves its battery
void lightsOnSet(bool on);
int lightGet(int row);
void lightSet(int row, int effect);
const char *lightName(int row);
const char *lightText(int effect);
bool smoothGet();        // chords turned to lie close to the one before (PAD_SMOOTH)
void smoothSet(bool on);
int presetGuardGet();     // while a song plays, a preset for a channel it uses is asked for twice (entry.inc)
void presetGuardSet(int on);
bool presetGuard(bool knob);   // true: this one only warned. knob: its next clicks belong to the same turn
void presetGuardReset();  // another song
int blepadHeard();        // what was played since the last call: a key, 128 as all are let go, -1: nothing
int blepadBattery();      // the numpad's, in percent; -1: not known
String blepadChord(int i);   // the name of the chord struck last (-1), or of the one on key 1-9 (0-8), or Num / * in Morph (9-11)
int blepadChordKey();     // the number key struck last, less one, or 9-11 for Num / * in Morph; -1: none yet
int blepadHelp();         // which keys the panel should explain now
// What the keys are set to do (mkeys.h): M_SETTINGS of them, a key's gestures one after the other.
#include "mkeys.h"
String mKeyName(int k);
int mKeyGet(int i);
void mKeySet(int i, int v);
int mKeyMost(int i);
const char *mKeyText(int i, int v);
int mKeyFor(int what);   // the first key that does it (MK_...), or -1
String mKeyLine(int k, int most, bool caps);  // all that the key does, in so many characters; empty: nothing
bool mKeyCombo(int k);   // in Live FX the key is a saved combo
bool fxLeft();            // Live FX (fxpad.h): an effect or its filter is still on, with its screen closed
