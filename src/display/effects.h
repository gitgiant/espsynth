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

// ---- Animations (animations.cpp): moved by the sound, the notes and the beat ----

// A wireframe cube spinning in each 8x8 block; each grows with its quarter of the spectrum,
// and all of them kick on the beat while the sequencer plays.
class Cubes : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  float angle[4][2] = {{0, 0}, {0.8f, 0.3f}, {1.6f, 0.9f}, {2.4f, 1.5f}};
  float size[4] = {};
  float kick = 0, lastBeat = -1;
  Canvas block{8, 8};
};

// Flying through stars: faster with the level, a burst on each note.
class Stars : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  static const int N = 24;
  float x[N], y[N], z[N];
  bool ready = false;
  float boost = 0;
  void place(int i, bool anywhere);
};

// The spectrum as stacked ridge lines (the "Unknown Pleasures" look): the newest line at the
// bottom, each older one two pixels higher, peaks rising out of the middle of flat lines, and every
// ridge hiding the lines behind it.
class Terrain : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  static const int GAP = 2;   // pixels between lines: one dark row, so they do not merge
  static const int ROWS = Canvas::MAX_H / GAP, COLS = Canvas::MAX_W;
  float row[ROWS][COLS] = {};   // heights in pixels, one a column
  float now[COLS] = {};
  float move = 0;   // 0..1: towards the next shift back
};

// A ball for each note, thrown up from its key (low notes left), higher for harder notes,
// bouncing until it settles.
class Balls : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  static const int N = 12;
  struct Ball { float x, y, vx, vy, life; } b[N] = {};
  int next = 0;
};

// A drop for each note, falling from its key's column (faster for harder notes), splashing
// on the bottom row.
class Rain : public Effect {
public:
  void draw(Canvas &c, const VizData &d, float dt) override;
private:
  static const int N = 24;
  struct Drop { float x, y, v, splash; bool on; } r[N] = {};
  int next = 0;
};

// A short message held in the middle (a new tempo, say), over whatever is playing.
class Popup {
public:
  void show(const char *text, float seconds);
  bool active() const { return left > 0; }
  void draw(Canvas &c, float dt);
private:
  char text[16] = "";
  float left = 0;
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
