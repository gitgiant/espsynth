// Live FX (livefx.h). Not in internal RAM (ENGINE_HOT): it only costs anything while FX mode is on.
#pragma GCC optimize("O2")
#include "livefx.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include "platform.h"

static const float SCALE = 8192.0f, UNSCALE = 1.0f / SCALE, PER = 1.0f / LiveFx::BLOCK, PI2 = 6.2831853f;
static const int FADE = 64;                      // samples from one place in the ring to another
static const int LINE_LEN[8] = {1129, 1327, 1523, 1777, 1987, 2203, 2521, 2797};
static const uint16_t CHOPS[] = {96, 64, 48, 32, 24, 16, 12}, REPEATS[] = {192, 96, 64, 48, 32, 24, 16, 12, 6}, BACKS[] = {48, 96, 192},
  TREMOLOS[] = {96, 64, 48, 32, 24, 16}, ECHOES[] = {24, 32, 48, 64, 72, 96, 144}, STOPS[] = {48, 96, 192, 384},
  BUILDS[] = {384, 768, 1536, 3072}, SWEEPS[] = {1536, 768, 384, 192, 96}, HALVES[] = {96, 192, 384};
#define MOST(a) (uint8_t)(sizeof a / sizeof *a - 1)

const LiveFx::Info LiveFx::INFO[COUNT] = {
  {"Chop", MOST(CHOPS), 4, 100}, {"Repeat", MOST(REPEATS), 3, 100}, {"Reverse", MOST(BACKS), 1, 100}, {"Filter", 40, 8, 30},
  {"Tremolo", MOST(TREMOLOS), 2, 80}, {"Crush", 10, 5, 100}, {"Reverb", 10, 5, 60}, {"Echo", MOST(ECHOES), 4, 60},
  {"Tape stop", MOST(STOPS), 1, 100}, {"Drop", 2, 0, 100}, {"Build-up", MOST(BUILDS), 2, 100}, {"Phaser", MOST(SWEEPS), 2, 80},
  {"Flanger", MOST(SWEEPS), 1, 70}, {"Pitch up", 11, 11, 100}, {"Pitch down", 11, 11, 100}, {"Half speed", MOST(HALVES), 1, 100}};

const uint16_t *LiveFx::ticksOf(int fx) {
  static const uint16_t *const OF[COUNT] = {CHOPS, REPEATS, BACKS, nullptr, TREMOLOS, nullptr, nullptr, ECHOES, STOPS, nullptr, BUILDS, SWEEPS, SWEEPS, nullptr, nullptr, HALVES};
  return fx >= 0 && fx < COUNT ? OF[fx] : nullptr;
}

bool LiveFx::begin(float sampleRate) {
  if (ready) return true;
  sr = sampleRate;
  // Not cleared (it would hold up the audio's own use of PSRAM): each is read only where it has been written.
  if (!ring) ring = (int16_t *)engineBigAlloc(RING * 4);
  if (!echo) echo = (int16_t *)engineBigAlloc(ECHO_LEN * 4);
  if (!pitch) pitch = (float *)engineBigAlloc(PITCH_LEN * 8);
  if (!flange) flange = (float *)engineBigAlloc(FLANGE_LEN * 8);
  bool all = ring && echo && pitch && flange;
  for (int i = 0; i < LINES; i++) {
    if (!lines[i] && (lines[i] = (float *)engineBigAlloc(LINE_LEN[i] * sizeof(float)))) memset(lines[i], 0, LINE_LEN[i] * sizeof(float));
    all = all && lines[i];
  }
  for (int i = 0; i < COUNT; i++) set(i, INFO[i].first, INFO[i].amount);
  return ready = all;
}

void LiveFx::set(int fx, int c, int a) {
  if (fx < 0 || fx >= COUNT) return;
  character[fx].store(std::min(std::max(c, 0), (int)INFO[fx].most), std::memory_order_relaxed);
  amount[fx].store(std::min(std::max(a, 0), 100), std::memory_order_relaxed);
}

static inline int16_t store(float v) { v *= SCALE; return (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v); }

