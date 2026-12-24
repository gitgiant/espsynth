// Live FX: effects that sound while a key is held, on the whole mix or on one channel. They start and stop on the
// beat, and what has a speed follows the tempo. fxpad.h turns keys and knob into the calls here.
//
// Order: what plays from memory (repeat, reverse, half speed, tape stop; one reader does them all, so they combine), pitch,
// crush, filter, build-up, phaser, flanger, tremolo, chop, drop, then echo and reverb, which ring on, and the DJ filter.
// The control thread calls begin, arm, hold and the settings; the audio thread calls process.
#pragma once
#include <atomic>
#include <stdint.h>

class LiveFx {
 public:
  enum Fx : uint8_t { CHOP, REPEAT, REVERSE, FILTER, TREMOLO, CRUSH, REVERB, ECHO, TAPE, DROP, BUILD, PHASER, FLANGER, UP, DOWN, HALF, COUNT };
  static const int BLOCK = 32, MIX = -1;
  // Each has a character (its speed, cutoff, size...: 0..most) and an amount in percent.
  struct Info { const char *name; uint8_t most, first, amount; };   // first, amount: what they are at the start
  static const Info INFO[COUNT];
  static const uint16_t *ticksOf(int fx);        // of each character, 96 to a beat; nullptr: it is no time

  bool begin(float sampleRate);                  // makes the buffers (0.9 MB, PSRAM). False: no room. Again: nothing
  void arm(bool on) { armed.store(on && ready, std::memory_order_release); }   // keeps the last seconds, for repeat and reverse
  void hold(uint32_t mask) {                     // the effects whose keys are down, a bit each
    taps.fetch_or(mask & ~down.load(std::memory_order_relaxed), std::memory_order_relaxed);
    down.store(mask, std::memory_order_release);
  }
  void set(int fx, int character, int amount);
  void setDj(int at, int resonance) { djAt.store(at, std::memory_order_relaxed); djRes.store(resonance, std::memory_order_relaxed); }   // -100 (dark) .. 0 (off) .. 100 (thin); 0..100
  void setQuantize(int ticks) { quant.store(ticks, std::memory_order_relaxed); }     // 0: at once
  void setGlide(int ticks) { glide.store(ticks, std::memory_order_relaxed); }        // the filter's way there and back
  void setTarget(int channel) { target.store(channel, std::memory_order_relaxed); }  // MIX or 0..7
  uint32_t beat() const { return beatNow.load(std::memory_order_relaxed); }          // where it is, in 1/256 tick (while FX mode is on)
  uint32_t running() const { return shown.load(std::memory_order_relaxed); }         // heard now, a bit each

  // ---- audio thread ----
  // Where the next block starts, in ticks (32.32), and how many it lasts. Not playing: a beat of its own goes on.
  // `total`: since play started; in a short pattern, which starts over and over, the slow sweeps go by that.
  void clock(uint64_t pos, uint64_t total, uint64_t inc, bool playing);
  int targetNow() const { return on ? aim : -2; }          // MIX, a channel, or -2: nothing to do
  void process(float *left, float *right);                 // one block, in place; every 4th does the work of all four
  void ease() { tooMuch = true; }                          // the board can't keep up: lets go of the effect pressed last

 private:
  static const int RING = 1 << 17, ECHO_LEN = 1 << 16, PITCH_LEN = 4096, FLANGE_LEN = 512, LINES = 8;   // frames
  struct Run { bool on, pending; uint32_t start; int64_t cell; };
  struct Svf { float at, a1, a2, a3, k, wet, s[2][2]; };
  float sr = 44100, perTick = 1;                 // samples to a tick
  bool ready = false, on = false;
  int aim = MIX;
  std::atomic<bool> armed{false};
  std::atomic<uint32_t> down{0}, taps{0}, shown{0}, beatNow{0};
  std::atomic<int> djAt{0}, djRes{20}, quant{24}, glide{48}, target{MIX};
  std::atomic<uint8_t> character[COUNT] = {}, amount[COUNT] = {};
  Run run[COUNT] = {};
  uint64_t far = 0, farFrom = 0, farAt = 0;      // as now, from and at, but not back to 0 with the pattern
  uint64_t now = 0, nowInc = 0;                  // ticks, 32.32: of the block that comes in, and how many it lasts
  uint64_t from = 0, fromInc = 0, at = 0;        // the same of the batch, and where in it the effects are
  int64_t cellWas = -1;
  uint32_t heard = 0, valid = 0;                 // samples that came in; how many of the last ones are in the ring
  uint32_t t = 0;                                // the sample that the effects are at
  static const int BATCH = 4;                    // blocks worked on at once
  float *work = nullptr;                         // a batch: comes out as the next one goes in
  int fill = 0;                                  // the blocks of it that are in
  bool engaged = false, dry = false, entering = false, leaving = false;
  uint32_t barred = 0;                           // held, but let go of by ease()
  bool tooMuch = false;
  int16_t *ring = nullptr, *echo = nullptr, *pitch = nullptr;
  float *flange = nullptr, *lines[LINES] = {};
  // the reader: how far behind it is and its speed, the same for what it fades from, and its loudness and mix
  float back = 0, step = 1, oldBack = 0, oldStep = 1, fade = 1, gain = 1, oldGain = 1, readWet = 0;
  bool reading = false;
  uint32_t pitchFrom = 0;                        // since when `pitch` is written
  float pitchWet = 0, pitchAt = 0, pitchStep = 0;
  float crushWet = 0, crushHeld[2] = {}, crushPhase = 0;
  Svf filter = {}, buildUp = {}, dropped = {}, dj = {};
  float buildNoise = 0;
  uint32_t seed = 1;
  float phaseWet = 0, phaseA = 0, phaseZ[2][4] = {}, phaseLast[2] = {};
  float flangeWet = 0, flangeD = 20;
  float tremolo = 1, chop = 1, drop = 1;
  float echoIn = 0, echoFb = 0;
  int echoLen = 0;
  uint32_t echoFor = 0, echoQuiet = 0;           // samples since it woke, and since something was written; 0, 0: asleep
  bool echoOn = false, reverbOn = false;
  float reverbIn = 0, damp[LINES] = {};
  int linePos[LINES] = {}, reverbQuiet = 0, keepFor = -1;
  float keeps[LINES] = {};

  bool wanted() const { return down.load(std::memory_order_relaxed) || taps.load(std::memory_order_relaxed) || djAt.load(std::memory_order_relaxed); }
  bool batch();
  void keys();
  float wetOf(int fx) const { return run[fx].on ? amount[fx].load(std::memory_order_relaxed) * 0.01f : 0.0f; }
  int charOf(int fx) const { return character[fx].load(std::memory_order_relaxed); }
  float samples(int ticks) const { return ticks * perTick; }
  float phase(int ticks) const;                  // 0..1 through a note value, on the beat
  uint32_t into(uint32_t from, float length) const;   // samples since the last of its repeats, counted from `from`
  void read(float *x[2]);
  void shift(float *x[2]);
  void crush(float *x[2]);
  void sweep(Svf &f, float at, float resonance, float *x[2], float most = 1);
  void phaser(float *x[2]);
  void flanger(float *x[2]);
  void gates(float *x[2]);
  void echoes(float *x[2]);
  void reverb(float *x[2]);
};
