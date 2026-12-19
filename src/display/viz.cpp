#include "viz.h"
#include <math.h>
#include <string.h>

static const float FLOOR_DB = -48.0f;

float vizDb(float x) {
  if (x <= 0) return 0;
  const float db = 20.0f * log10f(x);
  return db <= FLOOR_DB ? 0 : db >= 0 ? 1 : 1 - db / FLOOR_DB;
}

Analyzer::Analyzer() {
  for (int i = 0; i < FFT_N; i++) window[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / (FFT_N - 1));
}

// In place, radix 2.
void Analyzer::fft() {
  for (int i = 1, j = 0; i < FFT_N; i++) {
    int bit = FFT_N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= FFT_N; len <<= 1) {
    const float a = -2 * (float)M_PI / len;
    const float wr = cosf(a), wi = sinf(a);
    for (int i = 0; i < FFT_N; i += len) {
      float cr = 1, ci = 0;
      for (int k = 0; k < len / 2; k++) {
        const int p = i + k, q = p + len / 2;
        const float tr = re[q] * cr - im[q] * ci, ti = re[q] * ci + im[q] * cr;
        re[q] = re[p] - tr; im[q] = im[p] - ti;
        re[p] += tr; im[p] += ti;
        const float nr = cr * wr - ci * wi;
        ci = cr * wi + ci * wr; cr = nr;
      }
    }
  }
}

void Analyzer::update(VizData &d, const int16_t *s, const float *chanPeaks, float sr) {
  if (sr != lastRate) {   // the bands' bins: log-spaced edges, each band at least one bin wide
    lastRate = sr;
    const float lo = 50, hi = 16000, binHz = sr / FFT_N;
    for (int b = 0; b < VizData::BANDS; b++) {
      const float f0 = lo * powf(hi / lo, (float)b / VizData::BANDS), f1 = lo * powf(hi / lo, (float)(b + 1) / VizData::BANDS);
      bandLo[b] = (int)(f0 / binHz + 0.5f);
      bandHi[b] = (int)(f1 / binHz + 0.5f);
      if (bandLo[b] < 1) bandLo[b] = 1;
      if (bandHi[b] <= bandLo[b]) bandHi[b] = bandLo[b] + 1;
    }
  }
  int peak = 0;
  for (int i = 0; i < FFT_N; i++) {
    const int a = s[i] < 0 ? -s[i] : s[i];
    if (a > peak) peak = a;
    re[i] = s[i] * window[i];
    im[i] = 0;
  }
  d.level = vizDb(peak / 30000.0f);   // the engine's full scale is 30000
  for (int ch = 0; ch < VizData::CHANNELS; ch++) d.chan[ch] = vizDb(chanPeaks[ch]);
  memcpy(d.scope, s + FFT_N - VizData::SCOPE, sizeof d.scope);
  d.sound = peak > 60;   // about -54 dB
  if (!d.sound) { memset(d.band, 0, sizeof d.band); return; }
  fft();
  // A full-scale sine through the Hann window peaks at 30000 * N / 4.
  const float full = 30000.0f * FFT_N / 4;
  for (int b = 0; b < VizData::BANDS; b++) {
    float m = 0;
    for (int k = bandLo[b]; k < bandHi[b]; k++) { const float x = re[k] * re[k] + im[k] * im[k]; if (x > m) m = x; }
    d.band[b] = vizDb(sqrtf(m) / full);
  }
}
