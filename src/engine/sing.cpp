// The Voice mode: notes that sing words. eSpeak NG (src/espeak) turns the words into syllables beforehand, each a list
// of short stretches in which the mouth goes from one shape to the next, and of recorded noise for the consonants. Here
// a note plays one syllable at its own pitch: up to the middle of the vowel, which lasts as long as the note is held,
// and the rest when it is let go.
//
// The sound itself is made as eSpeak NG's wavegen.c does it (Copyright (C) 2005 to 2015 Jonathan Duddington, 2015-2017
// Reece H. Dunn; GPL version 3 or later), at 22050 Hz, but with a state for each voice, so that several can sing.
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include "../espeak/es_words.h"

static const int SING_BLOCK = Engine::BLOCK / 2;     // samples a block at 22050 Hz
static const int TONES = 64;                   // harmonics at most
static const int STEP = 4;                     // blocks from one look at the mouth to the next (64 samples)
static const float LIVE_ONSET = 0.09f;         // a key played live: its vowel comes at most this late, in seconds
static const float TOGETHER = 0.03f;           // notes this close sing the same syllable
static const float SING_GAIN = 3.0f / TAB_AMP;            // eSpeak NG's 16-bit samples to the size of the oscillators

struct Engine::Words { EsWords w; const uint8_t *sounds; };

// The shape of a resonance, from its middle to its edge.
static ENGINE_HOT_DATA const uint8_t PEAK[257] = {
  255, 254, 254, 254, 254, 254, 253, 253, 252, 251, 251, 250, 249, 248, 247, 246, 245, 244, 242, 241, 239, 238, 236, 234, 233, 231, 229, 227, 225, 223, 220, 218,
  216, 213, 211, 209, 207, 205, 203, 201, 199, 197, 195, 193, 191, 189, 187, 185, 183, 180, 178, 176, 173, 171, 169, 166, 164, 161, 159, 156, 154, 151, 148, 146,
  143, 140, 138, 135, 132, 129, 126, 123, 120, 118, 115, 112, 108, 105, 102, 99, 96, 95, 93, 91, 90, 88, 86, 85, 83, 82, 80, 79, 77, 76, 74, 73,
  72, 70, 69, 68, 67, 66, 64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 55, 54, 53, 52, 52, 51, 50, 50, 49, 48, 48, 47, 47, 46, 46, 46,
  45, 45, 45, 44, 44, 44, 44, 44, 44, 44, 43, 43, 43, 43, 44, 43, 42, 42, 41, 40, 40, 39, 38, 38, 37, 36, 36, 35, 35, 34, 33, 33,
  32, 32, 31, 30, 30, 29, 29, 28, 28, 27, 26, 26, 25, 25, 24, 24, 23, 23, 22, 22, 21, 21, 20, 20, 19, 19, 18, 18, 18, 17, 17, 16,
  16, 15, 15, 15, 14, 14, 13, 13, 13, 12, 12, 11, 11, 11, 10, 10, 10, 9, 9, 9, 8, 8, 8, 7, 7, 7, 7, 6, 6, 6, 5, 5,
  5, 5, 4, 4, 4, 4, 4, 3, 3, 3, 3, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  0};

struct Singer {
  const Engine::Words *words;
  uint16_t part, end;                          // the part being played, and where the syllable ends
  uint16_t holdPart, holdAt;                   // where a held note waits: a part, and samples into it
  int32_t at;                                  // samples into the part
  int32_t wait, off;                           // blocks until it starts; once let go, blocks until it goes on (-1: held)
  int32_t tail;                                // how long the syllable goes on after the hold, in samples
  bool holding, over;
  uint8_t stage;                               // singStage
  uint8_t step;                                // blocks until the next look at the mouth
  uint8_t tones;
  uint32_t phase;
  float amp[TONES + 1], to[TONES + 1];         // each harmonic now, and what a block adds
  float hiAmp[3], hiTo[3], window;             // the three highest resonances: one harmonic each, in a window round the cycle's start
  uint16_t hiTone[3];
  const uint8_t *mix;                          // noise along with the voice
  uint32_t mixAt, mixMax, mixLeft;
  float mixGain;
  bool mixWide;
  float last[3];                               // for doubling the sample rate
};
static_assert(sizeof(Singer) <= Engine::EXTRA_BYTES, "EXTRA_BYTES");

