// MAX7219 LED matrix modules daisy-chained (the "4 in 1" 32x8 board is four). Driven over the
// ESP32's second SPI unit with a CS pin we toggle ourselves.
#pragma once
#include <stdint.h>
#include "canvas.h"

class Max7219 {
public:
  // How the panel's chips and pixels sit, found by looking at a test pattern once:
  //   reverse:  the chip nearest DIN is on the right (false: on the left)
  //   mirror:   each 8x8 block is mirrored left to right
  //   flip:     each 8x8 block is upside down
  struct Layout { bool reverse, mirror, flip; };

  void begin(int din, int clk, int cs, int chips);
  void brightness(uint8_t level);    // 0..15
  void power(bool on);
  // Sends the canvas's top-left chips*8 x 8 pixels. Skips the rows that did not change.
  // steps 0: any non-zero pixel is lit. steps n (fake grey): this is sub-frame `sub` of n; a pixel
  // is lit in about value/255 of each n sub-frames, each pixel starting at its own place in the
  // cycle so a grey area does not blink as one.
  void show(const Canvas &c, Layout l, int sub = 0, int steps = 0);

private:
  int cs = -1, chips = 0;
  uint8_t shown[8][8];   // [row][chip in chain order]
  bool valid = false, on = true;
  uint8_t level = 1;
  uint32_t lastSetup = 0;
  void setup();
  void sendAll(uint8_t reg, uint8_t value);
  void sendRow(uint8_t reg, const uint8_t *perChip);
};
