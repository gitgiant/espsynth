// The messages by which one synth's display shows another synth's sound (matrixlink.h sends and receives them):
// what is in VizData, in few bytes, not the sound. Plain C++, so that tools/link_check.cpp runs it on a PC.
// A frame is 210 bytes, 40 a second. Numbers go as both boards keep them (little endian).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "viz.h"

namespace vizlink {
const int PORT = 4210;               // UDP
const int VERSION = 1;
const int SCOPE = VizData::SCOPE / 2;   // every other sample
const size_t MOST = 300;             // no message is longer
enum : uint8_t { HELLO = 1, FRAME, GRID };

// From the display, every 2 seconds: send to me, this source (-1: the mix, else a channel), the Steps grid too or not.
struct Hello { int8_t source; bool grid; };
size_t packHello(uint8_t *to, const Hello &h);
bool readHello(const uint8_t *m, size_t len, Hello &h);

// To the display: a frame with its number and the tempo (beats a minute), or the grid (sent when it changes).
size_t packFrame(uint8_t *to, uint16_t number, const VizData &d, float tempo);
size_t packGrid(uint8_t *to, const VizData &d);

// The display's end: keeps the newest frame and makes VizData of it for a moment that lies a little later.
class Receiver {
public:
  bool take(const uint8_t *m, size_t len, int64_t nowUs);   // false: not one of ours, or older than what is here
  bool fresh(int64_t nowUs) const { return got && nowUs - at < 2000000; }
  void read(VizData &d, int64_t nowUs);   // the notes since the last read; the beat runs on between frames
  float tempo = 0;
  uint32_t frames = 0, lost = 0;

private:
  VizData now = {};
  bool got = false;
  uint16_t number = 0;
  int64_t at = 0;
  float lastBeat = 0;
  void note(const VizData::Note &n);
};
}
