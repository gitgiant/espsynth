// The Drum kit's own drums: a pad that is not given a sample is worked out here, each kind with a
// recipe of its own (as the old drum machines had a circuit for each). Everything a drum needs is
// fixed when it is struck (drumStart); a pad changed later sounds from its next note.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include "drums.h"
#include <math.h>
#include <string.h>

namespace {
const float DRUM_GAIN = 3.5f;                  // as loud as the built-in kick and snare sounds
const int PARTS = 6;                           // the six squares of a hat; a drum with a skin uses one or two sines
struct Drum {                                  // a sounding drum, in Voice::extra
  uint8_t kind, bursts;                        // bursts: a clap's hands still to come
  bool squares;
  uint32_t phase[PARTS];
  float hz[PARTS];                             // in cycles a sample at the pad's tuning, before the sweep
  float amp, ampK;                             // the whole drum's envelope: what a sample leaves of it
  float sweep, sweepK, sweepBy;                // the pitch starts this many times higher (on top of 1) and falls
  float kick, kickK, kickBy;                   // and a much shorter one: the click
  float body, bodyK, noise, noiseK;            // the skin's and the noise's own envelopes
  float bodyMix, noiseMix, second;             // second: how loud the second tone is
  float click, clickK;                         // a burst of noise at the very start
  float rise, riseK;                           // a shaker's soft start: 1 = there
  int gap, gapLen;                             // samples to a clap's next hand
  float burstK;
  float cut, g, k, a1, a2, a3, ic1, ic2, lp;        // a filter for the noise (or the squares), and a one-pole for the click
  float hG, hs;                                // a high-pass after it
  float drive, post;                           // 0: clean
};
static_assert(sizeof(Drum) <= Engine::EXTRA_BYTES, "EXTRA_BYTES");
enum : uint8_t { BP, HP, LP };

inline float fallPer(float seconds, float sr) { return expf(-1.0f / (seconds * sr)); }   // to 37 % in `seconds`
inline float mixTo(float lo, float hi, float x) { return lo * powf(hi / lo, x); }
// Rounds off as a tube would: 1:1 for small sounds, never past 1.
inline float soft(float x) {
  if (x > 3.0f) return 1.0f;
  if (x < -3.0f) return -1.0f;
  const float q = x * x;
  return x * (27.0f + q) / (27.0f + 9.0f * q);
}
void filterAt(Drum &d, float hz, float res, float sr) {
  if (hz > sr * 0.42f) hz = sr * 0.42f;
  d.cut = hz;
  d.g = tanf((float)M_PI * hz / sr);
  d.k = res;
  d.a1 = 1.0f / (1.0f + d.g * (d.g + d.k));
  d.a2 = d.g * d.a1;
  d.a3 = d.g * d.a2;
}
void highPass(Drum &d, float hz, float sr) { d.hG = 1.0f - expf(-2.0f * (float)M_PI * hz / sr); }
template <int TYPE>
ENGINE_INLINE float filtered(Drum &d, float in) {
  const float v3 = in - d.ic2, v1 = d.a1 * d.ic1 + d.a2 * v3, v2 = d.ic2 + d.a2 * d.ic1 + d.a3 * v3;
  d.ic1 = 2.0f * v1 - d.ic1;
  d.ic2 = 2.0f * v2 - d.ic2;
  return TYPE == BP ? v1 * d.k : TYPE == LP ? v2 : in - d.k * v1 - v2;
}
ENGINE_INLINE float white(uint32_t &x) {
  x = x * 1664525u + 1013904223u;
  return (float)(int32_t)x * (1.0f / 2147483648.0f);
}
}  // namespace

float Engine::kitSeconds(uint8_t decay) { return 0.01f * powf(400.0f, (decay - 1) * (1.0f / 126.0f)); }

