// Small helpers shared by the effects' files.
#pragma once
#include <math.h>
#include <stdlib.h>

static inline float frand(float lo, float hi) { return lo + (hi - lo) * (rand() & 0xFFFF) / 65535.0f; }
static inline int roundi(float v) { return (int)floorf(v + 0.5f); }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
// A key's column: C2 (36) at the left edge to C7 (96) at the right.
static inline float keyX(int key, int w) { return clampf((key - 36) * (w - 1) / 60.0f, 0, w - 1); }
// Up at once, down over about `fall` seconds.
static inline void follow(float &v, float target, float fall, float dt) {
  v = target > v ? target : v - dt / fall;
  if (v < target) v = target;
}
// 0..1 to a pixel value: with shades the value itself, without lit above `cut`.
static inline unsigned char shade(float v, bool grey, float cut = 0.5f) {
  v = clampf(v, 0, 1);
  return grey ? (unsigned char)(v * 255 + 0.5f) : (v > cut ? 255 : 0);
}
