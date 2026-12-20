// A TM1637 4-digit 7-segment display. Several share one clock wire, each with its own data wire,
// so only one of them may be in the middle of a write at a time (the caller sees to that).
// A write is sent a byte at a time (step), each about 0.2 ms, so that a caller with little time
// to spare can spread it out.
#pragma once
#include <stdint.h>

class Tm1637 {
public:
  void begin(int clk, int dio);
  void set(const uint8_t seg[4], int level, bool on);   // segments left to right; level 0..7
  bool pending(uint32_t nowMs) const;   // there is something to send (or it is time to look again)
  bool step(uint32_t nowMs);            // sends the next byte; true while the write goes on
  bool found() const { return present; }   // it answered the last write
  static uint8_t digit(int d);          // the segments of 0..9
  static const uint8_t DASH = 0x40;

private:
  int clk = -1, dio = -1;
  uint8_t want[5] = {}, sending[5] = {}, shown[5] = {};   // four digits and the on/brightness byte
  int at = 0;
  bool present = false, valid = false;
  uint32_t lastTry = 0, lastSent = 0;
  void start();
  void stop();
  bool write(uint8_t b);
};
