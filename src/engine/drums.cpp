// The Drum synth mode: twelve drums on one channel, worked out as they play (no samples).
// A key's name picks the drum (every C is the kick, every D the snare: DRUM_NAMES), in any octave. A drum is
// a body (two waves whose pitch drops, driven into a soft clipper), a hiss (noise, or the six clashing square
// waves of an old drum machine's cymbals, through a filter, struck once or several times as in a clap) and a
// click. DRUM_KITS holds what each kit makes of them; the channel's Tune, Decay and Snap and each drum's own
// settings (Engine::DrumPad) go on top. Everything is settled when a drum is struck.
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"

enum : uint8_t { LP, BP, HP };
struct DrumSpec {
  uint16_t hz, hz2;                            // the body's two waves
  uint8_t bend, bendMs;                        // it starts this many semitones higher, and is a third as far off after bendMs
  uint16_t ms;                                 // the body's time to fall 60 dB
  uint8_t body, body2, square, drive;          // %; square: both are square waves
  uint16_t nHz;                                // the hiss: its filter (nQ %, type), time to fall 60 dB, time to come up
  uint8_t nQ, type;
  uint16_t nMs;
  uint8_t nUp, hiss, metal, strikes, click;    // metal: % of it that is the six square waves
  uint8_t level;                               // evens out the kits (tools/drum_check.py says what it should be)
};

const char *const DRUM_NAMES[Engine::DRUMS] = {"Kick", "Rim", "Snare", "Clap", "Cowbell", "Low tom", "Closed hat", "Mid tom", "Shaker", "High tom", "Open hat", "Cymbal"};

static const int DRUM_KIT_COUNT = 16;
static const DrumSpec DRUM_KITS[DRUM_KIT_COUNT][Engine::DRUMS] = {
#include "drum_kits.h"
};
static_assert(sizeof(DrumSpec) <= 28, "the kits are kept small");

struct Hit {
  uint32_t ph1, ph2, inc1, inc2, metal[6], metalInc[6];
  float f1, f2, bend, bendKeep;                // cycles a sample; octaves above them still, and what a block leaves of that
  float body, bodyKeep, a1, a2, drive, make;   // the body's envelope; its waves' levels; into the clipper, and after it
  float hiss, hissKeep, lastKeep, up, upStep, noiseAmt, metalAmt;
  float ic1, ic2, g1, g2, g3, k;               // the hiss's filter
  float click, clickLow, level;
  int gap, wait, left;                         // the blocks between two strikes, to the next, and how many are to come
  uint8_t type, square;
};
static_assert(sizeof(Hit) <= Engine::EXTRA_BYTES, "EXTRA_BYTES");

static float keepFor(float ms, float sr) { return expf(-6908.0f / ((ms < 1 ? 1 : ms) * sr)); }   // a sample's share of falling 60 dB in ms

void Engine::setDrum(int ch, int drum, DrumPad d) {
  if (ch < 0 || ch >= NUM_CHANNELS || drum < 0 || drum >= DRUMS) return;
  auto within = [](int8_t v, int most) { return (int8_t)(v < -most ? -most : v > most ? most : v); };
  if (d.kit > DRUM_KIT_COUNT) d.kit = 0;
  d.tune = within(d.tune, 24); d.decay = within(d.decay, 100); d.tone = within(d.tone, 100); d.snap = within(d.snap, 100);
  if (d.level > 200) d.level = 200;
  if (!memcmp(&drums[ch][drum], &d, sizeof d)) return;
  drums[ch][drum] = d;                         // (bytes, each read once when a drum is struck: see setKitPad)
  changeCount.fetch_add(1, std::memory_order_relaxed);
}

