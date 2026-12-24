#include "songview.h"
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include "src/engine/engine.h"

extern Engine engine;
using eink::BLACK;
using eink::WHITE;
static const int W = eink::W;

static int widthOf(GFXcanvas1 &c, const char *s) { int16_t x, y; uint16_t w, h; c.getTextBounds(s, 0, 0, &x, &y, &w, &h); return w + x; }
static void write(GFXcanvas1 &c, const GFXfont *f, int x, int y, const char *s, uint16_t ink = BLACK, int room = 0) {
  c.setFont(f);
  c.setTextColor(ink);
  char t[24];
  snprintf(t, sizeof t, "%s", s);
  for (int n = strlen(t); room && n && widthOf(c, t) > room;) t[--n] = 0;
  c.setCursor(x, y);
  c.print(t);
}
static void cap(GFXcanvas1 &c, int x, int y, int key) {   // M1-M4 as a key cap, as in the menus
  const char t[] = {'M', (char)('1' + key), 0};
  write(c, &FreeSans9pt7b, x + 6, y, t);
  c.drawRoundRect(x, y - 17, widthOf(c, t) + 11, 23, 4, BLACK);
}
static void dotted(GFXcanvas1 &c, int x, int y0, int y1, int gap) { for (int y = y0; y < y1; y += gap) c.drawPixel(x, y, BLACK); }
static void playLine(GFXcanvas1 &c, int x, int y0, int y1) {
  c.fillRect(x - 1, y0, 3, y1 - y0, WHITE);
  c.drawFastVLine(x, y0, y1 - y0, BLACK);
  c.fillTriangle(x - 5, y0 - 6, x + 5, y0 - 6, x, y0, BLACK);
}
static void frame(GFXcanvas1 &c, int x0, int y0, int x1, int y1) {   // two pixels, with a clear rim on both sides
  for (int i = -1; i < 3; i++) c.drawRect(x0 + i, y0 + i, x1 - x0 - 2 * i, y1 - y0 - 2 * i, i < 0 || i > 1 ? WHITE : BLACK);
}
static int keyRow(int key, int lo, int hi, int y, int h, int thick) { return y + (int)((long)(h - thick) * (hi - key) / max(hi - lo, 1)); }

// A line's value at each pixel of a row, joined up; below it a light shade. In a block of the song (`block`) the line is
// thicker and the shade a full gray, so that it reads at 7 mm high.
static void curve(GFXcanvas1 &c, const Song::Auto &a, float tick, float perPixel, int x0, int x1, int y, int h, bool block = false) {
  const int thick = block ? 3 : 2;
  int was = -1;
  for (int x = x0; x < x1; x++, tick += perPixel) {
    while (tick >= a.len) { tick -= a.len; was = -1; }   // it starts again: a gap
    const int at = y + lroundf((h - thick) * (1 - Song::autoAt(a, tick)));
    const int from = was < 0 ? at : min(was, at), to = was < 0 ? at : max(was, at);
    c.drawFastVLine(x, from, to - from + thick, BLACK);
    for (int s = to + thick + 2; s < y + h; s++) if (block ? !((x + s) & 1) : !(s & 1) && (x + (s & 2)) % 4 == 0) c.drawPixel(x, s, BLACK);
    was = at;
  }
}

void SongView::draw(GFXcanvas1 &c, int y, int h) {
  fresh_ = false;
  const SongLook l = looks_[now_];
  c.fillRect(0, y, W, h, WHITE);
  if (l.screen == SongLook::SONG) song(c, y, l);
  else if (l.screen == SongLook::NOTES) notes(c, y, l);
  else line(c, y, l);
}

