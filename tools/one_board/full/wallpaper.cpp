#pragma GCC optimize("O3")   // its pictures are drawn pixel by pixel, on what the sound leaves of a core
#include "wallpaper.h"
#include <math.h>
#include <new>
#include <utility>
#include "src/engine/platform.h"
#include "wallpapers_gen.h"
#ifdef ESP_PLATFORM
#include <miniz.h>   // in the chip's ROM
#else
#include <zlib.h>
#endif

static bool unpack(const uint8_t *from, size_t len, uint8_t *to, size_t bytes) {
#ifdef ESP_PLATFORM
  auto *state = (tinfl_decompressor *)engineBigAlloc(sizeof(tinfl_decompressor));   // 11 KB: too much for a task's stack
  if (!state) return false;
  tinfl_init(state);
  size_t in = len, out = bytes;
  const bool ok = tinfl_decompress(state, from, &in, to, to, &out, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) == TINFL_STATUS_DONE && out == bytes;
  engineBigFree(state);
  return ok;
#else
  uLongf out = bytes;
  return uncompress(to, &out, from, len) == Z_OK && out == bytes;
#endif
}

// The pictures for the way the panel stands, unpacked when the first of them is drawn. Only work() uses them.
static uint8_t *pictures;
static bool picturesTall;
static bool unpacked(bool tall) {
  if (pictures && picturesTall == tall) return true;
  if (pictures) engineBigFree(pictures);
  picturesTall = tall;
  const size_t bytes = tall ? TALL_BYTES : WALL_BYTES;
  pictures = (uint8_t *)engineBigAlloc(bytes);
  if (pictures && !(tall ? unpack(TALL_PACKED, sizeof TALL_PACKED, pictures, bytes) : unpack(WALL_PACKED, sizeof WALL_PACKED, pictures, bytes))) { engineBigFree(pictures); pictures = nullptr; }
  return pictures;
}

// The upright panel's pictures: a 0 stands for as many as the next byte says.
struct Packed {
  const uint8_t *at;
  int left = 0;
  uint8_t next() { if (left) { left--; return 0; } const uint8_t b = *at++; if (!b) left = *at++ - 1; return b; }
};
static bool stands(GFXcanvas1 &c) { return c.width() < c.height(); }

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
  for (int i = 0; i < TALL_LINES; i++) hills(b->ridge[i], POINTS, 77 + 1000 * i);
  for (int i = 0; i < ROWS_DEEP; i++) hills(b->land[i], POINTS, 5 + 1000 * i);
  now_ = b->one;
  next_ = b->other;
  b_ = b;
  return true;
}

void Wallpaper::sound(const uint8_t *levels) {
  if (!b_) return;
  if (levels) for (int i = 0; i < POINTS; i++) if (levels[i]) { b_->heard[i] = max(b_->heard[i], levels[i]); any_ = true; }
}

uint32_t Wallpaper::stepMs() const {
  uint32_t ms = max((uint32_t)(hears() ? barMs_ / 2 : barMs_), (uint32_t)50);
  const uint32_t least = max((int)SHORTEST_MS, min((int)art_, 5000) + 100 - (EARLY_MS - LATE_MS));   // the next one is begun as this one is shown: every second bar rather than now and then
  while (ms < least) ms *= 2;
  return ms;
}

bool Wallpaper::due() {
  const uint32_t now = millis(), each = stepMs();
  beatAt_ = 0;
  if (bars_ < 0) return now - steppedAt_ >= each;   // no music: at its own pace
  const float steps = (bars_ * barMs_ + (now - barsAt_)) / each;
  const uint32_t left = (1 - (steps - floorf(steps))) * each, at = now + left;
  if (left > EARLY_MS || at - target_ < each / 2) return false;
  if (left < LATE_MS) { target_ = at; return false; }   // the picture or the panel was not ready: none is better than one off the beat
  beatAt_ = at;
  return true;
}

void Wallpaper::ask(int frame) {
  job_ = {scene_, frame, y_, h_, tall_};
  asked_ = true;
  if (!threaded_) work();
}