void Engine::drumStart(int ch, uint8_t key, uint8_t velocity) {
  const int drum = key % 12;
  const DrumPad d = drums[ch][drum];
  const float *p = cur[ch];
  if (!d.level) return;
  // A drum cuts itself off, and a closed hat the open one.
  for (auto &x : voices)
    if (x.active && x.ch == ch && x.mode == MODE_DRUM && x.note != 255 && (x.note % 12 == drum || (drum == DRUM_CLOSED && x.note % 12 == DRUM_OPEN))) { x.stage = CHOKE; x.note = 255; }
  Voice *v = startNote(ch, key, velocity, 60);
  v->kitDecay = 1;                             // (it ends itself: drumSource)
  Hit &h = *(Hit *)v->extra;
  memset(&h, 0, sizeof h);
  const int kit = d.kit ? d.kit - 1 : (int)p[P_drumKit];
  const DrumSpec &s = DRUM_KITS[kit < DRUM_KIT_COUNT ? kit : 0][drum];
  const float tune = powf(2.0f, (d.tune + paramReal(P_drumTune, p[P_drumTune])) / 12.0f);
  const float longer = powf(2.0f, (d.decay + paramReal(P_drumDecay, p[P_drumDecay])) / 50.0f);      // a quarter to four times (each)
  const float snap = powf(2.0f, (d.snap + paramReal(P_drumSnap, p[P_drumSnap])) / 50.0f), tone = powf(2.0f, d.tone / 50.0f);
  const float hard = v->velRaw, bright = powf(2.0f, (hard - 0.8f) * 0.8f) * tone;                   // a harder blow is brighter

  h.f1 = s.hz * tune * invSr;
  h.f2 = s.hz2 * tune * invSr;
  h.bend = s.bend * (1.0f / 12.0f) * (snap < 1 ? snap : 1 + (snap - 1) * 0.3f);
  h.bendKeep = s.bendMs ? expf(-BLOCK * 1000.0f * invSr / s.bendMs) : 0;
  h.body = 1;
  h.bodyKeep = keepFor(s.ms * longer, sr);
  h.a1 = s.body * 0.01f; h.a2 = s.body2 * 0.01f;
  h.square = s.square;
  const float drive = s.drive * 0.01f * tone;
  h.drive = 0.35f + 3.0f * drive;
  const float most = (h.a1 + h.a2) * h.drive;
  h.make = most > 0 ? (h.a1 + h.a2) / softClip(most) : 0;
  if (h.a1 + h.a2 <= 0) h.body = 0;

  h.hiss = s.hiss ? 1 : 0;
  h.lastKeep = keepFor(s.nMs * longer, sr);
  h.left = s.strikes > 1 ? s.strikes - 1 : 0;
  h.gap = h.wait = (int)(0.0105f * sr / BLOCK);
  h.hissKeep = h.left ? keepFor(30, sr) : h.lastKeep;
  h.up = s.nUp ? 0 : 1;
  h.upStep = s.nUp ? 1000.0f * invSr / s.nUp : 0;
  const float hiss = s.hiss * 0.01f * snap;
  h.noiseAmt = hiss * (1.0f - s.metal * 0.01f) * (1.0f / 2147483648.0f);
  h.metalAmt = hiss * s.metal * 0.01f * 0.3f;
  float hz = s.nHz * bright * (s.metal ? tune : sqrtf(tune)) * invSr;
  if (hz > 0.42f) hz = 0.42f;
  const float g = tanf((float)M_PI * hz);
  h.k = 2.0f - 1.9f * s.nQ * 0.01f;
  h.g1 = 1.0f / (1.0f + g * (g + h.k)); h.g2 = g * h.g1; h.g3 = g * h.g2;
  h.type = s.type;
  static const float CLASH[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
  for (int i = 0; i < 6; i++) { h.metalInc[i] = (uint32_t)(CLASH[i] * 1.6f * tune * invSr * 4294967296.0f); h.metal[i] = v->noise * (i + 1); }
  h.click = s.click * 0.01f * snap * hard * 1.6f;
  h.level = 2.0f * s.level * 0.01f * d.level * 0.01f;
}

ENGINE_HOT void Engine::drumSource(Voice &v, float base, float *tmp) {
  Hit &h = *(Hit *)v.extra;
  const float level = h.level;
  if (h.body > 0) {
    const float turn = fastExp2(h.bend) * (v.inc > 0 ? base / v.inc : 1.0f) * 4294967296.0f;   // (the wheel and the matrix bend it too)
    float f1 = h.f1 * turn, f2 = h.f2 * turn;
    if (f1 > 1.9e9f) f1 = 1.9e9f;
    if (f2 > 1.9e9f) f2 = 1.9e9f;
    if (!v.primed) { h.inc1 = (uint32_t)f1; h.inc2 = (uint32_t)f2; }
    uint32_t p1 = h.ph1, p2 = h.ph2, i1 = h.inc1, i2 = h.inc2;
    const int32_t d1 = (int32_t)((uint32_t)f1 - i1) / BLOCK, d2 = (int32_t)((uint32_t)f2 - i2) / BLOCK;
    float env = h.body;
    const float keep = h.bodyKeep, make = h.make * level;
    if (h.square) {
      const float a1 = h.a1 * h.drive, a2 = h.a2 * h.drive;
      for (int i = 0; i < BLOCK; i++) {
        tmp[i] += softClip((((int32_t)p1 < 0 ? -a1 : a1) + ((int32_t)p2 < 0 ? -a2 : a2)) * env) * make;
        env *= keep; p1 += i1; p2 += i2; i1 += d1; i2 += d2;
      }
    } else {
      const float a1 = h.a1 * h.drive * (1.0f / TAB_AMP), a2 = h.a2 * h.drive * (1.0f / TAB_AMP);
      for (int i = 0; i < BLOCK; i++) {
        tmp[i] += softClip((tabRead(sineTab, p1) * a1 + tabRead(sineTab, p2) * a2) * env) * make;
        env *= keep; p1 += i1; p2 += i2; i1 += d1; i2 += d2;
      }
    }
    h.ph1 = p1; h.ph2 = p2; h.inc1 = i1; h.inc2 = i2;
    h.body = env > 0.0004f ? env : 0;
    h.bend *= h.bendKeep;
  }
  uint32_t n = v.noise;
  if (h.hiss > 0 || h.left) {
    if (h.left && --h.wait <= 0) {             // the next of a clap's hands
      h.wait = h.gap;
      h.hiss = 1;
      if (!--h.left) h.hissKeep = h.lastKeep;
    }
    float x[BLOCK];
    const float white = h.noiseAmt, clash = h.metalAmt;
    for (int i = 0; i < BLOCK; i++) { n = n * 1664525u + 1013904223u; x[i] = (float)(int32_t)n * white; }
    if (clash > 0)
      for (int k = 0; k < 6; k++) {
        uint32_t p = h.metal[k];
        const uint32_t inc = h.metalInc[k];
        for (int i = 0; i < BLOCK; i++) { x[i] += (int32_t)p < 0 ? -clash : clash; p += inc; }
        h.metal[k] = p;
      }
    float env = h.hiss, up = h.up, ic1 = h.ic1, ic2 = h.ic2;
    const float keep = h.hissKeep, upStep = h.upStep, g1 = h.g1, g2 = h.g2, g3 = h.g3, k = h.k;
    const int type = h.type;
    for (int i = 0; i < BLOCK; i++) {
      const float v3 = x[i] - ic2, v1 = g1 * ic1 + g2 * v3, v2 = ic2 + g2 * ic1 + g3 * v3;
      ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
      tmp[i] += (type == LP ? v2 : type == BP ? v1 * k : x[i] - k * v1 - v2) * env * up * level;
      env *= keep;
      if (up < 1.0f) { up += upStep; if (up > 1.0f) up = 1.0f; }
    }
    h.hiss = env > 0.0004f ? env : 0;
    h.up = up; h.ic1 = ic1; h.ic2 = ic2;
  }
  if (h.click > 0) {
    float c = h.click, low = h.clickLow;
    for (int i = 0; i < BLOCK; i++) {
      n = n * 1664525u + 1013904223u;
      low += 0.45f * ((float)(int32_t)n * (1.0f / 2147483648.0f) + 0.6f - low);   // a push, and a little noise
      tmp[i] += low * c * level;
      c *= 0.978f;
    }
    h.click = c > 0.0005f ? c : 0; h.clickLow = low;
  }
  v.noise = n;
  if (h.body == 0 && h.hiss == 0 && !h.left && h.click == 0) v.level = 0;   // over
}
