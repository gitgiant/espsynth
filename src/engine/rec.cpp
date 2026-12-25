// Recording live playing into the song (see rec.h). Control thread.
#include "rec.h"
#include "platform.h"
#include <math.h>
#include <string.h>
#include <algorithm>

static const int64_t HALF = 1ll << 31;        // half a tick, in 32.32
static inline int64_t nearestTick(uint64_t pos) { return (int64_t)((pos + HALF) >> 32); }

void Recorder::init(Engine *e, Out *o) { eng = e; out = o; big = &engineBig<Big>(); }

// The song's changes made while this lives are one undo step (History).
struct StepTag {
  Song &s;
  StepTag(Song &song, uint32_t tag) : s(song) { s.watchTag = tag; }
  ~StepTag() { s.watchTag = 0; }
};

int Recorder::gridTicks(int setting) {
  static const uint8_t T[] = {0, Song::TPQ, Song::TPQ / 2, Song::TPQ / 3, Song::TPQ / 4, Song::TPQ / 6, Song::TPQ / 8};
  return setting > 0 && setting < (int)sizeof(T) ? T[setting] : 0;
}
int64_t Recorder::onGrid(uint64_t pos) const {
  const int64_t g = gridTicks((int)eng->getParam(0, P_recGrid));
  if (!g) return nearestTick(pos);
  return (int64_t)((pos + ((uint64_t)g << 31)) / ((uint64_t)g << 32)) * g;
}

void Recorder::arm(bool on) {
  isArmed = on;
  eng->setMetronome(on);
  update();
  momentary = closing = false;                 // after update(): the take that ended was still one step
}

void Recorder::press(int64_t now) {
  if (closing) arm(false);                     // the last one's notes still ring: this is a new take
  Engine::SeqClock c;
  eng->seqClock(c);
  pressed = true;
  pressArmed = isArmed;
  pressPlaying = c.on;
  pressAt = now;
  used = false;
  if (isArmed || !c.on) return;
  isArmed = momentary = true;                  // no metronome: it may be for a few notes only
  update();
  // A note struck together with it, or a moment before, and still held, belongs to it.
  Where w;
  if (!take || dead || !where(now, w) || w.counting) return;
  const int64_t loop = (int64_t)(c.len - c.start), near = (int64_t)c.inc * TOGETHER / Engine::BLOCK;
  for (uint32_t i = playedN > PLAYED ? playedN - PLAYED : 0; i < playedN && heldN < HELD; i++) {
    Played &p = big->played[i % PLAYED];
    if (p.len || !p.free || p.run != run || p.song != songTake || (!songTake && p.pat != pattern)) continue;
    if ((songTake ? 0 : (w.pass - p.pass) * loop) + (int64_t)w.pos - (int64_t)p.pos > near) continue;
    if (songTake && p.pos >> 32 < clipStart) continue;
    p.free = false;
    hold(p.ch, p.key, p.vel, p.pos, p.pass);
  }
}

void Recorder::letGo(int64_t now) {
  if (!pressed) return;
  pressed = false;
  const bool latch = now - pressAt < LATCH;
  if (pressArmed) { if (isArmed) arm(false); return; }
  if (!pressPlaying) { if (latch) arm(true); return; }
  if (!momentary) return;                      // switched since by something else
  Engine::SeqClock c;
  eng->seqClock(c);
  if (!used && latch && c.on) arm(true);
  else if (heldN) { closing = true; closeAt = now; }
  else arm(false);
}

// The position heard at `sample`, from the sequencer's clock: in the pattern (or the song) and
// which time round the loop. During a count-in: where play will start, and how far before it.
bool Recorder::where(int64_t sample, Where &w) {
  Engine::SeqClock c;
  eng->seqClock(c);
  if (!c.on || !c.inc || !c.len) return false;
  int64_t t = (int64_t)c.total + (int64_t)c.inc * (sample - (int64_t)c.sample) / Engine::BLOCK;   // ticks since play started
  if (t < 0) t = 0;
  w.counting = c.countEnd && t < (int64_t)c.countEnd;
  w.early = w.counting ? (int64_t)c.countEnd - t : 0;
  if (w.counting) t = c.countEnd;
  // The position only moves once the count-in is over.
  const int64_t ref = std::max((int64_t)c.total, (int64_t)c.countEnd);
  int64_t p = Engine::swingMove((int64_t)c.pos, t - ref, c.swing);   // swing: the position does not move evenly
  int32_t pass = c.loops;
  const int64_t L = (int64_t)c.len, S = (int64_t)c.start;
  loopS = c.song ? 0 : (uint32_t)(c.start >> 32); loopE = c.song ? 0 : (uint32_t)(c.len >> 32);
  while (p >= L) { p -= L - S; pass++; }
  while (p < S && pass > 0) { p += L - S; pass--; }
  if (p < 0) p = 0;
  w.pos = (uint64_t)p;
  w.pass = pass;
  return true;
}

