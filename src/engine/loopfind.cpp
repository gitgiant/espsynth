#include "loopfind.h"
#include <math.h>
#include <initializer_list>
#include <string.h>
#include "platform.h"

static bool digit(char c) { return c >= '0' && c <= '9'; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool letter(char c) { return low(c) >= 'a' && low(c) <= 'z'; }

static bool range(const char *p) {              // "160-169 bpm" is a shelf of tempos, not one
  const char *q = p;
  while (digit(*q)) q++;
  if (*q == '-' && digit(q[1]) && digit(q[2]) && q - p >= 2) return true;
  return false;
}

// The number at p (where one starts), if it could be a tempo; `next` is what follows it.
static float number(const char *name, const char *p, const char *&next) {
  float v = 0;
  const char *q = p;
  while (digit(*q) && q - p < 6) v = v * 10 + (*q++ - '0');
  if (*q == '.' && digit(q[1])) for (float part = 0.1f; digit(*++q); part *= 0.1f) v += part * (*q - '0');
  next = q;
  return v >= 40 && v <= 240 && !(p > name && (digit(p[-1]) || p[-1] == '.')) ? v : 0;
}

static float saysBpm(const char *name) {
  for (const char *p = name; *p; p++) {
    if (!digit(*p)) continue;
    if (range(p)) { while (digit(*p) || *p == '-') p++; p--; continue; }
    const char *r, *b = p;
    const float v = number(name, p, r);
    if (!v) continue;
    while (*r == ' ' || *r == '_' || *r == '-') r++;
    while (b > name && (b[-1] == ' ' || b[-1] == '_' || b[-1] == '-')) b--;
    const bool after = low(r[0]) == 'b' && low(r[1]) == 'p' && low(r[2]) == 'm';
    const bool before = b - name >= 3 && low(b[-1]) == 'm' && low(b[-2]) == 'p' && low(b[-3]) == 'b';
    if (after || before) return v;
  }
  return 0;
}

float tempoSaid(const char *path, float inFile, float seconds) {
  char part[128];
  const char *file = path;
  for (const char *end = path + strlen(path); end > path;) {     // the file's own name first, then its folders
    const char *from = end;
    while (from > path && from[-1] != '/') from--;
    if (!*end) file = from;
    const size_t n = (size_t)(end - from) < sizeof part - 1 ? end - from : sizeof part - 1;
    memcpy(part, from, n);
    part[n] = 0;
    if (const float v = saysBpm(part)) return v;
    end = from > path ? from - 1 : path;
  }
  // A bare number is as often a serial number, and 120 is what many programs write into a file without
  // knowing. Either is believed only if the sound is just as long as whole bars at that tempo.
  const auto fits = [seconds](float bpm) {
    const float bars = seconds * bpm / 240.0f;
    return bars > 0.9f && fabsf(bars - roundf(bars)) < 0.0065f * bars;
  };
  for (const char *p = file; *p; p++) {
    const char *next;
    if (!digit(*p) || (p > file && letter(p[-1]))) continue;
    const float v = number(file, p, next);
    if (v >= 60 && v <= 200 && !letter(*next) && fits(v)) return v;
  }
  return inFile != 120 || fits(inFile) ? inFile : 0;
}

LoopInfo loopFind(const int16_t *d, uint32_t len, float rate, float said) {
  LoopInfo out;
  const float seconds = len / rate;
  if (seconds < 0.3f) return out;
  if (said > 0) {
    const float n = seconds * said / 60.0f, whole = roundf(n);
    if (whole >= 2 && fabsf(n - whole) < 0.012f * n) { out.beats = whole; out.bpm = whole * 60.0f / seconds; return out; }
    const float bars = floorf(n / 4) * 4;        // it rings on after its last bar
    if (bars >= 4) { out.beats = bars; out.bpm = said; return out; }
  }
  if (seconds < 0.7f || seconds > 90) return out;

  // How suddenly the sound gets louder, every 5 ms: its hits. (Of the difference between neighbouring
  // samples, so that a hi-hat counts beside a bass drum.)
  const int hop = (int)(rate * 0.005f), n = (int)(len / hop);
  float *hit = (float *)engineBigAlloc(n * sizeof(float));
  if (!hit) return out;
  float peak = 0;
  for (int i = 0; i < n; i++) {
    const int16_t *x = d + i * hop;
    float sum = 0;
    for (int k = 1; k < hop; k++) { const float y = (float)(x[k] - x[k - 1]); sum += y * y; }
    hit[i] = sum / hop;
    if (hit[i] > peak) peak = hit[i];
  }
  if (peak <= 0) { engineBigFree(hit); return out; }
  float end = 0;                                 // how loud the last twentieth is, against the loudest
  for (int i = n - n / 20 - 1; i < n; i++) if (hit[i] > end) end = hit[i];
  end /= peak;
  float before[2] = {0, 0}, total = 0;
  int hits = 0, since = 100;
  for (int i = 0; i < n; i++) {                  // levels to hits, in place
    const float level = 10.0f * log10f(hit[i] / peak + 1e-5f);
    const float base = before[0] > before[1] ? before[0] : before[1];
    float up = i < 2 ? 0 : level - base - 4.0f;
    if (up < 0) up = 0;
    if (up > 20) up = 20;
    up *= level > -35 ? 1.0f : 0.0f;
    before[0] = before[1]; before[1] = level;
    hit[i] = i < 6 ? 0 : up;                     // the first hit is at the start whatever the tempo
    total += hit[i];
    since++;
    if (hit[i] > 2 && since > 8) { hits++; since = 0; }
  }

  // Each length in beats that gives a likely tempo: do the hits lie on its sixteenths, and is the tempo a
  // whole number to the sample, as in a loop cut by a sequencer?
  float best = 0;
  for (int beats : {2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 256}) {
    const float bpm = beats * 60.0f / seconds;
    if (bpm < 65 || bpm > 190) continue;
    float on[2] = {0, 0};
    if (total > 0)
      for (int g = 0; g < 2; g++) {              // sixteenths, eighths
        const float turn = 2.0f * (float)M_PI * beats * (g ? 2 : 4) / (len / (float)hop);
        for (int i = 0; i < n; i++) if (hit[i] > 0) on[g] += hit[i] * cosf(turn * (i + 0.3f));
        on[g] /= total;
      }
    const float fit = hits < 3 ? 0 : on[1] > on[0] ? on[1] : on[0];
    const double even = beats * 60.0 * rate / round(bpm);
    const bool exact = fabs(even - len) <= 3;
    const float away = log2f(bpm / 124.0f), three = beats % 3 ? 0.0f : 0.2f;
    // Without hits (a pad) only the length speaks, and that of a single long note is often round in seconds.
    const bool round_ = fabsf(seconds * 2 - roundf(seconds * 2)) < 0.0005f;
    const bool pad = hits < 3 && beats >= 8 && end > 0.003f && !round_;
    if (!(fit > 0.6f && hits >= 4) && !(exact && ((fit > 0.25f && hits >= 3) || pad))) continue;
    const float score = 1 + fit + (exact ? 0.6f : 0) - 0.4f * fabsf(away) - three;
    if (score > best) { best = score; out.beats = beats; out.bpm = bpm; }
  }
  // Threes that fit are mostly a swung loop in four: 6 beats at 183 is 4 at 122, 6 at 96 is 8 at 128.
  if ((int)out.beats % 3 == 0 && out.beats > 3) {
    const float to = out.bpm > 150 ? 2 / 3.0f : out.bpm < 100 ? 4 / 3.0f : 1;
    out.beats *= to; out.bpm *= to;
  }
  engineBigFree(hit);
  return out;
}

int hitsFind(const int16_t *d, uint32_t len, float rate, SoundHit *hits) {
  const int hop = (int)(rate * 0.003f), n = (int)(len / hop);
  if (n < 8) return 0;
  float *level = (float *)engineBigAlloc(n * sizeof(float));
  if (!level) return 0;
  float peak = 0;
  for (int i = 0; i < n; i++) {                  // of the difference between samples (hi-hats) and a little of the sound itself (bass)
    const int16_t *x = d + i * hop;
    float sum = 0;
    for (int k = 1; k < hop; k++) { const float y = (float)(x[k] - x[k - 1]); sum += y * y + 0.002f * x[k] * x[k]; }
    level[i] = sum / hop;
    if (level[i] > peak) peak = level[i];
  }
  if (peak <= 0) { engineBigFree(level); return 0; }
  for (int i = 0; i < n; i++) level[i] = 10.0f * log10f(level[i] / peak + 1e-6f);
  const int near = 13;                           // 40 ms: two hits closer than that are one
  int count = 0, last = -near;
  for (int i = 3; i + 2 < n; i++) {
    float before = -60;
    for (int k = i > 8 ? i - 8 : 0; k < i; k++) if (level[k] > before) before = level[k];
    if (level[i] - before < 1.5f) continue;
    float top = level[i];                        // it may take a few steps to get up there
    for (int k = i + 1; k <= i + 4 && k < n; k++) if (level[k] > top) top = level[k];
    const float up = top - before;
    if (up < 3 || top < -45) continue;
    float s = (up < 24 ? up / 24 : 1) * (1 + top / 50) * 255;
    const uint8_t strength = s < 1 ? 1 : s > 255 ? 255 : (uint8_t)s;
    // To the sample: the first of its steps of 16 that is well on its way up, then back to where the sound crosses zero.
    const int64_t from = (int64_t)(i - 1) * hop, to = (int64_t)(i + 3) * hop;
    float most = 0, was = 0;
    auto step = [&](int64_t a) { float m = 0; for (int k = 0; k < 16 && a + k + 1 < len; k++) { const float y = fabsf((float)(d[a + k + 1] - d[a + k])) + 0.03f * fabsf((float)d[a + k]); if (y > m) m = y; } return m; };
    for (int64_t a = from; a < to; a += 16) { const float m = step(a); if (m > most) most = m; if (a < from + hop && m > was) was = m; }
    const float over = was < 0.5f * most ? (was > 0.12f * most ? was * 1.2f : 0.12f * most) : 0.5f * most;
    int64_t at = from;
    while (at < to && step(at) <= over) at += 16;
    for (int k = 0; k < 64 && at > 1; k++, at--) if ((d[at] >= 0) != (d[at - 1] >= 0) || d[at] == 0) break;
    if (at < rate * 0.03f) continue;             // the first slice starts at the sound's own start
    if (i - last < near) {
      if (count && strength > hits[count - 1].strength * 2) { hits[count - 1] = {(uint32_t)at, strength}; last = i; }
      continue;
    }
    if (count == HITS_MAX) break;
    hits[count++] = {(uint32_t)at, strength};
    last = i;
  }
  engineBigFree(level);
  return count;
}

int slicesFind(const SoundHit *hits, int count, uint32_t len, float rate, const LoopInfo &loop, int how, float detail, uint32_t *at) {
  if (how == SLICE_OFF || len < 2) return 0;
  int n = 0;
  at[n++] = 0;
  if (how == SLICE_HITS) {
    int least = (int)(1 + 160 * (1 - detail) * (1 - detail)), total = 0;
    uint16_t with[256] = {};                     // how many hits have each strength
    for (int i = 0; i < count; i++) with[hits[i].strength]++;
    for (int k = 255; k >= least; k--) if ((total += with[k]) >= SLICES_MAX) { least = k + 1; break; }   // too many: only the stronger ones
    for (int i = 0; i < count; i++) if (hits[i].strength >= least && hits[i].at < len) at[n++] = hits[i].at;
  } else {
    const int parts = how == SLICE_4 ? 1 : how == SLICE_8 ? 2 : 4;
    const bool timed = loop.bpm > 0 && loop.beats > 0;
    const double step = timed ? rate * 60.0 / loop.bpm / parts : len / (4.0 * parts);
    int total = timed ? (int)(loop.beats * parts + 0.5f) : 4 * parts;
    if (total > SLICES_MAX) total = SLICES_MAX;
    for (int i = 1; i < total && step * i < len - 1; i++) at[n++] = (uint32_t)(step * i);
    if (timed && step * total < len) len = (uint32_t)(step * total);   // (what rings on, or is past the 64th, is left out)
  }
  at[n] = len;
  return n;
}