void Wallpaper::work() {
  if (!asked_) return;
  const Job j = job_;
  struct Sheet : GFXcanvas1 { Sheet(uint8_t *to, bool tall) : GFXcanvas1(tall ? eink::H : eink::W, tall ? eink::W : eink::H, false) { buffer = to; } } c(next_, j.tall);
  const uint32_t from = millis();
  c.fillRect(0, j.y, c.width(), j.h, DARK);
  const bool drawn = j.scene == FLIGHT || j.scene == RIDGES;   // from nothing but sums
  if (drawn || unpacked(j.tall)) switch (j.scene) {   // else no memory for them: dark
    case MOON: picture(c, j.y, j.h, 0, j.frame); break;
    case BEACH: beach(c, j.y, j.h, j.frame); break;
    case FLIGHT: flight(c, j.y, j.h, j.frame); break;
    case PLANETS: picture(c, j.y, j.h, 2, j.frame); break;
    case SUNSET: picture(c, j.y, j.h, 1, 0); land(c, j.y); break;
    case RIDGES: ridges(c, j.y, j.h); break;
  }
  const uint32_t took = millis() - from;
  art_ = max(took, (art_ * 7 + took) / 8);
  asked_ = false;
}

void Wallpaper::take() {
  std::swap(now_, next_);
  shown_ = job_;
  ready_ = false;
  fresh_ = true;
}

// Called again and again while the wallpaper is on the screen: asks for the next picture early, and shows it when its time
// has come. One that is not ready by then waits for the next beat.
bool Wallpaper::fresh() {
  if (!b_ || h_ <= 0) return true;                // it does not know its place yet: draw() tells it
  const uint32_t now = millis();
  auto fits = [&](const Job &j) { return j.scene == scene_ && j.y == y_ && j.h == h_ && j.tall == tall_; };
  const bool step = due();
  if (asked_ || fresh_) return fresh_;
  if (!ready_) {
    if (!fits(shown_)) ask(shown_.scene == scene_ ? shown_.frame : 0);
    else if (!hears()) ask(shown_.frame + 1);
    else if (any_ && now - steppedAt_ + AHEAD_MS > stepMs()) {
      if (scene_ == RIDGES) {                     // one line after another, from the top down: only that one changes
        memcpy(b_->ridge[line_], b_->heard, POINTS);
        line_ = (line_ + 1) % (tall_ ? +TALL_LINES : +LINES);
      } else {                                    // born at the horizon, and all of it comes a row nearer
        newest_ = (newest_ + ROWS_DEEP - 1) % ROWS_DEEP;
        memcpy(b_->land[newest_], b_->heard, POINTS);
      }
      memset(b_->heard, 0, POINTS);
      any_ = false;
      ask(0);
    } else return false;
    ready_ = true;                                // once asked_ is false again
    if (asked_) return false;
  }
  if (!fits(job_)) ready_ = false;                // the scene was changed meanwhile
  else if (!fits(shown_)) take();   // a new scene: at once
  else if (step) {
    const uint32_t still = now - touched_, awake = scene_ == BEACH ? DAY * stepMs() : scene_ == FLIGHT ? TRIP * stepMs() : (uint32_t)AWAKE_MS;
    if (hears() || (still > AFTER_KEY_MS && still < awake)) { take(); steps_++; steppedAt_ = now; seenAt_ = target_ = beatAt_; }   // not while keys are played: they come first
  }
  return fresh_;
}

void Wallpaper::draw(GFXcanvas1 &c, int y, int h) {
  y_ = y;
  h_ = min(h, c.height() - y);
  tall_ = stands(c);
  if (!threaded_) fresh();
  fresh_ = false;
  if (!b_ || shown_.y != y || shown_.h != h_ || shown_.tall != tall_) { c.fillRect(0, y, c.width(), h, DARK); return; }   // it comes in a moment
  const int from = y * (c.width() / 8);
  memcpy(c.getBuffer() + from, now_ + from, h_ * (c.width() / 8));
}

