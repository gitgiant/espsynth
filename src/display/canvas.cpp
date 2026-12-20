#include "canvas.h"
#include "font5x7.h"

int Canvas::text(int x, int y, const char *s) {
  const int x0 = x;
  for (; *s; s++, x += 6) {
    const char c = *s >= 32 && *s <= 126 ? *s : '?';
    for (int col = 0; col < 5; col++)
      for (int row = 0; row < 7; row++)
        if (FONT5X7[c - 32][col] >> row & 1) set(x + col, y + row);
  }
  return x - x0;
}

void Canvas::line(int x0, int y0, int x1, int y1, uint8_t v) {
  const int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  const int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    add(x0, y0, v);
    if (x0 == x1 && y0 == y1) return;
    const int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void Canvas::blend(const Canvas &o, float t) {
  const int k = (int)(t * 256);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint8_t &p = px[y * MAX_W + x];
      const uint8_t q = o.px[y * MAX_W + x];
      if (grey) p = (uint8_t)((p * (256 - k) + q * k) >> 8);
      else if (((x * 37 + y * 91) * 73 & 255) < k) p = q;   // a fixed scatter of switch-over moments
    }
  for (int b = 0; b < BLOCKS; b++) block[b] = (uint8_t)((block[b] * (256 - k) + o.block[b] * k) >> 8);
}
