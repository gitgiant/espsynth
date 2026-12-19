#include "effects.h"
#include <stdlib.h>
#include <string.h>

// A bar rises at once and falls a little each frame; its peak dot waits, then falls.
static void fall(float target, float &bar, float &hold, int &holdFor) {
  bar = target > bar ? target : bar - 0.04f;
  if (bar < 0) bar = 0;
  if (target >= hold) { hold = target; holdFor = 20; }
  else if (holdFor > 0) holdFor--;
  else hold -= 0.02f;
  if (hold < 0) hold = 0;
}

// Height in pixels for 0..1: anything above zero shows at least one pixel.
static int pixels(float v, int h) {
  if (v <= 0.005f) return 0;
  const int n = (int)(v * h + 0.5f);
  return n < 1 ? 1 : n > h ? h : n;
}

void Meters::draw(Canvas &c, const VizData &d) {
  const int w = c.w / VizData::CHANNELS;
  for (int ch = 0; ch < VizData::CHANNELS; ch++) {
    fall(d.chan[ch], bar[ch], hold[ch], holdFor[ch]);
    const int n = pixels(bar[ch], c.h), p = pixels(hold[ch], c.h);
    for (int x = 0; x < w - 1; x++) {
      c.bar(ch * w + x, n);
      if (p > n) c.set(ch * w + x, c.h - p);
    }
  }
}

void Spectrum::draw(Canvas &c, const VizData &d) {
  for (int x = 0; x < c.w; x++) {
    const int b = x * VizData::BANDS / c.w;
    if (x == b * c.w / VizData::BANDS) fall(d.band[b], bar[b], hold[b], holdFor[b]);
    const int n = pixels(bar[b], c.h), p = pixels(hold[b], c.h);
    c.bar(x, n);
    if (p > n) c.set(x, c.h - p);
  }
}

void Scope::draw(Canvas &c, const VizData &d) {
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
  gain += (want - gain) * (want < gain ? 0.5f : 0.05f);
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

void Idle::draw(Canvas &c, const VizData &) {
  if (++tick % 6 == 0) {   // about 5 steps a second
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

void Scroller::draw(Canvas &c) {
  if (!on) return;
  c.text(x, 0, text);
  if (--x < -Canvas::textWidth(text)) on = false;
}
