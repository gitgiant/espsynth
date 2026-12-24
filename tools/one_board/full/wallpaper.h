// Wallpapers for the panel's home screen, with its texts on top. Moon and planets are pictures in which a small part
// moves, once a bar (2 s at 120 bpm), for a minute after the last key: each refresh wears the panel a little. The beach
// goes from day to night and back in 60 bars, the flight past the Sun and its planets takes 81: once round after the last key. In the sunset the ground and in
// the ridges everything is the sound, by the spectrogram's slices (spectro.h): one more every half bar, none in silence.
#pragma once
#include <ui/ui.h>
#include "spectro.h"

class Wallpaper : public eink::Picture {
 public:
  enum Scene : uint8_t { MOON, SUNSET, RIDGES, PLANETS, BEACH, FLIGHT };
  bool begin();                                  // takes its memory; false: there is none
  void scene(Scene s) { if (s != scene_) frame_ = 0; scene_ = s; fresh_ = true; }
  bool hears() const { return scene_ == SUNSET || scene_ == RIDGES; }
  void sound(const uint8_t *levels);             // Spectro::ROWS of them, low notes first; nullptr: silence
  // From the synth: how long a bar is; which one plays, in half bars, -1: none. While it plays the steps are on its beat.
  void beat(uint32_t barMs, int32_t half) { barMs_ = barMs; half_ = half; }
  void touch() { touched_ = millis(); }          // a key: the pictures may move again
  uint32_t steps() const { return steps_; }      // how many have been drawn
  bool fresh() override;
  bool under() const override { return true; }
  void draw(GFXcanvas1 &c, int y, int h) override;
 private:
  static const int POINTS = Spectro::ROWS, LINES = 17, ROWS_DEEP = 11, AWAKE_MS = 60000, DAY = 60, SLOT = 9, TRIP = 9 * SLOT /* frames */, AFTER_KEY_MS = 600;
  struct Buffers { uint8_t ridge[LINES][POINTS], land[ROWS_DEEP][POINTS], heard[POINTS], drawn[eink::W / 8 * eink::H]; float shore[eink::W], wet[eink::W], hill[eink::W], crest[3][eink::W], force[3][eink::W]; uint8_t things[eink::W / 8 * eink::H], edges[eink::W / 8 * eink::H]; };   // drawn: the scene as it is, so that only a step costs time
  Buffers *b_ = nullptr;
  volatile Scene scene_ = MOON;
  volatile bool fresh_ = false;
  volatile uint32_t touched_ = 0, barMs_ = 2000;
  volatile int32_t half_ = -1;
  int32_t stepped_ = -1;                         // half_ at the last step
  bool due(int halves);                          // is it time for a step? every so many half bars
  int drawnY_ = -1, drawnH_ = 0;
  bool any_ = false;                             // heard has something in it
  uint32_t steppedAt_ = 0, steps_ = 0;
  int frame_ = 0, line_ = 0, newest_ = 0;
  void picture(GFXcanvas1 &c, int y, int h, int scene, int frame);
  void ridges(GFXcanvas1 &c, int y, int h);
  void beach(GFXcanvas1 &c, int y, int h);
  void flight(GFXcanvas1 &c, int y, int h);
  void land(GFXcanvas1 &c, int y);
};
