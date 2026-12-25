// The sequencer, on the audio thread: plays the pattern or the playlist into note events (Engine::seqBlock).
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>

// ---------- sequencer (audio thread) ----------

void Engine::seqRelease(SeqHeld &h) {
  for (int i = 0; i < h.n; i++) noteEnd(h.note[i].ch, h.note[i].key);
  h.n = 0;
}
void Engine::seqReleaseAll() {
  if (awayNow) sendAway(AW_CUT, 255);
  seqRelease(seqHeld);
  seqRelease(aw->held);
  seqRelease(aw->sung);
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
ENGINE_HOT void Engine::seqRun(uint64_t from, uint64_t to, Whose who) {
  SeqHeld &held = heldOf(who);
  for (int i = 0; i < held.n;) {
    if (held.note[i].end < to) { noteEnd(held.note[i].ch, held.note[i].key); held.note[i] = held.note[--held.n]; }
    else i++;
  }
  for (int slides = 0; slides < 2; slides++) {
    if (!seqSong) {
      const Song::Buf &b = *song.live(seqPat);
      seqPart(b, 0, 0, b.len, from, to, slides, who);
      continue;
    }
    const Song::List &l = *song.liveList();
    for (int i = 0; i < l.count; i++) {        // sorted by start: stop at the first that starts later
      const Clip &c = l.clips[i];
      if (((uint64_t)c.start << 32) >= to) break;
      if (((uint64_t)(c.start + c.len) << 32) <= from || (c.flags & CLIP_MUTED) || (l.mute >> c.track & 1) || c.kind != CLIP_PATTERN) continue;
      seqPart(*song.live(c.index), c.start, c.offset, c.start + c.len, from, to, slides, who);
    }
  }
}

// One clip's part of [from, to): the pattern `b` placed so that its tick `offset` is at `start`,
// repeating, and heard until `end` (all in seqPos ticks). Notes are cut at the clip's end and where
// the pattern starts again. Pattern mode is one clip: start 0, offset 0, end the pattern's length.
ENGINE_HOT void Engine::seqPart(const Song::Buf &b, int64_t start, int64_t offset, int64_t end, uint64_t from, uint64_t to, bool slides, Whose who) {
  SeqHeld &held = heldOf(who);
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
      if (whose(n.ch) != who || cc[n.ch].silent || (n.flags & NOTE_MUTED)) continue;   // muted channels and muted notes play nothing
      if (slides) {
        // The slide's length is turned into blocks at the tempo of the moment.
        if ((n.flags & NOTE_SLIDE) && seqInc) slideTo(n.ch, notePitch(n), (int)(((uint64_t)n.len << 32) / seqInc));
        continue;
      }
      if (n.flags & NOTE_SLIDE) continue;
      if (who == SEQ_SUNG) {                   // how long until it is due; across the loop's end, the way round
        uint64_t s0, s1;
        seqRange(s0, s1);
        const uint64_t at = (uint64_t)(base + n.start) << 32;
        const uint64_t far = (at >= seqPos ? at - seqPos : at + (s1 - s0) - seqPos) + seqCount * seqInc;
        sungDue = seqInc ? (int)std::min<uint64_t>(far / seqInc, 2 * sungLead()) : 0;
      }
      noteStart(n.ch, n.key, n.vel, notePitch(n));
      seqStarted++;
      const uint64_t endAt = (uint64_t)std::min(base + n.start + n.len, cut) << 32;
      int h = 0;
      while (h < held.n && !(held.note[h].ch == n.ch && held.note[h].key == n.key)) h++;   // the same key again: one entry
      if (h == held.n) {
        if (held.n == SEQ_HELD) { noteEnd(held.note[0].ch, held.note[0].key); h = 0; }   // full: end the first one now
        else held.n++;
      }
      held.note[h] = {n.ch, n.key, endAt};
    }
  }
}

// The loop: the pattern's, or the song's (a bar when the playlist is empty; no end while a
// recording makes the song longer).
void Engine::seqRange(uint64_t &start, uint64_t &end) const {
  start = 0;
  if (!seqSong) { seqBounds(start, end); return; }
  const uint32_t e = recSong.load(std::memory_order_relaxed) ? Song::MAX_SONG : song.liveList()->end;
  end = (uint64_t)(e ? e : Song::BAR) << 32;
}

// ---- Ensemble: the channels that another synth plays ----

void Engine::sendAway(uint8_t type, int ch, int key, int vel, float pitch) {
  const uint32_t h = awayOutHead.load(std::memory_order_relaxed);
  if (h - awayOutTail.load(std::memory_order_acquire) >= AWAY_RING) return;   // full: nobody takes them
  aw->out[h % AWAY_RING] = {type, (uint8_t)ch, (uint8_t)key, (uint8_t)vel, pitch, awaySeq, awaySeq ? awayAt : rendered};
  awayOutHead.store(h + 1, std::memory_order_release);
}

