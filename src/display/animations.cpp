// The animations (see effects.h). Positions are in pixels and floats; speeds in pixels a second.
#include "effects.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static float frand(float lo, float hi) { return lo + (hi - lo) * (rand() & 0xFFFF) / 65535.0f; }
static int roundi(float v) { return (int)floorf(v + 0.5f); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// A key's column: C2 (36) at the left edge to C7 (96) at the right.
static float keyX(int key, int w) { return clampf((key - 36) * (w - 1) / 60.0f, 0, w - 1); }

// Up at once, down over about `fall` seconds.
static void follow(float &v, float target, float fall, float dt) {
  v = target > v ? target : v - dt / fall;
  if (v < target) v = target;
}

// ---- Cubes ----

void Cubes::draw(Canvas &c, const VizData &d, float dt) {
  // A kick on every beat while the sequencer plays.
  if (d.playing && floorf(d.beat) != floorf(lastBeat)) kick = 1;
  lastBeat = d.playing ? d.beat : -1;
  kick = kick > dt * 5 ? kick - dt * 5 : 0;

  const int blocks = c.w / 8 < 4 ? c.w / 8 : 4;
  for (int i = 0; i < blocks; i++) {
    float loud = 0;   // the loudest band in this cube's quarter
    for (int b = i * VizData::BANDS / 4; b < (i + 1) * VizData::BANDS / 4; b++) if (loud < d.band[b]) loud = d.band[b];
    follow(size[i], loud, 0.5f, dt);
    const float spin = 0.6f + 0.15f * i + 2.0f * d.level;
    angle[i][0] += dt * spin * (i & 1 ? -1 : 1);
    angle[i][1] += dt * spin * 0.7f;
    const float scale = 0.65f + 0.25f * size[i] + 0.1f * kick;
    const float sa = sinf(angle[i][0]), ca = cosf(angle[i][0]), sb = sinf(angle[i][1]), cb = cosf(angle[i][1]);
    int px[8], py[8];
    for (int v = 0; v < 8; v++) {
      const float x = (v & 1 ? 1 : -1) * scale, y = (v & 2 ? 1 : -1) * scale, z = (v & 4 ? 1 : -1) * scale;
      const float x1 = x * ca + z * sa, z1 = -x * sa + z * ca;   // round the vertical axis
      const float y2 = y * cb - z1 * sb, z2 = y * sb + z1 * cb;  // then round the horizontal one
      const float f = 7.0f / (z2 + 4);
      px[v] = roundi(3.5f + x1 * f);
      py[v] = roundi(3.5f + y2 * f);
    }
    // Drawn in a block of its own, so a corner that reaches out is cut off, not drawn on its neighbour.
    block.clear();
    for (int v = 0; v < 8; v++)
      for (int bit = 1; bit < 8; bit <<= 1)
        if (!(v & bit)) block.line(px[v], py[v], px[v | bit], py[v | bit]);   // each edge once
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) if (block.get(x, y)) c.set(i * 8 + x, y);
  }
}

// ---- Stars ----

void Stars::place(int i, bool anywhere) {
  x[i] = frand(-1, 1);
  y[i] = frand(-1, 1);
  z[i] = anywhere ? frand(0.1f, 1) : 1;
}

void Stars::draw(Canvas &c, const VizData &d, float dt) {
  if (!ready) { for (int i = 0; i < N; i++) place(i, true); ready = true; }
  if (d.noteN) boost = 1;
  boost = boost > dt * 2 ? boost - dt * 2 : 0;
  const float speed = 0.2f + 1.2f * d.level + 1.5f * boost;   // depth a second (stars start at 1)
  const float cx = (c.w - 1) / 2.0f, cy = (c.h - 1) / 2.0f;
  const float sx = c.w * 0.2f, sy = c.h * 0.2f;   // the spread at the far plane
  for (int i = 0; i < N; i++) {
    const float was = z[i];
    z[i] -= speed * dt;
    if (z[i] <= 0.05f) { place(i, false); continue; }
    const int x1 = roundi(cx + x[i] / z[i] * sx), y1 = roundi(cy + y[i] / z[i] * sy);
    if (x1 < 0 || x1 >= c.w || y1 < 0 || y1 >= c.h) { place(i, false); continue; }
    // Near and fast: a streak from where it was.
    if (z[i] < 0.25f) c.line(roundi(cx + x[i] / was * sx), roundi(cy + y[i] / was * sy), x1, y1);
    else c.set(x1, y1);
  }
}

// ---- Terrain ----

