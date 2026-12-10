// The sequencer, on the audio thread: plays the pattern or the playlist into note events (Engine::seqBlock).
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>

// ---------- sequencer (audio thread) ----------

void Engine::seqReleaseAll() {
  for (int i = 0; i < seqHeldN; i++) noteEnd(seqHeld[i].ch, seqHeld[i].key);
  seqHeldN = 0;
}

// A note's pitch in semitones: its key and its fine pitch (cents, at most a semitone either way).
static inline float notePitch(const SeqNote &n) {
  const int fine = n.fine < -100 ? -100 : n.fine > 100 ? 100 : n.fine;
  return n.key + fine * 0.01f;
}

// Ends the notes whose time is up, then starts the notes that fall in [from, to) (seqPos ticks,
// 32.32): in Pattern mode the pattern's, in Song mode every playing clip's. Ends come first, so a
// note can follow another on the same key. Slide notes go after all the notes that start with them
// (a slide on the first tick of its note bends it).
ENGINE_HOT void Engine::seqRun(uint64_t from, uint64_t to) {
  for (int i = 0; i < seqHeldN;) {
    if (seqHeld[i].end < to) { noteEnd(seqHeld[i].ch, seqHeld[i].key); seqHeld[i] = seqHeld[--seqHeldN]; }
    else i++;
  }
  for (int slides = 0; slides < 2; slides++) {
    if (!seqSong) {
      const Song::Buf &b = *song.live(seqPat);
      seqPart(b, 0, 0, b.len, from, to, slides);
      continue;
    }
    const Song::List &l = *song.liveList();
    for (int i = 0; i < l.count; i++) {        // sorted by start: stop at the first that starts later
      const Clip &c = l.clips[i];
      if (((uint64_t)c.start << 32) >= to) break;
      if (((uint64_t)(c.start + c.len) << 32) <= from || (c.flags & CLIP_MUTED) || (l.mute >> c.track & 1) || c.kind != CLIP_PATTERN) continue;
      seqPart(*song.live(c.index), c.start, c.offset, c.start + c.len, from, to, slides);
    }
  }
}

// One clip's part of [from, to): the pattern `b` placed so that its tick `offset` is at `start`,
// repeating, and heard until `end` (all in seqPos ticks). Notes are cut at the clip's end and where
// the pattern starts again. Pattern mode is one clip: start 0, offset 0, end the pattern's length.
ENGINE_HOT void Engine::seqPart(const Song::Buf &b, int64_t start, int64_t offset, int64_t end, uint64_t from, uint64_t to, bool slides) {
  const int64_t L = b.len;
  if (!L || !b.count) return;
  const int64_t F = std::max((int64_t)from, start << 32), T = std::min((int64_t)to, end << 32);
  if (F >= T) return;
  const int64_t shift = (offset - start) << 32, Lq = L << 32;
  const int64_t a = F + shift, z = T + shift;  // in clip time: pattern ticks counted on through the repeats
  for (int64_t k = a / Lq; k * Lq < z; k++) {
    const int64_t sa = std::max(a, k * Lq) - k * Lq, sb = std::min(z, (k + 1) * Lq) - k * Lq;   // in the pattern
    const int64_t base = start - offset + k * L;                // where the pattern's tick 0 is, this time round
    const int64_t cut = std::min(end, base + L);
    int lo = 0, hi = b.count;                  // the first note at or after sa
    while (lo < hi) {
      const int mid = (lo + hi) / 2;
      if (((int64_t)b.notes[mid].start << 32) < sa) lo = mid + 1; else hi = mid;
    }
    for (int i = lo; i < b.count && ((int64_t)b.notes[i].start << 32) < sb; i++) {
      const SeqNote &n = b.notes[i];
      if (cc[n.ch].silent) continue;           // muted channels play nothing (and cost nothing)
      if (slides) {
        // The slide's length is turned into blocks at the tempo of the moment.
        if ((n.flags & NOTE_SLIDE) && seqInc) slideTo(n.ch, notePitch(n), (int)(((uint64_t)n.len << 32) / seqInc));
        continue;
      }
      if (n.flags & NOTE_SLIDE) continue;
      noteStart(n.ch, n.key, n.vel, notePitch(n));
      seqStarted++;
      const uint64_t endAt = (uint64_t)std::min(base + n.start + n.len, cut) << 32;
      int h = 0;
      while (h < seqHeldN && !(seqHeld[h].ch == n.ch && seqHeld[h].key == n.key)) h++;   // the same key again: one entry
      if (h == seqHeldN) {
        if (seqHeldN == SEQ_HELD) { noteEnd(seqHeld[0].ch, seqHeld[0].key); h = 0; }   // full: end the first one now
        else seqHeldN++;
      }
      seqHeld[h] = {n.ch, n.key, endAt};
    }
  }
}

ENGINE_HOT void Engine::seqBlock() {
  if (!seqOn) return;
  // The loop: the pattern's length, or the song's (a bar when the playlist is empty).
  uint64_t len;
  if (seqSong) { const uint32_t e = song.liveList()->end; len = (uint64_t)(e ? e : Song::BAR) << 32; }
  else len = (uint64_t)song.live(seqPat)->len << 32;
  if (seqPos >= len) { seqReleaseAll(); seqPos %= len; }   // made shorter while playing
  uint64_t end = seqPos + seqInc;
  if (end < len) {
    seqRun(seqPos, end);
  } else {                                     // the loop comes round inside this block
    seqRun(seqPos, len);
    seqReleaseAll();                           // notes are cut at the loop's end
    end -= len;
    seqRun(0, end);
  }
  seqPos = end;
  seqTotal += seqInc;
  seqSamples += BLOCK;
}
