// Wallpapers for the panel's home screen, with its texts on top. Moon and planets are pictures in which a small part
// moves, once a bar (2 s at 120 bpm), for a minute after the last key: each refresh wears the panel a little. The beach
// goes from day to night and back in 60 bars, the flight past the Sun and its planets takes 81: once round after the last key. In the sunset the ground and in
// the ridges and the northern lights everything is the sound, by the slices of spectro.h: one more every half bar, none in silence.
#pragma once
#include <ui/ui.h>
#include "spectro.h"

class Wallpaper : public eink::Picture {
 public:
  enum Scene : uint8_t { MOON, SUNSET, RIDGES, PLANETS, BEACH, FLIGHT, DEEP, ROCKET, AURORA };   // saved by number; the last three are for the upright panel
  bool begin();                                  // takes its memory; false: there is none
  void scene(Scene s) { scene_ = s; }
  bool hears() const { return scene_ == SUNSET || scene_ == RIDGES || scene_ == AURORA; }
  void sound(const uint8_t *levels);             // Spectro::ROWS of them, low notes first; nullptr: silence
  // From the synth: how long a bar is; which one plays, in half bars, -1: none. While it plays the steps are on its beat.
  void beat(uint32_t barMs, float bars) { barMs_ = barMs; bars_ = bars; barsAt_ = millis(); }   // a bar's length, and how many have been played (-1: it does not play)
  uint32_t seenAt() override { const uint32_t t = seenAt_; seenAt_ = 0; return t; }
  void touch() { touched_ = millis(); }          // a key: the pictures may move again
  uint32_t artMs() const { return art_; }        // about how long it takes to draw one ahead
  uint32_t steps() const { return steps_; }      // how many have been shown
  // The next picture is drawn ahead, so that a step takes only the panel's own time. A task of its own calls work() again
  // and again once threaded() is called; without one, it is drawn on the spot.
  void threaded() { threaded_ = true; }
  void work();
  bool fresh() override;
  bool under() const override { return true; }
  void draw(GFXcanvas1 &c, int y, int h) override;
 private:
  static const int POINTS = Spectro::ROWS, LINES = 17 /* ridges; upright TALL_LINES */, TALL_LINES = 52, ROWS_DEEP = 11 /* the sunset's ground; upright TALL_DEEP */, TALL_DEEP = 24, AWAKE_MS = 60000, DAY = 60, SLOT = 9, TRIP = 9 * SLOT /* frames */, AFTER_KEY_MS = 600, AHEAD_MS = 700,   // a picture of the sound is begun this long before its step
      SHORTEST_MS = 1300, EARLY_MS = 950, LATE_MS = 760;   // a step begins this long before its beat: drawing, sending, the panel's own 430; later than LATE_MS it would miss it
 
  struct Buffers { uint8_t ridge[TALL_LINES][POINTS], land[TALL_DEEP][POINTS], glow[POINTS] /* what the northern lights show */, heard[POINTS], one[eink::W / 8 * eink::H], other[eink::W / 8 * eink::H]; float shore[eink::W], wet[eink::W], hill[eink::W], crest[3][eink::W], force[3][eink::W]; union { struct { uint8_t things[eink::W / 8 * eink::H], edges[eink::W / 8 * eink::H]; }; uint8_t rays[eink::H * 297]; }; };   // one, other: the scene as it is, and its next picture
  Buffers *b_ = nullptr;
  volatile Scene scene_ = MOON;
  Scene seen() const { return tall_ || scene_ < DEEP ? (Scene)scene_ : scene_ == DEEP ? BEACH : scene_ == ROCKET ? FLIGHT : RIDGES; }   // sideways another stands in for the last three
  volatile bool fresh_ = false;
  volatile uint32_t touched_ = 0, barMs_ = 2000;
  volatile uint32_t art_ = 0;
  float bars_ = -1;
  uint32_t barsAt_ = 0, seenAt_ = 0, beatAt_ = 0, target_ = 0;   // beatAt_: of the step that is due; target_: of the last one, shown or left out
  uint32_t stepMs() const;                       // from one step to the next: a bar, or a half, or more when that is too short for the panel
  bool due();                                    // is it time for a step?
  struct Job { Scene scene; int frame, y, h; bool tall; } job_ = {}, shown_ = {MOON, 0, -1, 0, false};
  bool tall_ = false;                            // the canvas it was last given is upright
  volatile bool threaded_ = false, asked_ = false;   // asked_: job_ and next_ are work()'s until it is false again
  bool ready_ = false;                           // next_ holds job_, not shown yet
  uint8_t *now_ = nullptr, *next_ = nullptr;
  int y_ = -1, h_ = 0;                           // the rows it was last given
  void ask(int frame);
  void take();
  bool any_ = false;                             // heard has something in it
  uint32_t steppedAt_ = 0, steps_ = 0;
  int line_ = 0, newest_ = 0, drift_ = 0;
  void picture(GFXcanvas1 &c, int y, int h, int scene, int frame);
  void ridges(GFXcanvas1 &c, int y, int h);
  void beach(GFXcanvas1 &c, int y, int h, int frame);
  void flight(GFXcanvas1 &c, int y, int h, int frame);
  void land(GFXcanvas1 &c, int y);
  void canyon(GFXcanvas1 &c, int y);
  void shore(GFXcanvas1 &c, int y, int h, int frame);
  void aurora(GFXcanvas1 &c, int y, int h);
  static int swayAt(int frame, int sways);
  static float uneven(float x, int id);
};
