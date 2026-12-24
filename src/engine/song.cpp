#include "song.h"
#include <stddef.h>
#include <string.h>
#include <algorithm>
#include <math.h>
#include "platform.h"

int Song::BAR = 4 * Song::TPQ, Song::BEAT = Song::TPQ;

bool Song::setBar(int beats, bool eighths) {
  if (beats < 1) beats = 1; else if (beats > 16) beats = 16;
  const int beat = eighths ? TPQ / 2 : TPQ, bar = beats * beat;
  if (bar == BAR && beat == BEAT) return false;
  BEAT = beat;
  BAR = bar;
  return true;
}

void Song::init(void (*wait)()) {
  waitFn = wait;
  for (int p = 0; p < PATTERNS; p++) {
    Buf *b = (Buf *)engineBigAlloc(sizeof(Buf));
    b->len = BAR;
    b->count = 0;
    pat[p].store(b, std::memory_order_release);
  }
  spare = (Buf *)engineBigAlloc(sizeof(Buf));
  spareFreeAt = blocks.load(std::memory_order_acquire);
  List *l = (List *)engineBigAlloc(sizeof(List));
  l->end = 0; l->count = 0; l->mute = 0;
  lst.store(l, std::memory_order_release);
  spareList = (List *)engineBigAlloc(sizeof(List));
  spareListFreeAt = spareFreeAt;
  for (int i = 0; i <= AUTOS; i++) {
    Auto *a = (Auto *)engineBigAlloc(sizeof(Auto));
    a->ch = 0; a->param = 0; a->len = BAR; a->count = 0;
    if (i < AUTOS) aut[i].store(a, std::memory_order_release); else spareAuto = a;
  }
  spareAutoFreeAt = spareFreeAt;
}

void Song::waitFor(uint32_t freeAt) {
  for (int i = 0; i < 50 && waitFn && (int32_t)(blocks.load(std::memory_order_acquire) - freeAt) < 0; i++) waitFn();
}

static inline bool before(const SeqNote &a, const SeqNote &b) {
  if (a.start != b.start) return a.start < b.start;
  if (a.ch != b.ch) return a.ch < b.ch;
  return a.key < b.key;
}
static inline bool sameSpot(const SeqNote &a, const SeqNote &b) { return a.start == b.start && a.ch == b.ch && a.key == b.key; }

Song::Buf *Song::takeSpare(int pattern) {
  // Wait until the audio thread has finished every block that may have read this buffer. If it
  // is not running (or this is a PC render), nobody can be reading it.
  waitFor(spareFreeAt);
  const Buf &now = get(pattern);
  spare->len = now.len;
  spare->count = now.count;
  memcpy(spare->notes, now.notes, now.count * sizeof(SeqNote));
  return spare;
}

void Song::publish(int pattern, Buf *b) {
  Buf *old = pat[pattern].exchange(b, std::memory_order_acq_rel);
  spare = old;
  // A block that read `old` is either running now or has finished: two more blocks and it is free.
  spareFreeAt = blocks.load(std::memory_order_acquire) + 2;
  changeCount++;
}

// Finds where a note goes (or is) in a sorted buffer: the first note not before it.
static int lowerBound(const Song::Buf &b, const SeqNote &n) {
  int lo = 0, hi = b.count;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    if (before(b.notes[mid], n)) lo = mid + 1; else hi = mid;
  }
  return lo;
}