void Recorder::update() {
  Engine::SeqClock c;
  eng->seqClock(c);
  if (c.on && !wasOn) run++;
  wasOn = c.on;
  if (take && (!isArmed || !c.on || c.song != songTake || (!songTake && c.pat != pattern))) endTake();
  if (!take && isArmed && c.on) startTake(c);
}

void Recorder::poll(int64_t now) {
  Where w;
  release(false);
  const bool on = take && where(now, w);
  if (on && !w.counting) { lastPos = w.pos; lastPass = w.pass; }
  if (closing && (!heldN || now - closeAt > RING)) arm(false);
  update();
  if (!take) return;
  if (songTake && !dead && on && !w.counting) {
    const uint32_t at = (uint32_t)(w.pos >> 32);
    const StepTag step(eng->song, tag());
    if (at + Song::BAR / 4 >= clipStart + clipLen && clipLen + Song::BAR <= Song::maxBars() * Song::BAR) growClip(clipLen + Song::BAR);
  }
  if (now - sentAt >= 4410 || now < sentAt) { sentAt = now; sendAutos(); }
}

void Recorder::sendAutos() {
  for (int i = 0; i < autoN; i++)
    if (autos[i].dirty) { autos[i].dirty = false; out->automation(autos[i].index); }
}

// The first track with no clip in [from, to), or (onwards) none ending after `from`; -1 if none.
int Recorder::freeTrack(uint32_t from, uint32_t to, bool onwards) const {
  const Song::List &l = eng->song.list();
  for (int t = 0; t < Song::TRACKS; t++) {
    bool used = false;
    for (int i = 0; i < l.count && !used; i++) {
      const Clip &c = l.clips[i];
      used = c.track == t && c.start + c.len > from && (onwards || c.start < to);
    }
    if (!used) return t;
  }
  return -1;
}

void Recorder::startTake(const Engine::SeqClock &c) {
  take = true;
  dead = told = false;
  songTake = c.song;
  pattern = c.pat;
  takes++;
  curPass = INT32_MIN;                         // the first note starts a group of its own
  heldN = autoN = 0;
  autoPlaced = false;
  lastEnd = 0;
  lastPos = c.pos;
  lastPass = c.loops;
  if (!songTake) return;
  const StepTag step(eng->song, tag());
  if (!newPattern((uint32_t)(c.pos >> 32) / Song::BAR * Song::BAR)) { dead = true; return; }   // the bar it starts in (a count-in has not moved it yet)
  eng->setSongRecording(true);
  growClip(Song::BAR);
}

// Song mode: an empty pattern that no clip plays, and room for a clip of it from `start` on.
bool Recorder::newPattern(uint32_t start) {
  const Song &s = eng->song;
  const Song::List &l = s.list();
  int p = -1;
  for (int i = 0; i < Song::PATTERNS && p < 0; i++) {
    bool used = s.get(i).count != 0;
    for (int k = 0; k < l.count && !used; k++) used = l.clips[k].kind == CLIP_PATTERN && l.clips[k].index == i;
    for (int k = 0; k < waitingN && !used; k++) used = big->waiting[k].pattern == i;
    if (!used) p = i;
  }
  if (p < 0) { say("Recording: no empty pattern left for the take"); return false; }
  int t = freeTrack(start, 0, true);
  if (t < 0) t = freeTrack(start, start + Song::BAR, false);
  if (t < 0) { say("Recording: no free track"); return false; }
  pattern = p;
  clipStart = start;
  clipTrack = t;
  clipLen = 0;
  return true;
}

