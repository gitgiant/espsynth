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
uint16_t audioPeak();         // loudest sample (0..32767) rendered since the last call
bool audioMeter(Meter &m);     // true when a new reading is ready (about 10 a second)
// Silence at the amp only: the engine renders as usual, so snapshots, meters and the CPU
// figures are the same as when it is heard. For tests that should not make a sound.
void audioSilent(bool on);
void audioMute(bool mute);
// The engine sample (Engine::samplesRendered's count) heard at the amp at that moment (esp_timer
// microseconds), give or take a fraction of a millisecond. For recording.
int64_t audioHeardSample(int64_t micros);     // fade the output out (or back in), e.g. while new firmware is written

// Writing to flash stops both cores for longer than the audio buffer lasts. Wrap a write in
// these: Begin fades the sound out; End fades it back in, forgets the dropouts the write
// caused and returns how many there were.
void audioQuietBegin();
uint32_t audioQuietEnd();
