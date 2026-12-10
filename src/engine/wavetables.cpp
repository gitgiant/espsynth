// Arduino builds with -Os; this runs once at start-up and is worth optimising for speed.
#pragma GCC optimize("O2")

#include "wavetables.h"
#include <math.h>

static const int N = 1024, H = 256;          // samples in a full cycle; most harmonics in a frame
static const float PI_F = 3.14159265f;

static float mix(float a, float b, float t) { return a + (b - a) * t; }
// A repeatable "random" number 0..1 for harmonic h.
static float scatter(int h) {
  uint32_t x = (uint32_t)h * 2654435761u;
  x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
  return (x & 0xFFFF) * (1.0f / 65536.0f);
}

// Tables described as a wave shape: x is the place in the cycle, 0..1; t is the frame, 0..1.
static bool shape(int table, float t, float x, float &y) {
  const float w = 2.0f * PI_F * x;
  switch (table) {
    case 9:  y = sinf(w * (1.0f + 7.0f * t)) * (1.0f - x * x * x * x); return true;         // Sync: a faster sine, restarted every cycle
    case 10: y = sinf(0.5f * PI_F * (1.0f + 7.0f * t) * sinf(w)); return true;              // Fold: a sine pushed past the top and folded back
    case 11: y = sinf(w + 5.0f * t * sinf(2.0f * w)); return true;                          // Phase: a sine bent by one twice as fast
    case 14: { const float q = 16.0f * powf(2.0f, -4.0f * t); y = roundf(sinf(w) * q) / q; return true; }   // Crush: a sine in ever fewer steps
    default: return false;
  }
}

