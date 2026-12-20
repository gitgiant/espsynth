// Views that show the synth's state (Steps, Meters, Peek) and the sound's (Waterfall, Orbit).
// See effects.h.
#include "effects.h"
#include "fx_util.h"
#include <string.h>

// ---- Steps ----

void Steps::draw(Canvas &c, const VizData &d, float dt) {
  if (d.playStep != lastStep) { flash = 1; lastStep = d.playStep; }
  flash = flash > dt * 6 ? flash - dt * 6 : 0;
  const int w = c.w < VizData::GRID_W ? c.w : VizData::GRID_W, h = c.h < VizData::GRID_H ? c.h : VizData::GRID_H;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const uint8_t g = d.grid[y][x];
      const bool head = g >= 2, here = x == d.playStep;
      if (c.grey) {
        int v = head ? 90 + (g - 2) * 165 / 253 : g == 1 ? 30 : 0;
        if (here) v = head ? 255 : v > 70 ? v : 70;   // the playing column: a dim band, its notes at full
        else if (!g && x % 4 == 0 && y == h - 1) v = 12;   // a faint beat mark
        c.set(x, y, (uint8_t)v);
      } else {
        // Without shades the playing column is drawn inverted (its notes dark), and flashes its notes.
        const bool lit = here ? !head || flash > 0.5f : head;
        if (lit) c.set(x, y);
      }
    }
}

// ---- Meters ----

void Meters::draw(Canvas &c, const VizData &d, float dt) {
  for (int ch = 0; ch < 8 && ch < c.h; ch++) {
    const float lin = d.chLevel[ch] / 255.0f;
    const float v = vizDb(lin * lin);   // the square-root scale back to linear, then to dB
    follow(bar[ch], v, 0.6f, dt);
    if (v >= peak[ch]) { peak[ch] = v; holdFor[ch] = 1.0f; }
    else if ((holdFor[ch] -= dt) <= 0) peak[ch] -= dt / 1.5f;
    if (peak[ch] < 0) peak[ch] = 0;
    const float len = bar[ch] * c.w;
    const int full = (int)len;
    for (int x = 0; x < full && x < c.w; x++) c.set(x, ch, c.grey ? (uint8_t)(120 + 135 * x / c.w) : 255);
    if (c.grey && full < c.w) c.set(full, ch, (uint8_t)((len - full) * 200));   // the tip, part lit
    const int p = (int)(peak[ch] * c.w);
    if (peak[ch] > 0.02f && p < c.w) c.add(p, ch, c.grey ? 150 : 255);
  }
}

// ---- Waterfall ----

void Waterfall::draw(Canvas &c, const VizData &d, float dt) {
  // The newest column: 8 rows of 4 bands each (lows at the bottom), the loudest moment since it
  // started.
  uint8_t col[8];
  for (int r = 0; r < 8; r++) {
    float v = 0;
    for (int b = 0; b < 4; b++) { const float x = d.band[(7 - r) * 4 + b]; if (v < x) v = x; }
    v = clampf((v - 0.3f) / 0.65f, 0, 1);
    col[r] = (uint8_t)(v * v * 255);
  }
  move += dt * 14;   // columns a second: the panel holds about 2.3 s
  if (move >= 1) {
    move -= floorf(move);
    memmove(hist[0], hist[1], sizeof hist - sizeof hist[0]);
    memset(hist[Canvas::MAX_W - 1], 0, 8);
  }
  for (int r = 0; r < 8; r++) if (hist[Canvas::MAX_W - 1][r] < col[r]) hist[Canvas::MAX_W - 1][r] = col[r];
  for (int x = 0; x < c.w; x++)
    for (int r = 0; r < 8 && r < c.h; r++) {
      const uint8_t v = hist[Canvas::MAX_W - c.w + x][r];
      if (c.grey) c.set(x, r, v);
      else if (v > 90) c.set(x, r);
    }
}

// ---- Orbit ----