void Recorder::endTake() {
  while (heldN) finish(heldN - 1, lastPos, lastPass);   // notes still held end where it stopped
  if (songTake && !dead) {
    const StepTag step(eng->song, tag());
    if (!lastEnd && !autoN) {                  // nothing recorded: take the clip away again
      Song::ClipOp op{0, {clipStart, (uint16_t)clipLen, 0, clipTrack, CLIP_PATTERN, (uint8_t)pattern, 0}};
      eng->song.editList(&op, 1);
      out->clips(&op, 1);
      eng->song.setLength(pattern, 1);
      out->length(pattern);
    } else {                                   // cut to the bars that have something in them
      growClip(std::max<uint32_t>(1, (lastEnd + Song::BAR - 1) / Song::BAR) * Song::BAR);
    }
    eng->setSongRecording(false);
  }
  sendAutos();
  Engine::SeqClock c;
  eng->seqClock(c);
  if (!c.on) release(true);                    // nothing plays them twice now
  eng->setAutoSkip(0);
  take = false;
}

// Song mode: the take's clip (and its automations' clips) made `len` ticks long.
void Recorder::growClip(uint32_t len) {
  Song::ClipOp ops[1 + TAKE_AUTOS];
  int n = 0;
  ops[n++] = {1, {clipStart, (uint16_t)len, 0, clipTrack, CLIP_PATTERN, (uint8_t)pattern, 0}};
  for (int i = 0; i < autoN; i++) {
    ops[n++] = {1, {clipStart, (uint16_t)len, 0, autos[i].track, CLIP_AUTO, autos[i].index, 0}};
    static auto &a = engineBig<Song::Auto>();
    a = eng->song.getAuto(autos[i].index);
    a.len = len;
    if (eng->song.setAuto(autos[i].index, a)) autos[i].dirty = true;
  }
  eng->song.editList(ops, n);
  out->clips(ops, n);
  clipLen = len;
  eng->song.setLength(pattern, len / Song::BAR);
  out->length(pattern);
}

void Recorder::noteOn(int ch, int key, int vel, int64_t sample) {
  update();
  Where w;
  if (ch < 0 || ch >= Engine::NUM_CHANNELS || !where(sample, w)) return;
  if (!w.counting) {
    Engine::SeqClock c;
    eng->seqClock(c);
    big->played[playedN++ % PLAYED] = {w.pos, w.pass, 0, run, (uint8_t)ch, (uint8_t)key, (uint8_t)vel, c.pat, c.song, !take || dead || closing};
  }
  if (!take || dead || closing) return;
  if (w.counting && w.early > ((int64_t)EARLY << 32)) return;   // too early in the count-in: not recorded
  for (int h = 0; h < heldN; h++)
    if (held[h].ch == ch && held[h].key == key) { finish(h, w.pos, w.pass); break; }
  if (heldN == HELD) return;
  hold(ch, key, vel, w.pos, w.pass);
}

void Recorder::hold(int ch, int key, int vel, uint64_t pos, int32_t pass) {
  if (pass != curPass) { curPass = pass; group++; }   // a new pass (or take): a new undo step
  used = true;
  held[heldN++] = {(uint8_t)ch, (uint8_t)key, (uint8_t)vel, group, pos, pass};
}

// Ticks from one place to another, loops counted.
static int64_t ticksBetween(uint64_t from, int32_t pass, uint64_t to, int32_t toPass, int64_t loop) {
  return ((toPass - pass) * (loop << 32) + (int64_t)to - (int64_t)from + HALF) >> 32;
}

void Recorder::noteOff(int ch, int key, int64_t sample) {
  update();
  for (uint32_t i = playedN; i-- > 0 && playedN - i <= PLAYED;) {
    Played &p = big->played[i % PLAYED];
    if (p.len || p.ch != ch || p.key != key) continue;
    Where w;
    Engine::SeqClock c;
    eng->seqClock(c);
    const bool on = p.run == run && where(sample, w);
    p.len = on ? (uint32_t)std::min<int64_t>(65535, std::max<int64_t>(1, ticksBetween(p.pos, p.pass, w.pos, w.pass, (int64_t)(c.len - c.start) >> 32))) : Song::TPQ / 4;
    break;
  }
  int h = 0;
  while (h < heldN && !(held[h].ch == ch && held[h].key == key)) h++;
  if (h == heldN) return;
  Where w;
  if (!where(sample, w)) { w.pos = lastPos; w.pass = lastPass; }
  finish(h, w.pos, w.pass);
}

