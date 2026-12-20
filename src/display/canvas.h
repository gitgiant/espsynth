// A pixel canvas the effects draw on, apart from any hardware. One byte a pixel (0 off, 1..255
// lit). A driver with only on and off treats any non-zero as on, unless it fakes grey (`grey`).
#pragma once
#include <stdint.h>
#include <string.h>

struct Canvas {
  static const int MAX_W = 64, MAX_H = 16;
  int w, h;
  uint8_t px[MAX_W * MAX_H];
  bool grey = false;   // the output shows shades: effects may draw dim pixels and part pixels
  // Each 8-column block's light, 0..255 of the display's brightness (255: as set). A display whose
  // chips each have their own brightness (the MAX7219) uses it; clear() puts every block at 255.
  static const int BLOCKS = MAX_W / 8;
  uint8_t block[BLOCKS];

  Canvas(int width = 32, int height = 8) : w(width), h(height) { clear(); }
  void clear() { memset(px, 0, sizeof px); memset(block, 255, sizeof block); }
  // Mixes `other` in: t 0 keeps this, 1 is `other`. With shades a crossfade; without, a dissolve
  // (each pixel switches over at its own moment).
  void blend(const Canvas &other, float t);
  void set(int x, int y, uint8_t v = 255) { if (x >= 0 && x < w && y >= 0 && y < h) px[y * MAX_W + x] = v; }
  uint8_t get(int x, int y) const { return (x >= 0 && x < w && y >= 0 && y < h) ? px[y * MAX_W + x] : 0; }
  // A column from the bottom: `n` lit pixels counted up from row h-1.
  void bar(int x, int n, uint8_t v = 255) { for (int i = 0; i < n && i < h; i++) set(x, h - 1 - i, v); }
  // Text in the 5x7 font, one empty column between characters, top row at `y`. Returns its width.
  int text(int x, int y, const char *s);
  // Keeps the brighter of what is there and `v`.
  void add(int x, int y, uint8_t v) { if (get(x, y) < v) set(x, y, v); }
  // A line, both ends included (where lines cross, the brighter wins).
  void line(int x0, int y0, int x1, int y1, uint8_t v = 255);
  static int textWidth(const char *s) { return (int)strlen(s) * 6; }
};