float LiveFx::phase(int ticks) const {
  const uint64_t p = (uint64_t)ticks << 32;
  return (float)((now % p) >> 16) / (float)(p >> 16);
}
uint32_t LiveFx::into(uint32_t from, float length) const {
  const uint64_t p = std::max((uint64_t)(length * 256.0f), (uint64_t)256);
  return (uint32_t)((((uint64_t)(t - from) << 8) % p) >> 8);
}

void LiveFx::clock(uint64_t pos, uint64_t inc, bool playing) {
  if (!ready) return;
  now = playing ? pos : now + inc;
  if (inc) perTick = BLOCK * 4294967296.0f / (float)inc;
  if (!on && !armed.load(std::memory_order_acquire) && !down.load(std::memory_order_relaxed) && !taps.load(std::memory_order_relaxed) &&
      !djAt.load(std::memory_order_relaxed)) { cellWas = -1; return; }
  if (!on) valid = 0;
  on = true;
  const int to = target.load(std::memory_order_relaxed);
  if (to != aim) { aim = to; valid = 0; }        // the ring holds another sound
  keys();
}

// What starts and what stops in this block: on the grid, or a hair after a line, as if it had been on it.
void LiveFx::keys() {
  const uint32_t held = down.load(std::memory_order_acquire), tapped = taps.exchange(0, std::memory_order_relaxed);
  const int q = quant.load(std::memory_order_relaxed);
  const int64_t cell = q ? (int64_t)(now / ((uint64_t)q << 32)) : 0;
  const float since = q ? (float)((now % ((uint64_t)q << 32)) >> 16) / 65536.0f : 0;   // ticks after the line
  const bool line = !q || (cell != cellWas && cellWas >= 0), late = since < std::min(q * 0.25f, 6.0f);
  cellWas = cell;
  uint32_t heard = 0;
  for (int i = 0; i < COUNT; i++) {
    Run &r = run[i];
    const bool is = held >> i & 1;
    if (tapped >> i & 1) r.pending = true;
    if (r.on && r.pending) { r.pending = false; r.cell = cell; }   // again, before it had stopped
    if (!r.on && r.pending && (line || late)) {
      r = {true, false, t - (uint32_t)(q ? samples(1) * since : 0), cell};
      if (i == FLANGER) memset(flange, 0, FLANGE_LEN * 8);
    }
    else if (r.on && !is && (!q || (r.cell != cell && (line || late)))) r.on = false;
    if (r.on) heard |= 1u << i;
  }
  shown.store(heard, std::memory_order_relaxed);
}

void LiveFx::process(float *left, float *right) {
  float *x[2] = {left, right};
  for (int i = 0; i < BLOCK; i++) {
    int16_t *to = ring + 2 * ((t + i) & (RING - 1));
    to[0] = store(left[i]);
    to[1] = store(right[i]);
  }
  valid = std::min(valid + BLOCK, (uint32_t)RING);
  const float *in[2] = {left, right};
  read(in, x);
  shift(x);
  crush(x);
  bool busy = reading || pitchWet > 0 || crushWet > 0;

  // The build-up: noise and a rising high-pass, on top of the repeats that read() makes ever shorter.
  float far = 0;
  if (run[BUILD].on) far = std::min((float)(t - run[BUILD].start) / samples(BUILDS[charOf(BUILD)]), 1.0f) * wetOf(BUILD);
  const float noise = far * far * 0.1f, dNoise = (noise - buildNoise) * PER;
  if (noise > 0 || buildNoise > 0) {
    for (int i = 0; i < BLOCK; i++) {
      seed = seed * 1664525u + 1013904223u;
      buildNoise += dNoise;
      const float n = (int32_t)seed * (1.0f / 2147483648.0f) * buildNoise;
      left[i] += n;
      right[i] += n;
    }
    buildNoise = noise;
  }
  const int glideTicks = glide.load(std::memory_order_relaxed);
  const float whole = glideTicks ? BLOCK / samples(glideTicks) : 0.1f;
  busy |= sweep(filter, run[FILTER].on ? (charOf(FILTER) - 20) * 0.05f : 0, amount[FILTER].load(std::memory_order_relaxed) * 0.01f, x, whole);
  busy |= sweep(buildUp, far * 0.6f, 0.2f, x, 0.1f);
  phaser(x);
  flanger(x);
  gates(x);
  const int left_ = run[DROP].on ? charOf(DROP) : 0;   // what a drop leaves: nothing, the bass, the top
  busy |= sweep(dropped, left_ == 1 ? -0.85f * wetOf(DROP) : left_ == 2 ? 0.8f * wetOf(DROP) : 0, 0.1f, x, 0.25f);
  busy |= phaseWet > 0 || flangeWet > 0 || tremolo < 1 || chop < 1 || drop < 1;
  echoes(x);
  reverb(x);
  busy |= sweep(dj, djAt.load(std::memory_order_relaxed) * 0.01f, djRes.load(std::memory_order_relaxed) * 0.01f, x, 0.02f);
  t += BLOCK;
  bool waits = false;
  for (const Run &r : run) waits |= r.on || r.pending;
  if (!busy && !waits && !echoOn && !reverbOn && !armed.load(std::memory_order_relaxed)) on = false;
}

