// The Keychron K0 Max number pad with its MIDI firmware (keychron/), plugged into the USB port:
// its settings, read and changed over system exclusive (keychron/docs/PROTOCOL.md). The numpad
// is in charge: what is here is a copy of what it last said. Everything is for loop().
#pragma once
#include <Arduino.h>

// A setting's value is as the numpad counts it: profile 0..7, layout, scale, root 0..11, octave
// + 1 (0 is octave -1), channel 1..16, keys 0 controller / 1 number pad, the chord layout's chord.
// Then the chord modifiers, which shape what the chord layout's pads play and are not part of a
// profile (a profile change or a power loss takes them off): quality (0 the scale's own, major,
// minor, sus4, sus2, diminished) and six that are off or on. Then latch, off or on.
enum : uint8_t { K0_PROFILE, K0_LAYOUT, K0_SCALE, K0_ROOT, K0_OCTAVE, K0_CHANNEL, K0_MODE, K0_CHORD,
                 K0_QUALITY, K0_SEVENTH, K0_NINTH, K0_ELEVENTH, K0_THIRTEENTH, K0_SUB, K0_BASS, K0_LATCH, K0_SETTINGS,
                 // Not settings:
                 K0_SAVE = K0_SETTINGS,     // stores the profile as it is now
                 K0_PANIC };                // all notes off
const int K0_PROFILES = 8;

struct K0State {
  bool present;                 // a numpad answered
  uint8_t firmware[2];          // major, minor
  uint8_t v[K0_SETTINGS];
  char names[K0_PROFILES][17];  // the profiles': stored ones as they were when the numpad was plugged in
};

void k0Loop();
const K0State &k0State();
uint32_t k0Version();                       // counts up whenever the state changes
void k0Set(uint8_t what, uint8_t value);    // out of range, or no numpad: nothing happens
void k0Save();
void k0Panic();                             // the numpad lets go of every note, and tells the synth to

// For menus: a setting's name, its lowest and highest value, and a value in words.
const char *k0Label(uint8_t what);
int k0Min(uint8_t what);
int k0Max(uint8_t what);
String k0Text(uint8_t what, int value);
