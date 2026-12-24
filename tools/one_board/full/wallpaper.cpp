#include "wallpaper.h"
#include <math.h>
#include <new>
#include "src/engine/platform.h"
#include "wallpapers_gen.h"

static const uint16_t LIT = eink::BLACK, DARK = eink::WHITE;   // as in dark mode: the ink is what is lit

// Something to look at before there is a sound: a few hills, others in each line.
static void hills(uint8_t *to, int points, uint32_t seed) {
  auto next = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 16) / 65536.0f; };
  float at[7], high[7], wide[7];
  for (int i = 0; i < 7; i++) { at[i] = points * (0.25f + 0.5f * next()); high[i] = 40 + 190 * next() * next(); wide[i] = 1.5f + 4 * next(); }
  for (int p = 0; p < points; p++) {
    float v = 0;
    for (int i = 0; i < 7; i++) { const float d = (p - at[i]) / wide[i]; v += high[i] * expf(-d * d); }
    to[p] = min(v, 255.0f);
  }
}

bool Wallpaper::begin() {
  if (b_) return true;
  void *m = engineBigAlloc(sizeof(Buffers));
  if (!m) return false;
  Buffers *b = new (m) Buffers();
  for (int i = 0; i < LINES; i++) hills(b->ridge[i], POINTS, 77 + 1000 * i);
  for (int i = 0; i < ROWS_DEEP; i++) hills(b->land[i], POINTS, 5 + 1000 * i);
  b_ = b;
  return true;
}

void Wallpaper::sound(const uint8_t *levels) {
  if (!b_) return;
  if (levels) for (int i = 0; i < POINTS; i++) if (levels[i]) { b_->heard[i] = max(b_->heard[i], levels[i]); any_ = true; }
  if (!any_ || millis() - steppedAt_ < STEP_MS) return;
  steppedAt_ = millis();
  if (scene_ == RIDGES) {                        // one line after another, from the top down: only that one changes
    memcpy(b_->ridge[line_], b_->heard, POINTS);
    line_ = (line_ + 1) % LINES;
  } else {                                       // born at the horizon, and all of it comes a row nearer
    newest_ = (newest_ + ROWS_DEEP - 1) % ROWS_DEEP;
    memcpy(b_->land[newest_], b_->heard, POINTS);
  }
  memset(b_->heard, 0, POINTS);
  any_ = false;
  fresh_ = true;
}

bool Wallpaper::fresh() {
  if (!hears()) {
    const uint32_t now = millis(), still = now - touched_;
    if (now - steppedAt_ >= FRAME_MS && still > AFTER_KEY_MS && still < AWAKE_MS) { steppedAt_ = now; frame_++; fresh_ = true; }   // not while keys are played: they come first
  }
  return fresh_;
}

void Wallpaper::draw(GFXcanvas1 &c, int y, int h) {
  fresh_ = false;
  c.fillRect(0, y, eink::W, h, DARK);
  switch (scene_) {
    case MOON: picture(c, y, h, 0, frame_); break;
    case PLANETS: picture(c, y, h, 2, frame_); break;
    case SUNSET: picture(c, y, h, 1, 0); if (b_) land(c, y); break;
    case RIDGES: if (b_) ridges(c, y, h); break;
  }
}

void Wallpaper::picture(GFXcanvas1 &c, int y0, int h, int scene, int frame) {
  const WallScene &s = WALL_SCENES[scene];
  auto put = [&](const uint8_t *from, int x, int y, int w, int rows) {
    for (int r = 0; r < rows && y + r < h; r++, from += w)
      for (int i = 0; i < w; i++) c.getBuffer()[(y0 + y + r) * (eink::W / 8) + x + i] = ~from[i];
  };
  put(WALL_DATA + s.at, 0, 0, WALL_W / 8, WALL_H);
  const int f = s.start + frame % s.frames;
  for (int p = WALL_STARTS[f]; p < WALL_STARTS[f + 1]; p++) { const WallPatch &b = WALL_PATCHES[p]; put(WALL_DATA + b.at, b.x, b.y, b.w, b.h); }
}