void Wallpaper::picture(GFXcanvas1 &c, int y0, int h, int scene, int frame) {
  if (stands(c)) {
    const WallScene &s = TALL_SCENES[scene];
    auto put = [&](uint32_t at, int x, int y, int w, int rows) {
      Packed p{pictures + at};
      for (int r = 0; r < rows; r++) for (int i = 0; i < w; i++) { const uint8_t b = p.next(); if (y + r < h) c.getBuffer()[(y0 + y + r) * (eink::H / 8) + x + i] = ~b; }
    };
    put(s.at, 0, 0, eink::H / 8, eink::W);
    const int f = s.start + frame % s.frames;
    for (int p = TALL_STARTS[f]; p < TALL_STARTS[f + 1]; p++) { const WallPatch &b = TALL_PATCHES[p]; put(b.at, b.x, b.y, b.w, b.h); }
    return;
  }
  const WallScene &s = WALL_SCENES[scene];
  auto put = [&](const uint8_t *from, int x, int y, int w, int rows) {
    for (int r = 0; r < rows && y + r < h; r++, from += w)
      for (int i = 0; i < w; i++) c.getBuffer()[(y0 + y + r) * (eink::W / 8) + x + i] = ~from[i];
  };
  put(pictures + s.at, 0, 0, WALL_W / 8, WALL_H);
  const int f = s.start + frame % s.frames;
  for (int p = WALL_STARTS[f]; p < WALL_STARTS[f + 1]; p++) { const WallPatch &b = WALL_PATCHES[p]; put(pictures + b.at, b.x, b.y, b.w, b.h); }
}

// The light of the beach through its day, 0-1: these keys, and what lies between them.
struct Light { float at, top, low, sea, sand, night; };         // the sky above and at the horizon; night: stars, lit edges
static const Light LIGHTS[] = {
    {0.00f, 0.42f, 0.86f, 0.52f, 0.90f, 0}, {0.30f, 0.40f, 0.84f, 0.50f, 0.88f, 0}, {0.44f, 0.20f, 0.72f, 0.34f, 0.62f, 0},
    {0.52f, 0.07f, 0.48f, 0.18f, 0.36f, 0.25f}, {0.60f, 0.01f, 0.20f, 0.06f, 0.18f, 0.8f}, {0.66f, 0, 0.09f, 0.02f, 0.13f, 1},
    {0.84f, 0, 0.09f, 0.02f, 0.13f, 1}, {0.91f, 0.05f, 0.40f, 0.14f, 0.30f, 0.4f}, {0.96f, 0.24f, 0.72f, 0.34f, 0.62f, 0}, {1.00f, 0.42f, 0.86f, 0.52f, 0.90f, 0}};
static uint32_t scramble(uint32_t v) { v = (v ^ v >> 15) * 2246822519u; v = (v ^ v >> 13) * 3266489917u; return v ^ v >> 16; }

