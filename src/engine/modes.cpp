// The newer sources of a voice: the wavefolder on the oscillators (Fold), and the modes Formant
// (the oscillators through the resonances of a mouth), Modal (something struck: bars, bells, skins)
// and Granular (a sample as a cloud of short grains).
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"

// The chip divides, rounds and makes 64-bit numbers of floats in functions that lie in flash, where they
// cost a voice more than all its arithmetic. So the code that runs every block goes without: what needs a
// division is worked out beforehand (invSr, ChanCoefs, or when the note or a grain starts).
static ENGINE_INLINE float wrapped(float x) { x -= (float)(int)x; return x < 0 ? x + 1.0f : x; }   // into 0..1

// sin(x) for x within +/-pi/2, exact enough for the lowest notes (the 16-bit table is not).
static ENGINE_INLINE float smallSin(float x) {
  const float q = x * x;
  return x * (1.0f - q * (1.0f / 6.0f) * (1.0f - q * (1.0f / 20.0f) * (1.0f - q * (1.0f / 42.0f) * (1.0f - q * (1.0f / 72.0f)))));
}

// A resonance as two running values, its output y and y's last step d: d = keep d - pull y + in, y += d.
// Unlike the textbook form it stays in tune at the lowest notes in 32-bit numbers. `inc`: its pitch in
// cycles per sample; `loss`: 1 - what a swing keeps from one sample to the next.
static ENGINE_INLINE void resonance(float inc, float loss, float &keep, float &pull) {
  const float s = smallSin((float)M_PI * inc), r = 1.0f - loss;
  keep = r * r;
  pull = loss * loss + 4.0f * r * s * s;
}

// FM from 2: oscillator 1 (as oscLoop in voice.cpp), pushed back and forth along its wave by oscillator 2, `by`.
// Depth is in cycles. The push is on the phase, so the note stays in tune. In flash: internal RAM is short.
void Engine::bendRun(int wave, float *out, uint32_t &phase, uint32_t inc, int32_t dinc, float g, float dg, const int16_t *tab,
                     uint32_t width, int32_t dwidth, const float *by, float depth, float dDepth) {
  uint32_t p = phase;
  for (int i = 0; i < BLOCK; i++) {
    const uint32_t at = p + ((uint32_t)(int32_t)(by[i] * depth * 268435456.0f) << 4);
    float s;
    if (wave == TRIANGLE) s = fabsf((float)(int32_t)at) * (2.0f * TAB_AMP / 2147483648.0f) - TAB_AMP;
    else if (wave == PULSE) { s = tabRead(tab, at + width) - tabRead(tab, at); width += dwidth; }
    else s = tabRead(tab, at);
    out[i] += s * g;
    g += dg;
    p += inc;
    inc += dinc;
    depth += dDepth;
  }
  phase = p;
}

// ---- Fold ----
// The oscillators' sum bends back each time it gets too high or too low, as sin() does; more Fold, more
// bends, more overtones. Fold offset pushes it to one side (even overtones). Taking the mean of sin()
// between two neighbouring samples (sin of the middle, times sinc of half the step) instead of its value
// at one keeps the aliasing down.
ENGINE_HOT void Engine::foldBlock(Voice &v, float fold, float offset, float *x) {
  const float PER_SAMPLE = 1.0f / BLOCK, TO_CYCLES = 0.5f / (float)M_PI;
  const float driveEnd = fastExp2(fold * 4.0f), wetEnd = fold < 0.125f ? fold * 8.0f : 1.0f, sideEnd = offset * (0.5f * (float)M_PI);
  if (!v.primed || v.foldWet == 0) {           // the note starts, or its Fold comes up from nothing
    v.foldDrive = driveEnd; v.foldSide = sideEnd;
    if (!v.primed) v.foldWet = wetEnd;
    v.foldLast = x[0] * driveEnd + sideEnd;
    v.foldDc = tabRead(sineTab, cyclesToPhase(sideEnd * TO_CYCLES)) * (1.0f / TAB_AMP);
  }
  float drive = v.foldDrive, wet = v.foldWet, side = v.foldSide, last = v.foldLast, dc = v.foldDc;
  const float dDrive = (driveEnd - drive) * PER_SAMPLE, dWet = (wetEnd - wet) * PER_SAMPLE, dSide = (sideEnd - side) * PER_SAMPLE;
  for (int i = 0; i < BLOCK; i++) {
    const float u = x[i] * drive + side, h = 0.5f * (u - last), q = h * h;
    const float mean = q < 9.0f ? 1.0f - q * (1.0f / 6.0f) * (1.0f - q * (1.0f / 20.0f) * (1.0f - q * (1.0f / 42.0f))) : 0.0f;
    const float s = tabRead(sineTab, cyclesToPhase((u - h) * TO_CYCLES)) * (1.0f / TAB_AMP) * mean;
    dc += (s - dc) * 0.0007f;                  // the offset's steady part, taken out (5 Hz)
    x[i] += (s - dc - x[i]) * wet;
    last = u;
    drive += dDrive; wet += dWet; side += dSide;
  }
  v.foldDrive = driveEnd; v.foldWet = wetEnd; v.foldSide = sideEnd; v.foldLast = last; v.foldDc = dc;
}