// A note let go: into the pattern. In Pattern mode a note held over the loop's end is cut there and
// goes on as a new note from the start (at most a whole loop in all).
void Recorder::finish(int h, uint64_t endPos, int32_t endPass) {
  const Held n = held[h];
  held[h] = held[--heldN];
  SeqNote notes[2];
  int count = 0;
  int64_t s = onGrid(n.pos), at;               // at: that place, loops counted, as in the sequencer's clock
  int32_t exact8;
  auto make = [&](int64_t start, int64_t len) {
    notes[count++] = {(uint16_t)start, (uint16_t)len, n.ch, n.key, n.vel, 0, 0, 0};
  };
  if (!songTake) {
    // The loop runs over [S, E): the pattern, or its loop region (as where() last saw it).
    const int64_t P = eng->song.get(pattern).len;
    int64_t S = 0, E = P;
    if (loopE && loopE <= P && loopS < loopE) { S = loopS; E = loopE; }
    const int64_t L = E - S;
    if (L <= 0) return;
    const int64_t Lq = L << 32;
    const int64_t from = (int64_t)n.pass * Lq + (int64_t)n.pos, to = (int64_t)endPass * Lq + (int64_t)endPos;
    int64_t dur = (to - from + HALF) >> 32;
    dur = std::max<int64_t>(1, std::min(dur, L));
    exact8 = (int32_t)(n.pos >> 24);
    at = n.pass * L + s;
    if (s >= E) { s = S; at = (n.pass + 1) * L + S; exact8 -= (int32_t)(L << 8); }   // the loop's end is its start
    if (s < S) s = S;
    const int64_t first = std::min(dur, E - s);
    make(s, first);
    if (dur > first && s > S) make(S, std::min(dur - first, s - S));
  } else {
    at = s;
    s -= clipStart;
    exact8 = (int32_t)(n.pos >> 24) - (int32_t)(clipStart << 8);
    const int64_t room = (int64_t)Song::maxBars() * Song::BAR - s;
    if (s < 0 || room <= 0) return;
    int64_t dur = ((int64_t)endPos - (int64_t)n.pos + HALF) >> 32;
    dur = std::max<int64_t>(1, std::min(dur, std::min<int64_t>(room, 65535)));
    make(s, dur);
    lastEnd = std::max(lastEnd, (uint32_t)(s + dur));
  }
  // Played before its place on the grid, and the sequencer (which is ahead of what is heard) not there yet: it waits.
  Engine::SeqClock c;
  eng->seqClock(c);
  const int64_t L = (int64_t)(c.len - c.start);
  if (c.on && !(!songTake && c.pat != pattern) && (songTake ? 0 : c.loops * L) + (int64_t)c.pos <= at << 32) {
    if (waitingN == HELD) release(true);
    Waiting &w = big->waiting[waitingN++];
    w = {(uint8_t)pattern, (uint8_t)count, songTake, n.group, exact8, tag(n.group), at, {}};
    memcpy(w.n, notes, sizeof(w.n));
    return;
  }
  const StepTag step(eng->song, tag(n.group));
  put(pattern, n.group, exact8, notes, count);
}

void Recorder::put(int to, uint16_t g, int32_t exact8, const SeqNote *n, int count) {
  Song::Op ops[NOTES];
  for (int i = 0; i < count; i++) ops[i] = {1, n[i]};
  if (!eng->song.edit(to, ops, count)) { say("Recording: the pattern is full"); return; }
  out->notes(to, g, exact8, n, count);
}

void Recorder::release(bool all) {
  if (!waitingN) return;
  Engine::SeqClock c;
  eng->seqClock(c);
  int kept = 0;
  for (int i = 0; i < waitingN; i++) {
    const Waiting w = big->waiting[i];
    const int64_t is = (w.song ? 0 : c.loops * (int64_t)(c.len - c.start)) + (int64_t)c.pos;
    if (!all && c.on && c.song == w.song && (w.song || c.pat == w.pattern) && is <= w.at << 32 && (w.at << 32) - is < (int64_t)Song::TPQ << 32) {
      big->waiting[kept++] = w;
      continue;
    }
    const StepTag step(eng->song, w.tag);
    put(w.pattern, w.group, w.exact8, w.n, w.count);
  }
  waitingN = kept;
}

void Recorder::settle() {
  if (take && songTake) arm(false);
  else if (take) endTake();
  release(true);
}