void Engine::changeAway(uint8_t channels) {
  const uint8_t gone = channels & ~awayNow, back = awayNow & ~channels;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    if (back >> ch & 1) sendAway(AW_ALL_OFF, ch);
    if (gone >> ch & 1) { releaseNote(ch, 255); monoN[ch] = 0; }
  }
  auto forget = [](SeqHeld &h, uint8_t mask) {
    for (int i = 0; i < h.n;) if (mask >> h.note[i].ch & 1) h.note[i] = h.note[--h.n]; else i++;
  };
  forget(seqHeld, gone);
  forget(aw->held, back);
  if (!awayNow) { awayPos = seqPos; awayLag = 0; }   // while playing, it gets ahead by going faster
  awayNow = channels;
  if (!awayNow) seqWait = 0;
}

// Play starts or jumps: the channels here wait until the others are far enough ahead (a count-in is
// time enough).
void Engine::seqAwayStart() {
  awayPos = seqPos;
  awayLag = 0;
  seqWait = awayNow && !seqCount ? awayLead : 0;
  if (!awayNow) return;
  awaySeq = true;
  awayAt = rendered + (uint64_t)(seqWait + seqCount) * BLOCK;
  sendAway(AW_LFO, 255);
  awaySeq = false;
}

// The other synth's part of a block. After it, the distance to seqPos plus the blocks still to wait
// is awayLead blocks at the tempo of now, or on its way there.
// (Not ENGINE_HOT, and kept out of seqBlock, which is: 1.4 KB of internal RAM for something used now and then.)
__attribute__((noinline)) void Engine::seqAhead(uint64_t start, uint64_t len) {
  const uint64_t wait = seqWait + seqCount, before = awayLag + wait * seqInc, want = (uint64_t)(awayLead + 1) * seqInc;
  const uint64_t step = before >= want ? 0 : std::min(want - before, 2 * seqInc);
  if (!step) return;
  // Where it should be: elsewhere when the loop was changed after one of the two had gone round.
  uint64_t due = swingA ? (uint64_t)swingMove(seqPos, awayLag, swingA) : seqPos + awayLag;
  if (due >= len) due = start + (due - len) % (len - start);
  const uint64_t off = due > awayPos ? due - awayPos : awayPos - due, tick = 1ull << 32;
  awaySeq = true;
  awayAt = rendered + (uint64_t)((float)(before >> 8) / (float)(seqInc >> 8) * BLOCK + 0.5f);
  if (awayPos >= len || (off > tick && off < len - start - tick)) {
    seqRelease(aw->held);
    awayPos = due;
  }
  uint64_t end = swingA ? seqStep(awayPos, step) : awayPos + step;
  if (end < len) seqRun(awayPos, end, SEQ_AWAY);
  else {
    seqRun(awayPos, len, SEQ_AWAY);
    seqRelease(aw->held);
    end = start + (end - len) % (len - start);
    seqRun(start, end, SEQ_AWAY);
  }
  awaySeq = false;
  awayPos = end;
  awayLag += step;
}

// Voice mode: the channels that sing, sungLead() blocks ahead of the others, so that a syllable's first consonants can
// come before its beat and its last ones before the next (singStart, singEnd). At the song's end they wait for it.
void Engine::seqSung(uint64_t start, uint64_t len, bool once) {
  const uint64_t loop = len - start, lead = (sungLead() + 1) * seqInc;
  if (!sungOn || seqPos >= len) { seqRelease(aw->sung); sungOn = true; sungPos = seqPos < len ? seqPos : start; }
  const uint64_t counted = seqCount * seqInc;
  if (counted >= lead) return;                 // still counting in
  uint64_t ahead = lead - counted;
  if (swingA) ahead = (uint64_t)(swingMove(seqPos, ahead, swingA) - (int64_t)seqPos);
  if (ahead >= loop) ahead = loop - 1;
  const uint64_t behind = sungPos >= seqPos ? sungPos - seqPos : sungPos + loop - seqPos;   // how far ahead it is now
  if (behind >= ahead) { if (behind > ahead + 4 * lead && behind < loop) sungPos = seqPos; return; }   // (a loop made shorter)
  uint64_t end = sungPos + (ahead - behind);
  sungNow = true;
  sungDue = sungLead();
  if (end < len) seqRun(sungPos, end, SEQ_SUNG);
  else {
    seqRun(sungPos, len, SEQ_SUNG);
    sungDue = sungLead();
    if (once) end = len;
    else {
      seqRelease(aw->sung);
      if (seqSong) for (uint32_t &n : wordNext) n = 0;   // the song starts again, and its words
      end = start + (end - len);
      seqRun(start, end, SEQ_SUNG);
    }
  }
  sungNow = false;
  sungDue = 0;
  sungPos = end;
}

