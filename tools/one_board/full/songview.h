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

class SongView : public eink::Picture {
 public:
  static const int BARS = 16, SHOWN_BARS = 4;   // that fit: of the song, of a pattern or an automation
  void show(const SongLook &look) { looks_[1 - now_] = look; now_ = 1 - now_; fresh_ = true; }
  bool fresh() override { return fresh_; }
  void draw(GFXcanvas1 &c, int y, int h) override;
 private:
  SongLook looks_[2] = {};
  volatile uint8_t now_ = 0;
  volatile bool fresh_ = false;
  void song(GFXcanvas1 &c, int y, const SongLook &l);
  void notes(GFXcanvas1 &c, int y, const SongLook &l);
  void line(GFXcanvas1 &c, int y, const SongLook &l);
};
