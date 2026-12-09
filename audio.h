// Audio output: the I2S amp, the task that renders the engine into it, and the meter.
#pragma once
#include "src/engine/engine.h"

extern Engine engine;
const int AUDIO_SAMPLE_RATE = 44100;

struct Meter {
  Engine::Stats stats;
  uint32_t dropouts;   // audio buffers that went out empty because rendering was late (since boot)
};

void audioStart();
bool audioMeter(Meter &m);     // true when a new reading is ready (about 10 a second)
// Silence at the amp only: the engine renders as usual, so snapshots, meters and the CPU
// figures are the same as when it is heard. For tests that should not make a sound.
void audioSilent(bool on);
void audioMute(bool mute);     // fade the output out (or back in), e.g. while new firmware is written

// Writing to flash stops both cores for longer than the audio buffer lasts. Wrap a write in
// these: Begin fades the sound out; End fades it back in, forgets the dropouts the write
// caused and returns how many there were.
void audioQuietBegin();
uint32_t audioQuietEnd();