// Tables described as harmonics: a[h] is the size of harmonic h's sine part, b[h] its cosine part.
static void harmonics(int table, int frame, float *a, float *b) {
  const float t = frame / (float)(WT_FRAMES - 1);
  switch (table) {
    case 0: {   // Basic: sine, triangle, saw, square
      const float u = t * 3.0f;
      const int k = u >= 3.0f ? 2 : (int)u;
      const float f = u - k;
      for (int h = 1; h <= H; h++) {
        const bool odd = h & 1;
        const float s[4] = {h == 1 ? 1.0f : 0.0f, odd ? ((h & 2) ? -1.0f : 1.0f) / ((float)h * h) : 0.0f, 0.6f / h, odd ? 0.8f / h : 0.0f};
        a[h] = mix(s[k], s[k + 1], f);
      }
      break;
    }
    case 1: {   // Saw sweep: a saw that opens from dull to bright
      const float top = powf(2.0f, t * 8.0f);
      for (int h = 1; h <= H; h++) { const float r = h / top; a[h] = 1.0f / (h * sqrtf(1.0f + r * r * r * r)); }
      break;
    }
    case 2: {   // Pulse width: from a square to a thin pulse
      const float width = 0.5f - 0.45f * t;
      for (int h = 1; h <= H; h++) b[h] = sinf(PI_F * h * width) / h;
      break;
    }
    case 3: {   // Resonant: a saw with a peak that climbs
      const float c = 2.0f * powf(2.0f, t * 4.0f);
      for (int h = 1; h <= H; h++) { const float d = (h - c) / (0.25f * c + 0.5f); a[h] = (1.0f + 6.0f * expf(-d * d)) / h; }
      break;
    }
    case 4: {   // Vowels: A E I O U (the three strongest bands of each, for a low voice)
      static const float F[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}};
      const float u = t * 4.0f;
      const int k = u >= 4.0f ? 3 : (int)u;
      const float f = u - k;
      for (int h = 1; h <= H; h++) {
        float sum = 0.03f;
        for (int n = 0; n < 3; n++) {
          const float d = (h * 110.0f - mix(F[k][n], F[k + 1][n], f)) / (70.0f + 40.0f * n);
          sum += (n == 0 ? 1.0f : n == 1 ? 0.6f : 0.35f) / (1.0f + d * d);
        }
        a[h] = sum / sqrtf((float)h);
      }
      break;
    }
    case 5: {   // Organ: drawbars pulled out one after another
      static const uint8_t BAR[9] = {1, 2, 3, 4, 6, 8, 10, 12, 16};
      static const uint8_t SET[WT_FRAMES][9] = {
        {8, 0, 0, 0, 0, 0, 0, 0, 0}, {8, 4, 0, 0, 0, 0, 0, 0, 0}, {8, 6, 8, 0, 0, 0, 0, 0, 0}, {8, 8, 8, 4, 0, 0, 0, 0, 0},
        {8, 8, 8, 8, 4, 2, 0, 0, 0}, {6, 8, 8, 8, 6, 6, 4, 2, 0}, {8, 8, 8, 8, 8, 8, 8, 6, 4}, {8, 8, 8, 8, 8, 8, 8, 8, 8}};
      for (int n = 0; n < 9; n++) a[BAR[n]] = SET[frame][n] / 8.0f;
      break;
    }
    case 6: {   // Bell: a few far-apart harmonics, the high ones growing
      static const uint8_t PART[10] = {1, 3, 5, 8, 12, 17, 23, 30, 38, 47};
      for (int n = 0; n < 10; n++) (n & 1 ? b : a)[PART[n]] = expf(-n * (1.2f - 1.1f * t));
      break;
    }
    case 7: {   // Hollow: odd harmonics only, from soft to hard
      const float power = 3.0f - 2.2f * t;
      for (int h = 1; h <= H; h += 2) a[h] = powf((float)h, -power);
      break;
    }
    case 8:     // Octaves: the note, then the octaves above it one by one
      for (int n = 0; n < 8; n++) {
        float g = t * 7.0f - n + 1.0f;
        g = g < 0 ? 0 : g > 1 ? 1 : g;
        a[1 << n] = g / sqrtf((float)(1 << n));
      }
      break;
    case 12: {  // Comb: a saw with evenly spaced gaps that move
      const float gap = 0.05f + 0.2f * t;
      for (int h = 1; h <= H; h++) a[h] = (0.5f + 0.5f * cosf(2.0f * PI_F * h * gap)) / h;
      break;
    }
    case 13: {  // Digital: harmonics of scattered sizes, more of them each frame
      const float top = 4.0f * powf(2.0f, t * 5.0f);
      for (int h = 1; h <= H && h <= top; h++) {
        const float r = scatter(h), edge = (top - h) / (0.25f * top);
        (scatter(h + 999) < 0.5f ? a : b)[h] = (0.15f + 0.85f * r) * (edge < 1.0f ? edge : 1.0f) / powf((float)h, 0.75f);
      }
      a[1] = 1.0f;
      break;
    }
    default: {  // 15, Overtone: the note with one harmonic made loud, a higher one each frame
      const int k = 2 + frame;
      a[1] = 1.0f; a[k] = 1.5f; a[2 * k] = 0.5f;
      break;
    }
  }
}

// One frame from its harmonics (a: sine parts, b: cosine parts, 1..H): its 9 levels, and its gain.
static void buildFrame(const float *a, const float *b, int16_t *out, float &gain, const int16_t *sine, float unit, float *acc) {
  // Stored at a size that cannot overflow whatever the harmonics add up to; the frame's
  // gain then brings it to the average power of a saw, so that all frames are about as
  // loud. A spiky wave (a thin pulse) would need tall peaks for that: its peaks stop at
  // twice a saw's and it stays a little quieter.
  float bound = 1e-9f, power = 1e-12f;
  for (int h = 1; h <= H; h++) { bound += fabsf(a[h]) + fabsf(b[h]); power += 0.5f * (a[h] * a[h] + b[h] * b[h]); }
  const float scale = 32000.0f / bound * unit;
  for (int i = 0; i < N; i++) acc[i] = 0;
  for (int level = 0, done = 0; level < WT_LEVELS; level++) {
    for (int h = done + 1; h <= (1 << level); h++) {      // add the harmonics this level has more than the last
      const float sa = a[h] * scale, sb = b[h] * scale;
      if (sa == 0 && sb == 0) continue;
      for (int i = 0, at = 0; i < N; i++, at += h) acc[i] += sa * sine[at & (N - 1)] + sb * sine[(at + N / 4) & (N - 1)];
    }
    done = 1 << level;
    const int bits = wtLevelBits(level), len = 1 << bits, step = N >> bits;
    int16_t *dst = out + WT_LEVEL_AT[level];
    for (int i = 0; i < len; i++) dst[i] = (int16_t)lrintf(acc[i * step]);
    dst[len] = dst[0];
  }
  float peak = 1e-9f;
  for (int i = 0; i < N; i++) if (fabsf(acc[i]) > peak) peak = fabsf(acc[i]);
  const float byPeak = 2.0f / peak, byPower = 0.58f / (sqrtf(power) * 32000.0f / bound);
  gain = power < 1e-9f ? 0.0f : byPeak < byPower ? byPeak : byPower;   // (an all-silent frame stays silent)
}

