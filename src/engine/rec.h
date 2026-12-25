// Recording live playing into the song (phase 4a): notes from MIDI and the pages, and knob moves.
// Plain C++ like the rest of the engine; control thread only (the one that edits the song).
//
// The Record button arms it (and turns the metronome on). While armed and playing, a take records:
//  - Pattern mode: notes go into the playing pattern, on the channel they were played on. The loop
//    keeps going and each pass adds on top (overdub); each pass's notes carry a group number of
//    their own, so a page can undo one pass at a time. A note held over the loop's end is cut
//    there and goes on as a new note from the start.
//  - Song mode: the take gets an empty pattern and a clip for it at the bar where it started, on the
//    first track that is free from there on. The song does not loop while recording; the clip
//    grows a bar at a time, and at the end it is cut to the bars that have something in them.
//  - Knob moves become automations (one per knob and take) with a clip on the playlist: in Song
//    mode alongside the take's clip, in Pattern mode under the pattern's first clip (made at the
//    song's end if the pattern has none). Pattern mode plays automation clips too (Engine::seqAutoPattern).
// Timing: a note's start goes to the nearest step of the Record grid (P_recGrid; Off: to the tick nearest to
// where it was heard), its length stays as played. A note moved ahead of the beat it was played before waits
// (`waiting`) until the sequencer is past that place, or it would be heard twice.
//
// What was played while nothing was recording is remembered too (`played`): keep() makes a take of it.
//
// Every input is stamped with the engine sample that was being heard when it was played (the
// caller takes the output latency off Engine::samplesRendered's count; the board also takes off
// a page's Wi-Fi lag). The sequencer's clock (Engine::seqClock) turns that into a position.
#pragma once
#include "engine.h"

class Recorder {
 public:
  // What the recorder changed in the song, for the pages.
  struct Out {
    // Notes added to `pattern` (an add replaces a note on the same channel, key and start), at most NOTES at once.
    // `exact8` is the first note's start before rounding, in 1/256 tick (for checks).
    virtual void notes(int pattern, uint16_t group, int32_t exact8, const SeqNote *n, int count) = 0;
    virtual void clips(const Song::ClipOp *ops, int count) = 0;   // playlist edits it made
    virtual void length(int pattern) = 0;                         // a pattern's length changed
    virtual void automation(int index) = 0;                       // an automation changed
    virtual void notice(const char *text) = 0;                    // something it could not do
  };
  static const int COUNT_IN_BARS = 1;
  enum : int { NOTES = 16 };
  static const int TAKE_AUTOS = 8;            // knobs recorded in one take
  static const int OUT_CLIPS = 1 + TAKE_AUTOS; // the most that Out::clips gets at once
  static const int LATCH = 110250;            // 2.5 s
  static const int TOGETHER = 6615;           // 0.15 s: a note this long before press() is still in it
  static const int RING = 8 * 44100;          // the longest that a note goes on being recorded after press() ... letGo()
  static const int EARLY = Song::TPQ / 4;     // a note this close before the count-in ends goes at the start

  void init(Engine *e, Out *o);
  void arm(bool on);                          // the Record button; the metronome follows it
  // The same button as a key that can be held. Held while something plays, it records what is played until it is let
  // go; a note still held then is recorded to its end. Let go within LATCH with nothing played, or pressed while
  // nothing plays or while Record is on, it switches Record as a click does. Times: samples heard, as for the notes.
  void press(int64_t sampleNow);
  void letGo(int64_t sampleNow);
  bool armed() const { return isArmed; }
  bool recording() const { return take; }
  void noteOn(int ch, int key, int vel, int64_t sample);
  void noteOff(int ch, int key, int64_t sample);
  void param(int ch, int id, float value, int64_t sample);
  // Call often (the board: every loop). Starts and ends takes, makes a Song-mode clip longer,
  // and passes on automation changes (at most 10 times a second).
  void poll(int64_t sampleNow);
  // Notes played since play started that no take has: into the song, as if Record had been on. In Pattern mode the
  // last time round the loop, up to the last note played; in Song mode everything back to a rest of two bars, as a new
  // pattern and clip. How many notes (0: none; -1: it could not, and a notice says why), and into which pattern.
  int keep(int64_t sampleNow, int &pattern);
  // Before undo or redo: notes still held or waiting are put in, and a take that is running ends there. In Pattern
  // mode the next poll starts a new one; in Song mode Record goes off, as a new take would put a clip on the playlist.
  void settle();
  static int gridTicks(int setting);          // P_recGrid's: 0 for Off
  // The position heard at `sample` (32.32 ticks in the pattern or song) and which time round the
  // loop; during a count-in, where play will start and how far before that it is. False if stopped.
  struct Where { bool counting; int64_t early; uint64_t pos; int32_t pass; };
  bool where(int64_t sample, Where &w);

