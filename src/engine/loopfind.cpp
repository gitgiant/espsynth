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

float tempoFromName(const char *name) {
  float found = 0;
  bool loop = false;                             // a bare number counts only in a name that says it is a loop
  for (const char *p = name; *p; p++) {
    for (const char *word : {"loop", "break", "beat", "groove"}) {
      size_t i = 0;
      while (word[i] && low(p[i]) == word[i]) i++;
      if (!word[i]) loop = true;
    }
  }
  for (const char *p = name; *p; p++) {
    if (!digit(*p) || (p > name && (digit(p[-1]) || p[-1] == '.'))) continue;
    if (range(p)) { while (digit(*p) || *p == '-') p++; p--; continue; }
    float v = 0;
    const char *q = p;
    while (digit(*q) && q - p < 6) v = v * 10 + (*q++ - '0');
    if (*q == '.' && digit(q[1])) for (float part = 0.1f; digit(*++q); part *= 0.1f) v += part * (*q - '0');
    const char *r = q;
    while (*r == ' ' || *r == '_' || *r == '-') r++;
    const bool after = low(r[0]) == 'b' && low(r[1]) == 'p' && low(r[2]) == 'm';
    const char *b = p;
    while (b > name && (b[-1] == ' ' || b[-1] == '_' || b[-1] == '-')) b--;
    const bool before = b - name >= 3 && low(b[-1]) == 'm' && low(b[-2]) == 'p' && low(b[-3]) == 'b';
    if ((after || before) && v >= 40 && v <= 240) return v;
    if (loop && !found && v >= 60 && v <= 200 && q - p >= 2 && !letter(*q) && (p == name || !letter(p[-1]))) found = v;
  }
  return found;
}

float tempoFromPath(const char *path) {
  char part[128];
  // Whoever says "bpm" is believed first, the file before its folders. A bare number ("loop - 101") is often
  // only a serial number, so it counts last, and only in the file's own name.
  for (int bare = 0; bare < 2; bare++) {
    const char *end = path + strlen(path);
    for (bool folder = false; end > path && !(bare && folder); folder = true) {
      const char *from = end;
      while (from > path && from[-1] != '/') from--;
      const size_t n = (size_t)(end - from) < sizeof part - 1 ? end - from : sizeof part - 1;
      memcpy(part, from, n);
      part[n] = 0;
      bool bpm = bare;
      for (size_t i = 0; i + 2 < n; i++) bpm |= low(part[i]) == 'b' && low(part[i + 1]) == 'p' && low(part[i + 2]) == 'm';
      if (bpm) if (const float v = tempoFromName(part)) return v;
      end = from > path ? from - 1 : path;
    }
  }
  return 0;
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
    const float away = log2f(bpm / 118.0f), three = beats % 3 ? 0.0f : 0.2f;
    // Without hits (a pad) only the length speaks, and that of a single long note is often round in seconds.
    const bool round_ = fabsf(seconds * 2 - roundf(seconds * 2)) < 0.0005f;
    const bool pad = hits < 3 && beats >= 8 && end > 0.003f && !round_;
    if (!(fit > 0.6f && hits >= 4) && !(exact && ((fit > 0.25f && hits >= 3) || pad))) continue;
    const float score = 1 + fit + (exact ? 0.6f : 0) - 0.4f * fabsf(away) - three;
    if (score > best) { best = score; out.beats = beats; out.bpm = bpm; }
  }
  engineBigFree(hit);
  return out;
}
