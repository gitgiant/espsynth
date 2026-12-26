// Part of wallpaper.cpp: the scenes of the upright panel that are drawn as they go. The others are pictures (tools/wallpapers_tall.py).

// The beach seen from above, through the same day. The waves come in from the left; the sun draws the shadows.
void Wallpaper::shore(GFXcanvas1 &c, int y0, int h, int step) {
  const int W = c.width(), frame = step % DAY, wave = frame / WAVE;
  const float t = (float)frame / DAY, run = (float)(frame % WAVE) / WAVE, runs = runAt(run);
  const bool rising = run < 0.3f;
  const Light l = lightAt(t);
  uint8_t *things = b_->things, *lit = b_->edges;
  memcpy(things, pictures, LAYER);
  memcpy(lit, pictures + LAYER, LAYER);
  const uint8_t *palm = pictures + 2 * LAYER + TALL_PALM_W * TALL_PALM_H * swayAt(frame, TALL_SWAYS);
  for (int r = 0; r < TALL_PALM_H; r++) for (int i = 0; i < TALL_PALM_W; i++) {
    const int to = (TALL_PALM_Y + r) * (W / 8) + TALL_PALM_X + i;
    things[to] |= palm[r * TALL_PALM_W + i];
    lit[to] &= ~palm[r * TALL_PALM_W + i];
  }
  auto thing = [&](int x, int y) { return x >= 0 && x < W && y >= 0 && y < h && things[y * (W / 8) + x / 8] & 0x80 >> (x & 7); };
  // Shadows: long and to the left in the morning, short at noon, long and to the right in the evening, none by night.
  const float day = (t > 0.8f ? t - 0.93f : t + 0.07f) / 0.58f;
  const int across = lroundf((day - 0.5f) * 52), down = 12;
  const float shade = 0.66f + 0.34f * l.night;
  auto reach = [&](int y, int id) { return 15 + 11 * uneven(y, id); };
  for (int y = 0; y < h; y++) {
    uint8_t *line = c.getBuffer() + (y0 + y) * (W / 8);
    const uint8_t *noise = WALL_NOISE + (y & 63) * 64;
    const float base = 138 + 30 * sinf(y / 118.0f + 0.4f) + 13 * sinf(y / 47.0f + 2), most = reach(y, wave);
    const float edge = base + most * runs, wet = base + (rising ? max(most * runs, reach(y, wave - 1) * (1 - run)) : most) + 9;
    const float white = 0.45f + 0.55f * (1 - l.night);
    float crest[3], force[3];
    for (int k = 0; k < 3; k++) {                 // the next waves: 0 far out, 1 on the shore
      const float q = (k + run) / 3;
      crest[k] = -14 + (base + 14) * powf(q, 0.8f) + (3 + 6 * q) * uneven(y * 1.6f, wave + 5 - k);
      force[k] = constrain(0.25f + q + 0.7f * uneven(y * 2.6f, wave + 3 - k), 0.0f, 1.0f);
    }
    uint8_t out = 0xFF;
    for (int x = 0; x < W; x++) {
      const int bit = 0x80 >> (x & 7), i = y * (W / 8) + x / 8;
      float g;
      if (things[i] & bit) {
        if (lit[i] & bit) g = 0.35f + 0.65f * (1 - l.night);
        else if (l.night > 0 && !(thing(x - 1, y) && thing(x + 1, y) && thing(x, y - 1) && thing(x, y + 1))) g = l.night * 0.6f;   // moonlit edges
        else g = 0;
      } else if (x < edge) {
        const float in = edge - x;
        g = l.sea * constrain(1.05f - 0.0072f * in, 0.12f, 1.0f) * (0.75f + 0.5f * cloud(x / 21.0f, y / 8.0f, 5));   // deeper, darker
        const float glint = cloud(x / 8.0f, y / 2.6f, 40 + (y / 40 * 7 + x / 40 + frame) % 3);
        if (glint > 0.86f) g = white * (0.55f + 0.45f * (1 - l.night));
        for (int k = 0; k < 3; k++) {
          const float d = crest[k] - x, thick = 1.5f + 6 * force[k] * (k + run) / 3;
          if (d < -7 || d > 3.5f * thick || force[k] < 0.05f) continue;
          if (d < 0) g *= 0.3f - 0.1f * d;        // the steep front, in its own shade
          else if (d < 2) g = white;
          else if (cloud(x / 4.5f, y / 4.5f, 65 + wave - k) > 0.30f + 0.62f * d / (3.5f * thick)) g = white;   // the foam it leaves, like lace
        }
        const float lace = rising ? 26 : 17;
        if (in < 2.2f || (in < lace && cloud(x / 5.0f, y / 5.0f, 80 + wave) > 0.38f + 0.5f * in / lace)) g = white;
      } else {
        g = l.sand * (x < wet ? 0.62f : 0.95f) + 0.06f * (cloud(x / 30.0f, y / 30.0f, 7) - 0.5f);
        if (x >= wet && scramble(y * 9176u + x) % 100 < 1) g *= 0.4f;
        if (day > 0 && day < 1 && thing(x - across, y - down)) g *= shade;
      }
      if (g * 256 > noise[x & 63]) out &= ~bit;
      if (bit == 1) { line[x / 8] = out; out = 0xFF; }
    }
  }
}