void Engine::setWords(int ch, const EsWords *w, const uint8_t *sounds) {
  if (ch < 0 || ch >= NUM_CHANNELS) return;
  Words *now = nullptr;
  if (w && w->syllables) {                     // the words and their three lists in one piece
    const size_t a = w->syllables * sizeof(EsSyllable), b = w->parts * sizeof(EsPart), c = w->frames * sizeof(EsFrame);
    uint8_t *p = (uint8_t *)engineBigAlloc(sizeof(Words) + b + a + c);
    if (p) {
      now = (Words *)p;
      now->w = *w;
      now->sounds = sounds;
      now->w.part = (EsPart *)memcpy(p + sizeof(Words), w->part, b);
      now->w.syllable = (EsSyllable *)memcpy(p + sizeof(Words) + b, w->syllable, a);
      now->w.frame = (EsFrame *)memcpy(p + sizeof(Words) + b + a, w->frame, c);
    }
  }
  Words *old = words[ch].exchange(now, std::memory_order_acq_rel);
  if (!old) return;
  song.waitBlocks(2);                          // as setSample: a voice whose words have gone stops
  engineBigFree(old);
}
int Engine::syllables(int ch) const {
  const Words *w = words[ch].load(std::memory_order_acquire);
  return w ? w->w.syllables : 0;
}

// Playing begins at `tick` of a pattern or the song: the words go on from the syllable that belongs there.
void Engine::wordsFrom(bool inSong, int pattern, uint32_t tick) {
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    uint32_t n = 0;
    // The notes (chords once) of a pattern that start in [from, to).
    auto count = [&](int pat, uint32_t from, uint32_t to) {
      const Song::Buf &b = *song.live(pat);
      int last = -1;
      for (int i = 0; i < b.count && b.notes[i].start < to; i++) {
        const SeqNote &s = b.notes[i];
        if (s.ch == ch && s.start >= from && s.start != last && !(s.flags & (NOTE_SLIDE | NOTE_MUTED))) { n++; last = s.start; }
      }
    };
    if (tick && words[ch].load(std::memory_order_acquire)) {
      if (!inSong) count(pattern, 0, tick);
      else {
        const Song::List &l = *song.liveList();
        for (int i = 0; i < l.count && l.clips[i].start < tick; i++) {
          const Clip &c = l.clips[i];
          const uint32_t len = song.live(c.index)->len;
          if (c.kind != CLIP_PATTERN || (c.flags & CLIP_MUTED) || (l.mute >> c.track & 1) || !len) continue;
          uint32_t left = tick - c.start < c.len ? tick - c.start : c.len, at = c.offset % len;
          while (left) { const uint32_t part = left < len - at ? left : len - at; count(c.index, at, at + part); left -= part; at = 0; }
        }
      }
    }
    wordStart[ch].store(n, std::memory_order_relaxed);
  }
}

// How long the consonants before a syllable's vowel take, in samples.
static int onsetOf(const EsWords &w, const EsSyllable &y) {
  int n = 0;
  for (int i = y.first; i < y.vowel; i++) if (w.part[i].kind != ES_MIX) n += w.part[i].len;
  return n;
}

