// The synth engine. Plain C++ with no Arduino includes, so it also builds on a PC
// (see tools/render.cpp).
//
// Threads: one control thread calls noteOn/noteOff/setParam/...; one audio thread calls
// render() and takeStats(). Nothing here blocks or allocates.
#pragma once
#include <atomic>
#include <stdint.h>
#include "params.h"

class Engine {
 public:
  static const int BLOCK = 32;        // frames per render block; modulation updates once per block
  static const int NUM_VOICES = 12;

  void init(float sampleRate);

  // ---- control thread ----
  void noteOn(uint8_t note, uint8_t velocity);
  void noteOff(uint8_t note);
  void allNotesOff();
  void setBend(float semitones);
  void setParam(int id, float value);          // clamped; out-of-range ids are ignored
  float getParam(int id) const { return target[id].load(std::memory_order_relaxed); }

  // ---- audio thread ----
  // Fills `out` with interleaved stereo 16-bit frames. `frames` must be a multiple of BLOCK.
  void render(int16_t *out, int frames);

  struct Stats {
    float cpu;        // share of real time spent rendering, 0..1, averaged since the last call
    float peak;       // the slowest single block, same scale
    float perVoice;   // average cost of one sounding voice, same scale
    float effects;    // everything that is not voices (filter, echo, reverb, clip)
    uint8_t voices;   // voices sounding now
  };
  Stats takeStats();

 private:
  struct Voice {
    bool active = false;
    uint8_t note = 0;
    float phase1 = 0, phase2 = 0, inc = 0;
    float level = 0, vel = 1.0f;
    enum { ATTACK, DECAY, RELEASE } stage = ATTACK;
    uint32_t started = 0;
  };
  struct Event { uint8_t type, a, b; };
  enum { EV_ON, EV_OFF, EV_ALL_OFF };

  void push(Event e);
  void startNote(uint8_t note, uint8_t velocity);
  void updateCoefs();
  void renderBlock(float *buf);
  float reverb(float in);

  float sr = 44100;
  Voice voices[NUM_VOICES];
  uint32_t noteCounter = 0;

  // Parameters: `target` is written by the control thread, `cur` follows it on the audio thread.
  std::atomic<float> target[PARAM_COUNT];
  float cur[PARAM_COUNT];
  std::atomic<float> bendRatio{1.0f};
  float smoothK = 1;
  bool coefsDirty = true;

  // Note events, control thread -> audio thread (single writer, single reader).
  static const uint32_t EVQ = 64;
  Event evq[EVQ];
  std::atomic<uint32_t> evHead{0}, evTail{0};

  // Per-block coefficients worked out from the parameters.
  struct {
    int wave;
    float attackStep, decayCoef, releaseCoef, sustain, detune;
    float a1, a2, a3, k;
    int echoLen;
    float echoFb, echoMix, revFb, revDamp, revMix, vol;
  } c;

  float sineTable[1024];
  float ic1 = 0, ic2 = 0;                      // filter state

  static const int DELAY_MAX = 36000;          // 0.75 s at 48 kHz
  int16_t echoBuf[DELAY_MAX];
  int echoPos = 0;

  float combBuf[8][1617], apBuf[4][556], combStore[8];
  int combPos[8], apPos[4];

  // Meter accumulators (audio thread only).
  uint32_t ticksTotal = 0, ticksVoices = 0, ticksPeak = 0, blocks = 0, voiceBlocks = 0;
  uint8_t voicesNow = 0;
};
