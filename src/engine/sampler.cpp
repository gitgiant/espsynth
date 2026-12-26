// The Sampler mode: a sound from a WAV file played at the note's pitch, looped without clicks and, if it
// has a tempo, in time with the song (Engine::samplerSource); and the slots that hold the sounds (Engine::setSample). Also the imported wavetables.
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"

void Engine::setSample(int slot, int16_t *data, uint32_t len, float rate, float said) {
  if (slot < 0 || slot >= SAMPLE_SLOTS || (data && len < 2)) {
    if (data) engineBigFree(data);
    return;
  }
  Sample *s = data ? new Sample{data, len, rate, loopFind(data, len, rate, said), nullptr, 0} : nullptr;
  if (s) {
    s->hits = (SoundHit *)engineBigAlloc(HITS_MAX * sizeof(SoundHit));
    if (s->hits) s->hitCount = hitsFind(data, len, rate, s->hits);
  }
  swapSample(smp[slot], s);
}

void Engine::swapSample(std::atomic<Sample *> &at, Sample *s) {
  Sample *old = at.exchange(s, std::memory_order_acq_rel);
  if (!old) return;
  // A block that started before the exchange may still be reading the old sound; one that
  // starts after it sees that its voice's sound has gone and stops the voice.
  song.waitBlocks(2);
  engineBigFree(old->data);
  if (old->hits) engineBigFree(old->hits);
  delete old;
}

void Engine::setHit(int ch, int pad, int16_t *data, uint32_t len, float rate) {
  if (ch < 0 || ch >= NUM_CHANNELS || pad < 0 || pad >= KIT_PADS || (data && len < 64)) {
    if (data) engineBigFree(data);
    return;
  }
  Sample *s = nullptr;
  if (data) {
    int peak = 1;
    for (uint32_t i = 0; i < len; i++) if (const int a = data[i] < 0 ? -data[i] : data[i]; a > peak) peak = a;
    // From just before it is heard to where it no longer is; what is cut off at the end fades out.
    uint32_t from = 0, to = len;
    while (from < len - 64 && abs(data[from]) * 100 < peak) from++;
    from = from > 16 ? from - 16 : 0;
    while (to > from + 64 && abs(data[to - 1]) * 1000 < peak) to--;
    const uint32_t most = (uint32_t)(HIT_SECONDS * rate), fade = (uint32_t)(0.08f * rate);
    if (to - from > most) to = from + most;
    memmove(data, data + from, (to - from) * sizeof *data);
    len = to - from;
    const uint32_t tail = fade < len / 4 ? fade : len / 4;
    for (uint32_t i = 0; i < tail; i++) data[len - 1 - i] = (int16_t)(data[len - 1 - i] * (float)i / tail);
    // How loud: its loudest 50 ms, with the lows counted less, as the ear (and a small speaker) has it.
    const uint32_t win = (uint32_t)(0.05f * rate);
    const float k = 1.0f - expf(-6.2832f * 500.0f / rate);
    float low = 0, sum = 0, top = 1;
    for (uint32_t i = 0, n = 0; i < len; i++) {
      low += k * (data[i] - low);
      sum += (data[i] - low) * (data[i] - low);
      if (sum > top) top = sum;
      if (++n == win / 2) { n = 0; sum *= 0.5f; }              // the past counts half as much every 25 ms
    }
    const float loud = sqrtf(top / win) / 32768.0f, high = peak / 32768.0f;
    s = new Sample{data, len, rate, LoopInfo(), nullptr, 0, 0.1f / loud, 7.0f / high};
  }
  swapSample(hits[ch][pad], s);
}

void Engine::importTable(int user, const int16_t *cycles, int count, int len) {
  if (user < 0 || user >= WT_USER || count < 1 || len < 2 || len > 4096) return;
  float *work = (float *)engineBigAlloc(2562 * sizeof(float));
  if (!work) return;
  wavetableImport(tableData(user), tableGains(user), cycles, count, len, sineTab, TAB_AMP, work);
  engineBigFree(work);
}