// The northern lights: one curtain that winds from the horizon up over us, made of rays side by side; each is a height in
// the sound, low notes at the far end. It is summed up at half the height; the lake mirrors that.
void Wallpaper::aurora(GFXcanvas1 &c, int y0, int h) {
  static const int STEPS = 2600, W = 272, ROWS = TALL_LAKE / 2 - 3;
  static const float FULL = 80;                   // so much in the sum is a brightness of 1
  uint8_t *sum = b_->rays;
  static_assert(W * ROWS <= sizeof b_->rays, "it is summed up in there");
  memset(sum, 0, W * ROWS);
  const float move = 0.06f * drift_;
  for (int k = 0; k < STEPS; k++) {
    const float t = (float)k / STEPS, turn = 2.5f + t * 8.2f + 0.35f * sinf(move), wide = (30 + 175 * t) * 0.72f;
    const int x = lroundf(150 + wide * sinf(turn));
    if (x < 0 || x >= W) continue;
    const float speed = fabsf(wide * cosf(turn) * 8.2f + 126 * sinf(turn)) / STEPS + 0.02f;   // where it turns, more rays stand on a spot
    const float level = b_->glow[(int)(t * 0.62f * (POINTS - 1))] / 255.0f, own = cell(k / 14, 0, 3);
    const float tall = (45 + 250 * t) * (0.45f + 0.35f * own + 0.7f * level) / 3, fade = expf(-1 / tall);
    const float foot = (560 - 215 * powf(t, 0.9f) + 14 * sinf(t * 23 + move)) / 2;
    float g = (0.22f + 0.95f * level) * (0.4f + 1.1f * own) * speed * FULL;
    for (int y = min((int)foot, ROWS - 1); y >= 40 && g > 0.4f; y--, g *= fade) {
      uint8_t &to = sum[y * W + x];
      to = min(to + (int)(g * min(1.0f, 0.45f + (foot - y) / 5) + 0.5f), 255);
    }
  }
  const uint8_t *stars = pictures, *hills = pictures + LAYER, *front = pictures + 2 * LAYER;
  auto bright = [&](int x, int y) {               // of the sky
    const uint8_t *at = sum + min(y / 2, ROWS - 1) * W;
    const float s = (2 * at[x] + at[max(x - 1, 0)] + at[min(x + 1, W - 1)]) / (4 * FULL), d = (y - TALL_LAKE + 20) / 75.0f;
    const float dawn = 0.62f / (1 + d * d * (1 + d * d)) + 0.03f;   // a glow over the horizon
    return max(1.8f * s / (1 + 1.6f * s), dawn) * (0.04f + 0.96f * constrain((y - 82) / 120.0f, 0.0f, 1.0f));   // quiet behind the texts
  };
  for (int y = 0; y < h; y++) {
    uint8_t *line = c.getBuffer() + (y0 + y) * (W / 8);
    const uint8_t *noise = WALL_NOISE + (y & 63) * 64;
    const int up = constrain((int)(TALL_LAKE - (y - TALL_LAKE) * 2.6f), 0, TALL_LAKE), ripple = constrain(y - TALL_LAKE + 40, 0, 120);
    for (int x = 0; x < W; x++) {
      const int i = y * (W / 8) + x / 8, bit = 0x80 >> (x & 7);
      if (front[i] & bit) continue;
      float g = 0.55f;                            // the shore
      if (y < TALL_LAKE) {
        if (hills[i] & bit) continue;
        g = stars[i] & bit ? 1 : bright(x, y);
      } else if (y > TALL_LAKE) {
        const int from = constrain(x + (int)((cloud(x / 60.0f, y / 5.0f, 14) - 0.5f) * 0.16f * ripple), 0, W - 1);
        if (hills[up * (W / 8) + from / 8] & 0x80 >> (from & 7)) continue;
        g = bright(from, up) * (cloud(x / 48.0f, y / 3.0f, 15) > 0.68f ? 0.25f : 0.9f);
      }
      if (g * 256 > noise[x & 63]) line[x / 8] &= ~bit;
    }
  }
}

// The sunset's ground: a road between two walls that rise up the sides of the screen. Low notes next to the road.
void Wallpaper::canyon(GFXcanvas1 &c, int y0) {
  static const float OUT[] = {0.27f, 0.8f, 1.35f, 1.9f, 2.5f, 3.2f, 4, 4.9f, 5.9f, 7};
  static const int N = 10, W = 272;
  Point far[2 * N], near[2 * N];
  for (int r = 0; r < TALL_DEEP; r++) {
    const float z = powf(15, 1 - (float)r / (TALL_DEEP - 1));
    const uint8_t *v = b_->land[(newest_ + r) % TALL_DEEP];
    const uint32_t own = v[10] + v[30] * 3 + v[50] * 7;   // the rock is rough, and a piece of it stays as it is on its way here
    for (int k = 0; k < N; k++) {
      float level = 0;
      for (int i = 0; i < 6; i++) level = max(level, v[min(max(k - 2, 0) * 8 + 14 + i, POINTS - 1)] / 255.0f);
      for (int side = 0; side < 2; side++) {
        const float high = max(OUT[k] - 1.2f, 0.0f) * (0.65f + 0.6f * cell(own, k, side) + level * level) * (0.55f + 0.45f * min(1.0f, z / 4));
        near[side ? N + k : N - 1 - k] = {(int16_t)lroundf(W / 2 + (side ? 1 : -1) * 118 * OUT[k] / z), (int16_t)max(y0 + 112, (int)lroundf(y0 + TALL_HORIZON + (330 - 172 * high) / z))};
      }
    }
    if (r) for (int n = 2 * N - 2; n >= 0; n--) {   // from the outside in: a wall hides what is behind it
      const int i = n % 2 ? N - 1 - (n + 1) / 2 : N - 1 + n / 2;
      piece(c, far[i], far[i + 1], near[i], near[i + 1]);
    }
    memcpy(far, near, sizeof far);
  }
}
