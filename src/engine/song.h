// The notes the board plays by itself: patterns of notes on the 8 channels, and the playlist that
// arranges them into a song, played by the sequencer inside the engine (Engine::seqBlock). Plain
// C++, like the rest of the engine.
//
// Time is counted in ticks, 96 to a quarter note. A pattern is 1 to 64 bars and holds notes for
// every channel, like a pattern in FL Studio. A bar is 4 quarter notes unless the time signature
// says otherwise (Song::setBar): one signature for the whole song.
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
  uint8_t flags;           // NOTE_SLIDE, NOTE_MUTED. Other bits are kept but mean nothing yet
  int8_t pan, fine;        // pan -100..100 (kept for a stereo amp; not heard yet); fine pitch in cents, -100..100
};
// A slide note starts no voice of its own: it bends the notes sounding on its channel to its pitch,
// arriving when it ends (as in FL Studio). Several notes sounding move together, keeping their intervals.
static const uint8_t NOTE_SLIDE = 1;
static const uint8_t NOTE_MUTED = 2;   // kept and shown (grey) but not played, slide or not (FL's muted notes)
static_assert(sizeof(SeqNote) == 10, "SeqNote must be 10 bytes: it is the wire format");

// A clip in the playlist, 12 bytes (also the wire format). It plays pattern `index` from `offset`
// ticks into the pattern for `len` ticks; past the pattern's end the pattern starts again, so a
// long clip repeats a short pattern. A clip is named by its track and start (an add on the same
// spot replaces it), like a note.
struct Clip {
  uint32_t start;          // ticks from the start of the song
  uint16_t len, offset;    // length in ticks (at least 1); where in the pattern it starts
  uint8_t track;           // 0..TRACKS-1
  uint8_t kind;            // CLIP_PATTERN or CLIP_AUTO
  uint8_t index;           // the pattern, or the automation
  uint8_t flags;           // CLIP_MUTED, or 0
};
static const uint8_t CLIP_PATTERN = 0, CLIP_AUTO = 1;   // kinds
static const uint8_t CLIP_MUTED = 1;                     // flags

// An automation's point: where (ticks from the automation's start) and the value, 0..65535 for the
// parameter's whole range (an enum's steps spread evenly over it). `shape` and `tension` (-100..100, 0:
// straight) are those of the line from here to the next point. 6 bytes, also on the wire.
struct AutoPoint { uint16_t tick, value; int8_t tension; uint8_t shape; };
static const uint8_t SHAPE_CURVE = 0, SHAPE_DOUBLE = 1, SHAPE_HOLD = 2, SHAPE_STAIRS = 3, SHAPES = 4;
static_assert(sizeof(AutoPoint) == 6, "AutoPoint must be 6 bytes: it is the wire format");
static_assert(sizeof(Clip) == 12, "Clip must be 12 bytes: it is the wire format");

class Song {
 public:
  static const int TPQ = 96;                   // ticks per quarter note (beat)
  // The time signature: BAR ticks to a bar, BEAT ticks to one of its beats (a quarter note or an
  // eighth). Set by the control thread (setBar) and only read elsewhere; a pattern keeps its length
  // in ticks, so changing the signature moves the bar lines, not the notes.
  static int BAR, BEAT;
  static const int MAX_BARS = 64;
  static const int MAX_TICKS = 65535;          // a pattern's length is a uint16
  static int maxBars() { return MAX_TICKS / BAR < MAX_BARS ? MAX_TICKS / BAR : MAX_BARS; }
  // `beats` 1..16 of a quarter note (eighths false) or an eighth. Returns false if nothing changed.
  static bool setBar(int beats, bool eighths);
  static const int PATTERNS = 16;
  static const int MAX_NOTES = 2048;           // per pattern

  static const int TRACKS = 16;
  static const int MAX_CLIPS = 512;
  static const uint32_t MAX_SONG = 999 * 4 * TPQ; // no clip ends later than this (999 bars of 4/4)
  static const int STRIPS = 11;                // an automation is for one of these (Engine::STRIPS)
  static const int AUTOS = 32;
  static const int MAX_POINTS = 128;           // per automation

  struct Buf {
    uint16_t len;                              // pattern length in ticks (a whole number of bars when it was set)
    uint16_t count;                            // notes in use, sorted by start, then channel, then key
    SeqNote notes[MAX_NOTES];
  };

  struct List {                                // the playlist
    uint32_t end;                              // the song's length: the last clip's end, in whole bars (0 if empty)
    uint16_t count;                            // clips in use, sorted by start, then track
    uint16_t mute;                             // muted tracks, a bit each
    Clip clips[MAX_CLIPS];
  };