// ---- Formant ----
// The first four resonances of a sung A, E, I, O, U: Hz, loudness, and width in Hz.
static const int VOWELS = 5, FORMANTS = 4;
static ENGINE_HOT_DATA const float VOWEL_LOG[VOWELS][FORMANTS] = {   // log2 of 700 1150 2700 3400, 450 1800 2600 3400, 300 2100 2900 3500, 430 820 2700 3300, 330 700 2600 3300
  {9.4512f, 10.1674f, 11.3987f, 11.7313f}, {8.8138f, 10.8138f, 11.3443f, 11.7313f}, {8.2288f, 11.0362f, 11.5018f, 11.7731f},
  {8.7482f, 9.6795f, 11.3987f, 11.6883f}, {8.3663f, 9.4512f, 11.3443f, 11.6883f}};
static ENGINE_HOT_DATA const float VOWEL_AMP[VOWELS][FORMANTS] = {
  {1.0f, 0.63f, 0.22f, 0.14f}, {1.0f, 0.42f, 0.28f, 0.16f}, {1.0f, 0.32f, 0.25f, 0.16f}, {1.0f, 0.45f, 0.10f, 0.08f}, {1.0f, 0.30f, 0.07f, 0.05f}};
static ENGINE_HOT_DATA const float FORMANT_WIDTH[FORMANTS] = {80, 100, 130, 160};
static_assert(sizeof(float) * 2 * FORMANTS <= Engine::EXTRA_BYTES, "EXTRA_BYTES");

ENGINE_HOT void Engine::formantBlock(Voice &v, const ChanCoefs &c, float base, const float *mod, float *x) {
  struct Mouth { float y[FORMANTS], d[FORMANTS], x1, x2; };
  Mouth &m = *(Mouth *)v.extra;
  const float at = clamp(c.voVowel + mod[MD_TABLE], 0.0f, 1.0f) * (VOWELS - 1);
  int a = (int)at;
  if (a > VOWELS - 2) a = VOWELS - 2;
  const float f = at - a;
  float in[BLOCK], out[BLOCK];
  float x1 = m.x1, x2 = m.x2;
  // Without its steady part and its highest treble, so that each resonance is as loud wherever it lies.
  for (int i = 0; i < BLOCK; i++) { in[i] = x[i] - x2; x2 = x1; x1 = x[i]; out[i] = 0; }
  m.x1 = x1; m.x2 = x2;
  for (int k = 0; k < FORMANTS; k++) {
    float inc = fastExp2(VOWEL_LOG[a][k] + (VOWEL_LOG[a + 1][k] - VOWEL_LOG[a][k]) * f + c.voShift) * invSr;
    if (k == 0 && inc < base * c.ratio[0]) inc = base * c.ratio[0];   // as singers do on high notes: else hardly anything is left
    if (inc > 0.4f) inc = 0.4f;
    const float loss = (float)M_PI * FORMANT_WIDTH[k] * invSr;
    float keep, pull;
    resonance(inc, loss, keep, pull);
    const float g = 2.2f * loss * (VOWEL_AMP[a][k] + (VOWEL_AMP[a + 1][k] - VOWEL_AMP[a][k]) * f);
    float y = m.y[k], d = m.d[k];
    for (int i = 0; i < BLOCK; i++) {
      d = keep * d - pull * y + in[i] * g;
      y += d;
      out[i] += y;
    }
    m.y[k] = y; m.d[k] = d;
  }
  for (int i = 0; i < BLOCK; i++) x[i] = out[i];
}

