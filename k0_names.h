// The number pad's names for its scales and chords, as both k0.cpp (USB) and k0_ble.cpp (Bluetooth) say them.
// web/k0.js has them too: tools/build.py stops if they differ.
#pragma once

static const char *const QUALITIES[] = {"Scale's own", "Major", "Minor", "Sus4", "Sus2", "Diminished"};
static const char *const SCALES[] = {"Major", "Minor", "Harmonic minor", "Melodic minor", "Dorian", "Phrygian", "Lydian", "Mixolydian",
                                     "Locrian", "Major pentatonic", "Minor pentatonic", "Blues", "Whole tone", "Hirajoshi", "In", "Kumoi",
                                     "Phrygian dominant", "Double harmonic", "Bhairav", "Hungarian minor", "Chromatic"};
static const char *const ROOTS[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const CHORDS[] = {"Triad", "Seventh", "Sus2", "Sus4", "Power", "Add9", "Ninth", "Major", "Minor", "Diminished",
                                     "Augmented", "Major 7th", "Minor 7th", "Dominant 7th"};
