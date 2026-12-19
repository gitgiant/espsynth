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
