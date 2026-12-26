#include "vizsource.h"
#include <string.h>
#include <algorithm>

void vizNotes(VizData &d, int source, uint32_t &seen) {
  const uint32_t n = engine.noteCount();
  if (n - seen > Engine::NOTE_RING) seen = n - Engine::NOTE_RING;   // fell behind: the newest
  d.noteN = 0;
  for (; seen != n; seen++) {
    const Engine::NoteEvent e = engine.note(seen);
    if (source >= 0 && e.ch != source) continue;
    if (d.noteN == VizData::NOTES) memmove(d.notes, d.notes + 1, sizeof d.notes - sizeof d.notes[0]), d.noteN--;
    d.notes[d.noteN++] = {(uint8_t)std::min<int>(e.ch, Engine::JAM - 1), e.key, e.vel};
  }
}

void vizClock(VizData &d, Engine::SeqClock &clock) {
  engine.seqClock(clock);
  d.playing = clock.on;
  d.beat = clock.on ? (float)((double)clock.total / 4294967296.0 / Song::TPQ) : 0;
}

// Steps: the notes in the 32 steps around where the sequencer plays (stopped: the start of its
// pattern). A pattern of one bar fills the width in 32nd notes; longer ones and songs show two
// bars of 16ths at a time. Read from the audio thread's buffers: an edit made while this reads
// can show wrong for a frame, nothing worse (the buffers stay allocated).
void vizGrid(VizData &d, int source, const Engine::SeqClock &k) {
  memset(d.grid, 0, sizeof d.grid);
  const uint32_t pos = k.on ? (uint32_t)(k.pos >> 32) : 0;
  int stepT = Song::TPQ / 4;
  uint32_t win = 0;
  // Each note in the window, by channel or key; two passes when rows are keys (find the range).
  int lo = 127, hi = 0;
  for (int pass = source >= 0 ? 0 : 1; pass < 2; pass++) {
    auto mark = [&](uint32_t t, const SeqNote &n) {
      if (source >= 0 && n.ch != source) return;
      if (pass == 0) { if (n.key < lo) lo = n.key; if (n.key > hi) hi = n.key; return; }
      int row = n.ch;
      if (source >= 0) {
        const int span = hi - lo;
        row = span > 7 ? 7 - (n.key - lo) * 7 / span : 7 - (n.key - lo) - (7 - span) / 2;
      }
      if (row < 0 || row > 7) return;
      const int s0 = (int)(t - win) / stepT, s1 = (int)(t - win + n.len - 1) / stepT;
      for (int s = s0 + 1; s <= s1 && s < VizData::GRID_W; s++) if (!d.grid[row][s]) d.grid[row][s] = 1;
      const int v = n.flags & NOTE_MUTED ? 1 : 2 + n.vel * 2;
      if (s0 >= 0 && s0 < VizData::GRID_W) d.grid[row][s0] = v > 255 ? 255 : v;
    };
    if (!k.on || !k.song) {
      const Song::Buf *b = engine.song.live(k.pat < Song::PATTERNS ? k.pat : 0);
      if (!b->len) return;
      if (b->len <= Song::BAR) stepT = Song::BAR / 32;
      const uint32_t winLen = stepT * 32;
      win = pos % b->len / winLen * winLen;
      for (int i = 0; i < b->count; i++) {
        const SeqNote &n = b->notes[i];
        if (n.start >= win && n.start < win + winLen && n.start < b->len) mark(n.start, n);
      }
    } else {
      const uint32_t winLen = stepT * 32;
      win = pos / winLen * winLen;
      const Song::List *l = engine.song.liveList();
      for (int c = 0; c < l->count; c++) {
        const Clip &cl = l->clips[c];
        if (cl.kind != CLIP_PATTERN || cl.flags & CLIP_MUTED || l->mute >> cl.track & 1 || cl.index >= Song::PATTERNS) continue;
        if (cl.start >= win + winLen || cl.start + cl.len <= win) continue;
        const Song::Buf *b = engine.song.live(cl.index);
        if (!b->len) continue;
        for (int i = 0; i < b->count; i++) {
          const SeqNote &n = b->notes[i];
          if (n.start >= b->len) continue;
          for (uint32_t t = cl.start + (n.start + b->len - cl.offset % b->len) % b->len; t < cl.start + cl.len && t < win + winLen; t += b->len)
            if (t >= win) mark(t, n);
        }
      }
    }
  }
  d.playStep = k.on ? (int)(pos - win) / stepT : -1;
  if (d.playStep >= VizData::GRID_W) d.playStep = -1;
}