void Orbit::draw(Canvas &c, const VizData &d, float dt) {
  const int16_t *s = d.scope;
  const int N = VizData::SCOPE;
  // The cycle's length from the rising zero crossings; a quarter of it is the delay.
  int first = -1, last = -1, count = 0, peakv = 1;
  for (int i = 1; i < N; i++) {
    if (s[i - 1] < 0 && s[i] >= 0) { if (first < 0) first = i; last = i; count++; }
    const int a = s[i] < 0 ? -s[i] : s[i];
    if (a > peakv) peakv = a;
  }
  int tau = count > 1 ? (last - first) / (count - 1) / 4 : 8;
  if (tau < 1) tau = 1;
  if (tau > 48) tau = 48;
  // Height follows the loudest sample: up at once, down slowly.
  const float want = 1.0f / peakv;
  gain = want < gain ? want : gain + (want - gain) * (1 - expf(-dt / 0.5f));
  // Traces fade over about a quarter of a second.
  const int keep = (int)(255 * expf(-dt / 0.08f));
  for (int y = 0; y < c.h; y++) for (int x = 0; x < c.w; x++) trail[y][x] = (uint8_t)(trail[y][x] * keep / 255);
  if (d.sound) {
    const float cx = (c.w - 1) / 2.0f, cy = (c.h - 1) / 2.0f;
    int px = -1, py = -1;
    for (int i = 0; i + tau < N; i += 2) {
      const int x = roundi(cx + s[i] * gain * cx), y = roundi(cy - s[i + tau] * gain * cy);
      if (px >= 0) {   // joined up, so a fast trace reads as a line
        const int dx = x - px, dy = y - py, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
        for (int k = 1; k <= n; k++) {
          const int qx = px + dx * k / n, qy = py + dy * k / n;
          if (qx >= 0 && qx < c.w && qy >= 0 && qy < c.h) trail[qy][qx] = 255;
        }
      }
      if (x >= 0 && x < c.w && y >= 0 && y < c.h) trail[y][x] = 255;
      px = x; py = y;
    }
  }
  for (int y = 0; y < c.h; y++)
    for (int x = 0; x < c.w; x++) {
      const uint8_t v = trail[y][x];
      if (c.grey) c.set(x, y, v);
      else if (v > 200) c.set(x, y);
    }
}

// ---- Peek ----

void Peek::filter(int type, float fc, float res) {
  kind = FILTER;
  left = 1.5f;
  base = 7;
  const float Q = 0.7f + res * res * 9;
  for (int x = 0; x < Canvas::MAX_W; x++) {
    const float f = 60 * powf(16000.0f / 60, x / 31.0f), r = f / fc;
    const float den = sqrtf((1 - r * r) * (1 - r * r) + (r / Q) * (r / Q));
    float g;
    switch (type) {
      case 0: g = 1 / den; break;                 // LP 12
      case 1: g = 1 / (den * den); break;         // LP 24 (two in a row)
      case 2: g = (r / Q) / den; break;           // Band
      case 3: g = r * r / den; break;             // High
      default: g = 1; break;                      // Off
    }
    const float db = 20 * log10f(g > 1e-4f ? g : 1e-4f);
    y[x] = clampf(2 - db / 6, 0, 7.4f);           // 0 dB on row 2, 6 dB a row
  }
}

void Peek::envelope(float a, float d, float s, float r) {
  kind = ENVELOPE;
  left = 1.5f;
  base = 7;
  // Widths on a square-root scale of time, fitted into the width with a hold for the sustain.
  float wa = 1 + 9 * sqrtf(a / 2), wd = 1 + 9 * sqrtf(d / 2), wr = 1 + 9 * sqrtf(r / 3), ws = 6;
  const float k = 31 / (wa + wd + ws + wr);
  if (k < 1) { wa *= k; wd *= k; ws *= k; wr *= k; }
  const float top = 0.5f, sus = 7 - 6.5f * s;
  for (int x = 0; x < Canvas::MAX_W; x++) {
    const float t = x + 0.5f;
    float v;
    if (t < wa) v = 7 - (7 - top) * t / wa;
    else if (t < wa + wd) v = top + (sus - top) * (t - wa) / wd;
    else if (t < wa + wd + ws) v = sus;
    else if (t < wa + wd + ws + wr) v = sus + (7 - sus) * (t - wa - wd - ws) / wr;
    else v = 7.4f;
    y[x] = v;
  }
}

void Peek::wave(const int16_t *frame, int len) {
  kind = WAVE;
  left = 1.5f;
  base = 3.5f;
  int peakv = 1;
  for (int i = 0; i < len; i++) { const int a = frame[i] < 0 ? -frame[i] : frame[i]; if (a > peakv) peakv = a; }
  for (int x = 0; x < Canvas::MAX_W; x++) y[x] = 3.5f - 3.4f * frame[x * len / 32 % len] / peakv;
}

void Peek::draw(Canvas &c, float dt) {
  if (left <= 0) return;
  left -= dt;
  c.clear();
  for (int x = 0; x < c.w; x++) {
    const int yy = roundi(y[x]);
    // Under the curve, dim (with shades): from the curve to the base line.
    if (c.grey) {
      const int lo = yy < base ? yy + 1 : roundi(base), hi = yy < base ? roundi(base) : yy - 1;
      for (int k = lo; k <= hi; k++) c.set(x, k, 40);
    }
    // The curve, joined to the next column so steep parts read as lines.
    const int to = x + 1 < c.w ? roundi(y[x + 1]) : yy;
    c.line(x, yy, x, (yy + to) / 2);
    if (yy < c.h) c.set(x, yy);
  }
  if (kind == WAVE && !c.grey) for (int x = 0; x < c.w; x += 4) c.add(x, 4, 255);   // the zero line, dotted
  if (kind == FILTER && c.grey) for (int x = 0; x < c.w; x += 2) c.add(x, 2, 25);   // 0 dB, faint
}