void Wallpaper::beach(GFXcanvas1 &c, int y0, int h, int step) {
  const bool up = stands(c);
  const int SEA = up ? TALL_HORIZON : WALL_HORIZON, W = c.width();
  const float big = up ? 2.2f : 1;                // the waves, nearer to us
  const int frame = step % DAY;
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
  const bool shines = way > 0 && way < 1;
  const float R = (sunny ? 19 + 11 * powf(fabsf(2 * way - 1), 3) : 16) * (up ? 1.4f : 1);   // the sun is larger when it is low
  const float cx = up ? 40 + 200 * way : 345 + 210 * way, cy = SEA + R - (SEA + R - (up ? 165 : 52)) * sinf((float)M_PI * way), haze = sunny ? 0.55f : 0.22f;
  const uint8_t *clouds = up ? b_->clouds : pictures + WALL_BEACH[2];
  // The palms sway in the breeze, now more, now less.
  uint8_t *things = b_->things, *edges = b_->edges;
  if (up) {
    uint8_t *const to[] = {things, edges, b_->clouds};
    for (int k = 0; k < 3; k++) { Packed p{pictures + TALL_BEACH[k]}; for (int i = 0; i < WALL_W / 8 * WALL_H; i++) to[k][i] = p.next(); }
  } else {
    memcpy(things, pictures + WALL_BEACH[0], WALL_W / 8 * WALL_H);
    memcpy(edges, pictures + WALL_BEACH[1], WALL_W / 8 * WALL_H);
  }
  const float turn = 2 * (float)M_PI * frame / DAY, breeze = 0.35f + (0.35f + 0.3f * sinf(3 * turn)) * sinf(17 * turn);
  const int box = WALL_PALM_W * WALL_PALM_H, sway = constrain((int)lroundf((breeze + 1) / 2 * (WALL_SWAYS - 1)), 0, WALL_SWAYS - 1);
  const uint8_t *palm = pictures + WALL_PALMS + 2 * box * sway;
  if (up) for (int k = 0; k < 2; k++) {
    Packed p{pictures + TALL_PALMS[2 * sway + k]};
    for (int r = 0; r < TALL_PALM_H; r++) for (int i = 0; i < TALL_PALM_W; i++) (k ? edges : things)[(TALL_PALM_Y + r) * (W / 8) + TALL_PALM_X + i] |= p.next();
  } else for (int r = 0; r < WALL_PALM_H; r++)
    for (int i = 0; i < WALL_PALM_W; i++) {
      const int to = (WALL_PALM_Y + r) * (WALL_W / 8) + WALL_PALM_X + i;
      things[to] |= palm[r * WALL_PALM_W + i];
      edges[to] |= palm[box + r * WALL_PALM_W + i];
    }
  // Waves: every WAVE frames one breaks on the shore, runs up the sand and drains back; the next two are on their way, each
  // crest wider and whiter the nearer it is. No two are alike along the shore.
  static const int WAVE = 6;
  const int wave = frame / WAVE;
  const float run = (float)(frame % WAVE) / WAVE;
  auto uneven = [](float x, int id) { const int k = (id + DAY / WAVE) % (DAY / WAVE); return (sinf(x * 0.012f + k * 1.7f) + 0.7f * sinf(x * 0.027f + k * 4.1f) + 0.4f * sinf(x * 0.061f + k * 2.3f)) / 2.1f; };
  auto reach = [&](float x, int id) { return (11 + 7 * uneven(x, id)) * big; };                    // how far up it runs, at most
  const float runs = run < 0.34f ? sinf(run / 0.34f * (float)M_PI / 2) : 1 - 0.95f * (run - 0.34f) / 0.66f;   // up fast, back slowly
  const bool rising = run < 0.3f;
  for (int x = 0; x < W; x++) {
    const float base = up ? SEA + 170 - 24 * sinf(x * 0.011f + 0.3f) : SEA + 41 - 13 * sinf(x * 0.0061f + 0.5f), most = reach(x, wave);
    b_->shore[x] = base + most * runs;
    b_->wet[x] = base + (rising ? max(most * runs, reach(x, wave - 1) * (1 - run)) : most);   // the sand it has left is dark
    for (int k = 0; k < 3; k++) {
      const float q = (k + run) / 3;                                                       // 0 far out, 1 on the shore
      b_->crest[k][x] = SEA + 3 + (base - SEA - 3) * powf(q, 1.35f) + (1 + 3 * q) * big * uneven(x * 1.6f, wave + 5 - k);
      b_->force[k][x] = constrain(q * 1.15f + 1.1f * uneven(x * 2.6f, wave + 3 - k) - 0.2f, 0.0f, 1.0f);   // 0: not breaking here
    }
    const int away = up ? x + 500 : x;
    b_->hill[x] = away <= 560 ? SEA : SEA - 25 * (up ? 1.5f : 1) * expf(-(away - 716) * (away - 716) / 2600.0f) - 13 * (up ? 1.5f : 1) * expf(-(away - 640) * (away - 640) / 1500.0f);
  }
  const float *hills = b_->hill;
  for (int y = 0; y < h; y++) {
    uint8_t *line = c.getBuffer() + (y0 + y) * (W / 8);
    const uint8_t *noise = WALL_NOISE + (y & 63) * 64;
    const int at = y * (W / 8);
    const float down = min((float)y / SEA, 1.0f), sky = top + (low - top) * down * down;
    // The arrays are in PSRAM: a byte's worth of each is read once, and the line written a byte at a time.
    const float deep = (float)(y - SEA) / (h - SEA), wide = R * 0.8f + (y - SEA) * (up ? 0.22f : 0.55f), dy2 = (y - cy) * (y - cy);
    const int rippled = 6 + (int)(20 * deep), glitter = 5 + (int)(16 * deep);
    const uint32_t skyOver = max(0, (int)ceilf(sky * 256));     // lit where the noise is less
    uint8_t out = 0xFF, thing = 0, cloudy = 0, edged = 0;
    for (int x = 0; x < W; x++) {
      const int i = at + x / 8, bit = 0x80 >> (x & 7);
      if (bit == 0x80) {
        if (x) { line[x / 8 - 1] &= out; out = 0xFF; }
        thing = things[i]; edged = thing ? edges[i] : 0; cloudy = y < SEA ? clouds[i] : 0;
        const float near = max(cx - (x + 7), x - cx);           // how far the sun is from these eight
        if (y < SEA && !thing && !cloudy && (!shines || near * max(near, 0.0f) + dy2 >= 140 * 140) && ((x + 7 <= 560 && !up) || y < SEA - (up ? 60 : 39))) {
          for (int k = 0; k < 8; k++) if (noise[(x + k) & 63] < skyOver) out &= ~(0x80 >> k);
          x += 7;
          continue;
        }
      }
      float g;
      if (y < SEA) {
        g = sky;
        const float d2 = (x - cx) * (x - cx) + dy2;
        if (shines && d2 < 140 * 140) {
          const float d = sqrtf(d2);
          if (d < R) g = 1.2f;
          else { const float n = 1 - (d - R) / (140 - R); g += haze * n * n * n * (1 - g); }
        }
        if (cloudy & bit) g += (0.12f + 0.88f * (1 - night) * low - g * 0.75f) * (1 - 0.75f * night);
        if (cloudy & bit && shines && d2 < R * R) g = 0.7f;            // in front of the sun or the moon
        if (y > hills[x] && SEA - hills[x] > 1) g = low * 0.42f;
      } else {
        const float edge = b_->shore[x], wet = b_->wet[x];
        auto speckle = [&] { return scramble(y * 9176u + x) % 100; };
        if (y < edge) {
          g = sea * (1 - 0.3f * deep);
          const uint32_t ripple = scramble(y * 131071u + (x + 5 * y) / rippled) % 100;
          if (ripple < 7) g += 0.25f + 0.25f * sea;                  // glints, that stay
          else if (ripple > 86) g *= 0.5f;
          const float off = fabsf(x - cx) / wide;
          if (shines && off < 1.4f && scramble((y >> 1) * 7919u + (x + 3 * y) / glitter + frame * 104729u) % 100 < 85 * (1 - off * 0.7f)) g = 1;
          if (y == SEA) g = max(g, low);
          const float white = 0.45f + 0.55f * (1 - night);           // foam: dimmer by moonlight
          for (int k = 0; k < 3; k++) {
            const float force = b_->force[k][x], thick = (1 + 4 * force * (k + run) / 3) * big, d = y - b_->crest[k][x];
            if (force < 0.05f || d < -thick - 4 || d > 0.8f * thick) continue;
            if (d > 0) g *= 0.55f;                                    // the steep front, in its own shade
            else if (d > -thick) g = white;
            else if (speckle() < 30 * force) g = white;                   // spray and foam that it leaves behind
          }
          const float in = edge - y;                                  // the thin water on the sand
          if (in < (rising ? 5.5f : 2) * big) g = white;
          else if (in < 16 * big && scramble(((y + frame) >> 1) * 5171u + (x + 2 * y) / 7) % 100 < (rising ? 50 : 26) * (1 - in / 16 / big)) g = white;
        } else if (y < wet) {
          g = sand * (0.4f + 0.12f * (y - edge) / max(wet - edge, 1.0f));     // wet, a little lighter where it dries
          if (wet - y < 1.6f && speckle() < 55) g = 0.45f + 0.5f * (1 - night);   // the line of foam where it turned
        } else {
          g = sand * 0.86f;
          if (speckle() < 2) g *= 0.3f;
        }
      }
      if (thing & bit) g = (edged & bit) ? night * 0.75f : 0;
      if (g * 256 > noise[x & 63]) out &= ~bit;
    }
    line[W / 8 - 1] &= out;
  }
  for (int i = 0; i < 170; i++) {                 // stars, one after another
    const uint32_t s = scramble(i + 77);
    const int x = s % W, y = (s >> 12) % 132 * ((s >> 20) % 64 + 20) / 84 * (up ? 3 : 1) + (up ? s >> 5 & 3 : 0);
    if (night * 170 <= i + 12 || (shines && hypotf(x - cx, y - cy) < R + 8) || things[y * (W / 8) + x / 8] & 0x80 >> (x & 7) || (!up && x > 580 && y > SEA - 32) || (up && y > b_->hill[x] - 4)) continue;
    c.drawPixel(x, y0 + y, LIT);
    if (s % 5 == 0) c.drawFastHLine(x, y0 + y, 2, LIT), c.drawFastHLine(x, y0 + y + 1, 2, LIT);
  }
}