void Engine::runAway(const Away &a) {
  switch (a.type) {
    case AW_ON: noteStart(a.ch, a.key, a.vel, a.pitch); break;
    case AW_OFF: noteEnd(a.ch, a.key); break;
    case AW_MOVE: noteMove(a.ch, a.key, a.vel); break;
    case AW_DROP: dropOne(a.ch, a.key); break;
    case AW_GLIDE: slideTo(a.ch, a.pitch, a.key | a.vel << 8); break;
    case AW_LFO:
      for (int ch = 0; ch < NUM_CHANNELS; ch++)
        for (int l = 0; l < 2; l++) if (cc[ch].lfoSync[l]) chanLfoPhase[ch][l] = 0;
      break;
  }
}

// What came from the other synth: played when due, in the order it came.
void Engine::awayBlock() {
  uint32_t tail = awayInTail.load(std::memory_order_relaxed);
  const uint32_t head = awayInHead.load(std::memory_order_acquire);
  if (tail == head && !awayPendN) return;
  Away *p = aw->pend;
  for (; tail != head; tail++) {
    const Away &a = aw->in[tail % AWAY_RING];
    if (a.type == AW_CUT || a.type == AW_ALL_OFF) {
      int n = 0;
      for (int i = 0; i < awayPendN; i++) {
        if (a.type == AW_CUT ? !p[i].seq : a.ch != 255 && p[i].ch != a.ch) p[n++] = p[i];
        else if (p[i].type == AW_OFF) runAway(p[i]);
      }
      awayPendN = n;
      if (a.type == AW_CUT) continue;
      releaseNote(a.ch, 255);
      for (int ch = 0; ch < NUM_CHANNELS; ch++) if (a.ch == 255 || a.ch == ch) monoN[ch] = 0;
    }
    else if (awayPendN < (int)AWAY_PEND) p[awayPendN++] = a;
    else runAway(a);
  }
  awayInTail.store(tail, std::memory_order_release);
  int n = 0;
  for (int i = 0; i < awayPendN; i++) {
    if (p[i].at < rendered + BLOCK) runAway(p[i]);
    else p[n++] = p[i];
  }
  awayPendN = n;
}

ENGINE_HOT void Engine::seqBlock() {
  if (!seqOn) return;
  const bool metro = metroOn.load(std::memory_order_relaxed);
  uint64_t len, start;                         // the loop: [start, len)
  seqRange(start, len);
  if (awayNow) {
    seqAhead(start, len);
    if (seqWait) { seqWait--; return; }
    if (!seqCount) awayLag -= std::min(awayLag, seqInc);
  }
  const bool once = seqSong && songOnce.load(std::memory_order_relaxed) && !recSong.load(std::memory_order_relaxed);
  uint8_t sung = 0;                            // the channels that sing
  for (int ch = 0; ch < NUM_CHANNELS; ch++) if (cc[ch].mode == MODE_VOICE && !isAway(ch)) sung |= 1u << ch;
  sungNowMask = sung;
  if (sung || aw->sung.n) seqSung(start, len, once); else sungOn = false;
  if (seqCount) {                              // counting in: clicks on the beats, nothing else
    metroSpan(seqTotal, seqTotal + seqInc);
    seqCount--;
    seqTotal += seqInc;
    seqSamples += BLOCK;
    return;
  }
  if (seqPos >= len) { seqRelease(seqHeld); seqPos = start + (seqPos - len) % (len - start); seqLoops++; }   // made shorter while playing
  uint64_t end = swingA ? seqStep(seqPos, seqInc) : seqPos + seqInc;
  if (end < len) {
    seqRun(seqPos, end, SEQ_HERE);
    if (metro) metroSpan(seqPos, end);
  } else {                                     // the loop comes round inside this block
    seqRun(seqPos, len, SEQ_HERE);
    if (metro) metroSpan(seqPos, len);
    if (once) {
      seqReleaseAll();
      seqOn = false;
      songEnded.store(true, std::memory_order_release);
      return;
    }
    seqRelease(seqHeld);                       // notes are cut at the loop's end
    end = start + (end - len) % (len - start);
    seqLoops++;
    seqRun(start, end, SEQ_HERE);
    if (metro) metroSpan(start, end);
  }
  seqPos = end;
  if (seqSong) seqAuto(seqPos);                // for the next block, which starts there
  else seqAutoPattern(seqPos);
  seqTotal += seqInc;
  seqSamples += BLOCK;
}

