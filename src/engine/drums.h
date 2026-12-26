// The Drum kit's own drums (drums.cpp): what a pad plays when its slot is SYNTH_PAD + one of these
// instead of a sample's (Engine::KitPad). web/kit.js has the same list (build.py compares them).
#pragma once
#include <stdint.h>

enum { DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_HAT, DRUM_CYMBAL, DRUM_TOM, DRUM_RIM, DRUM_COWBELL, DRUM_SHAKER, DRUM_CLAVE, DRUM_KINDS };
// Each drum's name, what its two own settings (KitPad::tone, KitPad::snap) are, and the Decay that 0 stands for.
struct DrumInfo { const char *name, *tone, *snap; uint8_t decay; };
static const DrumInfo DRUMS[DRUM_KINDS] = {
  {"Kick", "Sweep", "Click", 82},
  {"Snare", "Noise", "Snap", 64},
  {"Clap", "Bright", "Spread", 68},
  {"Hat", "Bright", "Noise", 41},
  {"Cymbal", "Bright", "Noise", 110},
  {"Tom", "Sweep", "Skin", 78},
  {"Rim", "Bright", "Click", 40},
  {"Cowbell", "Bright", "Click", 72},
  {"Shaker", "Bright", "Soft", 45},
  {"Clave", "Bright", "Click", 48},
};
