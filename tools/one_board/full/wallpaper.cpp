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
    if (now - steppedAt_ >= FRAME_MS && still > AFTER_KEY_MS && still < (scene_ == BEACH ? DAY * FRAME_MS : AWAKE_MS)) { steppedAt_ = now; frame_++; fresh_ = true; }   // not while keys are played: they come first
  }
  return fresh_;
}

void Wallpaper::draw(GFXcanvas1 &c, int y, int h) {
  uint8_t *rows = c.getBuffer() + y * (eink::W / 8);
  const size_t bytes = min((size_t)h * (eink::W / 8), sizeof b_->drawn);
  if (b_ && !fresh_ && y == drawnY_ && h == drawnH_) { memcpy(rows, b_->drawn, bytes); return; }
  fresh_ = false;
  c.fillRect(0, y, eink::W, h, DARK);
  switch (scene_) {
    case MOON: picture(c, y, h, 0, frame_); break;
    case BEACH: if (b_) beach(c, y, h); break;
    case PLANETS: picture(c, y, h, 2, frame_); break;
    case SUNSET: picture(c, y, h, 1, 0); if (b_) land(c, y); break;
    case RIDGES: if (b_) ridges(c, y, h); break;
  }
  if (b_) { memcpy(b_->drawn, rows, bytes); drawnY_ = y; drawnH_ = h; }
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

// The light of the beach through its day, 0-1: these keys, and what lies between them.
struct Light { float at, top, low, sea, sand, night; };         // the sky above and at the horizon; night: stars, lit edges
static const Light LIGHTS[] = {
    {0.00f, 0.42f, 0.86f, 0.52f, 0.90f, 0}, {0.30f, 0.40f, 0.84f, 0.50f, 0.88f, 0}, {0.44f, 0.20f, 0.72f, 0.34f, 0.62f, 0},
    {0.52f, 0.07f, 0.48f, 0.18f, 0.36f, 0.25f}, {0.60f, 0.01f, 0.20f, 0.06f, 0.18f, 0.8f}, {0.66f, 0, 0.09f, 0.02f, 0.13f, 1},
    {0.84f, 0, 0.09f, 0.02f, 0.13f, 1}, {0.91f, 0.05f, 0.40f, 0.14f, 0.30f, 0.4f}, {0.96f, 0.24f, 0.72f, 0.34f, 0.62f, 0}, {1.00f, 0.42f, 0.86f, 0.52f, 0.90f, 0}};
static uint32_t scramble(uint32_t v) { v = (v ^ v >> 15) * 2246822519u; v = (v ^ v >> 13) * 3266489917u; return v ^ v >> 16; }

void Wallpaper::beach(GFXcanvas1 &c, int y0, int h) {
  static const int SEA = 112, W = eink::W;
  const int frame = frame_ % DAY;
  const float t = (float)frame / DAY;
  int k = 0;
  while (LIGHTS[k + 1].at <= t) k++;
  const Light &a = LIGHTS[k], &b = LIGHTS[k + 1];
  const float f = (t - a.at) / (b.at - a.at);
  auto mix = [&](float Light::*what) { return a.*what + (b.*what - a.*what) * f; };
  const float top = mix(&Light::top), low = mix(&Light::low), sea = mix(&Light::sea), sand = mix(&Light::sand), night = mix(&Light::night);
  // The sun is up from 0.93 of one day to 0.51 of the next, the moon from 0.56 to 0.92: arcs from horizon to horizon.
  const float day = (t > 0.8f ? t - 0.93f : t + 0.07f) / 0.58f, dark = (t - 0.56f) / 0.36f;
  const bool sunny = day > 0 && day < 1;
  const float way = sunny ? day : dark;
  const bool up = way > 0 && way < 1;
  const float R = sunny ? 19 + 11 * powf(fabsf(2 * way - 1), 3) : 16;   // the sun is larger when it is low
  const float cx = 345 + 210 * way, cy = SEA + R - (SEA + R - 34) * sinf((float)M_PI * way), haze = sunny ? 0.55f : 0.22f;
  const uint8_t *things = WALL_DATA + WALL_BEACH[0], *edges = WALL_DATA + WALL_BEACH[1], *clouds = WALL_DATA + WALL_BEACH[2];
  const float tide = 3.5f * sinf(frame * (float)M_PI / 5);      // the water's edge comes and goes in 20 s
  float *shores = b_->shore, *hills = b_->hill;    // by column (the task's stack is small)
  for (int x = 0; x < W; x++) {
    shores[x] = 160 - 13 * sinf(x * 0.0061f + 0.5f) + 2.5f * sinf(x * 0.031f) + tide * (0.7f + 0.3f * sinf(x * 0.017f));
    hills[x] = x > 560 ? SEA - 25 * expf(-(x - 716) * (x - 716) / 2600.0f) - 13 * expf(-(x - 640) * (x - 640) / 1500.0f) : SEA;
  }
  for (int y = 0; y < h; y++) {
    uint8_t *line = c.getBuffer() + (y0 + y) * (W / 8);
    const uint8_t *noise = WALL_NOISE + (y & 63) * 64;
    const int at = y * (W / 8);
    const float down = min((float)y / SEA, 1.0f), sky = top + (low - top) * down * down;
    for (int x = 0; x < W; x++) {
      const int i = at + x / 8, bit = 0x80 >> (x & 7);
      float g;
      if (y < SEA) {
        g = sky;
        const float d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
        if (up && d2 < 140 * 140) {
          const float d = sqrtf(d2);
          if (d < R) g = 1.2f;
          else { const float n = 1 - (d - R) / (140 - R); g += haze * n * n * n * (1 - g); }
        }
        if (clouds[i] & bit) g += (0.12f + 0.88f * (1 - night) * low - g * 0.75f) * (1 - 0.75f * night);
        if (clouds[i] & bit && up && d2 < R * R) g = 0.7f;            // in front of the sun or the moon
        if (y > hills[x] && SEA - hills[x] > 1) g = low * 0.42f;
      } else {
        const float edge = shores[x];
        if (y < edge) {
          const float deep = (float)(y - SEA) / (h - SEA);
          g = sea * (1 - 0.35f * deep);
          const uint32_t wave = scramble(y * 131071u + (x + 5 * y) / (6 + (int)(20 * deep)));
          if (wave % 100 < 13) g += 0.35f + 0.25f * sea;             // crests, that stay
          else if (wave % 100 > 84) g *= 0.4f;
          const float wide = R * 0.8f + (y - SEA) * 0.55f, off = fabsf(x - cx) / wide;
          if (up && off < 1.4f && scramble((y >> 1) * 7919u + (x + 3 * y) / (5 + (int)(16 * deep)) + frame * 104729u) % 100 < 85 * (1 - off * 0.7f)) g = 1;
          if (y == SEA) g = max(g, low);
          if (edge - y < 2.2f) g = 1;                                 // foam
        } else {
          g = sand * (y - edge < 5 ? 0.62f : 1);                      // wet, then dry
          if (scramble(y * 9176u + x) % 60 == 0) g *= 0.3f;
        }
      }
      if (things[i] & bit) g = (edges[i] & bit) ? night * 0.75f : 0;
      if (g * 256 > noise[x & 63]) line[x / 8] &= ~bit;
    }
  }
  for (int i = 0; i < 130; i++) {                 // stars, one after another
    const uint32_t s = scramble(i + 77);
    const int x = s % W, y = (s >> 12) % 96 * ((s >> 20) % 64 + 20) / 84;
    if (night * 130 <= i + 12 || (up && hypotf(x - cx, y - cy) < R + 8) || things[y * (W / 8) + x / 8] & 0x80 >> (x & 7) || (x > 580 && y > 80)) continue;
    c.drawPixel(x, y0 + y, LIT);
    if (s % 5 == 0) c.drawFastHLine(x, y0 + y, 2, LIT), c.drawFastHLine(x, y0 + y + 1, 2, LIT);
  }
  // A sailing boat goes by once a day, with a light at night.
  const int bx = frame * 14 - 16, by = y0 + SEA + 7;
  const uint16_t hull = night > 0.5f ? LIT : DARK;
  c.fillTriangle(bx + 1, by - 25, bx + 1, by - 3, bx + 13, by - 3, night > 0.5f ? DARK : LIT);
  c.drawTriangle(bx + 1, by - 25, bx + 1, by - 3, bx + 13, by - 3, hull);
  c.fillTriangle(bx - 1, by - 21, bx - 1, by - 3, bx - 9, by - 3, night > 0.5f ? DARK : LIT);
  c.drawTriangle(bx - 1, by - 21, bx - 1, by - 3, bx - 9, by - 3, hull);
  c.fillRect(bx - 10, by - 1, 23, 2, hull);
  c.fillRect(bx - 8, by + 1, 18, 2, hull);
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