void SongView::song(GFXcanvas1 &c, int y, const SongLook &l) {
  static const int X = 192, BW = 37, RH = 39, TOP = 20, ROWS = 4;
  const int bar = Song::BAR, y0 = y + TOP, y1 = y0 + ROWS * RH;
  const float px = (float)BW / bar;
  const Song::List &list = engine.song.list();
  const int count = min((int)list.count, (int)Song::MAX_CLIPS);
  for (int b = 0; b <= BARS; b += 4) {
    if (b < BARS) write(c, &FreeSans9pt7b, X + b * BW + 2, y + 14, String(l.first / bar + b + 1).c_str());
    dotted(c, min(X + b * BW, W - 1), y0, y1, 3);
  }
  const uint32_t last = l.first + BARS * bar;
  for (int r = 0; r < ROWS; r++) {
    const int track = l.top + r, ry = y0 + r * RH, by = ry + 1, bh = RH - 3;
    cap(c, 6, ry + 26, r);
    write(c, &FreeSansBold9pt7b, 48, ry + 16, l.name[r], BLACK, X - 54);
    write(c, &FreeSans9pt7b, 48, ry + 33, l.about[r], BLACK, X - 54);
    for (int i = 0; i < count; i++) {
      const Clip k = list.clips[i];
      if (k.track != track || k.start >= last || k.start + k.len <= l.first) continue;
      const uint32_t from = max(k.start, l.first), to = min(k.start + k.len, last);
      const int x0 = X + lroundf((from - l.first) * px) + 1, x1 = max(X + (int)lroundf((to - l.first) * px) - 1, x0 + 2);
      c.fillRect(x0, by, x1 - x0, bh, WHITE);
      if (k.flags & CLIP_MUTED) { for (int x = x0; x < x1; x += 2) { c.drawPixel(x, by, BLACK); c.drawPixel(x, by + bh - 1, BLACK); } }
      else c.drawRect(x0, by, x1 - x0, bh, BLACK);
      const int iy = by + 3, ih = bh - 6;
      if (k.kind == CLIP_AUTO) {
        const Song::Auto &a = engine.song.getAuto(k.index % Song::AUTOS);
        if (a.count && a.len) curve(c, a, (from - k.start + k.offset) % a.len, 1 / px, x0 + 1, x1 - 1, iy, ih, true);
        continue;
      }
      const Song::Buf &p = engine.song.get(k.index % Song::PATTERNS);
      const int notes = min((int)p.count, (int)Song::MAX_NOTES), len = max((int)p.len, 1);
      int lo = 127, hi = 0;
      for (int n = 0; n < notes; n++) if (p.notes[n].start < len) { lo = min(lo, (int)p.notes[n].key); hi = max(hi, (int)p.notes[n].key); }
      const int thick = constrain(ih / (hi - lo + 1), 2, 4);
      const bool flat = hi - lo < 3;   // a drum: in the middle
      for (long rep = (long)k.start - k.offset; rep < (long)to; rep += len) {
        if (rep + len <= (long)from) continue;
        if (rep > (long)from) { const int x = X + lroundf((rep - (long)l.first) * px); c.drawFastVLine(x, by, 4, BLACK); c.drawFastVLine(x, by + bh - 4, 4, BLACK); }
        for (int n = 0; n < notes; n++) {
          const SeqNote &s = p.notes[n];
          const long a = rep + s.start, b = min(a + (long)s.len, rep + len);
          if (s.start >= len || s.flags & NOTE_MUTED || a < (long)from || a >= (long)to) continue;
          const int nx = X + (int)((a - (long)l.first) * px) + 1, nw = max((int)((min(b, (long)to) - a) * px) - 1, 2);
          if (flat) c.fillRect(nx, iy + ih / 2 - 4 + (hi - s.key) * 3, min(nw, x1 - 1 - nx), 8, BLACK);
          else c.fillRect(nx, keyRow(s.key, lo, hi, iy, ih, thick), min(nw, x1 - 1 - nx), thick, BLACK);
        }
      }
      if (from == k.start && x1 - x0 > 2 * BW - 4) {   // the pattern's number, where there is room
        const String t(k.index + 1);
        c.setFont(&FreeSansBold9pt7b);
        const int w = widthOf(c, t.c_str()) + 6;
        c.fillRect(x0, by, w + 1, 18, WHITE);
        c.fillRect(x0, by, w, 17, BLACK);
        write(c, &FreeSansBold9pt7b, x0 + 2, by + 14, t.c_str(), WHITE);
      }
    }
  }
  if (l.play >= (int32_t)l.first && l.play < (int32_t)last) playLine(c, X + (int)((l.play - l.first) * px), y0 - 1, y1);
  if (l.at >= l.first && l.at < last) frame(c, X + (int)((l.at - l.first) * px), y0 - 2, X + (int)((min(l.at + l.width, last) - l.first) * px), y1);

  // The map: a line for each track, the part that is shown above in a box.
  const int my = y1 + 5, mh = 20;
  const uint32_t end = max(max(list.end, last), (uint32_t)(32 * bar));
  const float mx = (float)(W - 12) / end;
  int tracks = 8;
  for (int i = 0; i < count; i++) tracks = max(tracks, list.clips[i].track + 1);
  const int gap = tracks > 8 ? 1 : 2;
  for (int i = 0; i < count; i++) {
    const Clip k = list.clips[i];
    const int x = 6 + (int)(k.start * mx);
    c.drawFastHLine(x, my + 2 + k.track * gap, max((int)(k.len * mx) - 1, 1), BLACK);
  }
  const int bx = 6 + (int)(l.first * mx), bw = (int)(BARS * bar * mx);
  c.drawRect(bx - 2, my - 1, bw + 4, mh + 2, BLACK);
  c.drawRect(bx - 1, my, bw + 2, mh, BLACK);
  if (l.play >= 0) c.fillRect(6 + (int)(l.play * mx), my - 1, 2, mh + 2, BLACK);
}