void Engine::clearTable(int user) {
  if (user < 0 || user >= WT_USER) return;
  for (int i = 0; i < WT_FRAMES; i++) tableGains(user)[i] = 0;
  memset(tableData(user), 0, WT_FRAMES * WT_FRAME_LEN * sizeof(int16_t));
}

const Engine::Sample *Engine::sample(int slot) const {
  return slot >= 0 && slot < SAMPLE_SLOTS ? smp[slot].load(std::memory_order_acquire) : nullptr;
}

// ---- playing ----
// Where a voice is in its sound is counted as the way it has come since the note started ("way": samples of
// the sound, 32.32 fixed point), which goes on growing while a loop goes round. The way the *song* has come
// is counted beside it: a sound with a tempo follows that one, so it can never drift from the notes.
//
// Tempo, Speed: the sound is simply played as fast as the song goes, and its pitch moves with it.
// Tempo, Stretch: it plays at its own pitch and is put right at every sixteenth: just before one, playing
// moves (a short crossfade) to where that sixteenth is, so every hit lands on its beat, whole. When the song
// is the slower one, the sound gets to the next hit too early: then the end of the sixteenth is played
// again, from the place near there that fits best. At the sound's own tempo none of this happens and it
// comes out as it went in.
enum { LOOP_OFF, LOOP_ON, LOOP_BOTH, LOOP_AUTO };
enum { FIT_OFF, FIT_STRETCH, FIT_SPEED };
static const int CROSS_BLOCKS = 5, CROSS = CROSS_BLOCKS * Engine::BLOCK;   // a move's crossfade: 3.6 ms
static const float FIX = 4294967296.0f;

struct SamplePlay {
  uint64_t way, old, song;                     // the sound's way, that of what is being faded out, the song's
  uint32_t left;                               // samples of the crossfade still to come
  int32_t half;                                // the song's beat is 2^half of the sound's (170 bpm in a song at 85: -1); 99: not worked out
  uint32_t slice;                              // sixteenths passed
  bool ended;
  // The plan: worked out when a control moves, the tempo changes or the note starts.
  const void *of;
  uint32_t rev;
  uint64_t inc;                                // the engine's seqInc it was worked out for
  bool loops, both, fits;
  uint32_t from;                               // Start, in whole samples (the rest of it is below one sample)
  uint64_t start, first, round;                // Start; the way to the loop's end the first time; once round the loop
  uint64_t songStep, sixteenth;                // the song's way in a block; a sixteenth
  uint32_t fade, fadeIn;                       // samples
  float perFade, seam;                         // 1 / fade; the step at the loop's end that is smoothed out
  bool cut;                                    // one slice of the sound: from `start`, `first` long, for as long as it plays
  bool cross;                                  // there is enough sound before the loop to fade it in under the loop's end
};
static_assert(sizeof(SamplePlay) <= Engine::EXTRA_BYTES, "EXTRA_BYTES");

bool Engine::sampleLoops(const Voice &v) const {
  const ChanCoefs &c = cc[v.ch];
  if (c.smpSlice && c.smpLoop == LOOP_AUTO) return false;   // a slice plays once
  if (c.smpLoop != LOOP_AUTO) return c.smpLoop != LOOP_OFF;
  const Sample *s = soundOf(v);
  return s && s == v.smp && (s->loop.bpm > 0 || c.smpBeats);
}

// A note starts. `before`: the sound this voice was still playing, or nullptr.
void Engine::sampleStart(Voice &v, const Sample *before) {
  SamplePlay &q = *(SamplePlay *)v.extra;
  const bool cross = before && before == v.smp && !q.ended && q.of == v.smp;
  const uint64_t was = q.way;
  memset(&q, 0, sizeof q);
  q.half = 99;
  if (cross) { q.old = was; q.left = CROSS; }
}