// A note starts. It sings the channel's next syllable, or the one that a note at the same moment has just taken.
void Engine::singStart(Voice &v) {
  Singer &s = *(Singer *)v.extra;
  memset(&s, 0, sizeof s);
  const Words *w = words[v.ch].load(std::memory_order_acquire);
  s.words = w;
  s.off = -1;
  s.over = !w;
  if (!w) return;
  const int64_t beat = (int64_t)rendered + (int64_t)sungDue * BLOCK;
  if (wordNext[v.ch] == 0 || beat - wordBeat[v.ch] > (int64_t)(TOGETHER * sr) || beat < wordBeat[v.ch]) { wordNext[v.ch]++; wordBeat[v.ch] = beat; }
  const EsSyllable &y = w->w.syllable[(wordNext[v.ch] - 1) % w->w.syllables];
  const EsPart *p = w->w.part;
  s.part = y.first;
  s.end = y.first + y.count;
  s.last[0] = s.last[1] = s.last[2] = 0;
  const int onset = onsetOf(w->w, y);
  int vowel = 0;
  for (int i = y.vowel; i < s.end; i++) {
    if (p[i].kind == ES_MIX) continue;
    if (i < y.end) vowel += p[i].len; else s.tail += p[i].len;
  }
  // Held in the middle of the vowel; one that turns into another (I, now) near its start, as singers do.
  int hold = vowel * 2 / 5;
  if (y.end > y.vowel) {
    const EsFrame &a = w->w.frame[p[y.vowel].a], &b = w->w.frame[p[y.end - 1].kind == ES_VOICE ? p[y.end - 1].a : p[y.vowel].a];
    const float far = fabsf((float)(a.freq[1] - b.freq[1])) * 2 + fabsf((float)(a.freq[2] - b.freq[2]));
    if (far > 600) hold = vowel / 5;
  }
  s.holdPart = y.vowel;
  s.holdAt = 0;
  s.tail += vowel - hold;
  for (int i = y.vowel, left = hold; i < y.end; i++) {
    if (p[i].kind != ES_VOICE) continue;
    s.holdPart = i;
    s.holdAt = left < p[i].len ? left : p[i].len;
    if (left <= p[i].len) break;
    left -= p[i].len;
  }
  // The first consonants come before the beat: wait for them to be due, or leave out what is too late.
  const int due = sungNow ? sungDue * SING_BLOCK : 0, room = due > LIVE_ONSET * 22050 ? due : (int)(LIVE_ONSET * 22050);
  if (due > onset) s.wait = (due - onset) / SING_BLOCK;
  for (int skip = onset - room; skip > 0 && s.part < y.vowel;) {
    if (p[s.part].kind == ES_MIX) { s.part++; continue; }
    if (p[s.part].len > skip) { s.at = skip; break; }
    skip -= p[s.part++].len;
  }
}

// Its key comes up: the rest of the syllable, now, or in time to be over when the next one's consonants begin.
void Engine::singEnd(Voice &v) {
  Singer &s = *(Singer *)v.extra;
  if (s.off >= 0) return;
  s.off = 0;
  if (!sungNow || !s.words || s.words != words[v.ch].load(std::memory_order_acquire)) return;
  const EsWords &w = s.words->w;
  const int spare = sungDue - (s.tail + onsetOf(w, w.syllable[wordNext[v.ch] % w.syllables])) / SING_BLOCK;
  if (spare > 0) s.off = spare;
}
// Play stops: what has not begun stays unsung, what sounds ends now.
void Engine::singStop() {
  for (auto &v : voices) {
    if (!v.active || v.mode != MODE_VOICE) continue;
    Singer &s = *(Singer *)v.extra;
    if (s.wait > 0) v.active = false;
    else if (s.off > 0) s.off = 0;
  }
}
bool Engine::singWaits(Voice &v) {
  Singer &s = *(Singer *)v.extra;
  if (s.off > 0) s.off--;
  if (s.wait <= 0) return false;
  s.wait--;
  if (s.words != words[v.ch].load(std::memory_order_acquire)) v.active = false;
  return true;
}
uint8_t &Engine::singStage(Voice &v) { return ((Singer *)v.extra)->stage; }
bool Engine::singOver(const Voice &v) const { return ((const Singer *)v.extra)->over; }

