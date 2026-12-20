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
  float low = 0, high = 0;   // the loudest band in the bottom and top quarters
  for (int b = 0; b < VizData::BANDS / 4; b++) if (low < d.band[b]) low = d.band[b];
  for (int b = VizData::BANDS * 3 / 4; b < VizData::BANDS; b++) if (high < d.band[b]) high = d.band[b];

  // Pulses: the sequencer's beat, a note, or the level jumping above where it has been.
  if (d.playing && floorf(d.beat) != floorf(lastBeat)) kick = 1;
  lastBeat = d.playing ? d.beat : -1;
  if (d.level - slow > 0.15f) kick = 1;
  slow += (d.level - slow) * (1 - expf(-dt / 0.3f));
  if (d.noteN) { kick = kick > 0.7f ? kick : 0.7f; spin += 2.5f; }
  kick = kick > dt * 4 ? kick - dt * 4 : 0;
  spin -= spin * (1 - expf(-dt / 0.6f));
  if (spin > 8) spin = 8;

  // Zoom follows the level: in quickly, out over about a second.
  const float tau = d.level > zoom ? 0.12f : 1.0f;
  zoom += (d.level - zoom) * (1 - expf(-dt / tau));

  angle[0] += dt * (0.5f + 2.5f * low + spin);           // about the vertical axis
  angle[1] += dt * (0.35f + 2.0f * high + 0.5f * spin);  // about the horizontal one
  angle[2] += dt * (0.15f + 0.8f * d.level);             // a slow roll
  sway += dt * (0.25f + 0.6f * d.level);

  const float D = 3.5f;   // the eye's distance (cube half-edge 1): near enough for strong perspective
  // Half-edge in pixels at the cube's centre: 2.6 fits the height; zooming starts above -17 dB
  // (level 0.65 on its scale), so ordinary music is not always zoomed right in.
  const float in = zoom > 0.65f ? (zoom - 0.65f) / 0.35f : 0;
  const float R = 2.6f + 11 * in * in + 2.0f * kick;
  const float cx = (c.w - 1) / 2.0f + sinf(sway) * (c.w / 2.0f - 5) * (1 - 0.7f * in), cy = (c.h - 1) / 2.0f;
  float s[3], k[3];
  for (int a = 0; a < 3; a++) { s[a] = sinf(angle[a]); k[a] = cosf(angle[a]); }
  int px[8], py[8];
  float pz[8];
  for (int v = 0; v < 8; v++) {
    float x = v & 1 ? 1 : -1, y = v & 2 ? 1 : -1, z = v & 4 ? 1 : -1, t;
    t = x * k[0] + z * s[0]; z = -x * s[0] + z * k[0]; x = t;   // round the vertical axis
    t = y * k[1] - z * s[1]; z = y * s[1] + z * k[1]; y = t;    // round the horizontal one
    t = x * k[2] - y * s[2]; y = x * s[2] + y * k[2]; x = t;    // roll
    const float f = R * D / (z + D);
    px[v] = roundi(cx + x * f);
    py[v] = roundi(cy + y * f);
    pz[v] = z;
  }
  // With shades, the far edges are dimmer (z is the depth, about -1.7 near to 1.7 far).
  for (int v = 0; v < 8; v++)
    for (int bit = 1; bit < 8; bit <<= 1)
      if (!(v & bit)) {   // each edge once
        const float far = clampf((pz[v] + pz[v | bit] + 2.4f) / 4.8f, 0, 1);
        c.line(px[v], py[v], px[v | bit], py[v | bit], (uint8_t)(255 - 190 * far));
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
    else c.set(x1, y1, (uint8_t)(255 * clampf((1.15f - z[i]) / 0.9f, 0.3f, 1)));   // far ones dim
  }
}

// ---- Terrain ----

