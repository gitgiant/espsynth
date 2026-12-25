// What a wallpaper hears (wallpaper.h: the sunset and the ridges): how loud the whole mix is at each height, low notes
// first, a tenth of a second at a time.
#pragma once
#include <Arduino.h>

class Spectro {
 public:
  static const int SLICE_MS = 100, ROWS = 96, N = 2048, HEARD = 2 * N;
  bool begin();                                  // takes its memory, 16 KB of PSRAM; false: there is none
  void slice(const int16_t *samples, float sampleRate);   // the newest HEARD samples, mono, oldest first
  const uint8_t *newest() const { return b_ && quiet_ <= 1 ? b_->level : nullptr; }   // ROWS levels; nullptr: silence
 private:
  struct Buffers { uint8_t level[ROWS]; float re[N], im[N]; };
  Buffers *b_ = nullptr;
  int quiet_ = 0;                                // slices of silence, 2: or more
  float top_ = -30;                              // dB: what counts as loudest. Follows the loudest of the last seconds
};