// How loud each harmonic of `hz` is with the mouth between two shapes, `t` of the way; reached in STEP blocks.
static void look(Singer &s, const EsWords &w, const EsPart &p, float t, float hz, float shift) {
  const EsFrame &a = w.frame[p.a], &b = w.frame[p.b];
  auto mid = [t](float x, float y) { return x + (y - x) * t; };
  float sum[TONES + 1];
  int n = 1;
  for (float &x : sum) x = 0;
  const float per = 1.0f / hz, loud = p.gain * hz * (0.02f / 256.0f);
  for (int k = 0; k < 6; k++) {
    const float high = mid(a.height[k], b.height[k]) * (128.0f / 32768.0f), low = mid(a.width[k], b.width[k]) * 4;
    float f = mid(a.freq[k], b.freq[k]) * shift;
    if (high <= 0 || f <= 0 || low < 1) continue;
    if (k == 1 && f < hz) f = hz;              // on high notes the mouth opens as far as the note
    const float up = k < 3 ? mid(a.right[k], b.right[k]) * 4 : low;
    int h = (int)((f - low) * per) + 1;
    if (h < 1) h = 1;
    float at = h * hz;
    for (; at < f && h <= TONES; at += hz) sum[h++] += PEAK[(int)((f - at) * 256.0f / low) & 255] * high;
    if (up < 1) continue;
    for (; at < f + up && h <= TONES; at += hz) sum[h++] += PEAK[(int)((at - f) * 256.0f / up) & 255] * high;
    if (h > n) n = h;
  }
  const float bass = mid(a.height[1], b.height[1]) * (10 * 128.0f / 32768.0f), fall = hz * 0.001f;   // more below 1 kHz
  for (int h = 1; h <= TONES; h++) { const float x = 1.0f - (h - 1) * fall; if (x <= 0) break; sum[h] += bass * x; if (h >= n) n = h + 1; }
  if (n > TONES + 1) n = TONES + 1;
  while (n > 1 && (n - 1) * hz > 10400) n--;
  const float each = 1.0f / STEP;
  const int flip = (int)(890 * per);           // the harmonics above run the other way: lower peaks
  for (int h = 1; h < n || h <= s.tones; h++) {
    float x = 0;
    if (h < n) {
      const int tone = (int)(h * hz * (1.0f / 32.0f));
      x = sum[h] * sum[h] * w.tone[tone > 255 ? 255 : tone] * (loud / (256.0f * 8192.0f));
      if (h == 1) x *= 1.25f;
      if (h > flip) x = -x;
    }
    s.to[h] = (x - s.amp[h]) * each;
  }
  if (n - 1 > s.tones) s.tones = n - 1;
  for (int k = 0; k < 3; k++) {
    const float f = mid(a.freq[k + 6], b.freq[k + 6]) * shift, high = k < 2 ? mid(a.height[k + 6], b.height[k + 6]) * (128.0f / 16384.0f) : 0;
    s.hiTone[k] = (uint16_t)(f * per + 0.5f);
    const float x = f < 10400 ? high * high * 2.5f * per * 0.5f * 127.0f * loud : 0;
    s.hiTo[k] = (x - s.hiAmp[k]) * each;
  }
  s.window = 22050.0f * per * (1.0f / 103.0f);   // a cycle, in windows
}
static void fade(Singer &s, int blocks) {      // the voice stops
  for (int h = 1; h <= s.tones; h++) s.to[h] = -s.amp[h] / blocks;
  for (int k = 0; k < 3; k++) s.hiTo[k] = -s.hiAmp[k] / blocks;
}
static ENGINE_INLINE float recorded(const uint8_t *from, uint32_t i, bool wide) {
  return wide ? (float)(int16_t)(from[2 * i] | from[2 * i + 1] << 8) : (float)(int8_t)from[i];
}