// Each line hides what is behind it.
void Wallpaper::ridges(GFXcanvas1 &c, int y0, int h) {
  static const int HIGH_ = 50, W = eink::W;
  for (int l = 0; l < LINES; l++) {
    const int base = y0 + h - 5 - (LINES - 1 - l) * (h - 5 - HIGH_) / (LINES - 1);
    const uint8_t *v = b_->ridge[l];
    uint32_t seed = l * 7919 + v[10] + v[30] * 3 + v[50] * 7;   // a line that has changed trembles in another way
    int was = base;
    float shake = 0;
    for (int x = 0; x < W; x++) {
      const float at = (float)x * (POINTS - 1) / (W - 1);
      const int i = min((int)at, POINTS - 2);
      const float t = at - i, s = t * t * (3 - 2 * t), even = (v[i] + (v[i + 1] - v[i]) * s) / 255, level = even * even;   // the quiet parts lower: the notes stand out
      seed = seed * 1664525u + 1013904223u;
      shake += (((seed >> 16) / 65536.0f - 0.5f) * (1.6f + 5 * level) - shake) * 0.35f;
      const int top = constrain(base - lroundf(level * HIGH_ + shake), y0, y0 + h - 2);
      if (top < base) c.drawFastVLine(x, top, base - top, DARK);
      if (!x) was = top;
      c.drawFastVLine(x, min(top, was), abs(top - was) + 2, LIT);
      was = top;
    }
  }
}

// A grid in perspective, the farthest row first, each piece hiding what is behind it. Low notes are next to the road in
// the middle, higher ones farther out, the same on both sides.
void Wallpaper::land(GFXcanvas1 &c, int y0) {
  static const int SIDE = 34, FLAT = 1, HIGH_ = 70, WIDE = 78;
  static const float NEAR = 1, DEEP = 0.62f;
  struct Point { int16_t x, y; } far[2 * SIDE + 1], near[2 * SIDE + 1];
  const int horizon = y0 + WALL_HORIZON, ground = WALL_H - WALL_HORIZON;
  for (int r = 0; r < ROWS_DEEP; r++) {
    const float s = NEAR / (NEAR + (ROWS_DEEP - 1 - r) * DEEP);
    const float tall = HIGH_ * powf(s, 0.7f);       // the far ones higher than they would be: more to see
    const uint8_t *v = b_->land[(newest_ + r) % ROWS_DEEP];
    for (int k = -SIDE; k <= SIDE; k++) {
      const int out = abs(k) - FLAT;
      float level = 0;
      if (out > 0) for (int i = 0; i < 3; i++) level = max(level, v[min((out - 1) * 5 / 2 + 14 + i, POINTS - 1)] / 255.0f);
      level *= level;
      if (out == 1) level *= 0.5f;
      near[k + SIDE] = {(int16_t)lroundf(eink::W / 2 + k * WIDE * s), (int16_t)lroundf(horizon + ground * s - level * tall)};
    }
    if (r) for (int i = 0; i < 2 * SIDE; i++) {
      const Point a = far[i], b = far[i + 1], d = near[i], e = near[i + 1];
      if (max(b.x, e.x) < 0 || min(a.x, d.x) >= eink::W) continue;
      c.fillTriangle(a.x, a.y, b.x, b.y, d.x, d.y, DARK);
      c.fillTriangle(b.x, b.y, d.x, d.y, e.x, e.y, DARK);
      c.drawLine(a.x, a.y, b.x, b.y, LIT);
      c.drawLine(a.x, a.y, d.x, d.y, LIT);
      c.drawLine(b.x, b.y, e.x, e.y, LIT);
      c.drawLine(d.x, d.y, e.x, e.y, LIT);
    }
    memcpy(far, near, sizeof far);
  }
}