void Engine::drumStart(Voice &v, const KitPad &k) {
  Drum &d = *(Drum *)v.extra;
  memset(&d, 0, sizeof d);
  d.kind = k.slot - SYNTH_PAD;
  const float t = k.tone * 0.01f, s = k.snap * 0.01f, cycle = 1.0f / sr;
  const float whole = kitSeconds(k.decay ? k.decay : DRUMS[d.kind].decay);        // to -60 dB, as for a sample
  const float up = v.inc * kitScale * sr;                                           // the pad's tuning: 1 = as it is
  d.amp = 1.0f;
  d.ampK = fallPer(whole / 6.9f, sr);
  d.sweepK = d.kickK = d.bodyK = d.noiseK = d.clickK = d.riseK = 1.0f;
  d.body = d.noise = d.rise = 1.0f;
  // The 808's six squares, which are in no key together: hats, cymbal; and two of them the cowbell.
  static const float METAL[PARTS] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
  switch (d.kind) {
    case DRUM_KICK:
      d.hz[0] = 49.0f * cycle * up;
      d.hz[1] = 5.0f * d.hz[0]; d.second = 0.20f * (1.0f - 0.7f * t);          // for a small speaker, which has nothing at 49 Hz
      d.sweep = 1; d.sweepBy = 0.5f + 5.0f * t * t + 1.5f * t; d.sweepK = fallPer(0.010f + 0.024f * t, sr);
      d.kick = 1; d.kickBy = 14.0f * s; d.kickK = fallPer(0.0025f, sr);
      d.bodyMix = 1.0f;
      d.click = 0.7f * s * s; d.clickK = fallPer(0.0035f, sr);
      break;
    case DRUM_TOM:
      d.hz[0] = 110.0f * cycle * up; d.hz[1] = d.hz[0] * 1.52f;
      d.sweep = 1; d.sweepBy = 0.1f + 1.3f * t; d.sweepK = fallPer(0.045f, sr);
      d.bodyMix = 0.85f; d.second = 0.12f + 0.15f * s;
      d.noiseMix = 0.45f * s; d.noiseK = fallPer(0.022f, sr);
      d.click = 0.5f * s; d.clickK = fallPer(0.003f, sr);
      filterAt(d, 900.0f + 2600.0f * s, 1.2f, sr);
      break;
    case DRUM_SNARE:
      d.hz[0] = 182.0f * cycle * up; d.hz[1] = 332.0f * cycle * up;
      d.sweep = 1; d.sweepBy = 0.35f + 0.8f * s; d.sweepK = fallPer(0.009f, sr);
      d.bodyMix = 0.80f * (1.0f - 0.80f * t); d.second = 0.55f;
      d.bodyK = fallPer(0.016f + whole * 0.09f * (1.0f - 0.6f * t), sr);
      d.noiseMix = 0.30f + 0.85f * t;
      d.click = 0.8f * s; d.clickK = fallPer(0.004f, sr);
      filterAt(d, mixTo(2400, 9500, s) * sqrtf(up), 1.0f, sr);
      highPass(d, 500.0f + 900.0f * t, sr);
      break;
    case DRUM_CLAP:
      d.noiseMix = 2.9f;
      filterAt(d, mixTo(620, 2400, t) * up, mixTo(0.95f, 0.5f, t), sr);
      highPass(d, 350, sr);
      d.bursts = 3;
      d.gap = d.gapLen = (int)((0.0055f + 0.011f * s) * sr);
      d.burstK = fallPer(0.0025f + 0.0030f * s, sr);
      break;
    case DRUM_HAT: case DRUM_CYMBAL: {
      const bool hat = d.kind == DRUM_HAT;
      for (int i = 0; i < PARTS; i++) d.hz[i] = METAL[i] * (hat ? 1.52f : 1.34f) * cycle * up;
      d.squares = true;
      d.bodyMix = (hat ? 1.05f : 0.45f) * (1.0f - s);
      d.noiseMix = (hat ? 1.05f : 0.60f) * s;
      filterAt(d, hat ? mixTo(4200, 13000, t) : mixTo(2300, 9500, t), hat ? 0.9f : 1.3f, sr);
      highPass(d, hat ? 5000 : 1800, sr);
      if (!hat) { d.click = 0.35f; d.clickK = fallPer(0.03f, sr); }                 // the stick
      break;
    }
    case DRUM_RIM:
      d.hz[0] = mixTo(950, 2300, t) * cycle * up; d.hz[1] = 455.0f * cycle * up;
      d.sweep = 1; d.sweepBy = 0.25f; d.sweepK = fallPer(0.002f, sr);
      d.bodyMix = 0.75f; d.second = 0.55f;
      d.click = 0.9f * s; d.clickK = fallPer(0.0018f, sr);
      highPass(d, 300, sr);
      break;
    case DRUM_CLAVE:
      d.hz[0] = mixTo(1500, 3100, t) * cycle * up; d.hz[1] = d.hz[0] * 1.505f;
      d.bodyMix = 0.8f; d.second = 0.12f;
      d.click = 0.6f * s; d.clickK = fallPer(0.0015f, sr);
      break;
    case DRUM_COWBELL:
      d.hz[0] = 540.0f * cycle * up; d.hz[1] = 800.0f * cycle * up;
      d.squares = true;
      d.bodyMix = 0.95f;
      d.body = 1.0f; d.bodyK = fallPer(0.012f, sr);                                // it starts louder than it rings
      d.click = 0.35f * s; d.clickK = fallPer(0.002f, sr);
      filterAt(d, mixTo(900, 3800, t) * up, 0.7f, sr);
      highPass(d, 350, sr);
      break;
    default:                                                                       // DRUM_SHAKER
      d.noiseMix = 3.2f;
      filterAt(d, mixTo(3000, 11000, t) * sqrtf(up), 0.7f, sr);
      highPass(d, 2000, sr);
      d.rise = s > 0.01f ? 0.0f : 1.0f; d.riseK = fallPer(0.0005f + 0.022f * s, sr);
      break;
  }
  if (d.kind != DRUM_KICK) {                   // no two hits quite alike, as from a hand: v.random is -1..1
    for (float &h : d.hz) h *= 1.0f + 0.006f * v.random;
    if (d.a1 > 0) filterAt(d, d.cut * (1.0f + 0.07f * v.random), d.k, sr);
    d.click *= 1.0f - 0.2f * v.random;
  }
  if (k.drive) {
    const float x = k.drive * 0.01f;
    d.drive = 1.0f + 19.0f * x * x + 2.0f * x;
    d.post = (1.0f - 0.25f * x) / soft(d.drive < 1.6f ? d.drive : 1.6f);
  }
  v.vel *= DRUM_GAIN;
  if (!v.gain) { v.level = 1; v.stage = DECAY; v.gain = v.vel * VOICE_GAIN; }       // at once: its attack is its own
}