int Recorder::keep(int64_t sampleNow, int &into) {
  told = false;
  update();
  if (take && !dead) { say("Already recording"); return -1; }
  // The last note no take has, and what belongs with it.
  const uint32_t first = playedN > PLAYED ? playedN - PLAYED : 0;
  auto at = [&](uint32_t i) -> Played & { return big->played[i % PLAYED]; };
  uint32_t last = playedN;
  while (last > first && !(at(last - 1).free && at(last - 1).run == run)) last--;
  if (last-- == first) return 0;
  const Played ref = at(last);
  Engine::SeqClock c;
  eng->seqClock(c);
  Where now;
  const bool on = c.on && where(sampleNow, now);
  const int64_t P = eng->song.get(ref.pat).len;
  int64_t S = 0, E = P;                        // Pattern mode: the loop, as it is now
  if (!ref.song && c.on && c.pat == ref.pat && !c.song) { S = (int64_t)(c.start >> 32); E = std::min(P, (int64_t)(c.len >> 32)); }
  const int64_t L = E - S;
  if (L <= 0) return 0;
  uint32_t from = last;
  int64_t start = (int64_t)ref.pos;            // Song mode: the first note's place so far
  for (uint32_t i = last; i-- > first;) {
    const Played &p = at(i);
    if (!p.free || p.run != ref.run || p.song != ref.song || (!ref.song && p.pat != ref.pat)) break;
    if (ref.song) {
      const int64_t gap = start - (int64_t)p.pos - ((int64_t)p.len << 32);
      if (p.pass != ref.pass || (int64_t)p.pos > start || gap > (int64_t)(2 * Song::BAR) << 32) break;
      if ((int64_t)ref.pos - (int64_t)p.pos > (int64_t)((Song::maxBars() - 1) * Song::BAR) << 32) break;
      start = (int64_t)p.pos;
    } else if ((ref.pass - p.pass) * (L << 32) + (int64_t)ref.pos - (int64_t)p.pos >= L << 32) break;
    from = i;
  }
  takes++;
  group++;
  const StepTag step(eng->song, tag());
  into = ref.pat;
  uint32_t end = 0;
  const uint32_t bar = (uint32_t)(start >> 32) / Song::BAR * Song::BAR;
  if (ref.song) {
    if (!newPattern(bar)) return -1;
    into = pattern;
    autoN = 0;
  }
  static auto &ops = engineBig<Song::Op[PLAYED + 1]>();
  int n = 0;
  for (uint32_t i = from; i <= last; i++) {
    Played &p = at(i);
    int64_t s = onGrid(p.pos), len = p.len;
    if (!len) len = on ? std::max<int64_t>(1, ticksBetween(p.pos, p.pass, now.pos, now.pass, L)) : Song::TPQ / 4;   // still held
    if (ref.song) {
      s = std::max<int64_t>(0, s - bar);
      len = std::min<int64_t>(len, Song::maxBars() * Song::BAR - s);
      end = std::max<uint32_t>(end, s + 1);
    } else {
      if (s >= E || s < S) s = S;
      len = std::min(len, E - s);
    }
    if (len < 1) continue;
    p.free = false;
    ops[n++] = {1, {(uint16_t)s, (uint16_t)len, p.ch, p.key, p.vel, 0, 0, 0}};
  }
  if (!n) return 0;
  for (uint32_t i = first; i < last; i++) at(i).free = false;   // the ones before are let go: the next keep() is of what comes now
  if (ref.song) growClip((end + Song::BAR - 1) / Song::BAR * Song::BAR);
  if (!eng->song.edit(into, ops, n)) { say("Recording: the pattern is full"); return -1; }
  for (int i = 0; i < n; i += NOTES) {
    SeqNote some[NOTES];
    const int k = std::min<int>(NOTES, n - i);
    for (int j = 0; j < k; j++) some[j] = ops[i + j].n;
    out->notes(into, group, some[0].start << 8, some, k);
  }
  return n;
}

void Recorder::param(int ch, int id, float value, int64_t sample) {
  update();
  if (!take || dead || closing || id < 0 || id >= PARAM_COUNT || ch < 0 || ch >= Engine::STRIPS) return;
  Where w;
  if (!where(sample, w) || w.counting) return;
  const ParamInfo &p = PARAM_INFO[id];
  if (p.scope == PS_GLOBAL) ch = 0;
  const StepTag step(eng->song, tag());
  int a = 0;
  while (a < autoN && !(autos[a].ch == ch && autos[a].id == id)) a++;
  if (a == autoN && (a = newAuto(ch, id)) < 0) return;
  used = true;
  autoPoint(a, w.pos, w.pass, p.curve == PC_ENUM ? (p.hi > 0 ? value / p.hi : 0) : value);
}

