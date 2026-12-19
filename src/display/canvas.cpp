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
    set(x0, y0, v);
    if (x0 == x1 && y0 == y1) return;
    const int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}