 private:
  void update();                              // starts or ends a take
  void sendAutos();
  void startTake(const Engine::SeqClock &c);
  void endTake();
  void hold(int ch, int key, int vel, uint64_t pos, int32_t pass);   // a note begins
  void finish(int h, uint64_t endPos, int32_t endPass);
  // The undo step that changes belong to: in Song mode or with Record held the take, else each time round the loop.
  uint32_t tag(uint16_t g) const { return takes << 16 | (songTake || momentary ? 0 : g); }
  uint32_t tag() const { return tag(group); }
  int64_t onGrid(uint64_t pos) const;         // the tick a note goes to
  void put(int pattern, uint16_t group, int32_t exact8, const SeqNote *n, int count);
  void release(bool all);                     // puts in the waiting notes that the sequencer is past
  bool newPattern(uint32_t start);            // Song mode: pattern, clipStart, clipTrack for a take from here
  int freeTrack(uint32_t from, uint32_t to, bool onwards) const;
  int newAuto(int ch, int id);
  void autoPoint(int a, uint64_t pos, int32_t pass, float value);
  void say(const char *text) { if (!told) { told = true; out->notice(text); } }
  void growClip(uint32_t len);

  Engine *eng = nullptr;
  Out *out = nullptr;
  // press(): how it was then, and since then. `momentary`: on only while held; `closing`: let go, the last notes ring.
  bool pressed = false, pressArmed = false, pressPlaying = false, momentary = false, closing = false, used = false;
  int64_t pressAt = 0, closeAt = 0;
  bool isArmed = false, take = false, dead = false, songTake = false;
  int pattern = 0;
  uint32_t loopS = 0, loopE = 0;               // Pattern mode: the loop region where() last saw (loopE 0: none)
  uint64_t lastPos = 0;                        // where poll last saw the sequencer (for notes let go after a stop)
  int32_t lastPass = 0;
  int64_t sentAt = 0;
  int32_t curPass = 0;
  uint16_t group = 0;
  bool told = false;                           // one notice a take is enough
  // Song mode: the take's clip.
  uint32_t clipStart = 0, clipLen = 0, lastEnd = 0;
  uint8_t clipTrack = 0;
  // Pattern mode automations: where the pattern's first clip is.
  uint32_t autoStart = 0;
  uint16_t autoOffset = 0;
  bool autoPlaced = false;

  uint32_t takes = 0;
  bool wasOn = false;                          // play, when poll last looked
  static const int HELD = 32, PLAYED = 256;
  struct Held { uint8_t ch, key, vel; uint16_t group; uint64_t pos; int32_t pass; } held[HELD];
  struct Waiting { uint8_t pattern, count; bool song; uint16_t group; int32_t exact8; uint32_t tag; int64_t at; SeqNote n[2]; };
  // A note played while the sequencer ran: where, and how long (0: still held). `free`: no take has it.
  struct Played { uint64_t pos; int32_t pass; uint32_t len; uint16_t run; uint8_t ch, key, vel, pat; bool song, free; };
  struct Big { Waiting waiting[HELD]; Played played[PLAYED]; } *big = nullptr;   // in PSRAM
  int waitingN = 0;
  uint32_t playedN = 0;                        // written so far; the last PLAYED of them are kept
  uint16_t run = 0;                            // times play has started
  int heldN = 0;

  struct RecAuto { uint8_t ch, id, index, track; int32_t pass, last; bool dirty; } autos[TAKE_AUTOS];
  int autoN = 0;
};