// Deletes mark notes (velocity 0); adds replace a note in place or go on the end; then the
// marked notes are taken out and, if anything went on the end, the whole list is sorted once.
// (One memmove per note would move up to 20 KB of PSRAM for each of a few hundred notes.)
bool Song::edit(int pattern, const Op *ops, int count) {
  if (pattern < 0 || pattern >= PATTERNS) return false;
  Buf *b = takeSpare(pattern);
  const int sorted = b->count;                 // notes [0, sorted) are in order; added ones follow
  int n = b->count;
  for (int i = 0; i < count; i++) {
    const SeqNote &x = ops[i].n;
    if (ops[i].add && !validNote(x)) continue;
    int at = lowerBound(*b, x);                // (searches the sorted part: count is still `sorted`)
    if (at >= sorted || !sameSpot(b->notes[at], x)) {
      at = -1;
      for (int j = sorted; j < n; j++) if (sameSpot(b->notes[j], x)) { at = j; break; }
    }
    if (!ops[i].add) {
      if (at < 0) continue;
      if (at >= sorted) b->notes[at] = b->notes[--n];   // an added note: just drop it
      else b->notes[at].vel = 0;                          // marked; taken out below
    } else if (at >= 0) {
      b->notes[at] = x;
    } else {
      if (n >= MAX_NOTES) return false;        // too many: the spare is left as it is, nothing changes
      b->notes[n++] = x;
    }
  }
  int kept = 0;
  for (int j = 0; j < n; j++) if (b->notes[j].vel) b->notes[kept++] = b->notes[j];
  b->count = kept;
  if (n > sorted) std::sort(b->notes, b->notes + kept, before);
  tell(A_PATTERN, pattern);
  publish(pattern, b);
  return true;
}

bool Song::setLength(int pattern, int bars) {
  return bars >= 1 && bars <= maxBars() && setTicks(pattern, bars * BAR);
}

bool Song::setTicks(int pattern, int ticks) {
  if (pattern < 0 || pattern >= PATTERNS || ticks < 1 || ticks > MAX_TICKS) return false;
  if (get(pattern).len == ticks) return true;
  Buf *b = takeSpare(pattern);
  b->len = ticks;
  tell(A_PATTERN, pattern);
  publish(pattern, b);
  return true;
}

void Song::rebar(int oldBar) {
  for (int p = 0; p < PATTERNS; p++) {
    int bars = (get(p).len + oldBar / 2) / oldBar;
    if (bars < 1) bars = 1; else if (bars > maxBars()) bars = maxBars();
    setLength(p, bars);
  }
  editList(nullptr, 0);                        // the song's end, in the new bars
}

bool Song::clear(int pattern) {
  if (pattern < 0 || pattern >= PATTERNS) return false;
  Buf *b = takeSpare(pattern);
  b->count = 0;
  tell(A_PATTERN, pattern);
  publish(pattern, b);
  return true;
}

bool Song::putPattern(int pattern, const Buf &from) {
  if (pattern < 0 || pattern >= PATTERNS) return false;
  Buf *b = takeSpare(pattern);
  memcpy(b, &from, offsetof(Buf, notes) + from.count * sizeof(SeqNote));
  tell(A_PATTERN, pattern);
  publish(pattern, b);
  return true;
}

// ---- the playlist ----

Song::List *Song::takeSpareList() {
  waitFor(spareListFreeAt);
  const List &now = list();
  spareList->end = now.end;
  spareList->count = now.count;
  spareList->mute = now.mute;
  memcpy(spareList->clips, now.clips, now.count * sizeof(Clip));
  return spareList;
}

void Song::publishList(List *l) {
  List *old = lst.exchange(l, std::memory_order_acq_rel);
  spareList = old;
  spareListFreeAt = blocks.load(std::memory_order_acquire) + 2;
  changeCount++;
}

static inline bool clipBefore(const Clip &a, const Clip &b) {
  if (a.start != b.start) return a.start < b.start;
  return a.track < b.track;
}
static inline bool sameClipSpot(const Clip &a, const Clip &b) { return a.start == b.start && a.track == b.track; }

// In order, and the song's end: the last clip's, in whole bars.
static void sortClips(Song::List *l) {
  std::sort(l->clips, l->clips + l->count, clipBefore);
  uint32_t end = 0;
  for (int j = 0; j < l->count; j++) end = std::max(end, l->clips[j].start + l->clips[j].len);
  l->end = (end + Song::BAR - 1) / Song::BAR * Song::BAR;
}

