// More animations (see effects.h): Fire, Plasma, Ripples, Fireworks, Life.
#include "effects.h"
#include "fx_util.h"
#include <string.h>

// A pulse from the sequencer's beat: true once on each new beat while it plays.
static bool newBeat(const VizData &d, float &lastBeat, float per = 1) {
  const bool hit = d.playing && lastBeat >= 0 && floorf(d.beat * per) != floorf(lastBeat * per);
  lastBeat = d.playing ? d.beat : -1;
  return hit;
}

// ---- Fire ----

void Fire::draw(Canvas &c, const VizData &d, float dt) {
  const int w = c.w, h = c.h;
  for (int i = 0; i < d.noteN; i++) {   // a hot spot at the key, three columns wide
    const int x = roundi(keyX(d.notes[i].key, w));
    for (int k = -1; k <= 1; k++) if (x + k >= 0 && x + k < w) spark[x + k] = 0.6f + d.notes[i].vel / 254.0f;
  }
  step += dt * 30;   // the flames move 30 times a second, whatever the frame rate
  while (step >= 1) {
    step -= 1;
    // The source: flickering heat under the bottom row, hotter with the level.
    for (int x = 0; x < w; x++) {
      float s = frand(0, 1) * (0.25f + 0.9f * d.level);
      if (spark[x] > s) s = spark[x];
      heat[h][x] = s;
      spark[x] *= 0.75f;
    }
    // Each cell takes the heat of one below it (drifting a column either way), cooled a little.
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        int from = x + (rand() % 3) - 1;
        from = from < 0 ? 0 : from >= w ? w - 1 : from;
        const float v = heat[y + 1][from] - frand(0.02f, 0.16f);
        heat[y][x] = v > 0 ? v : 0;
      }
  }
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const float v = heat[y][x];
      if (c.grey) c.set(x, y, shade(powf(clampf(v, 0, 1), 1.3f), true));
      else if (v > 0.38f) c.set(x, y);
    }
}

// ---- Plasma ----

void Plasma::draw(Canvas &c, const VizData &d, float dt) {
  // While the sequencer plays, time moves with the beat (a quarter turn a beat), so the waves keep
  // its tempo; otherwise with the level. Each beat gives a short push.
  const float was = lastBeat;
  if (newBeat(d, lastBeat)) kick = 1;
  kick = kick > dt * 3 ? kick - dt * 3 : 0;
  if (d.playing && was >= 0 && d.beat > was && d.beat - was < 1) t += (d.beat - was) * 1.5708f + dt * 1.2f * kick;
  else t += dt * (0.5f + 2.0f * d.level);
  const float cx = (c.w - 1) / 2.0f + 8 * sinf(t * 0.37f), cy = (c.h - 1) / 2.0f + 3 * cosf(t * 0.29f);
  for (int y = 0; y < c.h; y++)
    for (int x = 0; x < c.w; x++) {
      const float dx = x - cx, dy = (y - cy) * 2;
      float v = sinf(x * 0.28f + t) + sinf(y * 0.9f - t * 1.3f) + sinf((x + 2 * y) * 0.17f + t * 0.7f) +
                sinf(sqrtf(dx * dx + dy * dy) * 0.45f - t * 1.1f);
      v = (v + 4) / 8;   // 0..1
      if (c.grey) c.set(x, y, shade(v * v * (0.6f + 0.4f * d.level + 0.3f * kick), true));
      else {   // contour bands: the outlines of the waves
        const float f = v * 5 - floorf(v * 5);
        if (f < 0.18f) c.set(x, y);
      }
    }
}

// ---- Ripples ----

void Ripples::start(float x, float strength) {
  Ring &r = ring[next];
  next = (next + 1) % N;
  r = {x, 0, strength};
}

void Ripples::draw(Canvas &c, const VizData &d, float dt) {
  const float mid = (c.w - 1) / 2.0f, cy = (c.h - 1) / 2.0f;
  if (newBeat(d, lastBeat)) start(mid, 1);
  else if (d.level - slow > 0.15f) start(mid, 0.8f);
  slow += (d.level - slow) * (1 - expf(-dt / 0.3f));
  for (int i = 0; i < d.noteN; i++) start(keyX(d.notes[i].key, c.w), 0.4f + d.notes[i].vel / 212.0f);
  float glow[Canvas::BLOCKS] = {};
  for (Ring &r : ring) {
    if (r.life <= 0) continue;
    r.r += dt * 22;   // pixels a second
    r.life -= dt * 0.9f;
    for (int b = 0; b < Canvas::BLOCKS; b++) {   // the blocks the ring's edges are passing
      const float bx = b * 8 + 3.5f, e = fminf(fabsf(bx - (r.x - r.r)), fabsf(bx - (r.x + r.r)));
      const float g = r.life * expf(-e / 5);
      if (glow[b] < g) glow[b] = g;
    }
    for (int y = 0; y < c.h; y++)
      for (int x = 0; x < c.w; x++) {
        const float dx = x - r.x, dy = (y - cy) * 1.4f, e = fabsf(sqrtf(dx * dx + dy * dy) - r.r);
        if (e < 0.9f) c.add(x, y, shade(r.life * (1 - e / 0.9f), c.grey, 0.2f));
      }
  }
  for (int b = 0; b < Canvas::BLOCKS; b++) c.block[b] = (uint8_t)(110 + 145 * clampf(glow[b], 0, 1));
}