// What the pattern's and the automation's screens share: bars and beats along the top, M1-M4 at the foot.
static const int GX = 50, GY = 20, GH = 146;
static float grid(GFXcanvas1 &c, int y, const SongLook &l, uint32_t len) {
  const int bar = Song::BAR, beat = max(Song::BEAT, 1);
  const float px = (float)(W - 4 - GX) / (SongView::SHOWN_BARS * bar);
  for (uint32_t t = l.first; t <= l.first + SongView::SHOWN_BARS * bar; t += beat) {
    const int x = GX + lroundf((t - l.first) * px);
    const bool on = t % bar == 0;
    if (t <= len) dotted(c, x, y + GY, y + GY + GH, on ? 2 : 6);
    if (on && t < len) write(c, &FreeSans9pt7b, x + 2, y + 14, String(t / bar + 1).c_str());
  }
  for (int i = 0; i < 4; i++) {
    if (!l.name[i][0]) continue;
    cap(c, 8 + i * 196, y + 194, i);
    write(c, &FreeSansBold12pt7b, 52 + i * 196, y + 195, l.name[i]);
  }
  return px;
}
static void cursor(GFXcanvas1 &c, int y, const SongLook &l, float px) {
  const int x = GX + (int)((l.at - l.first) * px), w = max((int)(l.width * px), 5);
  c.drawRect(x, y + GY - 2, w, GH + 4, BLACK);
  c.drawRect(x + 1, y + GY - 1, w - 2, GH + 2, BLACK);
  c.fillTriangle(x + w / 2 - 6, y + GY - 10, x + w / 2 + 6, y + GY - 10, x + w / 2, y + GY - 3, BLACK);
}

void SongView::notes(GFXcanvas1 &c, int y, const SongLook &l) {
  const Song::Buf &p = engine.song.get(l.index % Song::PATTERNS);
  const int count = min((int)p.count, (int)Song::MAX_NOTES);
  const float px = grid(c, y, l, p.len);
  int lo = 127, hi = 0;
  for (int i = 0; i < count; i++) if (p.notes[i].ch == l.ch && p.notes[i].start < p.len) { lo = min(lo, (int)p.notes[i].key); hi = max(hi, (int)p.notes[i].key); }
  if (lo > hi) lo = 55, hi = 65;
  while (hi - lo < 11) { hi++; if (hi - lo < 11) lo--; }
  const float rh = (float)GH / (hi - lo + 1);
  static const char *const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  auto rowY = [&](int key) { return y + GY + (int)((hi - key) * rh); };
  int named = 9999;
  for (int k = lo; k <= hi; k++) {   // a line under each C, names as far as they fit
    if (k % 12 == 0) for (int x = GX; x < W - 4; x += 4) c.drawPixel(x, rowY(k - 1), BLACK);
    const int ty = rowY(k) + (int)(rh / 2) + 6;
    bool used = k % 12 == 0;
    for (int i = 0; i < count && !used; i++) used = p.notes[i].ch == l.ch && p.notes[i].key == k && p.notes[i].start < p.len;
    if (!used || named - ty < 17) continue;
    named = ty;
    write(c, &FreeSans9pt7b, 4, ty, (String(NAMES[k % 12]) + String(k / 12 - 1)).c_str());
  }
  const uint32_t last = l.first + SHOWN_BARS * Song::BAR;
  for (int i = 0; i < count; i++) {
    const SeqNote &n = p.notes[i];
    if (n.ch != l.ch || n.start >= p.len || n.start >= last || n.start + n.len <= l.first) continue;
    const int x0 = GX + (int)((max((uint32_t)n.start, l.first) - l.first) * px) + 1, x1 = GX + (int)((min((uint32_t)n.start + n.len, last) - l.first) * px);
    const int ny = rowY(n.key), nh = max((int)rh - 1, 3);
    if (n.flags & NOTE_MUTED) c.drawRect(x0, ny, max(x1 - x0, 3), nh, BLACK);
    else c.fillRect(x0, ny, max(x1 - x0, 3), nh, BLACK);
  }
  if (l.play >= (int32_t)l.first && l.play < (int32_t)last) playLine(c, GX + (int)((l.play - l.first) * px), y + GY - 1, y + GY + GH);
  cursor(c, y, l, px);
}

void SongView::line(GFXcanvas1 &c, int y, const SongLook &l) {
  const Song::Auto &a = engine.song.getAuto(l.index % Song::AUTOS);
  const float px = grid(c, y, l, a.len);
  write(c, &FreeSans9pt7b, 4, y + GY + 13, "max");
  write(c, &FreeSans9pt7b, 4, y + GY + GH, "min");
  if (a.count && a.len > l.first) curve(c, a, l.first, 1 / px, GX, GX + (int)((min((uint32_t)a.len, l.first + SHOWN_BARS * Song::BAR) - l.first) * px), y + GY, GH);
  for (int i = 0; i < min((int)a.count, (int)Song::MAX_POINTS); i++) {
    if (a.pts[i].tick < l.first || a.pts[i].tick > l.first + SHOWN_BARS * Song::BAR) continue;
    const int x = GX + (int)((a.pts[i].tick - l.first) * px), at = y + GY + lroundf((GH - 2) * (1 - a.pts[i].value / 65535.0f));
    c.fillCircle(x, at, 5, BLACK);
    if (a.pts[i].tick < l.at || a.pts[i].tick >= l.at + l.width) c.fillCircle(x, at, 3, WHITE);   // the one at the cursor is filled
  }
  if (l.play >= (int32_t)l.first && l.play < (int32_t)(l.first + SHOWN_BARS * Song::BAR)) playLine(c, GX + (int)((l.play - l.first) * px), y + GY - 1, y + GY + GH);
  cursor(c, y, l, px);
}