// Through the solar system: the Sun, then Mercury to Neptune, each for SLOT bars. A body comes up from far ahead, passes
// on one side, the next on the other. Drawn by its surface at each point of the ball, turned a little, lit from one side.
static float cell(int x, int y, uint32_t seed) { return (scramble(x * 7349u + y * 91193u + seed * 5039u) & 1023) / 1023.0f; }
static float cloud(float x, float y, uint32_t seed) {   // smooth noise, 0..1
  const int i = (int)floorf(x), j = (int)floorf(y);
  float u = x - i, v = y - j;
  u *= u * (3 - 2 * u); v *= v * (3 - 2 * v);
  const float a = cell(i, j, seed), b = cell(i + 1, j, seed), d = cell(i, j + 1, seed), e = cell(i + 1, j + 1, seed);
  return a + (b - a) * u + (d - a) * v + (a - b - d + e) * u * v;
}
static float rough(float x, float y, uint32_t seed) { return 0.55f * cloud(x, y, seed) + 0.3f * cloud(2.1f * x, 2.1f * y, seed + 1) + 0.15f * cloud(4.3f * x, 4.3f * y, seed + 2); }
enum { SUN, MERCURY, VENUS, EARTH, MARS, JUPITER, SATURN, URANUS, NEPTUNE, BODIES };
static float surface(int body, float lon, float lat) {   // how bright, 0..1; lat -1 (north) to 1
  switch (body) {
    case SUN: return 0.86f + 0.4f * (rough(5 * lon, 5 * lat, 3) - 0.35f);
    case MERCURY: {                    // craters: a dark floor, a bright rim
      float g = 0.42f + 0.35f * rough(4 * lon, 4 * lat, 11);
      const float x = lon * 3.2f, y = lat * 3.2f;
      for (int j = (int)floorf(y) - 1; j <= (int)floorf(y) + 1; j++) for (int i = (int)floorf(x) - 1; i <= (int)floorf(x) + 1; i++) {
        const float d = hypotf(x - i - cell(i, j, 21), y - j - cell(i, j, 22)), r = 0.16f + 0.3f * cell(i, j, 23);
        if (d < r) g += d > 0.78f * r ? 0.3f : -0.2f;
      }
      return g;
    }
    case VENUS: return 0.66f + 0.5f * (rough(1.4f * lon + 1.5f * fabsf(lat), 5 * lat + 1.2f * cloud(2 * lon, 2 * lat, 31), 32) - 0.45f);
    case EARTH: {
      if (fabsf(lat) > 0.86f) return 0.95f;
      const float land = rough(2.1f * lon + 9, 2.4f * lat, 47), clouds = rough(2.6f * lon + 0.8f * lat, 5 * lat, 53);
      return clouds > 0.62f ? 0.98f : land > 0.52f ? 0.6f + 0.5f * (land - 0.52f) : 0.2f;
    }
    case MARS: return lat < -0.86f || lat > 0.93f ? 1 : 0.58f - (rough(2 * lon, 2.6f * lat, 61) > 0.55f ? 0.28f : 0) + 0.2f * (rough(6 * lon, 6 * lat, 62) - 0.5f);
    case JUPITER: {
      const float x = (lon - 0.35f) / 0.34f, y = (lat - 0.36f) / 0.13f, spot = x * x + y * y;
      if (spot < 1) return spot > 0.7f ? 0.9f : 0.34f;
      return 0.62f + 0.3f * sinf(lat * 17 + 0.9f * (cloud(4 * lon, 9 * lat, 71) - 0.5f)) + 0.25f * (rough(3 * lon, 14 * lat, 72) - 0.5f);
    }
    case SATURN: return 0.66f + 0.13f * sinf(lat * 15) + 0.08f * sinf(lat * 31);
    case URANUS: return 0.7f + 0.06f * sinf(lat * 6);
    default: {
      const float x = (lon + 0.2f) / 0.3f, y = (lat - 0.25f) / 0.13f;
      if (x * x + y * y < 1) return 0.2f;
      return (rough(1.6f * lon, 13 * lat, 91) > 0.66f ? 0.9f : 0.48f) + 0.1f * sinf(lat * 9);
    }
  }
}