// A knob's first move in a take: an empty automation (one no clip plays) and a clip for it.
int Recorder::newAuto(int ch, int id) {
  if (autoN == TAKE_AUTOS) { say("Recording: at most 8 knobs a take"); return -1; }
  Song &s = eng->song;
  int index = -1;
  for (int i = 0; i < Song::AUTOS && index < 0; i++) {
    bool used = s.getAuto(i).count != 0;
    const Song::List &l = s.list();
    for (int k = 0; k < l.count && !used; k++) used = l.clips[k].kind == CLIP_AUTO && l.clips[k].index == i;
    for (int k = 0; k < autoN && !used; k++) used = autos[k].index == i;
    if (!used) index = i;
  }
  if (index < 0) { say("Recording: all 32 automations are in use"); return -1; }
  uint32_t start, len;
  if (songTake) {
    start = clipStart;
    len = clipLen;
  } else {
    len = s.get(pattern).len;
    if (!autoPlaced) {
      // Under the pattern's first clip (the one Pattern mode plays automations by); if it has none, a
      // clip of it at the song's end.
      const Song::List &l = s.list();
      int k = 0;
      while (k < l.count && !(l.clips[k].kind == CLIP_PATTERN && l.clips[k].index == pattern &&
                              !(l.clips[k].flags & CLIP_MUTED) && !(l.mute >> l.clips[k].track & 1))) k++;
      if (k < l.count) {
        autoStart = l.clips[k].start;
        autoOffset = l.clips[k].offset;
      } else {
        autoStart = l.end;
        autoOffset = 0;
        const int t = freeTrack(autoStart, autoStart + len, false);
        if (t < 0 || autoStart + len > Song::MAX_SONG) { say("Recording: no room on the playlist for the knob"); return -1; }
        Song::ClipOp op{1, {autoStart, (uint16_t)len, 0, (uint8_t)t, CLIP_PATTERN, (uint8_t)pattern, 0}};
        s.editList(&op, 1);
        out->clips(&op, 1);
      }
      autoPlaced = true;
    }
    start = autoStart;
  }
  const int t = freeTrack(start, start + len, false);
  if (t < 0) { say("Recording: no free track for the knob"); return -1; }
  static auto &a = engineBig<Song::Auto>();
  a.ch = ch;
  a.param = id;
  a.len = len;
  a.count = 0;
  if (!s.setAuto(index, a)) return -1;
  Song::ClipOp op{1, {start, (uint16_t)len, 0, (uint8_t)t, CLIP_AUTO, (uint8_t)index, 0}};
  s.editList(&op, 1);
  out->clips(&op, 1);
  autos[autoN] = {(uint8_t)ch, (uint8_t)id, (uint8_t)index, (uint8_t)t, INT32_MIN, -1, true};
  uint32_t skip = 0;
  for (int i = 0; i <= autoN; i++) skip |= 1u << autos[i].index;
  eng->setAutoSkip(skip);                      // what is being recorded is not played back meanwhile
  return autoN++;
}

// A knob's value at a position. Points are at least 12 ticks (an eighth of a beat) apart: a move
// sooner than that changes the last point. A later pass writes over what an earlier one left
// between its own points.
void Recorder::autoPoint(int k, uint64_t pos, int32_t pass, float v) {
  RecAuto &r = autos[k];
  static auto &a = engineBig<Song::Auto>();
  a = eng->song.getAuto(r.index);
  if (!a.len) return;
  int64_t t = nearestTick(pos);
  if (songTake) t -= clipStart;
  else t = ((t - autoOffset) % a.len + a.len) % a.len;
  if (t < 0 || t >= a.len) return;
  const uint16_t val = (uint16_t)lroundf(std::min(1.0f, std::max(0.0f, v)) * 65535.0f);
  if (r.pass == pass && t >= r.last && t - r.last < 12) {
    for (int i = 0; i < a.count; i++) if (a.pts[i].tick == r.last) a.pts[i].value = val;
  } else {
    int n = 0;
    for (int i = 0; i < a.count; i++) {
      const int tk = a.pts[i].tick;
      if (tk == t || (r.pass == pass && t > r.last && tk > r.last && tk <= t)) continue;
      a.pts[n++] = a.pts[i];
    }
    a.count = n;
    if (a.count == Song::MAX_POINTS) { say("Recording: an automation is full (128 points)"); return; }
    int i = a.count;
    while (i > 0 && a.pts[i - 1].tick > t) { a.pts[i] = a.pts[i - 1]; i--; }
    a.pts[i] = {(uint16_t)t, val};
    a.count++;
    r.last = (int32_t)t;
    r.pass = pass;
  }
  if (!eng->song.setAuto(r.index, a)) return;
  r.dirty = true;
  if (songTake) lastEnd = std::max(lastEnd, (uint32_t)t + 1);
}
