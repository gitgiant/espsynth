// The visualizer of the panel's home screen: a spectrogram of the whole mix, low notes at the bottom, louder is
// darker. It is written like a heart monitor: each slice of sound stays where it was drawn, and the new ones go on
// from the left again, over the oldest. So a refresh of the panel (half a second) changes only a few columns, and the
// rest neither flickers nor ghosts. In silence it stands still.
#pragma once
#include <ui/ui.h>

class Spectro : public eink::Picture {
 public:
  static const int SLICE_MS = 100, SLICE_W = 4, SLICES = eink::W / SLICE_W, ROWS = 96, N = 2048, HEARD = 2 * N;
  bool begin();                                  // takes its memory, about 44 KB of PSRAM; false: there is none
  void slice(const int16_t *samples, float sampleRate);   // the newest HEARD samples, mono, oldest first
  bool fresh() override { return fresh_; }
  const uint8_t *newest() const { return b_ && quiet_ <= 1 ? b_->level[(at_ + wide_ - 1) % wide_] : nullptr; }   // ROWS levels; nullptr: silence
  void draw(GFXcanvas1 &c, int y, int h) override;        // all of the canvas from y on, h rows
 private:
  struct Buffers { uint8_t level[SLICES][ROWS]; float re[N], im[N]; };
  Buffers *b_ = nullptr;
  volatile bool fresh_ = false;
  int at_ = 0, quiet_ = 0, wide_ = SLICES;          // wide_: how many fit across
  float top_ = -30;                              // dB: what is drawn black. Follows the loudest of the last seconds
};
