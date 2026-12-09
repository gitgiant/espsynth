// Audio output: the I2S amp, the task that renders the engine into it, and the meter.
#pragma once
#include "src/engine/engine.h"

extern Engine engine;

struct Meter {
  Engine::Stats stats;
  uint32_t dropouts;   // audio buffers that went out empty because rendering was late (since boot)
};

void audioStart();
bool audioMeter(Meter &m);     // true when a new reading is ready (about 10 a second)
void audioMute(bool mute);     // silence the output, e.g. while new firmware is written