// The cuts of a sound as a channel has it sliced; returns how many slices. at: SLICES_MAX + 1.
int Engine::sampleSlices(int how, float detail, int beats, const Sample *s, uint32_t *at) {
  LoopInfo loop = s->loop;
  if (beats) { loop.beats = beats; loop.bpm = beats * 60.0f * s->rate / s->len; }
  return slicesFind(s->hits, s->hitCount, s->len, s->rate, loop, how, detail, at);
}

int Engine::slices(int ch, uint32_t *at) const {
  const Sample *s = (int)getParam(ch, P_mode) == MODE_SAMPLER ? sample((int)getParam(ch, P_smpSlot)) : nullptr;
  return s ? sampleSlices((int)getParam(ch, P_smpSlice), getParam(ch, P_smpDetail), SAMPLE_BEATS[(int)getParam(ch, P_smpBeats) % 14], s, at) : 0;
}

float Engine::sliceTempo(int ch) const {
  const Sample *s = sample((int)getParam(ch, P_smpSlot));
  const int beats = SAMPLE_BEATS[(int)getParam(ch, P_smpBeats) % 14];
  return !s ? 0 : beats ? beats * 60.0f * s->rate / s->len : s->loop.bpm;
}

// A key of a sliced sound: from the root key up, each plays the next slice, at the sound's own pitch, to its
// end. It cuts off the slice before it, as in the sound itself; slices struck together sound together.
bool Engine::sliceStart(int ch, uint8_t key, uint8_t velocity, float fine) {
  const ChanCoefs &c = cc[ch];
  const Sample *s = smp[c.smpSlot].load(std::memory_order_acquire);
  const int n = key - c.smpKey;
  uint32_t at[SLICES_MAX + 1];
  if (!s || n < 0 || n >= sampleSlices(c.smpSlice, c.smpDetail, c.smpBeats, s, at)) return false;
  for (auto &x : voices)
    if (x.active && x.ch == ch && x.mode == MODE_SAMPLER && x.stage != CHOKE && (x.note == key || ((SamplePlay *)x.extra)->way >> 32 > s->rate * 0.01f)) { x.stage = CHOKE; x.note = 255; }
  Voice *v = startNote(ch, key, velocity, c.smpKey + fine);
  SamplePlay &q = *(SamplePlay *)v->extra;
  q.cut = true;
  q.left = 0;
  q.start = (uint64_t)at[n] << 32;
  q.first = (uint64_t)(at[n + 1] - at[n]) << 32;
  return true;
}

