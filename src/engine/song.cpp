#include "song.h"
#include <string.h>
#include <algorithm>
#include "platform.h"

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
  for (int i = 0; i < 50 && waitFn && (int32_t)(blocks.load(std::memory_order_acquire) - spareFreeAt) < 0; i++) waitFn();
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
  publish(pattern, b);
  return true;
}

bool Song::setLength(int pattern, int bars) {
  if (pattern < 0 || pattern >= PATTERNS || bars < 1 || bars > MAX_BARS) return false;
  if (get(pattern).len == bars * BAR) return true;
  Buf *b = takeSpare(pattern);
  b->len = bars * BAR;
  publish(pattern, b);
  return true;
}

bool Song::clear(int pattern) {
  if (pattern < 0 || pattern >= PATTERNS) return false;
  Buf *b = takeSpare(pattern);
  b->count = 0;
  publish(pattern, b);
  return true;
}