void Engine::singBlock(Voice &v, const ChanCoefs &c, float base, float *x) {
  Singer &s = *(Singer *)v.extra;
  if (!s.words || s.words != words[v.ch].load(std::memory_order_acquire)) { s.over = true; return; }
  const EsWords &w = s.words->w;
  float y[SING_BLOCK];
  for (float &q : y) q = 0;
  const float hz = clamp(base * c.ratio[0] * sr, 30.0f, 2500.0f);

  // Along the syllable: which part, and how far into it.
  bool voiced = false;
  for (int i = 0; i < SING_BLOCK;) {
    if (s.part >= s.end) { if (!s.over) { s.over = true; fade(s, 2); s.step = 2; s.mix = nullptr; } break; }
    const EsPart &p = w.part[s.part];
    if (p.kind == ES_MIX) {
      s.mix = s.words->sounds + p.at; s.mixWide = p.wide; s.mixGain = p.gain; s.mixAt = 0; s.mixLeft = p.len; s.mixMax = p.max ? p.max : p.len;
      s.part++; s.at = 0;
      continue;
    }
    int n = p.len - s.at;
    if (n > SING_BLOCK - i) n = SING_BLOCK - i;
    if (s.part == s.holdPart && s.off != 0 && s.at + n > s.holdAt) {   // the vowel waits here for the key to come up
      n = s.holdAt > s.at ? s.holdAt - s.at : 0;
      if (n > SING_BLOCK - i) n = SING_BLOCK - i;
      if (!n) { s.holding = true; n = SING_BLOCK - i; s.at -= n; }
    }
    else s.holding = false;
    if (p.kind == ES_VOICE) {
      if (p.stop && s.at == 0) s.mix = nullptr;
      voiced = true;
      if (s.step == 0) {
        float t = (float)(s.at + (s.holding ? 0 : STEP * SING_BLOCK)) / p.len;
        look(s, w, p, t < 0 ? 0 : t > 1 ? 1 : t, hz, fastExp2(c.voShift));
        s.step = STEP;
      }
    } else {
      s.mix = nullptr;
      if (p.kind == ES_NOISE) for (int j = 0; j < n; j++) y[i + j] += recorded(s.words->sounds + p.at, s.at + j, p.wide) * p.gain;
    }
    s.at += n;
    i += n;
    if (s.at >= p.len) { s.part++; s.at = 0; if (s.step > 1 && p.kind == ES_VOICE) s.step = 1; }
  }
  if (!voiced && !s.over && s.tones && s.step == 0) { fade(s, 1); s.step = 1; }

  // The harmonics. `phase` is where in its cycle the note is.
  const uint32_t inc = (uint32_t)(hz * (4294967296.0f / 22050.0f)), from = s.phase;
  const bool moves = s.step > 0;
  for (int h = 1; h <= s.tones; h++) {
    float a = s.amp[h] * (1.0f / TAB_AMP);
    const float d = moves ? s.to[h] * (1.0f / (SING_BLOCK * TAB_AMP)) : 0;
    uint32_t ph = from * h;
    const uint32_t dp = inc * h;
    for (int i = 0; i < SING_BLOCK; i++) { a += d; y[i] += a * sineTab[ph >> 22]; ph += dp; }
    if (moves) s.amp[h] += s.to[h];
  }
  if (s.hiAmp[0] > 0 || s.hiAmp[1] > 0 || moves) {
    uint32_t ph = from;
    for (int i = 0; i < SING_BLOCK; i++, ph += inc) {
      const float off = fabsf((float)(int32_t)ph) * (s.window / 4294967296.0f);   // from the cycle's start, in windows
      if (off >= 0.5f) continue;
      const float in = 1.0f + sineTab[((uint32_t)(off * 4294967296.0f) + 0x40000000u) >> 22] * (1.0f / TAB_AMP);
      for (int k = 0; k < 2; k++) y[i] += s.hiAmp[k] * in * sineTab[(ph * s.hiTone[k]) >> 22] * (1.0f / TAB_AMP);
    }
    if (moves) for (int k = 0; k < 3; k++) s.hiAmp[k] += s.hiTo[k];
  }
  s.phase = from + inc * SING_BLOCK;
  if (s.step > 0 && --s.step == 0) {
    int n = s.tones;
    while (n > 0 && fabsf(s.amp[n]) < 0.01f) s.amp[n--] = 0;
    s.tones = (uint8_t)n;
  }
  if (s.mix && !s.holding) for (int i = 0; i < SING_BLOCK && s.mixLeft; i++, s.mixLeft--) {
    y[i] += recorded(s.mix, s.mixAt, s.mixWide) * s.mixGain;
    if (++s.mixAt >= s.mixMax) s.mixAt -= s.mixMax * 3 / 4;
  }

  // To the engine's rate, twice this one: every other sample from its four neighbours.
  float p0 = s.last[0], p1 = s.last[1], p2 = s.last[2];
  for (int i = 0; i < SING_BLOCK; i++) {
    const float now = y[i] * SING_GAIN;
    x[2 * i] = p1;
    x[2 * i + 1] = (9.0f * (p1 + p2) - p0 - now) * (1.0f / 16.0f);
    p0 = p1; p1 = p2; p2 = now;
  }
  s.last[0] = p0; s.last[1] = p1; s.last[2] = p2;
}
