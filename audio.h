// Audio output: the I2S DAC and amp, the copy for the browsers, the task that renders the engine into them, and the meter.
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
void audioMute(bool mute);     // fade the output out (or back in), e.g. while new firmware is written
// The browser output (web.cpp sends it to the pages that asked). While it is on, the audio task
// keeps a copy of the last 0.19 s it rendered (silence in Silent mode). Frames are counted from
// when the board started; a frame is two int16 (left, right).
void audioStream(bool on);
// The displays' copies, mono: the mix (the sound as rendered, also in Silent mode), or one
// channel after its fader (before the shared echo and reverb). Kept while any of its users has it on.
enum { TAP_DISPLAY, TAP_LINK };
void audioTap(bool on, int user = TAP_DISPLAY);
void audioTapChannel(int ch);   // the channel the channel copy follows; -1: none
// The newest n samples (up to 1024), oldest first: of the mix (ch -1) or of the channel copy.
void audioTapRead(int ch, int16_t *dst, int n);
uint32_t audioStreamNow();    // the count of the frame rendered next
// Copies `frames` frames from frame `at` on and moves `at` past them; false if they are not all
// rendered yet. A reader that fell too far behind is moved on to what is still kept.
bool audioStreamRead(uint32_t &at, int16_t *dst, uint32_t frames);
// The engine sample (Engine::samplesRendered's count) heard at the amp at that moment (esp_timer
// microseconds), give or take a fraction of a millisecond. For recording.
int64_t audioHeardSample(int64_t micros);

// Writing to flash stops both cores for longer than the audio buffer lasts. Wrap a write in
// these: Begin fades the sound out; End fades it back in, forgets the dropouts the write
// caused and returns how many there were.
void audioQuietBegin();
uint32_t audioQuietEnd();