// ---- Fireworks ----

void Fireworks::burst(float x, float y) {
  const int n = 10 + rand() % 5;
  for (int i = 0; i < n; i++) {
    Spark &s = spark[nextSpark];
    nextSpark = (nextSpark + 1) % SPARKS;
    const float a = frand(0, 6.2832f), v = frand(5, 13);
    s = {x, y, cosf(a) * v * 1.6f, sinf(a) * v * 0.8f - 3, 0, frand(0.5f, 1.0f)};
    s.life = s.full;
  }
  const int b = (int)(x / 8);
  if (b >= 0 && b < Canvas::BLOCKS) flash[b] = 1;
}

void Fireworks::draw(Canvas &c, const VizData &d, float dt) {
  for (int i = 0; i < d.noteN; i++) {
    Rocket &r = rocket[nextRocket];
    nextRocket = (nextRocket + 1) % ROCKETS;
    r = {keyX(d.notes[i].key, c.w), (float)c.h, -frand(14, 20), frand(0.5f, 3.0f) - d.notes[i].vel / 127.0f, true};
  }
  for (Rocket &r : rocket) {
    if (!r.on) continue;
    r.y += r.vy * dt;
    if (r.y <= r.top) { r.on = false; burst(r.x, r.y); continue; }
    c.add(roundi(r.x), roundi(r.y), 255);
    c.add(roundi(r.x), roundi(r.y) + 1, c.grey ? 70 : 0);   // a short tail
  }
  for (Spark &s : spark) {
    if (s.life <= 0) continue;
    s.life -= dt;
    s.vy += 16 * dt;   // gravity
    s.vx -= s.vx * 1.5f * dt;   // air
    s.x += s.vx * dt;
    s.y += s.vy * dt;
    c.add(roundi(s.x), roundi(s.y), shade(s.life / s.full, c.grey, 0.35f));
  }
  for (int b = 0; b < Canvas::BLOCKS; b++) {
    c.block[b] = (uint8_t)(150 + 105 * flash[b]);
    flash[b] = flash[b] > dt * 4 ? flash[b] - dt * 4 : 0;
  }
}

// ---- Life ----

void Life::seed(int x, int y, int shape) {
  // A glider, an R-pentomino and a "lightweight spaceship" (each a list of cells, -1 ends it).
  static const int8_t SHAPES[3][20] = {
      {1, 0, 2, 1, 0, 2, 1, 2, 2, 2, -1},
      {1, 0, 2, 0, 0, 1, 1, 1, 1, 2, -1},
      {1, 0, 4, 0, 0, 1, 0, 2, 4, 2, 0, 3, 1, 3, 2, 3, 3, 3, -1},
  };
  const int8_t *s = SHAPES[shape % 3];
  for (int i = 0; s[i] >= 0; i += 2) cell[(y + s[i + 1]) & 7][(x + s[i]) & 31] = 1;
}

void Life::scatter(int w, int h) {
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) cell[y][x] = rand() % 100 < 30;
  gens = 0;
}

void Life::step(int w, int h) {
  uint8_t next[8][Canvas::MAX_W];
  uint32_t hash = 2166136261u;
  int alive = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int n = 0;
      for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++)
          if (i || j) n += cell[(y + j + h) % h][(x + i + w) % w];
      const uint8_t v = n == 3 || (n == 2 && cell[y][x]);
      if (cell[y][x] && !v) fade[y][x] = 1;   // just died: a glow that fades
      next[y][x] = v;
      alive += v;
      hash = (hash ^ (v + x * 7 + y * 131)) * 16777619u;
    }
  memcpy(cell, next, sizeof next);
  gens++;
  // Empty, or back to a board seen in the last four generations (still, or blinking): again.
  bool stuck = alive < 3;
  for (uint32_t s : seen) if (s == hash) stuck = true;
  memmove(seen + 1, seen, sizeof seen - sizeof seen[0]);
  seen[0] = hash;
  if (stuck && gens > 4) scatter(w, h);
}

void Life::draw(Canvas &c, const VizData &d, float dt) {
  const int w = c.w < 32 ? c.w : 32, h = c.h < 8 ? c.h : 8;
  if (gens < 0) scatter(w, h);
  for (int i = 0; i < d.noteN; i++) seed(roundi(keyX(d.notes[i].key, w)) - 1, rand() % h, d.notes[i].key % 3);
  // A generation every eighth note while playing, else 5 a second (faster with the level).
  bool go;
  if (d.playing) go = newBeat(d, lastBeat, 2);
  else { lastBeat = -1; wait -= dt * (1 + 2 * d.level); go = wait <= 0; if (go) wait = 0.2f; }
  if (go) step(w, h);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      fade[y][x] = fade[y][x] > dt * 2.5f ? fade[y][x] - dt * 2.5f : 0;
      if (cell[y][x]) c.set(x, y);
      else if (c.grey && fade[y][x] > 0) c.set(x, y, (uint8_t)(fade[y][x] * 90));
    }
}