// ---- what plays from memory ----

void LiveFx::read(const float *in[2], float *out[2]) {
  float pace = 1, loud = 1, wet = 0;
  float a = 0;                                   // samples behind now
  float slip = 0;                                // how far a stopping tape has fallen behind
  for (int fx : {REPEAT, REVERSE, HALF, TAPE}) wet = std::max(wet, wetOf(fx));
  auto fits = [&](float len, int times) { while (len * times > RING - 4096) len *= 0.5f; return len; };
  bool any = run[REVERSE].on || run[HALF].on || run[TAPE].on || run[REPEAT].on;
  float speed = run[HALF].on ? 0.5f : 1.0f;
  if (run[TAPE].on) {
    const float D = fits(samples(STOPS[charOf(TAPE)]), 2), x = std::min((float)(t - run[TAPE].start) / D, 1.0f);
    pace = 1 - x;
    slip = (float)(t - run[TAPE].start) - D * (x - 0.5f * x * x);
    loud = std::min(pace * 6, 1.0f);
  }
  // Repeats: the key's, or the build-up's, a quarter of the way in and then shorter and shorter.
  bool again = run[REPEAT].on;
  uint32_t from = run[REPEAT].start;
  int ticks = REPEATS[charOf(REPEAT)];
  if (!again && run[BUILD].on) {
    static const float STAGE[] = {0.25f, 0.5f, 0.75f, 0.875f};
    static const uint8_t EACH[] = {96, 48, 24, 12};
    const float whole = samples(BUILDS[charOf(BUILD)]), x = (float)(t - run[BUILD].start) / whole;
    for (int i = 0; i < 4; i++) if (x >= STAGE[i]) { again = true; from = run[BUILD].start + (uint32_t)(whole * STAGE[i]); ticks = EACH[i]; }
    if (again) { any = true; wet = std::max(wet, wetOf(BUILD)); }
  }
  if (again) {
    const float len = fits(samples(ticks), 1);
    float u;
    if (slip == 0 && speed == 1) u = into(from, len);
    else { u = fmodf(((float)(t - from) - slip) * speed, len); if (u < 0) u += len; }
    // Read a little early, so that a hit on the line is past the fade.
    a = run[REVERSE].on ? (float)(t - from) + u : (float)(t - from) + FADE - u;
  } else if (run[REVERSE].on || run[HALF].on) {
    const bool rev = run[REVERSE].on;
    const float len = fits(samples(rev ? BACKS[charOf(REVERSE)] : HALVES[charOf(HALF)]), 2);
    const float e = into(run[rev ? REVERSE : HALF].start, len), gone = std::max(e - slip, 0.0f) * speed;
    a = rev ? e + gone : e + FADE - gone;
  } else a = slip;
  float s = pace * speed * (run[REVERSE].on ? -1 : 1);
  if (!any) { a = 0; s = 1; loud = 1; }
  if (a > std::min(valid, (uint32_t)(RING - 64)) - (float)BLOCK) { if (any) loud = 0; a = std::min(a, (float)(RING - 128)); }   // before FX mode was on

  if (!any && !reading) { readWet = 0; back = 0; step = 1; gain = 1; fade = 1; return; }
  const float expected = back + BLOCK - BLOCK * step;
  float g = gain;
  if (!reading) { oldBack = 0; oldStep = 1; oldGain = 1; fade = 0; g = loud; readWet = wet; }
  else if (fabsf(a - expected) > 0.6f) { oldBack = expected; oldStep = step; oldGain = gain; fade = 0; g = loud; }
  else oldBack += BLOCK - BLOCK * oldStep;
  reading = true;
  back = a;
  step = s;
  const float dg = (loud - g) * PER, w1 = any ? wet : readWet;
  float w = readWet;
  const float dw = (w1 - w) * PER;
  auto tap = [&](float behind, float pace, int i, float &l, float &r) {
    const float p = i * pace - behind, f = floorf(p), k = p - f;
    const uint32_t n = t + (int32_t)f;
    const int16_t *u = ring + 2 * (n & (RING - 1)), *v = ring + 2 * ((n + 1) & (RING - 1));
    l = (u[0] + (v[0] - u[0]) * k) * UNSCALE;
    r = (u[1] + (v[1] - u[1]) * k) * UNSCALE;
  };
  for (int i = 0; i < BLOCK; i++) {
    float l, r;
    if (a == 0 && s == 1) { l = in[0][i]; r = in[1][i]; }
    else tap(a, s, i, l, r);
    g += dg;
    l *= g; r *= g;
    if (fade < 1) {
      float ol, or_;
      if (oldBack == 0 && oldStep == 1) { ol = in[0][i]; or_ = in[1][i]; } else tap(oldBack, oldStep, i, ol, or_);
      ol *= oldGain; or_ *= oldGain;
      l = ol + (l - ol) * fade;
      r = or_ + (r - or_) * fade;
      fade = std::min(fade + 1.0f / FADE, 1.0f);
    }
    w += dw;
    out[0][i] = in[0][i] + (l - in[0][i]) * w;
    out[1][i] = in[1][i] + (r - in[1][i]) * w;
  }
  gain = loud;
  readWet = w1;
  if (!any && fade >= 1) reading = false;
}

