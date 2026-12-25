#include "songview.h"
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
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
static const char *const ROW_KEYS[] = {"Num", "/", "*", "-"};
static void cap(GFXcanvas1 &c, int x, int y, int key) {   // the row keys, as key caps
  const char *t = ROW_KEYS[key];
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
  c.fillRect(0, y, c.width(), h, WHITE);
  if (c.width() < c.height()) { upright(c, y, h); return; }
  if (what_ == SLICES) { slices(c, y, *slices_); return; }
  if (what_ == FX) { effects(c, y, *fx_); return; }
  if (l.screen == SongLook::SONG) song(c, y, l);
  else if (l.screen == SongLook::NOTES) notes(c, y, l);
  else line(c, y, l);
}

// One block of the song with what is in it. X: where l.first is, px: pixels a tick, room: from what width on it has its number.
void SongView::clip(GFXcanvas1 &c, const SongLook &l, const Clip &k, int X, float px, int by, int bh, uint32_t last, int room) {
  const uint32_t from = max(k.start, l.first), to = min(k.start + k.len, last);
  const int x0 = X + lroundf((from - l.first) * px) + 1, x1 = max(X + (int)lroundf((to - l.first) * px) - 1, x0 + 2);
  c.fillRect(x0, by, x1 - x0, bh, WHITE);
  if (k.flags & CLIP_MUTED) { for (int x = x0; x < x1; x += 2) { c.drawPixel(x, by, BLACK); c.drawPixel(x, by + bh - 1, BLACK); } }
  else c.drawRect(x0, by, x1 - x0, bh, BLACK);
  const int iy = by + 3, ih = bh - 6;
  if (k.kind == CLIP_AUTO) {
    const Song::Auto &a = engine.song.getAuto(k.index % Song::AUTOS);
    if (a.count && a.len) curve(c, a, (from - k.start + k.offset) % a.len, 1 / px, x0 + 1, x1 - 1, iy, ih, true);
    return;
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
  if (from == k.start && x1 - x0 > room) {   // the pattern's number, where there is room
    const String t(k.index + 1);
    c.setFont(&FreeSansBold9pt7b);
    const int w = widthOf(c, t.c_str()) + 6;
    c.fillRect(x0, by, w + 1, 18, WHITE);
    c.fillRect(x0, by, w, 17, BLACK);
    write(c, &FreeSansBold9pt7b, x0 + 2, by + 14, t.c_str(), WHITE);
  }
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
    write(c, &FreeSansBold9pt7b, 57, ry + 16, l.name[r], BLACK, X - 62);
    write(c, &FreeSans9pt7b, 57, ry + 33, l.about[r], BLACK, X - 62);
    for (int i = 0; i < count; i++) {
      const Clip k = list.clips[i];
      if (k.track != track || k.start >= last || k.start + k.len <= l.first) continue;
      clip(c, l, k, X, px, by, bh, last, 2 * BW - 4);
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

// What the pattern's and the automation's screens share: bars and beats along the top, the row keys at the foot.
struct Place { int x, y, h, right; };
static Place gridPlace(GFXcanvas1 &c) { return c.width() > c.height() ? Place{50, 20, 146, W - 4} : Place{32, 26, 574, c.width() - 2}; }
static void keyStrip(GFXcanvas1 &c, int y, const char (*name)[20], const char (*is)[20]);
static float grid(GFXcanvas1 &c, int y, const SongLook &l, uint32_t len) {
  const auto [GX, GY, GH, right] = gridPlace(c);
  const int bar = Song::BAR, beat = max(Song::BEAT, 1);
  const float px = (float)(right - GX) / (l.bars * bar);
  for (uint32_t t = l.first; t <= l.first + l.bars * bar; t += beat) {
    const int x = GX + lroundf((t - l.first) * px);
    const bool on = t % bar == 0;
    if (t <= len) dotted(c, x, y + GY, y + GY + GH, on ? 2 : 6);
    if (on && t < len) write(c, &FreeSans9pt7b, x + 2, y + 14, String(t / bar + 1).c_str());
  }
  if (c.width() < c.height()) { keyStrip(c, y + GY + GH + 10, l.name, nullptr); return px; }
  for (int i = 0; i < 4; i++) {
    if (!l.name[i][0]) continue;
    cap(c, 8 + i * 196, y + 194, i);
    write(c, &FreeSansBold12pt7b, 62 + i * 196, y + 195, l.name[i]);
  }
  return px;
}
static void cursor(GFXcanvas1 &c, int y, const SongLook &l, float px) {
  const auto [GX, GY, GH, right] = gridPlace(c);
  const int x = GX + (int)((l.at - l.first) * px), w = max((int)(l.width * px), 5);
  c.drawRect(x, y + GY - 2, w, GH + 4, BLACK);
  c.drawRect(x + 1, y + GY - 1, w - 2, GH + 2, BLACK);
  c.fillTriangle(x + w / 2 - 6, y + GY - 10, x + w / 2 + 6, y + GY - 10, x + w / 2, y + GY - 3, BLACK);
}

void SongView::notes(GFXcanvas1 &c, int y, const SongLook &l) {
  const auto [GX, GY, GH, right] = gridPlace(c);
  const Song::Buf &p = engine.song.get(l.index % Song::PATTERNS);
  const int count = min((int)p.count, (int)Song::MAX_NOTES);
  const float px = grid(c, y, l, p.len);
  int lo = 127, hi = 0;
  for (int i = 0; i < count; i++) if (p.notes[i].ch == l.ch && p.notes[i].start < p.len) { lo = min(lo, (int)p.notes[i].key); hi = max(hi, (int)p.notes[i].key); }
  if (lo > hi) lo = 55, hi = 65;
  const int least = GH > 300 ? 23 : 11;
  while (hi - lo < least) { hi++; if (hi - lo < least) lo--; }
  const float rh = (float)GH / (hi - lo + 1);
  static const char *const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  auto rowY = [&, GY = GY](int key) { return y + GY + (int)((hi - key) * rh); };
  int named = 9999;
  for (int k = lo; k <= hi; k++) {   // a line under each C, names as far as they fit
    if (k % 12 == 0) for (int x = GX; x < right; x += 4) c.drawPixel(x, rowY(k - 1), BLACK);
    const int ty = rowY(k) + (int)(rh / 2) + 6;
    bool used = k % 12 == 0;
    for (int i = 0; i < count && !used; i++) used = p.notes[i].ch == l.ch && p.notes[i].key == k && p.notes[i].start < p.len;
    if (!used || named - ty < 17) continue;
    named = ty;
    write(c, &FreeSans9pt7b, 4, ty, (String(NAMES[k % 12]) + String(k / 12 - 1)).c_str());
  }
  const uint32_t last = l.first + l.bars * Song::BAR;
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
  const auto [GX, GY, GH, right] = gridPlace(c);
  const Song::Auto &a = engine.song.getAuto(l.index % Song::AUTOS);
  const float px = grid(c, y, l, a.len);
  write(c, &FreeSans9pt7b, 4, y + GY + 13, "max");
  write(c, &FreeSans9pt7b, 4, y + GY + GH, "min");
  if (a.count && a.len > l.first) curve(c, a, l.first, 1 / px, GX, GX + (int)((min((uint32_t)a.len, l.first + l.bars * Song::BAR) - l.first) * px), y + GY, GH);
  for (int i = 0; i < min((int)a.count, (int)Song::MAX_POINTS); i++) {
    if (a.pts[i].tick < l.first || a.pts[i].tick > l.first + l.bars * Song::BAR) continue;
    const int x = GX + (int)((a.pts[i].tick - l.first) * px), at = y + GY + lroundf((GH - 2) * (1 - a.pts[i].value / 65535.0f));
    c.fillCircle(x, at, 5, BLACK);
    if (a.pts[i].tick < l.at || a.pts[i].tick >= l.at + l.width) c.fillCircle(x, at, 3, WHITE);   // the one at the cursor is filled
  }
  if (l.play >= (int32_t)l.first && l.play < (int32_t)(l.first + l.bars * Song::BAR)) playLine(c, GX + (int)((l.play - l.first) * px), y + GY - 1, y + GY + GH);
  cursor(c, y, l, px);
}

// The keys as they lie on the numpad: cap, column, row, columns and rows taken. In the order of the slices (padplay.h), then Num.
struct SliceKey { const char *cap; uint8_t x, y, w, h; };
static const SliceKey SLICE_CAPS[] = {{"1", 0, 3, 1, 1}, {"2", 1, 3, 1, 1}, {"3", 2, 3, 1, 1}, {"4", 0, 2, 1, 1}, {"5", 1, 2, 1, 1}, {"6", 2, 2, 1, 1},
  {"7", 0, 1, 1, 1}, {"8", 1, 1, 1, 1}, {"9", 2, 1, 1, 1}, {"0", 0, 4, 2, 1}, {".", 2, 4, 1, 1}, {"Enter", 3, 3, 1, 2}, {"+", 3, 1, 1, 2}, {"-", 3, 0, 1, 1},
  {"*", 2, 0, 1, 1}, {"/", 1, 0, 1, 1}, {"Num", 0, 0, 1, 1}};
static const int CAPS = 17;

void SongView::slices(GFXcanvas1 &c, int y, const SliceLook &l) {
  const bool up = c.width() < c.height();
  const int X = up ? 3 : 10, WIDE = up ? 266 : 430, TOP = up ? 10 : 14, TALL = up ? 130 : 90;
  auto column = [&](int32_t at) { return X + (int)((int64_t)at * WIDE / max(l.len, (uint32_t)1)); };
  // The most the sound does between two places in it.
  auto most = [&](uint32_t from, uint32_t to) {
    const int a = min((int)((uint64_t)from * SliceLook::COLUMNS / max(l.len, (uint32_t)1)), SliceLook::COLUMNS - 1), b = min((int)((uint64_t)to * SliceLook::COLUMNS / max(l.len, (uint32_t)1)), +SliceLook::COLUMNS);
    int m = 0;
    for (int i = a; i < max(b, a + 1); i++) m = max(m, (int)l.peak[i]);
    return m;
  };
  const int mid = y + TOP + TALL / 2;
  const bool lit = l.lit >= 0 && l.lit < l.count;
  const int lx0 = lit ? column(l.at[l.lit]) : -1, lx1 = lit ? column(l.at[l.lit + 1]) : -1;
  if (lit) c.fillRect(lx0, y + TOP, max(lx1 - lx0, 2), TALL, BLACK);
  if (!l.len) write(c, &FreeSans9pt7b, X, mid + 5, "No sample here");
  else for (int i = 0; i < WIDE; i++) {
    const int p = most((uint64_t)i * l.len / WIDE, (uint64_t)(i + 1) * l.len / WIDE) * (TALL / 2 - 2) / 127, x = X + i;
    c.drawFastVLine(x, mid - p, 2 * p + 1, x >= lx0 && x < lx1 ? WHITE : BLACK);
  }
  for (int i = 0; i < l.count; i++) {   // the cuts; those on the keys now reach out above
    const int x = column(l.at[i]);
    const bool here = i >= l.page && i < l.page + CAPS - 1;
    if (!(x > lx0 && x < lx1)) dotted(c, x, y + TOP, y + TOP + TALL, 3);
    c.drawFastVLine(x, y + TOP - (here ? 8 : 2), here ? 10 : 4, BLACK);
  }
  char does[4][20], is[4][20];
  for (int i = 0; i < 4; i++) { strcpy(does[i], l.does[i]); strcpy(is[i], l.is[i]); }
  if (up) keyStrip(c, y + 225, does, is);
  else for (int i = 0; i < 4; i++) {
    const int kx = 8 + (i & 1) * 214, ky = y + 142 + (i >> 1) * 42;
    cap(c, kx, ky, i);
    write(c, &FreeSansBold12pt7b, kx + 53, ky + 1, l.does[i]);
    c.setFont(&FreeSansBold12pt7b);
    write(c, &FreeSans12pt7b, kx + 60 + widthOf(c, l.does[i]), ky + 1, l.is[i]);
  }
  for (int i = 0; i < CAPS; i++) {
    const SliceKey &k = SLICE_CAPS[i];
    const int kw = up ? 68 : 81, kh = up ? 94 : 40, x = (up ? 1 : 462) + k.x * kw, ky = y + (up ? 210 : 3) + k.y * kh, w = kw * k.w - (up ? 2 : 5), h = kh * k.h - 4, n = l.page + i;
    if (i >= CAPS - 4) continue;   // on this screen these keys do what the boxes say
    const bool on = n == l.lit && lit;
    const uint16_t ink = on ? WHITE : BLACK;
    if (on) c.fillRect(x, ky, w, h, BLACK);
    else c.drawRect(x, ky, w, h, BLACK);
    write(c, &FreeSansBold9pt7b, x + 4, ky + 14, k.cap, ink);
    if (n >= l.count) continue;
    const String t(n + 1);
    c.setFont(&FreeSans9pt7b);
    write(c, &FreeSans9pt7b, x + w - 5 - widthOf(c, t.c_str()), ky + (up && strlen(k.cap) > 3 ? 32 : 14), t.c_str(), ink);
    const int wide = w - 12, my = up ? ky + (h + 18) / 2 : k.h == 1 ? ky + h - 10 : ky + h / 2 + 8, tall = up ? h / 2 - 14 : k.h == 1 ? 8 : 18;
    const uint32_t from = l.at[n], long_ = l.at[n + 1] - from;
    for (int q = 0; q < wide; q++) {
      const int p = most(from + (uint64_t)q * long_ / wide, from + (uint64_t)(q + 1) * long_ / wide) * tall / 127;
      c.drawFastVLine(x + 6 + q, my - p, 2 * p + 1, ink);
    }
  }
}

// The numpad in Live FX, where each key lies and what it does.
struct FxKey { const char *cap; int8_t fx; uint8_t x, y, w, h; };   // fx -1: Enter, which keeps
static const FxKey FX_KEYS[] = {{"Num", LiveFx::PHASER, 0, 0, 1, 1}, {"/", LiveFx::FLANGER, 1, 0, 1, 1}, {"*", LiveFx::UP, 2, 0, 1, 1}, {"-", LiveFx::DOWN, 3, 0, 1, 1},
  {"7", LiveFx::REVERB, 0, 1, 1, 1}, {"8", LiveFx::ECHO, 1, 1, 1, 1}, {"9", LiveFx::TAPE, 2, 1, 1, 1}, {"+", LiveFx::BUILD, 3, 1, 1, 2},
  {"4", LiveFx::FILTER, 0, 2, 1, 1}, {"5", LiveFx::TREMOLO, 1, 2, 1, 1}, {"6", LiveFx::CRUSH, 2, 2, 1, 1},
  {"1", LiveFx::CHOP, 0, 3, 1, 1}, {"2", LiveFx::REPEAT, 1, 3, 1, 1}, {"3", LiveFx::REVERSE, 2, 3, 1, 1}, {"Enter", -1, 3, 3, 1, 2},
  {"0", LiveFx::DROP, 0, 4, 2, 1}, {".", LiveFx::HALF, 2, 4, 1, 1}};

// Live FX. A key that plays is solid; one that is kept on has a white dot in its corner.
void SongView::effects(GFXcanvas1 &c, int y, const FxLook &l) {
  static const int X = 190, CW = 150, CH = 47;
  for (const FxKey &k : FX_KEYS) {
    const int x = X + k.x * CW, ky = y + 2 + k.y * CH, w = k.w * CW - 5, h = k.h * CH - 4;
    const bool on = k.fx < 0 ? l.kept != 0 : l.active >> k.fx & 1;
    const uint16_t ink = on ? WHITE : BLACK;
    if (on) c.fillRoundRect(x, ky, w, h, 5, BLACK); else c.drawRoundRect(x, ky, w, h, 5, BLACK);
    c.setFont(&FreeSans9pt7b);
    const int cw = max(widthOf(c, k.cap) + 11, 21), cy = k.h > 1 ? ky + 12 : ky + (h - 23) / 2;
    c.drawRoundRect(x + 7, cy, cw, 23, 4, ink);
    write(c, &FreeSans9pt7b, x + 7 + (cw - widthOf(c, k.cap)) / 2, cy + 17, k.cap, ink);
    const char *name = k.fx < 0 ? "Keep on" : LiveFx::INFO[k.fx].name;
    if (k.h > 1) write(c, &FreeSans9pt7b, x + 8, ky + 58, name, ink); else write(c, &FreeSans9pt7b, x + 14 + cw, cy + 17, name, ink, w - cw - 18);
    if (k.fx >= 0 && l.kept >> k.fx & 1) c.fillCircle(x + w - 9, ky + 9, 4, WHITE);
  }
  auto bar = [&](const char *name, int at, int low, int high, int by) {   // from low or, if that is under 0, from the middle
    write(c, &FreeSans9pt7b, 14, by, name);
    c.drawRect(14, by + 8, 160, 11, BLACK);
    const int zero = 14 + 160 * (0 - low) / (high - low), to = 14 + 160 * (at - low) / (high - low);
    c.fillRect(min(zero, to), by + 8, abs(to - zero), 11, BLACK);
    if (low < 0) c.drawFastVLine(zero, by + 4, 19, BLACK);
  };
  const bool any = l.focus >= 0;
  const char *name = any ? l.name : "Live FX";
  c.setFont(&FreeSansBold18pt7b);
  const bool fits = widthOf(c, name) <= 168;
  write(c, fits ? &FreeSansBold18pt7b : &FreeSansBold12pt7b, 13, y + 36, name);
  write(c, &FreeSansBold12pt7b, 14, y + 68, any ? l.is : "Hold a key", BLACK, 170);
  if (any) bar("Amount", l.amount, 0, 100, y + 98); else bar("Resonance", l.djRes, 0, 100, y + 98);
  bar("DJ filter", l.dj, -100, 100, y + 148);
  for (int i = 0; i < 3; i++) if (l.keys >> i & 1) {   // the combos: a frame if it is empty, solid while it plays
    const int x = 14 + 55 * i, ky = y + 184;
    const bool on = l.comboDown >> i & 1, has = l.combos >> i & 1;
    const char t[] = {'M', (char)('1' + i), 0};
    if (on) c.fillRoundRect(x, ky, 50, 26, 5, BLACK); else c.drawRoundRect(x, ky, 50, 26, 5, BLACK);
    write(c, has ? &FreeSansBold9pt7b : &FreeSans9pt7b, x + 6, ky + 19, t, on ? WHITE : BLACK);
    if (has) c.fillCircle(x + 40, ky + 13, 3, on ? WHITE : BLACK);
  }
  write(c, &FreeSans9pt7b, 14, y + 230, "Saved combos");
  c.fillRect(0, y + 238, W, 34, BLACK);
  c.setTextColor(WHITE);
  c.setFont(&FreeSansBold12pt7b);
  c.setCursor(13, y + 262);
  c.print(l.foot[0]);
  c.setFont(&FreeSans12pt7b);
  c.setCursor(W - 13 - widthOf(c, l.foot[1]), y + 262);
  c.print(l.foot[1]);
}

#include "songview_tall.inc"
