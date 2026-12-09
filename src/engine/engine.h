// The synth engine. Plain C++ with no Arduino includes, so it also builds on a PC
// (see tools/render.cpp).
//
// Signal path: 8 channels share one pool of voices. A voice is two oscillators into its own
// filter (with a filter envelope) and amp envelope, added to its channel's buffer. The mixer
// gives each channel a level, pan, mute/solo and sends to the shared echo and reverb, then a
// master volume, limiter and soft clip.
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
  static const int NUM_VOICES = 16;
  static const int NUM_CHANNELS = 8;

  void init(float sampleRate);                 // call once, before anything else

  // ---- control thread ----  (channel is 0..7; out-of-range channels and ids are ignored)
  void noteOn(int channel, uint8_t note, uint8_t velocity);
  void noteOff(int channel, uint8_t note);
  void allNotesOff(int channel = -1);          // -1 = every channel
  void setBend(int channel, float semitones);
  void setParam(int channel, int id, float value);   // clamped; global parameters ignore the channel
  float getParam(int channel, int id) const;
  uint32_t changes() const { return changeCount.load(std::memory_order_relaxed); }  // counts setParam calls
  void setMuted(bool on) { muted.store(on, std::memory_order_relaxed); }   // fades the output out/in over 3 ms
  bool quiet() const { return isQuiet.load(std::memory_order_relaxed); }   // no voices and no effect tails

  // ---- audio thread ----
  // Fills `out` with interleaved stereo 16-bit frames. `frames` must be a multiple of BLOCK.
  void render(int16_t *out, int frames);

  struct Stats {
    float cpu;        // share of real time spent rendering, 0..1, averaged since the last call
    float peak;       // the slowest single block, same scale
    float perVoice;   // average cost of one sounding voice, same scale
    float effects;    // everything that is not voices (mixer, echo, reverb, limiter)
    uint8_t voices;   // voices sounding now
    uint8_t level[NUM_CHANNELS];   // each channel's loudest moment after its fader, 0..255
  };
  Stats takeStats();

 private:
  struct Voice {
    bool active = false, filterReady = false;
    uint8_t ch = 0, note = 0;
    uint8_t stage = 0, fStage = 0;                // envelope stages (attack, decay, release)
    uint32_t phase1 = 0, phase2 = 0;           // oscillator phases; the whole 32-bit range is one cycle
    float inc = 0;                             // cycles per sample before pitch bend
    float level = 0, vel = 1.0f;               // amp envelope
    float fLevel = 0;                          // filter envelope
    float ic1 = 0, ic2 = 0, ic3 = 0, ic4 = 0;  // filter state (ic3/ic4: second stage of the 24 dB mode)
    float a1 = 0, a2 = 0, a3 = 0;              // filter coefficients at the end of the last block
    uint32_t started = 0;
  };
  struct Event { uint8_t type, ch, a, b; };
  enum { EV_ON, EV_OFF, EV_ALL_OFF };

  // What a channel's parameters work out to; recalculated only when one of them moves.
  struct ChanCoefs {
    int wave, filterType;
    float attackStep, decayCoef, releaseCoef, sustain, detune;
    float fAttackStep, fDecayCoef, fReleaseCoef, fSustain;
    float cutIdx, envIdx, keyIdx;              // cutoff, envelope depth and key tracking as steps in gTab
    float k;                                   // filter damping (less = more resonance)
    float gainL, gainR, echoSend, revSend;     // mixer targets
  };
  struct MixGains { float l = 0, r = 0, echo = 0, rev = 0; };

  void push(Event e);
  void startNote(uint8_t ch, uint8_t note, uint8_t velocity);
  void followParams();
  void updateChannel(int ch);
  void updateMixer();
  void updateGlobal();
  void renderBlock(float *left, float *right);
  void reverbBlock(float *x);
  static int slot(int ch, int id) { return PARAM_INFO[id].scope == PS_GLOBAL ? 0 : ch; }

  float sr = 44100;
  Voice voices[NUM_VOICES];
  uint32_t noteCounter = 0;

  // Parameters: `target` is written by the control thread, `cur` follows it on the audio thread.
  // Global parameters live in channel 0's row.
  std::atomic<float> target[NUM_CHANNELS][PARAM_COUNT];
  float cur[NUM_CHANNELS][PARAM_COUNT];
  std::atomic<uint32_t> dirty{0};              // one bit per channel whose targets changed
  uint32_t moving = 0;                         // channels still gliding to their targets
  std::atomic<uint32_t> changeCount{0};
  std::atomic<float> bendRatio[NUM_CHANNELS];
  std::atomic<bool> muted{false}, isQuiet{true};
  float smoothK = 1;

  // Note events, control thread -> audio thread (single writer, single reader).
  static const uint32_t EVQ = 128;
  Event evq[EVQ];
  std::atomic<uint32_t> evHead{0}, evTail{0};

  ChanCoefs cc[NUM_CHANNELS];
  MixGains mix[NUM_CHANNELS];                  // mixer gains in use (they ramp to the targets)
  struct {
    int echoLen;
    float echoFb, revFb, revDamp, vol;
  } g;
  float volNow = 0, muteNow = 1, limiterGain = 1, limiterRelease = 0;

  // Wave tables, 1024 samples plus one repeat of the first. Saw comes in 10 versions with
  // 1, 2, 4 ... 400 harmonics, so that no note has harmonics above half the sample rate.
  // Square is two saws half a cycle apart.
  static const int TAB = 1024, SAW_TABLES = 10;
  int16_t sineTab[TAB + 1];
  int16_t sawTab[SAW_TABLES][TAB + 1];

  // Filter coefficient g = tan(pi * f / sr) for f = 20 Hz * 2^(i/16), up to 0.45 * sr.
  static const int GT_MAX = 176;
  float gTab[GT_MAX];
  int gtN = 0;

  float chanBuf[NUM_CHANNELS][BLOCK];
  float echoIn[BLOCK], revIn[BLOCK];

  static const int DELAY_MAX = 36000;          // 0.75 s at 48 kHz
  int16_t *echoBuf = nullptr;                  // allocated in init (see engineBigAlloc)
  int echoPos = 0;

  float combBuf[8][1617], apBuf[4][556], combStore[8];
  int combPos[8], apPos[4];

  // Meter accumulators (audio thread only).
  uint32_t ticksTotal = 0, ticksVoices = 0, ticksPeak = 0, blocks = 0, voiceBlocks = 0;
  uint8_t voicesNow = 0;
  float chanPeak[NUM_CHANNELS];
};
