// The effects: each draws VizData onto a canvas, keeping its own state (falling bars and so on)
// from frame to frame. One instance per display, so two displays never share a fall. Motion is
// timed in seconds (dt: since the last frame), so it is the same speed at any frame rate.
#pragma once
#include "canvas.h"
#include "viz.h"

class Effect {
public:
  virtual ~Effect() {}
  virtual void draw(Canvas &c, const VizData &d, float dt) = 0;
};

// One bar a band, with peak dots.
class Spectrum : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  float bar[VizData::BANDS] = {}, hold[VizData::BANDS] = {};
  float holdFor[VizData::BANDS] = {};
};

// The waveform, held still on a rising zero crossing, its height following the level.
class Scope : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  float gain = 1;
};

// A dim dot wandering about: the board is on, nothing is playing.
class Idle : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  int x = 0, y = 3, dx = 1, dy = 1;
  float wait = 0;
};

// Text moving right to left, once.
class Scroller {
public:
  void start(const char *text, int width);
  bool active() const { return on; }
  void draw(Canvas &c, float dt);
private:
  char text[96] = "";
  float x = 0;
  bool on = false;
};
