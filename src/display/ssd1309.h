// A 128 x 64 SSD1309 OLED (the 2.42" 4-pin board) on I2C, one bit a pixel.
#pragma once
#include <stdint.h>
#include <string.h>

class Ssd1309 {
public:
  static const int W = 128, H = 64, PAGES = H / 8;

  // Looks for the display (address 0x3C or 0x3D) and sets it up. False when nothing answers: the
  // pins are then free again.
  bool begin(int sda, int scl);
  void clear() { memset(fb, 0, sizeof fb); }
  void set(int x, int y) { if (x >= 0 && x < W && y >= 0 && y < H) fb[y >> 3][x] |= 1 << (y & 7); }
  void vline(int x, int y0, int y1);        // both ends included, either order
  void box(int x, int y, int w, int h);     // filled
  void frame(int x, int y, int w, int h);   // outline
  void text(int x, int y, const char *s, int scale = 1);   // 5x7 font, 6 columns a character
  // Sends the next 8-row strip that changed (about 1.5 ms). False when there is none left to send.
  bool step();
  bool power(bool on);   // false: no answer
  void end();            // lets go of the pins
  int address() const { return addr; }
  uint32_t errors() const { return failed; }
  void speed(int khz);   // sets the bus speed and sends the whole picture again
  int khz() const { return hz / 1000; }   // the bus speed: slowed down when sends fail

private:
  uint8_t fb[PAGES][W] = {}, shown[PAGES][W] = {};
  bool valid[PAGES] = {};   // `shown` is what the display holds
  int addr = 0, page = 0, hz = 0, fastFailed = 0;
  uint32_t failed = 0;
  bool command(const uint8_t *c, int n);
};