void Wallpaper::flight(GFXcanvas1 &c, int y0, int h, int step) {
  const bool up = stands(c);
  const int W = c.width(), CX = up ? W / 2 : W / 2 - 10, CY = up ? 390 : 134;
  static const float SIZE[BODIES] = {1.5f, 0.55f, 0.85f, 0.9f, 0.65f, 1.45f, 1.15f, 0.95f, 0.95f}, TILT[BODIES] = {0, 0, 0.1f, 0.4f, 0.42f, 0.05f, 0.42f, 1.35f, 0.45f};
  const int frame = (step + 16) % TRIP;           // it starts with the Sun ahead
  auto put = [&](int x, int y, bool on) { if (x >= 0 && x < W && y >= 0 && y < h) c.drawPixel(x, y0 + y, on ? LIT : DARK); };
  // Stars: each comes nearer three times on the way, from its own distance.
  for (int i = 0; i < 520; i++) {
    const uint32_t s = scramble(i + 501);
    float z = (float)(s & 1023) / 1024 + 3.0f * frame / TRIP;
    const int turn = (int)z;
    z = 1.02f - (z - turn);
    const uint32_t to = scramble(s + turn % 3 * 77 + 5);
    const float dx = ((to & 2047) - 1023.5f) / 1023.5f * (up ? 160 : 420), dy = ((to >> 11 & 2047) - 1023.5f) / 1023.5f * (up ? 500 : 175);
    const int x = CX + (int)(dx / z), y = CY + (int)(dy / z);
    put(x, y, true);
    if (z < 0.6f) put(x + 1, y, true);
    if (z < 0.35f) { put(x, y + 1, true); put(x + 1, y + 1, true); }
  }
  // Bodies, the farther one first. From one bar to the next a body is a third nearer, in 14 bars from a dot to gone.
  static const int PASS = 14;
  for (int back = 0; back < 2; back++) {
    const int slot = frame / SLOT + 1 - back, body = slot % BODIES, age = frame - (slot - 1) * SLOT + PASS - SLOT - 5;
    if (age < 0 || age >= PASS) continue;
    const float z = 7 * powf(0.755f, age), R = 40 * SIZE[body] / z, side = body % 2 ? 1 : -1;
    const float bx = CX + side * ((up ? 26 : 66) + 40 * SIZE[body]) / z, by = CY + (body % 3 - 1) * (up ? 40 : 9) / z;
    const float ct = cosf(TILT[body]), st = sinf(TILT[body]);
    const bool ringed = body == SATURN || body == URANUS;
    const float reach = body == SUN ? 1.9f : ringed ? 2.35f : 1.06f, flat = body == SATURN ? 0.3f : 0.22f, spin = 0.16f * age;
    const int x0 = max((int)(bx - R * reach) - 1, 0), x1 = min((int)(bx + R * reach) + 2, W), ya = max((int)(by - R * reach) - 1, 0), yb = min((int)(by + R * reach) + 2, h);
    // The light: from the Sun behind us, off to the other side.
    const float lx = -0.55f * side, ly = -0.35f, lz = 0.76f;
    for (int y = ya; y < yb; y++) for (int x = x0; x < x1; x++) {
      const float u = (x - bx) / R, v = (y - by) / R, d2 = u * u + v * v;
      const uint8_t noise = WALL_NOISE[(y & 63) * 64 + (x & 63)];
      const float a = u * ct + v * st, b = v * ct - u * st;         // along its equator, and down its axis
      float g = -1;
      if (d2 < 1) {
        const float n = sqrtf(1 - d2);
        g = surface(body, atan2f(a, n) + spin + body, b);
        if (body == SUN) g *= 0.75f + 0.35f * n;
        else g *= constrain(1.25f * (u * lx + v * ly + n * lz) + 0.12f, 0.03f, 1.15f);
        if (g < 0.02f) g = 0.02f;
      } else if (body == SUN) {
        const float f = 1 - (sqrtf(d2) - 1) / 0.9f;
        if (f > 0) { g = 0.75f * f * f * f; if (g * 256 <= noise) continue; }
      }
      if (ringed) {
        const float r = sqrtf(a * a + b * b / (flat * flat));
        const bool front = b > 0;
        const float ring = body == SATURN ? (r > 1.25f && r < 1.72f ? 0.8f - 0.25f * sinf(r * 40) * (r < 1.5f) : r > 1.8f && r < 2.2f ? 0.6f : -1) : (r > 1.72f && r < 1.8f ? 0.75f : -1);
        if (ring >= 0 && (front || d2 >= 1)) g = !front && a * side > 0 && fabsf(b) < 0.5f && a * side < 1.35f && d2 < 1.9f && body == SATURN ? ring * 0.25f : ring;   // behind it, partly in its shade
      }
      if (g >= 0) put(x, y, g * 256 > noise);
    }
  }
}