// Two readers run through a short memory at another speed, each faded in and out as it jumps back. What was before the
// key is in the ring.
void LiveFx::shift(float *x[2]) {
  const float up = wetOf(UP), dn = wetOf(DOWN), wet = std::max(up, dn);
  if (up > 0 || dn > 0) pitchStep = 1 - exp2f(((up > 0 ? charOf(UP) + 1 : 0) - (dn > 0 ? charOf(DOWN) + 1 : 0)) / 12.0f);
  const int WIN = 2048;
  const float dw = (wet - pitchWet) * PER;
  if (wet == 0 && pitchWet == 0) { pitchFrom = t + BLOCK; return; }
  auto past = [&](uint32_t n, float &l, float &r) {
    if ((int32_t)(n - pitchFrom) >= 0) { const float *p = pitch + 2 * (n & (PITCH_LEN - 1)); l = p[0]; r = p[1]; }
    else if (t + BLOCK - n <= valid) { const int16_t *p = ring + 2 * (n & (RING - 1)); l = p[0] * UNSCALE; r = p[1] * UNSCALE; }
    else l = r = 0;
  };
  for (int i = 0; i < BLOCK; i++) {
    const uint32_t n = t + i;
    float *to = pitch + 2 * (n & (PITCH_LEN - 1));
    to[0] = x[0][i];
    to[1] = x[1][i];
    pitchAt += pitchStep;                        // samples behind, 0..WIN
    if (pitchAt >= WIN) pitchAt -= WIN; else if (pitchAt < 0) pitchAt += WIN;
    float l = 0, r = 0;
    for (int k = 0; k < 2; k++) {
      float d = pitchAt + k * (WIN / 2);
      if (d >= WIN) d -= WIN;
      float e = d * (2.0f / WIN);
      if (e > 1) e = 2 - e;
      e = e * e * (3 - 2 * e);
      const int whole = (int)d;
      const float part = d - whole;
      float u[2], v[2];
      past(n - whole, u[0], u[1]);
      past(n - whole - 1, v[0], v[1]);
      l += (u[0] + (v[0] - u[0]) * part) * e;
      r += (u[1] + (v[1] - u[1]) * part) * e;
    }
    pitchWet += dw;
    x[0][i] += (l - x[0][i]) * pitchWet;
    x[1][i] += (r - x[1][i]) * pitchWet;
  }
  pitchWet = wet;
}

