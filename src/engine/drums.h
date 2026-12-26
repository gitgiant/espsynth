// The Drum kit's own drums (drums.cpp): what a pad plays when its slot is SYNTH_PAD + one of these
// instead of a sample's (Engine::KitPad). web/kit.js has the same list (build.py compares them).
#pragma once
#include <stdint.h>

enum { DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_HAT, DRUM_CYMBAL, DRUM_TOM, DRUM_RIM, DRUM_COWBELL, DRUM_SHAKER, DRUM_CLAVE, DRUM_KINDS };
// Each drum's name, what its two own settings (KitPad::tone, KitPad::snap) are, the Decay that 0 stands for, and how
// loud a sound from the card is in its place (Engine::setHit), to keep a kit's balance.
struct DrumInfo { const char *name, *tone, *snap; uint8_t decay; float loud; };
static const DrumInfo DRUMS[DRUM_KINDS] = {
  {"Kick", "Sweep", "Click", 82, 11.9f},
  {"Snare", "Noise", "Snap", 64, 8.9f},
  {"Clap", "Bright", "Spread", 68, 6.4f},
  {"Hat", "Bright", "Noise", 41, 4.7f},
  {"Cymbal", "Bright", "Noise", 110, 6.3f},
  {"Tom", "Sweep", "Skin", 78, 6.0f},
  {"Rim", "Bright", "Click", 40, 9.9f},
  {"Cowbell", "Bright", "Click", 72, 6.3f},
  {"Shaker", "Bright", "Soft", 45, 7.2f},
  {"Clave", "Bright", "Click", 48, 10.5f},
};