void Terrain::draw(Canvas &c, const VizData &d, float dt) {
  // The newest line: the spectrum (lows left) across the middle, under a bell so the line rises
  // out of flat ends. Quiet bands stay flat; a loud one stands up to 7 pixels.
  const int margin = c.w / 6, span = c.w - 2 * margin;
  float raw[COLS];
  for (int x = 0; x < c.w; x++) {
    float h = 0;
    if (x >= margin && x < margin + span) {
      const float u = (x - margin + 0.5f) / span;
      const int b0 = (int)(u * VizData::BANDS - 0.5f * VizData::BANDS / span), b1 = (int)(u * VizData::BANDS + 0.5f * VizData::BANDS / span);
      float v = 0;
      for (int b = b0 < 0 ? 0 : b0; b <= b1 && b < VizData::BANDS; b++) if (v < d.band[b]) v = d.band[b];
      const float bell = sqrtf(sinf(3.14159f * u));
      v = (v - 0.25f) / 0.75f;
      h = v > 0 ? v * bell * 7 : 0;
    }
    raw[x] = h;
  }
  // Smoothed across neighbouring columns, so a loud band is a round hill, not a one-pixel spike.
  static const float K[5] = {0.15f, 0.25f, 0.3f, 0.25f, 0.15f};   // sums to 1.1: a little taller
  for (int x = 0; x < c.w; x++) {
    float h = 0;
    for (int k = -2; k <= 2; k++) if (x + k >= 0 && x + k < c.w) h += raw[x + k] * K[k + 2];
    follow(now[x], h, 0.08f, dt);   // pixels fall back over about half a second (0.08 s a pixel)
  }
  move += dt * 4;   // lines a second
  while (move >= 1) {
    move -= 1;
    memmove(row[1], row[0], sizeof row - sizeof row[0]);
  }
  memcpy(row[0], now, sizeof now);

  // Front to back, each line drawn only above everything nearer (the "floating horizon").
  int top[Canvas::MAX_W];
  for (int x = 0; x < c.w; x++) top[x] = c.h;
  for (int r = 0; r < ROWS && r * GAP < c.h; r++) {
    const int base = c.h - 1 - r * GAP;
    static const uint8_t SHADE[] = {255, 140, 70, 35};   // older lines fade (with shades on)
    const uint8_t shade = SHADE[r < 4 ? r : 3];
    int y[Canvas::MAX_W];
    for (int x = 0; x < c.w; x++) y[x] = roundi(base - row[r][x]);
    for (int x = 0; x < c.w; x++) {
      // From this column's height to the next one's, so steep sides read as lines.
      const int to = x + 1 < c.w ? y[x + 1] : y[x];
      const int lo = y[x] < to ? y[x] : to, hi = y[x] > to ? y[x] : to;
      for (int k = lo; k <= hi; k++) {
        const int col = (k == y[x] || to >= y[x]) ? x : x + 1;   // the side the slope is on
        if (k < top[col]) c.set(col, k, shade);
      }
    }
    for (int x = 0; x < c.w; x++) if (y[x] < top[x]) top[x] = y[x];
  }
}

// ---- Sweep ----

void Sweep::draw(Canvas &c, const VizData &d, float dt) {
  if (d.noteN) boost = 1;
  if (d.playing && floorf(d.beat) != floorf(lastBeat)) boost = boost > 0.6f ? boost : 0.6f;
  lastBeat = d.playing ? d.beat : -1;
  boost = boost > dt * 1.5f ? boost - dt * 1.5f : 0;
  phase += dt * (0.3f + 1.2f * d.level + 2.0f * boost);   // bands a second
  phase -= floorf(phase);
  slant += dt * 0.15f;
  const float WAVE = 16, tilt = 0.6f * sinf(slant * 6.2832f);   // pixels a band; pixels across per row
  for (int y = 0; y < c.h; y++)
    for (int x = 0; x < c.w; x++) {
      const float s = 0.5f + 0.5f * sinf(6.2832f * ((x + tilt * (y - c.h / 2.0f)) / WAVE - phase));
      const float v = s * s;   // more of the band dark, so the bright crest reads as moving
      if (c.grey) c.set(x, y, (uint8_t)(v * 255));
      else if (v > 0.35f) c.set(x, y);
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
      static const uint8_t FADE[] = {255, 110, 45};   // the tail fades (with shades on)
      for (int t = 0; t <= tail; t++) c.set(x, (y < bottom ? y : bottom) - t, FADE[t]);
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