void LiveFx::crush(float *x[2]) {
  const float wet = wetOf(CRUSH);
  if (wet == 0 && crushWet == 0) { crushPhase = 1; return; }
  const int c = charOf(CRUSH);
  const float dw = (wet - crushWet) * PER, inc = 1.0f / (1 + 0.25f * c * c), size = exp2f(1 - (12 - 0.8f * c)), per = 1 / size;
  for (int i = 0; i < BLOCK; i++) {
    crushPhase += inc;
    if (crushPhase >= 1) {
      crushPhase -= 1;
      for (int s = 0; s < 2; s++) crushHeld[s] = floorf(x[s][i] * per + 0.5f) * size;
    }
    crushWet += dw;
    for (int s = 0; s < 2; s++) x[s][i] += (crushHeld[s] - x[s][i]) * crushWet;
  }
  crushWet = wet;
}

// One knob from dark (-1, a low-pass down to 80 Hz) through off (0) to thin (1, a high-pass up to 7 kHz). It moves
// there by at most `most` a block. False: it is off and does nothing.
bool LiveFx::sweep(Svf &f, float at, float resonance, float *x[2], float most) {
  if (at == 0 && f.at == 0) return false;
  const bool fresh = f.at == 0;
  float to = f.at + std::min(std::max(at - f.at, -most), most);
  if (f.at * to < 0) to = 0;                     // from one kind of filter to the other: through off
  const bool high = to > 0 || (to == 0 && f.at > 0);
  const float hz = high ? 20 * exp2f(to * 8.5f) : std::min(18000 * exp2f(to * 7.8f), sr * 0.45f);
  const float g = tanf(3.14159265f * hz / sr), k = 2 - 1.8f * resonance;
  const float a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2, wet = std::min(fabsf(to) * 20, 1.0f);
  if (fresh) { f = {}; f.a1 = a1; f.a2 = a2; f.a3 = a3; f.k = k; }
  const float d1 = (a1 - f.a1) * PER, d2 = (a2 - f.a2) * PER, d3 = (a3 - f.a3) * PER, dk = (k - f.k) * PER, dw = (wet - f.wet) * PER;
  for (int s = 0; s < 2; s++) {
    float c1 = f.a1, c2 = f.a2, c3 = f.a3, ck = f.k, w = f.wet, s1 = f.s[s][0], s2 = f.s[s][1];
    for (int i = 0; i < BLOCK; i++) {
      c1 += d1; c2 += d2; c3 += d3; ck += dk; w += dw;
      const float v0 = x[s][i], v3 = v0 - s2, v1 = c1 * s1 + c2 * v3, v2 = s2 + c2 * s1 + c3 * v3;
      s1 = 2 * v1 - s1;
      s2 = 2 * v2 - s2;
      const float y = high ? v0 - ck * v1 - v2 : v2;
      x[s][i] = v0 + (y - v0) * w;
    }
    f.s[s][0] = s1; f.s[s][1] = s2;
  }
  f.a1 = a1; f.a2 = a2; f.a3 = a3; f.k = k; f.wet = wet; f.at = to;
  return true;
}

