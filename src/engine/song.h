// The notes the board plays by itself: patterns of notes on the 8 channels, looped by the
// sequencer inside the engine (Engine::seqBlock). Plain C++, like the rest of the engine.
//
// Time is counted in ticks, 96 to a quarter note (a beat). A pattern is 1 to 64 bars of 4 beats
// and holds notes for every channel, like a pattern in FL Studio.
//
// Threads: the control thread is the only one that changes patterns; the audio thread only reads
// the pattern that is playing. An edit is never made in place: the pattern is copied into a spare
// buffer, changed there, and the new buffer is published in one step (an atomic pointer). The
// audio thread picks it up at the start of its next block, so it never sees half an edit. The old
// buffer becomes the spare once the audio thread has finished any block that may still read it.
#pragma once
#include <atomic>
#include <stdint.h>

// One note, 10 bytes. The same bytes go over the WebSocket (little-endian; see protocol.h).
struct SeqNote {
  uint16_t start, len;     // ticks from the start of the pattern; length in ticks (at least 1)
  uint8_t ch, key, vel;    // channel 0..7, MIDI note 0..127, velocity 1..127
  uint8_t flags;           // NOTE_SLIDE, or 0. Other bits are kept but mean nothing yet
  int8_t pan, fine;        // pan -100..100 (kept for a stereo amp; not heard yet); fine pitch in cents, -100..100
};
// A slide note starts no voice of its own: it bends the notes sounding on its channel to its pitch,
// arriving when it ends (as in FL Studio). Several notes sounding move together, keeping their intervals.
static const uint8_t NOTE_SLIDE = 1;
static_assert(sizeof(SeqNote) == 10, "SeqNote must be 10 bytes: it is the wire format");

class Song {
 public:
  static const int TPQ = 96;                   // ticks per quarter note (beat)
  static const int BAR = 4 * TPQ;
  static const int MAX_BARS = 64;
  static const int PATTERNS = 16;
  static const int MAX_NOTES = 2048;           // per pattern

  struct Buf {
    uint16_t len;                              // pattern length in ticks, a whole number of bars
    uint16_t count;                            // notes in use, sorted by start, then channel, then key
    SeqNote notes[MAX_NOTES];
  };

  // Allocates the buffers (PSRAM on the board). `wait` is called while an edit waits for the
  // audio thread to let go of the spare buffer; it should sleep about a millisecond. Leave it
  // null when the audio runs on the same thread as the edits (a PC render).
  void init(void (*wait)());

  // ---- control thread ----
  // An edit: deletes and adds, applied together. A delete names a note by channel, key and start;
  // an add replaces any note with the same channel, key and start. Returns false (and changes
  // nothing) if the pattern would hold more than MAX_NOTES or the pattern number is out of range.
  struct Op { uint8_t add; SeqNote n; };
  bool edit(int pattern, const Op *ops, int count);
  bool setLength(int pattern, int bars);       // 1..MAX_BARS; notes past the end are kept, not played
  bool clear(int pattern);
  const Buf &get(int pattern) const { return *pat[pattern].load(std::memory_order_relaxed); }
  uint32_t changes() const { return changeCount; }   // counts edits, for saving

  // ---- audio thread ----
  const Buf *live(int pattern) const { return pat[pattern].load(std::memory_order_acquire); }
  void blockDone() { blocks.fetch_add(1, std::memory_order_release); }

  static bool validNote(const SeqNote &n) { return n.ch < 8 && n.key < 128 && n.vel >= 1 && n.vel < 128 && n.len >= 1; }

 private:
  Buf *takeSpare(int pattern);                 // the spare, ready to write, holding a copy of the pattern
  void publish(int pattern, Buf *b);

  std::atomic<Buf *> pat[PATTERNS];
  Buf *spare = nullptr;
  uint32_t spareFreeAt = 0;                    // the spare is safe once `blocks` has passed this
  std::atomic<uint32_t> blocks{0};
  void (*waitFn)() = nullptr;
  uint32_t changeCount = 0;
};