void Engine::samplePlan(Voice &v, const ChanCoefs &c) {
  SamplePlay &q = *(SamplePlay *)v.extra;
  const Sample *s = v.smp;
  const bool kit = v.mode == MODE_KIT;         // a drum: the whole sound, once, at its pad's tuning
  const uint64_t len = (uint64_t)s->len << 32, hadStart = q.start, one = 1ull << 32;
  const bool again = q.of == s;
  const double beats = kit ? 0 : c.smpBeats ? c.smpBeats : s->loop.beats;
  // Its length in beats; without Beats, what rings on after the loop's last beat does not count.
  const double beat = beats <= 0 ? 0 : c.smpBeats ? s->len / beats : s->rate * 60.0 / s->loop.bpm;
  q.of = s; q.rev = c.smpRev; q.inc = seqInc;
  q.loops = !kit && sampleLoops(v);
  q.both = q.loops && c.smpLoop == LOOP_BOTH;
  q.fits = beat > 0 && !kit && (q.cut ? c.smpFit == FIT_SPEED : c.smpFit != FIT_OFF);   // (a slice is short enough to be in time by its start)
  uint64_t a = kit ? 0 : (uint64_t)((double)c.smpStart * len), b = kit ? len : (uint64_t)((double)c.smpEnd * len);
  if (q.cut) { a = q.start; b = a + q.first; }
  else if (beat > 0 && (q.fits || q.loops) && beats * beat * 4294967296.0 < b) b = (uint64_t)(beats * beat * 4294967296.0);
  q.sixteenth = q.fits ? (uint64_t)(beat * (beat * 90 > s->rate * 60 ? 0.125 : 0.25) * 4294967296.0) : 0;   // under 90 bpm: thirty-seconds
  auto snap = [&](uint64_t x) { return q.fits && !q.cut ? (x + q.sixteenth / 2) / q.sixteenth * q.sixteenth : x; };   // Start, End and Loop from go to the nearest sixteenth
  a = snap(a); b = snap(b);
  const uint64_t least = q.fits && !q.cut ? q.sixteenth : 2 * one;
  if (b > len) b = q.fits && !q.cut ? len / q.sixteenth * q.sixteenth : len;
  if (b < least) b = least;
  if (a > b - least) a = b - least;
  uint64_t l = a + snap((uint64_t)((double)c.smpLoopAt * (b - a)));
  if (l > b - least) l = b - least;
  const uint64_t loop = b - l;
  q.start = a;
  q.from = (uint32_t)(a >> 32);
  q.first = b - a;
  q.round = q.both ? 2 * loop : loop;
  if (again && !q.fits && a != hadStart && q.way + hadStart >= a) q.way += hadStart - a;   // Start moved under a playing note: it plays on
  // The fades. A very short loop is one wave of a tone: it is left alone.
  uint32_t fade = kit ? 88 : (uint32_t)(c.smpFade * s->rate);
  const uint32_t quarter = (uint32_t)(loop >> 34);
  if (fade > quarter) fade = quarter;
  if (q.loops && (loop >> 32) < 256) fade = 0;
  q.fade = fade;
  q.fadeIn = a > 0 && !(q.cut && c.smpSlice == SLICE_HITS) ? fade : 0;   // from its very beginning, or a hit, a sound keeps its attack
  q.perFade = fade ? 1.0f / fade : 0;
  q.cross = fade && (l >> 32) > fade;
  const uint32_t e = (uint32_t)((b - 1) >> 32), k = (uint32_t)(l >> 32);
  q.seam = q.loops && !q.both && !q.cross && e > 1 ? 2.0f * s->data[e] - s->data[e - 1] - s->data[k] : 0;
  if (!q.fits) return;
  // The song's way: the tempo in the sound's samples. Half or double time, if that is nearer.
  double step = seqInc * (beat / Song::TPQ);
  if (q.half == 99) {
    q.half = 0;
    const double natural = BLOCK * 4294967296.0 * s->rate * invSr;
    if (!c.smpBeats && step > 0) {
      while (step * exp2(q.half) > natural * 1.42 && q.half > -3) q.half--;
      while (step * exp2(q.half) < natural * 0.705 && q.half < 3) q.half++;
    }
  }
  q.songStep = (uint64_t)(step * exp2(q.half));
}

