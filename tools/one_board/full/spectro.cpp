#include "spectro.h"
#include <math.h>
#include <new>
#include "src/display/viz.h"
#include "src/engine/platform.h"

static const float LOW_HZ = 60, HIGH_HZ = 8000;
static const float RANGE_DB = 42;                // from nothing to the loudest
static const float LOWEST_TOP = -42, FALL_DB = 0.3f;   // a quiet sound counts as louder, up to a point; dB a slice

bool Spectro::begin() {
  if (!b_) {
    void *m = engineBigAlloc(sizeof(Buffers));
    if (!m) return false;
    b_ = new (m) Buffers();
  }
  return true;
}

void Spectro::slice(const int16_t *s, float rate) {
  if (!b_) return;
  int peak = 0;
  for (int i = 0; i < HEARD; i++) peak = max(peak, abs((int)s[i]));
  quiet_ = peak > 60 ? 0 : min(quiet_ + 1, 2);   // about -54 dB
  uint8_t *to = b_->level;
  if (quiet_) { memset(to, 0, ROWS); return; }
  rate /= 2;                                   // pairs of samples as one: low notes are told apart better
  float *re = b_->re, *im = b_->im;
  for (int i = 0; i < N; i++) {
    re[i] = (s[2 * i] + s[2 * i + 1]) * 0.5f * (0.5f - 0.5f * cosf(2 * (float)M_PI * i / (N - 1)));
    im[i] = 0;
  }
  vizFft(re, im, N);
  const float full = 30000.0f * N / 4, step = powf(HIGH_HZ / LOW_HZ, 1.0f / ROWS);   // as in viz.cpp
  float loudest = -120, db[ROWS], hz = LOW_HZ;
  for (int r = 0; r < ROWS; r++, hz *= step) {
    // The loudest bin in the row's range; low down, where a row is narrower than a bin, between two bins.
    const float from = hz * N / rate, to = from * step;
    auto power = [&](int k) { return re[k] * re[k] + im[k] * im[k]; };
    const int k = (int)from;
    float m = power(k) + (power(k + 1) - power(k)) * (from - k);
    for (int j = k + 1; j < to && j < N / 2; j++) m = max(m, power(j));
    db[r] = 10 * log10f(m / full / full + 1e-12f);
    loudest = max(loudest, db[r]);
  }
  top_ = max(max(top_ - FALL_DB, loudest), LOWEST_TOP);
  for (int r = 0; r < ROWS; r++) {
    const float v = constrain((db[r] - top_ + RANGE_DB) / RANGE_DB, 0.0f, 1.0f);
    to[r] = 255 * v * sqrtf(v);                // the quiet parts lighter: the notes stand out
  }
}
