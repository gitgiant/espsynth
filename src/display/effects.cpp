#include "effects.h"
#include "font5x7.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

// A bar rises at once and falls over about 0.8 s; its peak dot waits 0.7 s, then falls over 1.7 s.
static void fall(float target, float &bar, float &hold, float &holdFor, float dt) {
  bar = target > bar ? target : bar - 1.2f * dt;
  if (bar < 0) bar = 0;
  if (target >= hold) { hold = target; holdFor = 0.67f; }
  else if (holdFor > 0) holdFor -= dt;
  else hold -= 0.6f * dt;
  if (hold < 0) hold = 0;
}

// Height in pixels for 0..1: anything above zero shows at least one pixel.
static int pixels(float v, int h) {
  if (v <= 0.005f) return 0;
  const int n = (int)(v * h + 0.5f);
  return n < 1 ? 1 : n > h ? h : n;
}

void Spectrum::draw(Canvas &c, const VizData &d, float dt) {
  for (int x = 0; x < c.w; x++) {
    const int b = x * VizData::BANDS / c.w;
    if (x == b * c.w / VizData::BANDS) fall(d.band[b], bar[b], hold[b], holdFor[b], dt);
    if (c.grey) {   // the bar's top pixel lit as far as the bar reaches into it; a dim peak dot
      const float f = bar[b] * c.h;
      const int n = (int)f, p = pixels(hold[b], c.h);
      c.bar(x, n);
      if (n < c.h) c.set(x, c.h - 1 - n, (uint8_t)((f - n) * 255));
      if (p > n + 1) c.set(x, c.h - p, 110);
      continue;
    }
    const int n = pixels(bar[b], c.h), p = pixels(hold[b], c.h);
    c.bar(x, n);
    if (p > n) c.set(x, c.h - p);
  }
}

void Scope::draw(Canvas &c, const VizData &d, float dt) {
  const int STEP = 4;   // samples a column: 32 columns are about 3 ms
  const int need = c.w * STEP;
  // The first rising zero crossing that leaves room for the whole trace.
  int start = 0;
  for (int i = 1; i + need < VizData::SCOPE; i++)
    if (d.scope[i - 1] < 0 && d.scope[i] >= 0) { start = i; break; }
  int peak = 1;
  for (int i = 0; i < VizData::SCOPE; i++) { const int a = abs(d.scope[i]); if (peak < a) peak = a; }
  // Quiet sounds are drawn larger, up to 16 times, the gain gliding so the trace does not jump.
  float want = 0.9f / (peak / 32768.0f);
  if (want > 16) want = 16;
  const float tau = want < gain ? 0.03f : 0.6f;   // seconds: down at once (no clipping), up slowly
  gain += (want - gain) * (1 - expf(-dt / tau));
  const float mid = (c.h - 1) / 2.0f;
  int prev = -1;
  for (int x = 0; x < c.w; x++) {
    const float v = d.scope[start + x * STEP] / 32768.0f * gain;
    int y = (int)(mid - v * mid + 0.5f);
    y = y < 0 ? 0 : y >= c.h ? c.h - 1 : y;
    // Join to the last column so steep edges are lines, not dots.
    if (prev >= 0) for (int k = prev < y ? prev : y; k <= (prev > y ? prev : y); k++) c.set(x, k);
    c.set(x, y);
    prev = y;
  }
}

void Idle::draw(Canvas &c, const VizData &, float dt) {
  if ((wait -= dt) <= 0) {   // 5 steps a second
    wait = 0.2f;
    if (rand() % 4 == 0) dx = rand() % 3 - 1;
    if (rand() % 4 == 0) dy = rand() % 3 - 1;
    if (x + dx < 0 || x + dx >= c.w) dx = -dx;
    if (y + dy < 0 || y + dy >= c.h) dy = -dy;
    x += dx; y += dy;
  }
  c.set(x, y);
}

void Scroller::start(const char *t, int width) {
  strncpy(text, t, sizeof text - 1);
  x = width;
  on = true;
}

void Scroller::draw(Canvas &c, float dt) {
  if (!on) return;
  if (!c.grey) c.text((int)floorf(x), 0, text);
  else {
    // Between pixels: each column a mix of the two text columns it lies between, so it glides.
    const int i = (int)floorf(x), n = (int)strlen(text) * 6;
    const float f = x - i;
    auto column = [&](int k) -> uint8_t {   // text column k's bits (the gap column is empty)
      if (k < 0 || k >= n || k % 6 == 5) return 0;
      const char ch = text[k / 6] >= 32 && text[k / 6] <= 126 ? text[k / 6] : '?';
      return FONT5X7[ch - 32][k % 6];
    };
    for (int sx = 0; sx < c.w; sx++) {
      const uint8_t a = column(sx - i), b = column(sx - i - 1);
      for (int row = 0; row < 7; row++) {
        const float v = (a >> row & 1) * (1 - f) + (b >> row & 1) * f;
        if (v > 0) c.set(sx, row, (uint8_t)(v * 255 + 0.5f));
      }
    }
  }
  x -= 25 * dt;   // pixels a second
  if (x < -Canvas::textWidth(text)) on = false;
}