void LiveFx::phaser(float *x[2]) {
  const float wet = wetOf(PHASER) * 0.5f;
  if (wet == 0 && phaseWet == 0) return;
  const float hz = 200 * exp2f(4.3f * (0.5f - 0.5f * cosf(PI2 * phase(SWEEPS[charOf(PHASER)])))), g = tanf(3.14159265f * hz / sr), a = (g - 1) / (g + 1);
  if (phaseWet == 0) { phaseA = a; memset(phaseZ, 0, sizeof phaseZ); phaseLast[0] = phaseLast[1] = 0; }
  const float da = (a - phaseA) * PER, dw = (wet - phaseWet) * PER;
  for (int s = 0; s < 2; s++) {
    float c = phaseA, w = phaseWet, *z = phaseZ[s], last = phaseLast[s];
    for (int i = 0; i < BLOCK; i++) {
      c += da; w += dw;
      float y = x[s][i] + 0.5f * last;
      for (int k = 0; k < 4; k++) { const float o = c * y + z[k]; z[k] = y - c * o; y = o; }
      last = y;
      x[s][i] += (y - x[s][i]) * w;
    }
    phaseLast[s] = last;
  }
  phaseA = a;
  phaseWet = wet;
}

void LiveFx::flanger(float *x[2]) {
  const float wet = wetOf(FLANGER) * 0.6f;
  if (wet == 0 && flangeWet == 0) return;
  const float d = sr * (0.0005f + 0.0045f * (0.5f + 0.5f * cosf(PI2 * phase(SWEEPS[charOf(FLANGER)]))));
  if (flangeWet == 0) flangeD = d;
  const float dd = (d - flangeD) * PER, dw = (wet - flangeWet) * PER;
  for (int i = 0; i < BLOCK; i++) {
    flangeD += dd; flangeWet += dw;
    const uint32_t n = t + i;
    const int whole = (int)flangeD;
    const float part = flangeD - whole;
    float *to = flange + 2 * (n & (FLANGE_LEN - 1));
    const float *u = flange + 2 * ((n - whole) & (FLANGE_LEN - 1)), *v = flange + 2 * ((n - whole - 1) & (FLANGE_LEN - 1));
    for (int s = 0; s < 2; s++) {
      const float y = u[s] + (v[s] - u[s]) * part;
      to[s] = x[s][i] + 0.6f * y;
      x[s][i] += (y - x[s][i] * 0.3f) * flangeWet;
    }
  }
  flangeD = d;
  flangeWet = wet;
}

// Tremolo, chop and drop: one gain. A chop takes 2 ms to open or close, so that it does not click.
void LiveFx::gates(float *x[2]) {
  const float was = tremolo * chop * drop;
  const float deep = wetOf(TREMOLO), cut = wetOf(CHOP);
  const float wave = deep == 0 ? 1 : 1 - deep * (0.5f - 0.5f * cosf(PI2 * phase(TREMOLOS[charOf(TREMOLO)])));
  auto slew = [](float from, float to) { return from + std::min(std::max(to - from, -1.0f / 3), 1.0f / 3); };
  tremolo = slew(tremolo, wave);
  chop = slew(chop, cut > 0 && phase(CHOPS[charOf(CHOP)]) >= 0.5f ? 1 - cut : 1);
  drop = slew(drop, run[DROP].on && charOf(DROP) == 0 ? 1 - wetOf(DROP) : 1);
  const float to = tremolo * chop * drop, d = (to - was) * PER;
  if (to == 1 && was == 1) return;
  float g = was;
  for (int i = 0; i < BLOCK; i++) { g += d; x[0][i] *= g; x[1][i] *= g; }
}

// ---- what rings on ----