// (Not in internal RAM, which is short, as this and sampleLike run seldom.)
// The sound between two of its samples, anywhere on its way: round the loop, and with the fades.
static __attribute__((noinline)) float sampleAt(const SamplePlay &q, const int16_t *d, uint32_t len, uint64_t way) {
  uint64_t at;
  bool back = false, round = false;
  if (way < q.first) at = way;
  else if (!q.loops) return 0;
  else {
    uint64_t w = way - q.first;                // (kept below a few times round by samplerSource)
    while (w >= q.round) w -= q.round;
    round = true;
    const uint64_t start = q.first - (q.both ? q.round / 2 : q.round);
    if (q.both && w < q.round / 2) { back = true; at = q.first - w; if (at) at--; }
    else at = start + (q.both ? w - q.round / 2 : w);
  }
  auto read = [&](uint64_t x) {
    x += q.start;
    uint32_t k = (uint32_t)(x >> 32), n = k + 1;
    if (k >= len) k = len - 1;
    if (n >= len) n = q.loops && !q.both ? (uint32_t)((q.start + q.first - q.round) >> 32) : len - 1;
    const float x0 = d[k];
    return x0 + (d[n] - x0) * ((uint32_t)x * (1.0f / FIX));
  };
  float y = read(at);
  if (!q.fade) return y;
  if (way < (uint64_t)q.fadeIn << 32) y *= (float)(uint32_t)(way >> 16) * (1.0f / 65536.0f) * q.perFade;
  if (back || q.both) return y;
  const uint64_t left = q.first - at;
  if (left < (uint64_t)q.fade << 32) {         // the end is near: fade out, or over to what leads up to the loop's start
    const float g = (float)(uint32_t)(left >> 16) * (1.0f / 65536.0f) * q.perFade;
    if (!q.loops) y *= g;
    else if (q.cross) y = y * g + read(at - q.round) * (1.0f - g);   // (at - round may wrap below 0; Start brings it back)
  }
  if (round && !q.cross) {
    const uint64_t in = at - (q.first - q.round);
    if (in < (uint64_t)q.fade << 32) { const float g = 1.0f - (float)(uint32_t)(in >> 16) * (1.0f / 65536.0f) * q.perFade; y += q.seam * g * g; }
  }
  return y;
}

// Adds one block of the sound to out, from `way` on, its gain moving in a straight line.
static ENGINE_HOT void sampleRun(const SamplePlay &q, const int16_t *d, uint32_t len, uint64_t way, uint64_t step, float *out, float g, float dg) {
  uint64_t at = way, end = q.first;
  if (q.loops && !q.both && at >= q.first) { do at -= q.round; while (at >= q.first); if (!q.cross && at < q.first - q.round + ((uint64_t)q.fade << 32)) end = 0; }
  const uint64_t last = at + step * Engine::BLOCK, room = ((uint64_t)q.fade + 2) << 32;
  if (last + room < end && way >= (uint64_t)q.fadeIn << 32) {   // nowhere near an end or a fade: nearly always
    at += q.start;
    for (int i = 0; i < Engine::BLOCK; i++) {
      const uint32_t k = (uint32_t)(at >> 32);
      const float x0 = d[k], x1 = d[k + 1];
      out[i] += (x0 + (x1 - x0) * ((uint32_t)at * (1.0f / FIX))) * g;
      g += dg;
      at += step;
    }
    return;
  }
  for (int i = 0; i < Engine::BLOCK; i++) { out[i] += sampleAt(q, d, len, way) * g; g += dg; way += step; }
}

// Of the places near `way`, the one from where the sound goes on most like it does from `now`.
static __attribute__((noinline)) uint64_t sampleLike(const SamplePlay &q, const int16_t *d, uint32_t len, uint64_t now, uint64_t way) {
  const int POINTS = 20, STRIDE = 8, REACH = 160;
  auto index = [&](uint64_t w) { while (w >= q.first && q.loops && !q.both) w -= q.round; return (int64_t)((w + q.start) >> 32); };
  const int64_t a = index(now), b = index(way);
  if (q.both || a + POINTS * STRIDE >= len || b < REACH || b + REACH + POINTS * STRIDE >= len) return way;
  int32_t best = INT32_MAX;
  int shift = 0;
  for (int s = -REACH; s <= REACH; s += STRIDE) {
    int32_t sum = 0;
    for (int i = 0; i < POINTS * STRIDE; i += STRIDE) { const int32_t x = d[a + i] - d[b + s + i]; sum += x < 0 ? -x : x; }
    if (sum < best) { best = sum; shift = s; }
  }
  return way + (uint64_t)((int64_t)shift * (1ll << 32));
}