// At most 512 clips: a plain search is quick enough, and the list is sorted once at the end.
bool Song::editList(const ClipOp *ops, int count) {
  List *l = takeSpareList();
  int n = l->count;
  for (int i = 0; i < count; i++) {
    const Clip &c = ops[i].c;
    if (ops[i].add && !validClip(c)) continue;
    int at = -1;
    for (int j = 0; j < n; j++) if (sameClipSpot(l->clips[j], c)) { at = j; break; }
    if (!ops[i].add) {
      if (at >= 0) l->clips[at] = l->clips[--n];
    } else if (at >= 0) {
      l->clips[at] = c;
    } else {
      if (n >= MAX_CLIPS) return false;        // too many: nothing changes
      l->clips[n++] = c;
    }
  }
  l->count = n;
  tell(THE_LIST, 0);
  sortClips(l);
  publishList(l);
  return true;
}

bool Song::putClips(const List &from) {
  List *l = takeSpareList();
  l->count = from.count;
  memcpy(l->clips, from.clips, from.count * sizeof(Clip));
  tell(THE_LIST, 0);
  sortClips(l);
  publishList(l);
  return true;
}

void Song::setTrackMute(uint16_t mask) {
  if (list().mute == mask) return;
  List *l = takeSpareList();
  l->mute = mask;
  publishList(l);
}

// ---- automations ----

bool Song::setAuto(int index, const Auto &a) {
  if (index < 0 || index >= AUTOS || a.ch >= STRIPS || a.len < 1 || a.len > maxBars() * BAR || a.count > MAX_POINTS) return false;
  waitFor(spareAutoFreeAt);
  Auto *s = spareAuto;
  s->ch = a.ch; s->param = a.param; s->len = a.len;
  int n = 0;
  for (int i = 0; i < a.count; i++) if (a.pts[i].tick <= a.len) {
    AutoPoint &p = s->pts[n++] = a.pts[i];
    p.tension = std::min(100, std::max(-100, (int)p.tension));
    if (p.shape >= SHAPES) p.shape = SHAPE_CURVE;
  }
  std::stable_sort(s->pts, s->pts + n, [](const AutoPoint &x, const AutoPoint &y) { return x.tick < y.tick; });
  s->count = n;
  tell(AN_AUTO, index);
  spareAuto = aut[index].exchange(s, std::memory_order_acq_rel);
  spareAutoFreeAt = blocks.load(std::memory_order_acquire) + 2;
  changeCount++;
  return true;
}

// Positive tension stays near the first point and hurries at the end, negative the other way round. A double curve
// is that twice, mirrored about the middle. Stairs: 4 steps, more with positive tension (to 16), fewer with negative.
// web/auto.js has the same as autoBend().
float Song::bend(int shape, int tension, float t) {
  if (shape == SHAPE_HOLD) return t < 1 ? 0 : 1;
  if (shape == SHAPE_STAIRS) {
    const int steps = 4 + (tension > 0 ? tension * 12 / 100 : tension * 2 / 100);
    return std::min(1.0f, floorf(t * steps) / (steps - 1));
  }
  if (!tension) return t;
  const float k = tension * 0.06f;
  if (shape == SHAPE_DOUBLE) return t < 0.5f ? 0.5f * expm1f(k * 2 * t) / expm1f(k) : 1 - 0.5f * expm1f(k * 2 * (1 - t)) / expm1f(k);
  return expm1f(k * t) / expm1f(k);
}

float Song::autoAt(const Auto &a, float tick) {
  const int n = a.count;
  if (!n) return 0;
  int lo = 0, hi = n;                          // the first point after `tick`
  while (lo < hi) { const int mid = (lo + hi) / 2; if (a.pts[mid].tick <= tick) lo = mid + 1; else hi = mid; }
  if (lo == 0) return a.pts[0].value * (1.0f / 65535);
  if (lo == n) return a.pts[n - 1].value * (1.0f / 65535);
  const AutoPoint &p = a.pts[lo - 1], &q = a.pts[lo];
  return (p.value + (q.value - p.value) * bend(p.shape, p.tension, (tick - p.tick) / (float)(q.tick - p.tick))) * (1.0f / 65535);
}