// Pattern mode: the loop runs over [start, end) (32.32 ticks): the pattern, or the loop region in it.
void Engine::seqBounds(uint64_t &start, uint64_t &end) const {
  const uint32_t len = song.live(seqPat)->len;
  start = 0; end = (uint64_t)len << 32;
  const uint64_t r = loopReg.load(std::memory_order_relaxed);
  const uint32_t from = r >> 16 & 0xFFFF, to = std::min<uint32_t>(r & 0xFFFF, len);
  if (r && (r >> 32) == seqPat && from < to) { start = (uint64_t)from << 32; end = (uint64_t)to << 32; }
}

// Swing: where `pos` is after `real` ticks of even time (real < 2^32: one block). The position
// runs slow through the first sixteenth of each pair and fast through the second, so that the
// second sixteenth is heard late and the pair still takes its 48 ticks; everything else (loops,
// clips, the playhead, recording) goes on counting in the pattern's own ticks.
ENGINE_HOT uint64_t Engine::seqStep(uint64_t pos, uint64_t real) const {
  const uint64_t H = 24ull << 32;
  for (int i = 0; i < 4 && real; i++) {
    const uint64_t ph = (uint64_t)((uint32_t)(pos >> 32) % 48) << 32 | (uint32_t)pos;   // place in the pair
    const int second = ph >= H;
    const uint64_t left = (second ? 2 * H : H) - ph;         // of this sixteenth
    const uint64_t d = real * swingK[second] >> 30;
    if (d <= left) return pos + d;
    pos += left;
    const uint64_t used = left * swingK[2 + second] >> 30;   // the even time that took
    real = used < real ? real - used : 0;
  }
  return pos;
}

// The metronome: a click if a beat falls in [from, to) (32.32 ticks), higher on a bar's first beat.
void Engine::metroSpan(uint64_t from, uint64_t to) {
  const uint64_t Q = (uint64_t)Song::BEAT << 32;
  const uint64_t b = (from + Q - 1) / Q * Q;
  if (b >= to) return;
  const float f = b % ((uint64_t)Song::BAR << 32) == 0 ? 1568.0f : 1046.5f;   // G6 on the bar, C6 on the other beats
  const float w = 2.0f * (float)M_PI * f / sr;
  clickK = 2.0f * cosf(w);
  clickY2 = 0;
  clickY1 = sinf(w);
  clickAmp = 0.3f;
}

// Pattern mode: automation clips play too, when a clip of the playing pattern is on the playlist
// (the first one, by start): the pattern's position is taken as that clip's place in the song.
ENGINE_HOT void Engine::seqAutoPattern(uint64_t pos) {
  const Song::List &l = *song.liveList();
  for (int i = 0; i < l.count; i++) {
    const Clip &c = l.clips[i];
    if (c.kind != CLIP_PATTERN || c.index != seqPat || (c.flags & CLIP_MUTED) || (l.mute >> c.track & 1)) continue;
    const uint64_t L = (uint64_t)song.live(seqPat)->len << 32;
    if (!L) return;
    const uint64_t rel = (pos + L - ((uint64_t)(c.offset % (L >> 32)) << 32)) % L;   // ticks into the clip
    seqAuto(((uint64_t)c.start << 32) + rel);
    return;
  }
}

// Automation clips (Song mode): each playing clip sets its parameter to its line's value at `pos`,
// the start of the next block; the parameter's own smoothing does the rest. After a clip ends the
// parameter stays where the clip left it. Where two clips move the same parameter, the later track wins.
ENGINE_HOT void Engine::seqAuto(uint64_t pos) {
  const Song::List &l = *song.liveList();
  const uint32_t t = (uint32_t)(pos >> 32);
  for (int i = 0; i < l.count; i++) {
    const Clip &c = l.clips[i];
    if (c.start > t) break;
    if (c.kind != CLIP_AUTO || t >= c.start + c.len || (c.flags & CLIP_MUTED) || (l.mute >> c.track & 1)) continue;
    if (autoSkip.load(std::memory_order_relaxed) >> c.index & 1) continue;   // being recorded
    const Song::Auto &a = *song.liveAuto(c.index);
    if (!a.count || a.ch >= STRIPS || a.param >= PARAM_COUNT) continue;
    const uint64_t rel = pos - ((uint64_t)c.start << 32);
    const uint32_t whole = (uint32_t)((rel >> 32) + c.offset) % a.len;
    float v = Song::autoAt(a, whole + (float)(uint32_t)rel * (1.0f / 4294967296.0f));
    const ParamInfo &p = PARAM_INFO[a.param];
    if (p.curve == PC_ENUM) v = roundf(v * p.hi);
    const int s = slot(a.ch, a.param);
    if (target[s][a.param].load(std::memory_order_relaxed) == v) continue;
    target[s][a.param].store(v, std::memory_order_relaxed);
    moving |= 1u << s;
    autoMarks[s][a.param >> 5].fetch_or(1u << (a.param & 31), std::memory_order_relaxed);
    changeCount.fetch_add(1, std::memory_order_relaxed);
  }
}