ENGINE_HOT void Engine::samplerSource(Voice &v, const ChanCoefs &c, float base, float *tmp) {
  const Sample *s = soundOf(v);
  if (!s || s != v.smp) { v.stage = CHOKE; return; }       // the slot was emptied or given a new sound
  SamplePlay &q = *(SamplePlay *)v.extra;
  if (q.of != s || q.rev != c.smpRev || (q.fits && q.inc != seqInc)) samplePlan(v, c);
  if (q.ended) { v.stage = CHOKE; return; }
  const int16_t *d = s->data;
  float f = base * (v.mode == MODE_KIT ? kitScale : c.smpScale) * s->rate;
  if (f > 64.0f) f = 64.0f;
  // At the root key the step is exactly one sample, so the sound comes out as it went in.
  const uint32_t whole = (uint32_t)f;
  uint64_t step = fabsf(f - 1.0f) < 1e-6f ? (1ull << 32) : (uint64_t)whole << 32 | (uint32_t)((f - (float)whole) * 4294967040.0f);
  if (q.fits && c.smpFit == FIT_SPEED) { step = q.songStep / BLOCK; q.way = q.song; }
  else if (q.fits && step) {
    uint64_t next = (uint64_t)(q.slice + 1) * q.sixteenth;
    while (q.song >= next) { q.slice++; next += q.sixteenth; }               // (the tempo jumped)
    if (next - q.song <= q.songStep * CROSS_BLOCKS) {                        // a sixteenth is about to start
      const float blocks = (float)(uint32_t)((next - q.song) >> 16) / (float)(uint32_t)(q.songStep >> 16);
      const uint64_t lead = (uint64_t)(uint32_t)(blocks * BLOCK * 256.0f) * (step >> 8);
      const uint64_t to = next > lead ? next - lead : 0;
      const int64_t off = (int64_t)(q.way - to), most = (int64_t)(uint32_t)(s->rate * 0.0015f) << 32;
      if (off > most || off < -most) { q.old = q.way; q.left = CROSS; q.way = to; }
      q.slice++;
    } else if (!q.left && q.way + 2 * CROSS * step > next) {                 // the next hit would come too early
      // How far back: what is missing until then, so that no more is heard twice than has to be.
      const uint64_t begin = next - q.sixteenth, half = q.sixteenth / 2, least = 2 * CROSS * step;
      const uint64_t to = q.way + (uint64_t)((float)(uint32_t)((next - q.song) >> 16) / (float)(uint32_t)(q.songStep >> 16) * BLOCK * 256.0f) * (step >> 8);
      uint64_t back = to > next ? to - next + CROSS * step : least;
      if (back < least) back = least;
      if (back > half) back = half;
      if (to > next + ((uint64_t)(uint32_t)(s->rate * 0.0015f) << 32) && q.way > begin + back) { q.old = q.way; q.left = CROSS; q.way = sampleLike(q, d, s->len, q.way, q.way - back); }
    }
  }
  const float unit = 1.0f / 32768.0f;
  if (q.left) {
    const float g = q.left * (unit / CROSS), dg = -unit / CROSS;
    sampleRun(q, d, s->len, q.old, step, tmp, g, dg);
    sampleRun(q, d, s->len, q.way, step, tmp, unit - g, -dg);
    q.old += step * BLOCK;
    q.left -= BLOCK;
  } else sampleRun(q, d, s->len, q.way, step, tmp, unit, 0);
  q.way += step * BLOCK;
  q.song += q.songStep;
  if (!q.loops) {
    if (q.way >= q.first && !q.left && (!q.fits || q.song >= q.first)) { q.ended = true; }   // silent from here
  } else if (!q.fits) {                        // back by whole rounds, so that the way never gets long
    if (q.way >= q.first + 2 * q.round && !q.left) q.way -= (q.way - q.first) / q.round * q.round;
  } else if (q.song >= q.first + 4 * q.round && !q.left && (q.cut || q.round % q.sixteenth == 0)) {
    const uint64_t rounds = 3 * q.round;
    if (q.way >= q.first + rounds) { q.way -= rounds; q.song -= rounds; q.slice -= (uint32_t)(rounds / q.sixteenth); }
  }
}