// ---- Modal ----
// What is struck, as the pitches of its first eight ways to ring against the lowest, and how loud each is.
static const int PARTIALS = 8;
struct Material { float ratio[PARTIALS], amp[PARTIALS]; };
static const Material MATERIAL[] = {
  {{1, 3.98f, 10.0f, 17.5f, 23.7f, 31, 39, 48}, {1, 0.45f, 0.2f, 0.1f, 0.06f, 0.03f, 0.02f, 0.01f}},          // Wood: a tuned bar (marimba)
  {{1, 2.756f, 5.404f, 8.933f, 13.344f, 18.64f, 24.8f, 31.9f}, {1, 0.6f, 0.4f, 0.25f, 0.15f, 0.1f, 0.06f, 0.04f}},   // Steel: an even bar (glockenspiel)
  {{0.5f, 1, 1.183f, 1.506f, 2, 2.514f, 3.011f, 4.166f}, {0.5f, 1, 0.8f, 0.4f, 0.9f, 0.35f, 0.4f, 0.3f}},      // Bell
  {{1, 2.32f, 4.25f, 6.63f, 9.38f, 12.22f, 15.4f, 18.9f}, {1, 0.35f, 0.3f, 0.12f, 0.1f, 0.05f, 0.04f, 0.02f}},  // Glass
  {{1, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.5f}, {1, 0.7f, 0.55f, 0.4f, 0.4f, 0.3f, 0.25f, 0.2f}},    // Skin: a drum's head
  {{1, 1.47f, 2.09f, 2.56f, 3.24f, 4.13f, 5.23f, 6.79f}, {0.8f, 0.9f, 1, 0.8f, 0.8f, 0.7f, 0.6f, 0.5f}},         // Plate: a gong
};
struct Struck { float y[PARTIALS], d[PARTIALS], keep[PARTIALS], pull[PARTIALS], base, loss, damp, click; int material; };
static_assert(sizeof(Struck) <= Engine::EXTRA_BYTES, "EXTRA_BYTES");

// A note starts: the blow sets every partial swinging. A hard mallet, or a hard blow, reaches the high ones.
void Engine::modalStrike(Voice &v, const ChanCoefs &c) {
  Struck &s = *(Struck *)v.extra;
  const Material &m = MATERIAL[c.moMat];
  const float base = v.inc * c.ratio[0], hard = clamp(c.moHard + 0.4f * (v.velRaw - 0.7f), 0.0f, 1.0f);
  const float reach = 0.7f * fastExp2(hard * 5.5f);        // the partial (as a ratio) that gets half as much
  float a[PARTIALS], sum = 1e-6f;
  for (int k = 0; k < PARTIALS; k++) {
    const float q = m.ratio[k] / reach;
    a[k] = base * m.ratio[k] < MAX_INC ? m.amp[k] / (1.0f + q * q) : 0.0f;
    sum += a[k] * a[k];
  }
  const float level = 1.3f / sqrtf(sum);
  for (int k = 0; k < PARTIALS; k++) if (a[k] > 0) s.d[k] += a[k] * level * sinf(2.0f * (float)M_PI * base * m.ratio[k]);
  s.click = 0.5f * hard * hard;
  s.base = 0;                                              // work the partials out again
}

ENGINE_HOT void Engine::modalSource(Voice &v, const ChanCoefs &c, float base, float *tmp) {
  Struck &s = *(Struck *)v.extra;
  base *= c.ratio[0];                          // oscillator 1's octave, semitone and fine tune it
  if (base != s.base || c.moLoss != s.loss || c.moDamp != s.damp || c.moMat != s.material) {
    s.base = base; s.loss = c.moLoss; s.damp = c.moDamp; s.material = c.moMat;
    const Material &m = MATERIAL[c.moMat];
    for (int k = 0; k < PARTIALS; k++) {
      const float inc = base * m.ratio[k];
      if (inc >= MAX_INC) { s.y[k] = s.d[k] = s.keep[k] = s.pull[k] = 0; continue; }
      // Damping: the higher a partial, the sooner it is gone. The time is that to fall 60 dB.
      const float over = m.ratio[k] > 1 ? m.ratio[k] - 1 : 0, loss = c.moLoss * (1.0f + c.moDamp * over);
      resonance(inc, loss < 0.02f ? loss : 0.02f, s.keep[k], s.pull[k]);
    }
  }
  for (int k = 0; k < PARTIALS; k++) {
    const float keep = s.keep[k], pull = s.pull[k];
    if (keep == 0) continue;
    float y = s.y[k], d = s.d[k];
    for (int i = 0; i < BLOCK; i++) {
      d = keep * d - pull * y;
      y += d;
      tmp[i] += y;
    }
    if (fabsf(y) + fabsf(d) < 1e-9f) y = d = 0;  // rung out
    s.y[k] = y; s.d[k] = d;
  }
  if (s.click > 0.001f) {                      // the mallet's own knock: a few ms of noise
    uint32_t n = v.noise;
    float g = s.click * (1.0f / 2147483648.0f);
    for (int i = 0; i < BLOCK; i++) {
      n = n * 1664525u + 1013904223u;
      tmp[i] += (float)(int32_t)n * g;
      g *= 0.99f;
    }
    v.noise = n;
    s.click = g * 2147483648.0f;
  }
}