void LiveFx::echoes(float *x[2]) {
  const float send = std::min(wetOf(ECHO) * 1.3f, 1.0f);
  if (!echoOn && send == 0) return;
  if (!echoOn) { echoOn = true; echoFor = echoQuiet = 0; echoIn = 0; echoLen = 0; }
  float want = samples(ECHOES[charOf(ECHO)]);
  while (want > ECHO_LEN - 64) want *= 0.5f;
  const int len = std::max((int)want, (int)BLOCK), old = echoLen ? echoLen : len;
  const float fb = 0.3f + 0.45f * amount[ECHO].load(std::memory_order_relaxed) * 0.01f, dIn = (send - echoIn) * PER;
  float top = 0;
  for (int i = 0; i < BLOCK; i++) {
    const uint32_t n = t + i;
    const int16_t *a = echo + 2 * ((n - len) & (ECHO_LEN - 1)), *b = echo + 2 * ((n - old) & (ECHO_LEN - 1));
    const float ka = echoFor + i >= (uint32_t)len ? UNSCALE : 0, kb = echoFor + i >= (uint32_t)old ? UNSCALE : 0, mix = (i + 1) * PER;
    int16_t *to = echo + 2 * (n & (ECHO_LEN - 1));
    echoIn += dIn;
    for (int s = 0; s < 2; s++) {
      const float y = b[s] * kb + (a[s] * ka - b[s] * kb) * mix, in = x[s][i] * echoIn + y * fb;
      to[s] = store(in);
      top = std::max(top, fabsf(in));
      x[s][i] += y;
    }
  }
  echoIn = send;
  echoLen = len;
  echoFor += BLOCK;
  echoQuiet = top > 4e-4f ? 0 : echoQuiet + BLOCK;
  if (send == 0 && echoQuiet > (uint32_t)len) echoOn = false;
}

// Eight delay lines, each fed with a mix of them all (a Hadamard matrix), so that the echoes get denser and denser.
void LiveFx::reverb(float *x[2]) {
  const float far = run[BUILD].on ? std::min((float)(t - run[BUILD].start) / samples(BUILDS[charOf(BUILD)]), 1.0f) * 0.4f * wetOf(BUILD) : 0;
  const float send = std::max(wetOf(REVERB), far);
  if (!reverbOn && send == 0) return;
  if (!reverbOn) { reverbOn = true; reverbQuiet = 0; reverbIn = 0; }
  const float seconds = exp2f(charOf(REVERB) * 0.4f);   // to die away: 1 to 16
  float y[LINES][BLOCK];
  for (int n = 0; n < LINES; n++) {
    const float keep = exp2f(-9.97f * LINE_LEN[n] / (seconds * sr)) * 0.35355f;
    float d = damp[n];
    int p = linePos[n];
    for (int i = 0; i < BLOCK; i++) {
      d += (lines[n][p] - d) * 0.6f;
      y[n][i] = d * keep;
      if (++p == LINE_LEN[n]) p = 0;
    }
    damp[n] = d;
  }
  const float dIn = (send - reverbIn) * PER;
  float top = 0;
  for (int i = 0; i < BLOCK; i++) {
    float v[LINES];
    for (int n = 0; n < LINES; n++) v[n] = y[n][i];
    reverbIn += dIn;
    const float l = x[0][i] * reverbIn, r = x[1][i] * reverbIn;
    x[0][i] += (v[0] - v[2] + v[4] - v[6]) * 1.6f;
    x[1][i] += (v[1] - v[3] + v[5] - v[7]) * 1.6f;
    top = std::max(top, fabsf(v[0]) + fabsf(v[1]) + fabsf(v[5]));
    for (int h = 1; h < LINES; h *= 2)
      for (int j = 0; j < LINES; j += 2 * h)
        for (int k = j; k < j + h; k++) { const float a = v[k], b = v[k + h]; v[k] = a + b; v[k + h] = a - b; }
    for (int n = 0; n < LINES; n++) {
      y[n][i] = v[n] + (n & 1 ? r : l) * (n & 2 ? -0.6f : 0.6f);
    }
  }
  for (int n = 0; n < LINES; n++) {
    int p = linePos[n];
    for (int i = 0; i < BLOCK; i++) { lines[n][p] = y[n][i]; if (++p == LINE_LEN[n]) p = 0; }
    linePos[n] = p;
  }
  reverbIn = send;
  reverbQuiet = top > 1e-5f || send > 0 ? 0 : reverbQuiet + 1;
  if (reverbQuiet > 200) reverbOn = false;       // longer than the longest line
}