ENGINE_HOT void Engine::drumSource(Voice &v, float base, float *tmp) {
  Drum d = *(Drum *)v.extra;                   // worked on out here: the voice's memory is the slow one
  const float bent = base / v.inc;             // the pitch wheel and the matrix
  uint32_t rnd = v.noise;
  const float scale = 4294967296.0f * bent, unit = 1.0f / TAB_AMP;
  auto drive = [&](float x) { return d.drive ? soft(x * d.drive) * d.post : x; };
  if (d.squares) {
    uint32_t inc[PARTS];
    const int parts = d.kind == DRUM_COWBELL ? 2 : PARTS;
    for (int p = 0; p < parts; p++) inc[p] = (uint32_t)(d.hz[p] * scale);
    for (int i = 0; i < BLOCK; i++) {
      int sum = 0;
      for (int p = 0; p < parts; p++) { d.phase[p] += inc[p]; sum += (int32_t)d.phase[p] >> 31; }
      float x = (float)(2 * sum + parts) * d.bodyMix;
      if (d.noiseMix > 0) x += white(rnd) * d.noiseMix * 2.4f;
      if (d.click > 1e-4f) { x += white(rnd) * d.click * 3.0f; d.click *= d.clickK; }
      if (d.kind == DRUM_COWBELL) {
        x = filtered<BP>(d, x) * (0.42f + 0.58f * d.body);
        d.body *= d.bodyK;
      } else x = filtered<HP>(d, x);
      d.hs += d.hG * (x - d.hs);
      tmp[i] = drive((x - d.hs) * d.amp * 0.6f);
      d.amp *= d.ampK;
    }
  } else {
    // The sweep moves the pitch once in four samples, which no ear can tell from every one.
    const float sweepK4 = d.sweepK * d.sweepK * d.sweepK * d.sweepK, kickK4 = d.kickK * d.kickK * d.kickK * d.kickK;
    uint32_t inc0 = 0, inc1 = 0;
    const bool tone = d.bodyMix > 0, noisy = d.noiseMix > 0;
    for (int i = 0; i < BLOCK; i++) {
      if (tone && !(i & 3)) {
        float f = 1.0f + d.sweep * d.sweepBy + d.kick * d.kickBy;
        d.sweep *= sweepK4; d.kick *= kickK4;
        const float a = d.hz[0] * f * bent, b = d.hz[1] * f * bent;
        inc0 = (uint32_t)((a > 0.45f ? 0.45f : a) * 4294967296.0f);
        inc1 = (uint32_t)((b > 0.45f ? 0.45f : b) * 4294967296.0f);
      }
      float x = 0;
      if (tone) {
        d.phase[0] += inc0; d.phase[1] += inc1;
        x = tabRead(sineTab, d.phase[0]);
        if (d.second > 0) x += d.second * tabRead(sineTab, d.phase[1]);
        x *= unit * d.bodyMix * d.body;
        d.body *= d.bodyK;
      }
      if (noisy) {
        float n = white(rnd);
        if (d.kind == DRUM_CLAP) {
          n = filtered<BP>(d, n * d.noise);
          if (d.bursts) {
            d.noise *= d.burstK;
            if (--d.gap <= 0) { d.gap = d.gapLen; d.noise = --d.bursts ? 1.0f : 0.72f; }
          }
        } else {
          n = (d.kind == DRUM_SNARE ? filtered<LP>(d, n) : filtered<BP>(d, n)) * d.noise;
          d.noise *= d.noiseK;
        }
        if (d.hG > 0) { d.hs += d.hG * (n - d.hs); n -= d.hs; }
        if (d.rise < 1.0f) { n *= d.rise; d.rise = 1.0f - (1.0f - d.rise) * d.riseK; }
        x += n * d.noiseMix;
      }
      if (d.click > 1e-4f) {
        d.lp += 0.45f * (white(rnd) - d.lp);
        x += d.lp * d.click;
        d.click *= d.clickK;
      }
      tmp[i] = drive(x * d.amp);
      d.amp *= d.ampK;
    }
  }
  v.noise = rnd;
  *(Drum *)v.extra = d;
  if (d.amp * (d.drive > 1 ? d.drive : 1.0f) < 0.0005f) v.stage = CHOKE;
}