// ---- Granular ----
// Short pieces of the Sampler's sound, each fading in and out, overlapping. Where they are taken from is
// Position, which wanders on at Speed and is scattered by Spray; their pitch is the key's. So a sound can
// be stretched, frozen or smeared without changing its pitch.
static const int GRAINS = 6;
struct Cloud { struct { uint64_t pos; float at, step; } g[GRAINS]; float head, wait, pace; const void *of; };   // at: how far through the grain, 0..1 (1: free)
static_assert(sizeof(Cloud) <= Engine::EXTRA_BYTES, "EXTRA_BYTES");

ENGINE_HOT void Engine::grainSource(Voice &v, const ChanCoefs &c, float base, const float *mod, float *tmp) {
  Cloud &q = *(Cloud *)v.extra;
  const Sample *s = smp[v.smpSlot].load(std::memory_order_acquire);
  if (!s || s != v.smp) { v.stage = CHOKE; return; }       // the slot was emptied or given a new sound
  const float last = (float)(s->len - 1);
  float f = base * c.smpScale * s->rate;
  if (f > 16.0f) f = 16.0f;
  const uint32_t whole = (uint32_t)f;
  const uint64_t step = (uint64_t)whole << 32 | (uint32_t)((f - (float)whole) * 4294967040.0f);
  if (!v.primed) { for (auto &g : q.g) g.at = 1; q.head = q.wait = 0; }
  if (q.of != s) { q.of = s; q.pace = BLOCK * s->rate * invSr / last; }
  auto random = [&]() { v.noise = v.noise * 1664525u + 1013904223u; return (float)(int32_t)v.noise * (1.0f / 2147483648.0f); };

  q.head = wrapped(q.head + c.grSpeed * q.pace);
  q.wait -= BLOCK;
  if (q.wait <= 0) {
    for (auto &g : q.g) {
      if (g.at < 1) continue;
      float size = c.grSize * sr;              // in samples of the output
      if (size * f > last * 0.9f) size = last * 0.9f / f;   // a short sound: the grain has to fit in it
      if (size < 2 * BLOCK) size = 2 * BLOCK;
      const float from = wrapped(clamp(c.grPos + mod[MD_TABLE], 0.0f, 1.0f) + q.head + 0.5f * c.grSpray * random());
      const float room = last - size * f - 1;
      g.pos = (uint64_t)(uint32_t)(from * (room > 0 ? room : 0)) << 32;
      g.at = 0;
      g.step = 1.0f / size;
      q.wait += size / c.grDensity * (1.0f + 0.25f * random());
      break;
    }
    if (q.wait < 0) q.wait = 0;                // all grains are busy, or the next is due already
  }
  const int16_t *d = s->data;
  const uint64_t end = (uint64_t)(s->len - 1) << 32;
  for (auto &g : q.g) {
    float at = g.at;
    if (at >= 1) continue;
    uint64_t pos = g.pos;
    for (int i = 0; i < BLOCK && at < 1; i++) {
      if (pos >= end) { at = 1; break; }       // (a bend upwards can take it past the end)
      const uint32_t k = (uint32_t)(pos >> 32);
      const float x0 = d[k], x1 = d[k + 1], w = 4.0f * at * (1.0f - at);
      tmp[i] += (x0 + (x1 - x0) * ((uint32_t)pos * (1.0f / 4294967296.0f))) * w * w * c.grGain;
      pos += step;
      at += g.step;
    }
    g.pos = pos;
    g.at = at;
  }
}
