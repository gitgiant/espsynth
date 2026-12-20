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
  void brightness(uint8_t level);    // 0..15, every chip
  // Each 8-column block of the canvas its own level (0..15), in canvas order (left first).
  void brightness(const uint8_t *perBlock, Layout l);
  void power(bool on);
  // Sends the canvas's top-left chips*8 x 8 pixels. Skips the rows that did not change.
  // steps 0: any non-zero pixel is lit. steps n (fake grey): this is sub-frame `sub` of n; a pixel
  // is lit in about value/255 of each n sub-frames, each pixel starting at its own place in the
  // cycle so a grey area does not blink as one.
  // smooth (fake grey, any number of levels): each pixel keeps a running sum of its share of on
  // time and is lit whenever it carries over (sigma-delta), on a curve that suits the eye; a lit
  // pixel is on at least 1 tick in 8. `sub` and `steps` are not used.
  void show(const Canvas &c, Layout l, int sub = 0, int steps = 0, bool smooth = false);

private:
  int cs = -1, chips = 0;
  uint8_t shown[8][8];   // [row][chip in chain order]
  bool valid = false, on = true;
  uint8_t level[8] = {1, 1, 1, 1, 1, 1, 1, 1};   // [chip in chain order]
  uint8_t acc[8][64] = {};   // smooth: each pixel's running sum [y][x]
  uint32_t lastSetup = 0;
  void setup();
  void sendAll(uint8_t reg, uint8_t value);
  void sendRow(uint8_t reg, const uint8_t *perChip);
};