void Terrain::draw(Canvas &c, const VizData &d, float dt) {
  for (int k = 0; k < COLS; k++) {
    const int b = k * VizData::BANDS / COLS;
    float v = 0;
    for (int j = b; j < b + VizData::BANDS / COLS; j++) if (v < d.band[j]) v = d.band[j];
    follow(now[k], v, 0.4f, dt);
  }
  move += dt * 5;   // rows a second
  while (move >= 1) {
    move -= 1;
    memmove(row[1], row[0], sizeof row - sizeof row[0]);
  }
  memcpy(row[0], now, sizeof now);

  // Front to back, each ridge drawn only above everything nearer (the "floating horizon").
  int top[Canvas::MAX_W];
  for (int x = 0; x < c.w; x++) top[x] = c.h;
  const float cx = (c.w - 1) / 2.0f, wide = c.w * 1.3f, ground = c.h - 0.5f, tall = c.h * 0.9f;
  for (int r = 0; r < ROWS; r++) {
    const float z = 1 + (r + move) * 0.5f;
    int prev = -1;
    for (int x = 0; x < c.w; x++) {
      const float u = ((x - cx) * z / wide + 0.5f) * (COLS - 1);
      if (u < 0 || u > COLS - 1) { prev = -1; continue; }
      const int k = (int)u;
      const float f = u - k, v = k + 1 < COLS ? row[r][k] * (1 - f) + row[r][k + 1] * f : row[r][k];
      const int y = roundi((ground - v * tall) / z);
      const uint8_t shade = (uint8_t)(255 - r * 18);
      if (y < top[x]) {
        c.set(x, y, shade);
        // A steep slope: join to the last column so it reads as a line.
        if (prev >= 0) for (int j = y + 1; j < prev && j < top[x]; j++) c.set(x, j, shade);
        if (prev >= 0) for (int j = prev + 1; j < y && j < top[x - 1]; j++) c.set(x - 1, j, shade);
      }
      prev = y;
    }
    for (int x = 0; x < c.w; x++) {   // what this ridge hides, for the ridges behind it
      const float u = ((x - cx) * z / wide + 0.5f) * (COLS - 1);
      if (u < 0 || u > COLS - 1) continue;
      const int k = (int)u;
      const float f = u - k, v = k + 1 < COLS ? row[r][k] * (1 - f) + row[r][k + 1] * f : row[r][k];
      const int y = roundi((ground - v * tall) / z);
      if (y < top[x]) top[x] = y;
    }
  }
}

// ---- Balls ----

void Balls::draw(Canvas &c, const VizData &d, float dt) {
  const float GRAVITY = 45, floor = c.h - 1;
  for (int i = 0; i < d.noteN; i++) {
    Ball &n = b[next];
    next = (next + 1) % N;
    n.x = keyX(d.notes[i].key, c.w);
    n.y = floor;
    n.vx = frand(3, 9) * (rand() & 1 ? 1 : -1);
    n.vy = -(12 + d.notes[i].vel * (14.0f / 127));   // 26 px/s rises about 7 pixels
    n.life = 6;
  }
  for (Ball &n : b) {
    if (n.life <= 0) continue;
    n.life -= dt;
    n.vy += GRAVITY * dt;
    n.x += n.vx * dt;
    n.y += n.vy * dt;
    if (n.y > floor) {
      n.y = floor;
      n.vy = -n.vy * 0.7f;
      if (n.vy > -5) n.vy = 0;          // too low to bounce: it rolls
      n.vx *= 0.9f;
    }
    if (n.vy == 0 && n.y >= floor) n.vx -= n.vx * 2 * dt;   // rolling slows it
    if (n.x < 0) { n.x = -n.x; n.vx = -n.vx; }
    if (n.x > c.w - 1) { n.x = 2 * (c.w - 1) - n.x; n.vx = -n.vx; }
    if (n.vy == 0 && fabsf(n.vx) < 0.5f && n.life > 0.5f) n.life = 0.5f;   // at rest: gone soon
    c.set(roundi(n.x), roundi(n.y));
  }
}

// ---- Rain ----

void Rain::draw(Canvas &c, const VizData &d, float dt) {
  for (int i = 0; i < d.noteN; i++) {
    Drop &n = r[next];
    next = (next + 1) % N;
    n.x = keyX(d.notes[i].key, c.w);
    n.y = -1;
    n.v = 10 + d.notes[i].vel * (25.0f / 127);
    n.splash = 0;
    n.on = true;
  }
  const int bottom = c.h - 1;
  for (Drop &n : r) {
    if (!n.on) continue;
    const int x = roundi(n.x);
    if (n.y < bottom) {
      n.y += n.v * dt;
      const int y = roundi(n.y), tail = n.v > 22 ? 2 : 1;
      for (int t = 0; t <= tail; t++) c.set(x, (y < bottom ? y : bottom) - t);
    } else {   // a splash spreading out on the bottom row for a quarter of a second
      n.splash += dt;
      const int s = 1 + (int)(n.splash * 8);
      c.set(x - s, bottom);
      c.set(x + s, bottom);
      if (s < 2) c.set(x, bottom - 1);
      if (n.splash > 0.25f) n.on = false;
    }
  }
}

// ---- Popup ----

void Popup::show(const char *t, float seconds) {
  strncpy(text, t, sizeof text - 1);
  left = seconds;
}

void Popup::draw(Canvas &c, float dt) {
  if (left <= 0) return;
  left -= dt;
  const int w = Canvas::textWidth(text) - 1, x = (c.w - w) / 2;
  for (int i = x - 1; i <= x + w; i++) for (int y = 0; y < c.h; y++) c.set(i, y, 0);   // a clear box behind it
  c.text(x, 0, text);
}