void wavetableImport(int16_t *table, float *gains, const int16_t *cycles, int count, int len, const int16_t *sine, float sineAmp, float *work) {
  float *a = work, *b = work + (H + 1), *acc = work + 2 * (H + 1);
  const float unit = 1.0f / sineAmp;
  const int top = len / 2 < H ? len / 2 : H;               // no harmonic above half the cycle's samples
  for (int frame = 0; frame < WT_FRAMES; frame++) {
    const int16_t *x = cycles + (size_t)len * (count > 1 ? (frame * (count - 1) + (WT_FRAMES - 1) / 2) / (WT_FRAMES - 1) : 0);
    for (int h = 0; h <= H; h++) a[h] = b[h] = 0;
    // The cycle's harmonics: for each, add up the samples times a sine and a cosine of it. The phase
    // runs in 32-bit fixed point, so a cycle of any length reads the 1024-sample sine.
    for (int h = 1; h <= top; h++) {
      const uint32_t inc = (uint32_t)(((uint64_t)h << 32) / len);
      float s = 0, c = 0;
      uint32_t ph = 0;
      for (int i = 0; i < len; i++, ph += inc) {
        const int at = ph >> 22;
        s += x[i] * (float)sine[at];
        c += x[i] * (float)sine[(at + N / 4) & (N - 1)];
      }
      a[h] = s * unit * (2.0f / len) * (1.0f / 32768.0f);
      b[h] = c * unit * (2.0f / len) * (1.0f / 32768.0f);
    }
    buildFrame(a, b, table + frame * WT_FRAME_LEN, gains[frame], sine, unit, acc);
  }
}

void wavetableBuild(int16_t *tables, float *gains, const int16_t *sine, float sineAmp, float *work) {
  float *a = work, *b = work + (H + 1), *acc = work + 2 * (H + 1), *wave = acc + N;   // 257 + 257 + 1024 + 1024 floats
  const float unit = 1.0f / sineAmp;
  for (int i = WT_BUILT_IN * WT_FRAMES * WT_FRAME_LEN; i < WT_SAMPLES; i++) tables[i] = 0;   // imported tables start empty
  for (int i = WT_BUILT_IN * WT_FRAMES; i < WT_TABLES * WT_FRAMES; i++) gains[i] = 0;
  for (int table = 0; table < WT_BUILT_IN; table++) {
    for (int frame = 0; frame < WT_FRAMES; frame++) {
      for (int h = 0; h <= H; h++) a[h] = b[h] = 0;
      float probe;
      if (shape(table, 0, 0, probe)) {
        // A wave shape: measure its harmonics, so that it can be put together again with
        // only as many as each level may have.
        const float t = frame / (float)(WT_FRAMES - 1);
        for (int i = 0; i < N; i++) shape(table, t, i / (float)N, wave[i]);
        for (int h = 1; h <= H; h++) {
          float s = 0, c = 0;
          for (int i = 0, at = 0; i < N; i++, at += h) {
            s += wave[i] * sine[at & (N - 1)];
            c += wave[i] * sine[(at + N / 4) & (N - 1)];
          }
          a[h] = s * unit * (2.0f / N);
          b[h] = c * unit * (2.0f / N);
        }
      } else {
        harmonics(table, frame, a, b);
      }
      buildFrame(a, b, tables + (table * WT_FRAMES + frame) * WT_FRAME_LEN, gains[table * WT_FRAMES + frame], sine, unit, acc);
    }
  }
}
