// Undo for the song: the notes, the playlist and the automations, whoever changed them (a take, the e-ink, a page).
// Control thread only, like the edits. The song says what is about to change (Song::watch) and a copy of it is kept
// in PSRAM; undoing swaps the copy with what is there, so doing it again is the same swap.
// Changes that follow each other within PAUSE ms are one step; those of a take go by its own tag (Recorder).
#pragma once
#include "song.h"

class History : public Song::Watch {
 public:
  static const int STEPS = 24, PIECES = 12;
  static const uint32_t ROOM = 256 * 1024;     // bytes of copies in all: the oldest steps go first
  static const uint32_t PAUSE = 700;

  void init(Song *s);
  void clear();                                // another song: nothing to go back to
  void tick(uint32_t ms) { now = ms; }         // often: the time, for PAUSE
  void before(int kind, int index, uint32_t tag) override;

  // One step back (or forward). False if there is none. What changed is in `changed` until the next call.
  bool undo();
  bool redo();
  // What a single key does: undoes, and pressed again does it again. 1 undone, 2 done again, 0 nothing to do.
  int toggle();
  uint32_t changed = 0, changedAutos = 0;      // a bit a pattern, LIST; and a bit an automation
  static const uint32_t LIST = 1u << 31;

 private:
  struct Piece { uint8_t kind, index; uint32_t size; uint8_t *data; };
  struct Step { uint32_t tag; int count; Piece p[PIECES]; };
  bool copy(int kind, int index, Piece &to);
  bool put(const Piece &p);
  bool swap(Step &s);
  void drop(Step &s);
  void dropFrom(int from);
  void dropOldest();

  Song *song = nullptr;
  Step *steps = nullptr;                       // [0, pos) can be undone, [pos, n) done again
  int n = 0, pos = 0;
  uint32_t used = 0, now = 0, last = 0;
  friend struct HistoryOff;
  bool busy = false, back = false;             // back: the last thing done was an undo
};

// While it lives nothing is kept, and then there is nothing to go back to: a song is loaded, or emptied.
struct HistoryOff {
  History &h;
  explicit HistoryOff(History &of) : h(of) { h.busy = true; }
  ~HistoryOff() { h.busy = false; h.clear(); }
};