  // An automation: one parameter of one channel (a global one: any channel) moved along the
  // lines between points, straight or bent (bend()). An automation clip plays it as a pattern clip plays a pattern: from its
  // offset, repeating every `len` ticks. Before the first point the line holds the first value,
  // after the last the last.
  struct Auto {
    uint8_t ch, param;                         // channel 0..7, parameter id (an empty automation: count 0)
    uint16_t len;                              // ticks, 1..maxBars() bars
    uint16_t count;                            // points in use, sorted by tick
    AutoPoint pts[MAX_POINTS];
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
  bool setLength(int pattern, int bars);       // 1..maxBars(); notes past the end are kept, not played
  bool setTicks(int pattern, int ticks);       // the same in ticks (a saved song's own length)
  // After setBar: every pattern keeps its number of bars (`oldBar` ticks each before), and the
  // song's end is worked out again.
  void rebar(int oldBar);
  bool clear(int pattern);
  const Buf &get(int pattern) const { return *pat[pattern].load(std::memory_order_relaxed); }
  // The playlist, the same way: an add replaces a clip on the same track and start. Returns false
  // (and changes nothing) if it would hold more than MAX_CLIPS. Bad clips are left out.
  struct ClipOp { uint8_t add; Clip c; };
  bool editList(const ClipOp *ops, int count);
  void setTrackMute(uint16_t mask);
  const List &list() const { return *lst.load(std::memory_order_relaxed); }
  // Replaces an automation (points are sorted; those past `len` are dropped). Returns false (and
  // changes nothing) for a bad index, channel, length or count.
  bool setAuto(int index, const Auto &a);
  const Auto &getAuto(int index) const { return *aut[index].load(std::memory_order_relaxed); }
  uint32_t changes() const { return changeCount; }   // counts edits, for saving
  // Whole pieces put back, for undo (history.h). The clips only: muted tracks stay as they are.
  bool putPattern(int pattern, const Buf &b);
  bool putClips(const List &l);
  // Told just before anything but the muted tracks changes (control thread). `tag`: watchTag, 0 or the take's.
  enum { A_PATTERN, THE_LIST, AN_AUTO };
  struct Watch { virtual void before(int kind, int index, uint32_t tag) = 0; } *watch = nullptr;
  uint32_t watchTag = 0;

  // ---- audio thread ----
  const Buf *live(int pattern) const { return pat[pattern].load(std::memory_order_acquire); }
  const List *liveList() const { return lst.load(std::memory_order_acquire); }
  const Auto *liveAuto(int index) const { return aut[index].load(std::memory_order_acquire); }
  static float bend(int shape, int tension, float t);   // how far from one point to the next at t, both 0..1
  static float autoAt(const Auto &a, float tick);   // the line's value at `tick` (0..len), 0..1
  void blockDone() { blocks.fetch_add(1, std::memory_order_release); }
  // Control thread: until the audio thread has finished `n` more blocks (gives up after about 50 ms).
  void waitBlocks(uint32_t n) { waitFor(blocks.load(std::memory_order_acquire) + n); }

  static bool validNote(const SeqNote &n) { return n.ch < 8 && n.key < 128 && n.vel >= 1 && n.vel < 128 && n.len >= 1; }
  static bool validClip(const Clip &c) {
    return c.track < TRACKS && (c.kind == CLIP_PATTERN ? c.index < PATTERNS : c.kind == CLIP_AUTO && c.index < AUTOS) &&
           c.len >= 1 && c.start + c.len <= MAX_SONG;
  }

 private:
  void tell(int kind, int index) { if (watch) watch->before(kind, index, watchTag); }
  Buf *takeSpare(int pattern);                 // the spare, ready to write, holding a copy of the pattern
  void publish(int pattern, Buf *b);
  void waitFor(uint32_t freeAt);               // until the audio thread has let go of a spare
  List *takeSpareList();
  void publishList(List *l);

  std::atomic<Buf *> pat[PATTERNS];
  Buf *spare = nullptr;
  uint32_t spareFreeAt = 0;                    // the spare is safe once `blocks` has passed this
  std::atomic<List *> lst{nullptr};
  List *spareList = nullptr;
  uint32_t spareListFreeAt = 0;
  std::atomic<Auto *> aut[AUTOS];
  Auto *spareAuto = nullptr;
  uint32_t spareAutoFreeAt = 0;
  std::atomic<uint32_t> blocks{0};
  void (*waitFn)() = nullptr;
  uint32_t changeCount = 0;
};
