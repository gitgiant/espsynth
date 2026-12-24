// The □ Song tab's picture (songs.inc works it): the song as in FL Studio's playlist, four tracks and 16 bars at a time
// with the notes and automation lines inside the blocks and a map of the whole song below; or one pattern's notes; or
// one automation's points. Drawn from the engine's own song by the panel's task, by what the host says to show.
#pragma once
#include <ui/ui.h>

struct SongLook {
  enum : uint8_t { SONG, NOTES, LINE };
  uint8_t screen, top;               // the first of the four tracks
  uint8_t index, ch;                 // NOTES: the pattern and its channel. LINE: the automation
  uint32_t first, at, width;         // in ticks: the left edge, the frame (or cursor) and how wide it is
  int32_t play;                      // where it plays, -1: not in what is shown
  uint32_t edits;                    // Song::changes(): only so that an edit makes this another look
  char name[4][20], about[4][20];    // SONG: the tracks. NOTES and LINE: name is what M1-M4 do
};

struct SliceLook {                   // a sound and its slices, beside them the numpad with what each key plays
  static const int COLUMNS = 2048;
  int count, page, lit;              // the slice on key 1, less one; the one played last, -1: none
  uint32_t len, at[65];
  char does[4][12], is[4][12];       // what M1-M4 do, and what that is set to
  int8_t peak[COLUMNS];              // how far the sound goes in each column of its length, 0-127
};

struct FxLook {                      // Live FX: the numpad with its effects, and the one that the knob works
  uint16_t active, kept;
  uint8_t combos, comboDown;
  int8_t focus, dj;
  uint8_t djRes, amount;
  char name[12], is[16], foot[2][40];   // foot: left and right
};

class SongView : public eink::Picture {
 public:
  static const int BARS = 16, SHOWN_BARS = 4;   // that fit: of the song, of a pattern or an automation
  void show(const SongLook &look) { looks_[1 - now_] = look; now_ = 1 - now_; what_ = SONGS; fresh_ = true; }
  void show(const SliceLook *look) { slices_ = look; what_ = SLICES; fresh_ = true; }   // it stays as it is until the next call; of two in turn
  void show(const FxLook *look) { fx_ = look; what_ = FX; fresh_ = true; }
  bool fresh() override { return fresh_; }
  void draw(GFXcanvas1 &c, int y, int h) override;
 private:
  SongLook looks_[2] = {};
  const SliceLook *volatile slices_ = nullptr;
  const FxLook *volatile fx_ = nullptr;
  enum : uint8_t { SONGS, SLICES, FX };
  volatile uint8_t what_ = SONGS;    // shows
  volatile uint8_t now_ = 0;
  volatile bool fresh_ = false;
  void song(GFXcanvas1 &c, int y, const SongLook &l);
  void notes(GFXcanvas1 &c, int y, const SongLook &l);
  void effects(GFXcanvas1 &c, int y, const FxLook &l);
  void slices(GFXcanvas1 &c, int y, const SliceLook &l);
  void line(GFXcanvas1 &c, int y, const SongLook &l);
};
