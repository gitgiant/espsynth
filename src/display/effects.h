// The effects: each draws VizData onto a canvas, keeping its own state (falling bars and so on)
// from frame to frame. One instance per display, so two displays never share a fall.
#pragma once
#include "canvas.h"
#include "viz.h"

class Effect {
public:
  virtual ~Effect() {}
  virtual void draw(Canvas &c, const VizData &d) = 0;   // called about 30 times a second
};

// Each synth channel a bar (w / 8 columns, the last one a gap), with a peak dot that falls slowly.
class Meters : public Effect {
public:
  void draw(Canvas &c, const VizData &d) override;
private:
  float bar[VizData::CHANNELS] = {}, hold[VizData::CHANNELS] = {};
  int holdFor[VizData::CHANNELS] = {};
};

// One bar a band, with peak dots.
class Spectrum : public Effect {
public:
  void draw(Canvas &c, const VizData &d) override;
private:
  float bar[VizData::BANDS] = {}, hold[VizData::BANDS] = {};
  int holdFor[VizData::BANDS] = {};
};

// The waveform, held still on a rising zero crossing, its height following the level.
class Scope : public Effect {
public:
  void draw(Canvas &c, const VizData &d) override;
private:
  float gain = 1;
};

// A dim dot wandering about: the board is on, nothing is playing.
class Idle : public Effect {
public:
  void draw(Canvas &c, const VizData &d) override;
private:
  int x = 0, y = 3, dx = 1, dy = 1, tick = 0;
};

// Text moving right to left, once.
class Scroller {
public:
  void start(const char *text, int width);
  bool active() const { return on; }
  void draw(Canvas &c);   // one pixel a call
private:
  char text[96] = "";
  int x = 0;
  bool on = false;
};