// Each line hides what is behind it.
void Wallpaper::ridges(GFXcanvas1 &c, int y0, int h) {
  const bool up = stands(c);                      // under the texts, which the first ones reach
  const int HIGH_ = up ? 96 : 66, W = c.width(), lines = up ? +TALL_LINES : +LINES;
  for (int l = 0; l < lines; l++) {
    const int base = y0 + h - 5 - (lines - 1 - l) * (h - 5 - HIGH_ - (up ? 110 : 0)) / (lines - 1);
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
  static const int SIDE = 34, FLAT = 1;
  const bool up = stands(c);
  const int HIGH_ = up ? 210 : 92, WIDE = up ? 70 : 90, W = c.width();
  static const float NEAR = 1, DEEP = 0.62f;
  struct Point { int16_t x, y; } far[2 * SIDE + 1], near[2 * SIDE + 1];
  const int horizon = y0 + (up ? TALL_HORIZON : WALL_HORIZON), ground = up ? eink::W - TALL_HORIZON : WALL_H - WALL_HORIZON;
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
      near[k + SIDE] = {(int16_t)lroundf(W / 2 + k * WIDE * s), (int16_t)lroundf(horizon + ground * s - level * tall)};
    }
    if (r) for (int i = 0; i < 2 * SIDE; i++) {
      const Point a = far[i], b = far[i + 1], d = near[i], e = near[i + 1];
      if (max(b.x, e.x) < 0 || min(a.x, d.x) >= W) continue;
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
