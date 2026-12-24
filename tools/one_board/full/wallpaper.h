// Wallpapers for the panel's home screen, with its texts on top. Moon and planets are pictures in which a small part
// moves, every 2 s, for a minute after the last key: each refresh wears the panel a little. The beach goes from day to
// night and back in two minutes, once after the last key. In the sunset the ground and in
// the ridges everything is the sound, by the spectrogram's slices (spectro.h): one more every second, none in silence.
#pragma once
#include <ui/ui.h>
#include "spectro.h"

class Wallpaper : public eink::Picture {
 public:
  enum Scene : uint8_t { MOON, SUNSET, RIDGES, PLANETS, BEACH };
  bool begin();                                  // takes its memory; false: there is none
  void scene(Scene s) { scene_ = s; fresh_ = true; }
  bool hears() const { return scene_ == SUNSET || scene_ == RIDGES; }
  void sound(const uint8_t *levels);             // Spectro::ROWS of them, low notes first; nullptr: silence
  void touch() { touched_ = millis(); }          // a key: the pictures may move again
  bool fresh() override;
  bool under() const override { return true; }
  void draw(GFXcanvas1 &c, int y, int h) override;
 private:
  static const int POINTS = Spectro::ROWS, LINES = 17, ROWS_DEEP = 11, STEP_MS = 1000, FRAME_MS = 2000, AWAKE_MS = 60000, DAY = 60 /* frames */, AFTER_KEY_MS = 600;
  struct Buffers { uint8_t ridge[LINES][POINTS], land[ROWS_DEEP][POINTS], heard[POINTS], drawn[eink::W / 8 * 200]; float shore[eink::W], hill[eink::W]; };   // drawn: the scene as it is, so that only a step costs time
  Buffers *b_ = nullptr;
  volatile Scene scene_ = MOON;
  volatile bool fresh_ = false;
  volatile uint32_t touched_ = 0;
  int drawnY_ = -1, drawnH_ = 0;
  bool any_ = false;                             // heard has something in it
  uint32_t steppedAt_ = 0;
  int frame_ = 0, line_ = 0, newest_ = 0;
  void picture(GFXcanvas1 &c, int y, int h, int scene, int frame);
  void ridges(GFXcanvas1 &c, int y, int h);
  void beach(GFXcanvas1 &c, int y, int h);
  void land(GFXcanvas1 &c, int y);
};
