// Recording live playing into the song (see rec.h). Control thread.
#include "rec.h"
#include "platform.h"
#include <math.h>
#include <string.h>
#include <algorithm>

static const int64_t HALF = 1ll << 31;        // half a tick, in 32.32
static inline int64_t nearestTick(uint64_t pos) { return (int64_t)((pos + HALF) >> 32); }

void Recorder::arm(bool on) {
  isArmed = on;
  eng->setMetronome(on);
  update();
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
  if (take && (!isArmed || !c.on || c.song != songTake || (!songTake && c.pat != pattern))) endTake();
  if (!take && isArmed && c.on) startTake(c);
}

void Recorder::poll(int64_t now) {
  Where w;
  const bool on = take && where(now, w);
  if (on && !w.counting) { lastPos = w.pos; lastPass = w.pass; }
  update();
  if (!take) return;
  if (songTake && !dead && on && !w.counting) {
    const uint32_t at = (uint32_t)(w.pos >> 32);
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
  curPass = INT32_MIN;                         // the first note starts a group of its own
  heldN = autoN = 0;
  autoPlaced = false;
  lastEnd = 0;
  lastPos = c.pos;
  lastPass = c.loops;
  if (!songTake) return;
  // Song mode: an empty pattern that no clip plays, and a clip for it where the take starts.
  const Song &s = eng->song;
  const Song::List &l = s.list();
  int p = -1;
  for (int i = 0; i < Song::PATTERNS && p < 0; i++) {
    bool used = s.get(i).count != 0;
    for (int k = 0; k < l.count && !used; k++) used = l.clips[k].kind == CLIP_PATTERN && l.clips[k].index == i;
    if (!used) p = i;
  }
  if (p < 0) { dead = true; say("Recording: no empty pattern left for the take"); return; }
  clipStart = (uint32_t)(c.pos >> 32) / Song::BAR * Song::BAR;   // the bar it starts in (a count-in has not moved it yet)
  int t = freeTrack(clipStart, 0, true);
  if (t < 0) t = freeTrack(clipStart, clipStart + Song::BAR, false);
  if (t < 0) { dead = true; say("Recording: no free track"); return; }
  pattern = p;
  clipTrack = t;
  clipLen = 0;
  eng->setSongRecording(true);
  growClip(Song::BAR);
}

void Recorder::endTake() {
  while (heldN) finish(heldN - 1, lastPos, lastPass);   // notes still held end where it stopped
  if (songTake && !dead) {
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
  if (!take || dead || ch < 0 || ch >= Engine::NUM_CHANNELS) return;
  Where w;
  if (!where(sample, w)) return;
  if (w.counting && w.early > ((int64_t)EARLY << 32)) return;   // too early in the count-in: not recorded
  for (int h = 0; h < heldN; h++)
    if (held[h].ch == ch && held[h].key == key) { finish(h, w.pos, w.pass); break; }
  if (heldN == HELD) return;
  if (w.pass != curPass) { curPass = w.pass; group++; }   // a new pass (or take): a new undo step
  held[heldN++] = {(uint8_t)ch, (uint8_t)key, (uint8_t)vel, group, w.pos, w.pass};
}

void Recorder::noteOff(int ch, int key, int64_t sample) {
  update();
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
  int64_t s = nearestTick(n.pos);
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
    if (s >= E) { s -= L; exact8 -= (int32_t)(L << 8); }
    const int64_t first = std::min(dur, E - s);
    make(s, first);
    if (dur > first && s > S) make(S, std::min(dur - first, s - S));
  } else {
    s -= clipStart;
    exact8 = (int32_t)(n.pos >> 24) - (int32_t)(clipStart << 8);
    const int64_t room = (int64_t)Song::maxBars() * Song::BAR - s;
    if (s < 0 || room <= 0) return;
    int64_t dur = ((int64_t)endPos - (int64_t)n.pos + HALF) >> 32;
    dur = std::max<int64_t>(1, std::min(dur, std::min<int64_t>(room, 65535)));
    make(s, dur);
    lastEnd = std::max(lastEnd, (uint32_t)(s + dur));
  }
  Song::Op ops[2];
  for (int i = 0; i < count; i++) ops[i] = {1, notes[i]};
  if (!eng->song.edit(pattern, ops, count)) { say("Recording: the pattern is full"); return; }
  out->notes(pattern, n.group, exact8, notes, count);
}

void Recorder::param(int ch, int id, float value, int64_t sample) {
  update();
  if (!take || dead || id < 0 || id >= PARAM_COUNT || ch < 0 || ch >= Engine::STRIPS) return;
  Where w;
  if (!where(sample, w) || w.counting) return;
  const ParamInfo &p = PARAM_INFO[id];
  if (p.scope == PS_GLOBAL) ch = 0;
  int a = 0;
  while (a < autoN && !(autos[a].ch == ch && autos[a].id == id)) a++;
  if (a == autoN && (a = newAuto(ch, id)) < 0) return;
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
