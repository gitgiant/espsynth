// Undo for the song (see history.h). Control thread.
#include "history.h"
#include "platform.h"
#include <stddef.h>
#include <string.h>

void History::init(Song *s) {
  song = s;
  steps = (Step *)engineBigAlloc(sizeof(Step) * STEPS);
  if (steps) song->watch = this;
}

void History::drop(Step &s) {
  for (int i = 0; i < s.count; i++) { used -= s.p[i].size; engineBigFree(s.p[i].data); }
  s.count = 0;
}
void History::dropFrom(int from) { while (n > from) drop(steps[--n]); if (pos > n) pos = n; }
void History::clear() { dropFrom(0); back = false; }
void History::dropOldest() {
  drop(steps[0]);
  memmove(steps, steps + 1, sizeof(Step) * --n);
  if (pos) pos--;
}

// A piece of the song as it is now: a pattern, the playlist's clips or an automation, no longer than it is full.
bool History::copy(int kind, int index, Piece &to) {
  const void *from; uint32_t size;
  if (kind == Song::A_PATTERN) { const Song::Buf &b = song->get(index); from = &b; size = offsetof(Song::Buf, notes) + b.count * sizeof(SeqNote); }
  else if (kind == Song::THE_LIST) { const Song::List &l = song->list(); from = &l; size = offsetof(Song::List, clips) + l.count * sizeof(Clip); }
  else { const Song::Auto &a = song->getAuto(index); from = &a; size = offsetof(Song::Auto, pts) + a.count * sizeof(AutoPoint); }
  uint8_t *data = (uint8_t *)engineBigAlloc(size);
  if (!data) return false;
  memcpy(data, from, size);
  used += size;
  to = {(uint8_t)kind, (uint8_t)index, size, data};
  return true;
}

bool History::put(const Piece &p) {
  if (p.kind == Song::A_PATTERN) return song->putPattern(p.index, *(const Song::Buf *)p.data);
  if (p.kind == Song::THE_LIST) return song->putClips(*(const Song::List *)p.data);
  static auto &a = engineBig<Song::Auto>();    // setAuto() takes a whole one
  memcpy(&a, p.data, p.size);
  return song->setAuto(p.index, a);
}

void History::before(int kind, int index, uint32_t tag) {
  if (busy) return;
  const bool goesOn = pos == n && n && steps[n - 1].tag == tag && (tag || now - last < PAUSE);
  last = now;
  back = false;
  dropFrom(pos);                               // a change after an undo: what was undone is gone
  if (!goesOn) {
    if (n == STEPS) dropOldest();
    steps[n].tag = tag;
    steps[n++].count = 0;
    pos = n;
  }
  Step &s = steps[n - 1];
  for (int i = 0; i < s.count; i++) if (s.p[i].kind == kind && s.p[i].index == index) return;
  // A step that cannot be kept whole is not kept at all, nor what came before it.
  if (s.count == PIECES || !copy(kind, index, s.p[s.count])) { clear(); return; }
  s.count++;
  while (used > ROOM && n > 1) dropOldest();
}

// Puts a step's copies in place and keeps what was there instead. False if that changed nothing (a take that
// left nothing, a note put back by hand).
bool History::swap(Step &s) {
  bool any = false;
  changed = changedAutos = 0;
  busy = true;
  for (int i = s.count; i-- > 0;) {
    Piece was;
    if (!copy(s.p[i].kind, s.p[i].index, was)) continue;
    // The playlist: only its clips count. The song's end follows from them, and muted tracks stay as they are.
    const uint32_t from = was.kind == Song::THE_LIST ? offsetof(Song::List, clips) : 0;
    const bool same = was.size == s.p[i].size && !memcmp(was.data + from, s.p[i].data + from, was.size - from);
    if (same || !put(s.p[i])) { used -= was.size; engineBigFree(was.data); continue; }
    used -= s.p[i].size;
    engineBigFree(s.p[i].data);
    s.p[i] = was;
    any = true;
    if (was.kind == Song::A_PATTERN) changed |= 1u << was.index;
    else if (was.kind == Song::THE_LIST) changed |= LIST;
    else changedAutos |= 1u << was.index;
  }
  busy = false;
  return any;
}

bool History::undo() { while (pos > 0) if (swap(steps[--pos])) return back = true; return false; }
bool History::redo() { back = false; while (pos < n) if (swap(steps[pos++])) return true; return false; }
int History::toggle() {
  if (back && redo()) return 2;
  return undo() ? 1 : 0;
}
