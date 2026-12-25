#include "spectro.h"
#include <math.h>
#include <new>
#include "src/display/viz.h"
#include "src/engine/platform.h"

static const float LOW_HZ = 60, HIGH_HZ = 8000;
static const float RANGE_DB = 42;                // from white to black
static const float LOWEST_TOP = -42, FALL_DB = 0.3f;   // a quiet sound is drawn as if louder, up to a point; dB a slice
static const int GAP = 4;                        // slices left white ahead of the newest
static const int TAIL = 6;                       // slices of silence still drawn, so that a sound is seen to end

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
  quiet_ = peak > 60 ? 0 : quiet_ + 1;           // about -54 dB
  if (quiet_ > TAIL) { quiet_ = TAIL + 1; return; }
  uint8_t *to = b_->level[at_];
  if (quiet_) memset(to, 0, ROWS);
  else {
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
  at_ = (at_ + 1) % wide_;
  for (int i = 0; i < GAP; i++) memset(b_->level[(at_ + i) % wide_], 0, ROWS);
  fresh_ = true;
}

void Spectro::draw(GFXcanvas1 &c, int y0, int h) {
  static const uint8_t DOTS[8][8] = {   // ordered dither (Bayer)
      {0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
      {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
      {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
  if (!b_) return;
  fresh_ = false;
  if (wide_ != c.width() / SLICE_W) { wide_ = c.width() / SLICE_W; at_ = 0; memset(b_->level, 0, sizeof b_->level); }   // the panel was turned
  for (int y = 0; y < h; y++) {
    const int row = ROWS - 1 - y * ROWS / h;
    uint8_t *line = c.getBuffer() + (y0 + y) * (c.width() / 8);
    const uint8_t *dots = DOTS[y & 7];
    for (int x = 0; x < c.width(); x += 8) {
      uint8_t bits = 0xFF;
      for (int i = 0; i < 8; i++) if (b_->level[(x + i) / SLICE_W][row] > dots[i] * 4 + 3) bits &= ~(0x80 >> i);
      *line++ = bits;
    }
  }
}
