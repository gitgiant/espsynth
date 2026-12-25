// SongView's pictures on an upright panel, 272 wide: songview.cpp includes this. A pattern's notes, an automation and the
// slices are its own, in another place; the song, Live FX and the two below are drawn here. What follows the numpad or
// M1-M4 stands beside those keys: rows of 108.5 pixels from 321 down, the case holds the numpad there.
#include <ui/ink.h>
#include <Fonts/FreeSansBold24pt7b.h>

// The case covers up to 5 pixels at each side: text and thin lines from EDGE, INNER wide.
static const int ACROSS = eink::H, FOOT = 753, EDGE = 6, INNER = ACROSS - 2 * EDGE;
static int rowAt(int row) { return 321 + row * 217 / 2; }   // 0-3: beside M1-M4, 4: the foot

static void right(GFXcanvas1 &c, const GFXfont *f, int x, int y, const char *s, uint16_t ink = BLACK) { c.setFont(f); write(c, f, x - widthOf(c, s), y, s, ink); }
static int tag(GFXcanvas1 &c, int x, int y, int key) {   // a row key, white on black, up to x; returns its width
  c.setFont(&FreeSansBold9pt7b);
  const int w = max(widthOf(c, ROW_KEYS[key]) + 5, 13);
  c.fillRect(x - w, y, w, 19, BLACK);
  write(c, &FreeSansBold9pt7b, x - w + (w - widthOf(c, ROW_KEYS[key])) / 2, y + (key == 2 ? 18 : 15), ROW_KEYS[key], WHITE);
  return w;
}
static int keyCap(GFXcanvas1 &c, int x, int y, const char *s, uint16_t ink = BLACK) {   // y: the baseline; returns its width
  c.setFont(&FreeSans9pt7b);
  const int w = max(widthOf(c, s) + 10, 21);
  c.drawRoundRect(x, y - 17, w, 23, 4, ink);
  write(c, &FreeSans9pt7b, x + (w - widthOf(c, s)) / 2, y, s, ink);
  return w;
}
static void keyStrip(GFXcanvas1 &c, int y, const char (*name)[20], const char (*is)[20]) {   // what the row keys do, side by side as they are
  c.drawFastHLine(0, y, ACROSS, BLACK);
  c.drawFastHLine(0, y + 69, ACROSS, BLACK);
  for (int i = 0; i < 4; i++) {
    const int x = EDGE + i * 65;
    if (i) c.drawFastVLine(x, y, 69, BLACK);
    if (!name[i][0]) continue;
    c.setFont(&FreeSansBold9pt7b);
    const bool fits = widthOf(c, name[i]) <= 62;
    const char *space = strchr(name[i], ' ');
    if (!fits && (!is || !is[i][0]) && space) {   // two words, one above the other
      char first[20];
      strlcpy(first, name[i], min((int)sizeof first, (int)(space - name[i]) + 1));
      write(c, &FreeSansBold9pt7b, x + 3, y + 18, first);
      write(c, &FreeSansBold9pt7b, x + 3, y + 40, space + 1, BLACK, 61);
    } else { c.setFont(fits ? &FreeSansBold9pt7b : &FreeSans9pt7b); eink::printTight(c, name[i], x + 2, y + 18, 62, BLACK); }
    if (is) write(c, &FreeSans9pt7b, x + 3, y + 40, is[i], BLACK, 60);
    c.setFont(&FreeSans9pt7b);
    keyCap(c, x + (65 - max(widthOf(c, ROW_KEYS[i]) + 10, 21)) / 2, y + 62, ROW_KEYS[i]);
  }
}
static void footer(GFXcanvas1 &c, const char *left, const char *rightText) {
  c.setFont(&FreeSansBold12pt7b);
  if (eink::symbolsWidth(c, left, 16) > 215) c.setFont(&FreeSansBold9pt7b);
  const String l = eink::cutTo(c, left, 230, 16);
  const int to = 15 + eink::symbolsWidth(c, l, 16);
  eink::shade(c, FOOT, eink::W - FOOT, to, max(to + 1, 236));
  c.setTextColor(WHITE);
  eink::printText(c, l, 7, FOOT + 26, 14, WHITE);
  c.setFont(&FreeSans9pt7b);
  c.setTextColor(BLACK);
  eink::printText(c, rightText, 246, FOOT + 26, 14, BLACK);
}

void SongView::upright(GFXcanvas1 &c, int y, int h) {
  if (what_ == SLICES) { slices(c, y, *slices_); return; }
  if (what_ == FX) { uprightFx(c, *fx_); return; }
  if (what_ == CHORDS) { uprightChords(c, chords_[chord_]); return; }
  if (what_ == SOUND) { uprightSound(c, y, h, sound_); return; }
  const SongLook l = looks_[now_];
  if (l.screen == SongLook::SONG) uprightSong(c, y, l);
  else if (l.screen == SongLook::NOTES) notes(c, y, l);
  else line(c, y, l);
}

// On top all of the song, a row for each track with the patterns' numbers, the part shown below in a frame. Below four
// tracks beside M1-M4, 16 bars from edge to edge.
void SongView::uprightSong(GFXcanvas1 &c, int y, const SongLook &l) {
  const int bar = Song::BAR;
  const Song::List &list = engine.song.list();
  const int count = min((int)list.count, (int)Song::MAX_CLIPS);
  const uint32_t last = l.first + BARS * bar, end = max(max(list.end, last), (uint32_t)(16 * bar));
  int tracks = 8;
  for (int i = 0; i < count; i++) tracks = max(tracks, list.clips[i].track + 1);
  static const int MX = 19, MH = 216;
  const int top = y + 2, high = MH / tracks;
  const float mx = (float)(ACROSS - EDGE - MX) / end;
  for (int t = 0; t < tracks; t++) {
    const bool shown = t >= l.top && t < l.top + 4;
    if (high >= 18) write(c, shown ? &FreeSansBold9pt7b : &FreeSans9pt7b, EDGE, top + t * high + (high + 12) / 2, String(t + 1).c_str());
    else if (shown) c.fillRect(EDGE + 4, top + t * high, 5, high - 1, BLACK);
  }
  for (int i = 0; i < count; i++) {
    const Clip k = list.clips[i];
    const int x0 = MX + (int)(k.start * mx) + 1, x1 = max(MX + (int)((k.start + k.len) * mx) - 1, x0 + 1), by = top + k.track * high + 2, bh = high - 4;
    if (k.kind == CLIP_AUTO) {
      c.drawRect(x0, by, x1 - x0, bh, BLACK);
      const Song::Auto &a = engine.song.getAuto(k.index % Song::AUTOS);
      if (a.count && a.len) for (int x = x0 + 1, was = -1; x < x1 - 1; x++) {
        const int at = by + 1 + lroundf((bh - 4) * (1 - Song::autoAt(a, fmodf((x - x0) / mx + k.offset, a.len))));
        c.drawFastVLine(x, was < 0 ? at : min(was, at), (was < 0 ? 0 : abs(was - at)) + 2, BLACK);
        was = at;
      }
      continue;
    }
    if (k.flags & CLIP_MUTED) { c.drawRect(x0, by, x1 - x0, bh, BLACK); continue; }
    c.fillRect(x0, by, x1 - x0, bh, BLACK);
    const String t(k.index + 1);
    c.setFont(&FreeSans9pt7b);
    if (bh >= 18 && widthOf(c, t.c_str()) + 4 < x1 - x0) write(c, &FreeSans9pt7b, x0 + 3, by + (bh + 12) / 2, t.c_str(), WHITE);
  }
  frame(c, MX + (int)(l.first * mx) - 1, top - 1, min(MX + (int)(last * mx) + 1, ACROSS - EDGE + 1), top + tracks * high + 1);
  if (l.play >= 0) { const int x = MX + (int)(l.play * mx); c.fillRect(x - 1, top, 4, tracks * high, WHITE); c.fillRect(x, top, 2, tracks * high, BLACK); }

  const float px = (float)INNER / (BARS * bar);
  const int y0 = rowAt(0);
  for (int b = 0; b < BARS; b += 4) {
    write(c, &FreeSans9pt7b, EDGE + b * INNER / BARS + 2, y0 - 6, String(l.first / bar + b + 1).c_str());
    if (b) dotted(c, EDGE + b * INNER / BARS, y0, FOOT, 4);
  }
  for (int r = 0; r < 4; r++) {
    const int ry = rowAt(r), by = ry + 25, bh = rowAt(r + 1) - by - 2;
    c.drawFastHLine(0, ry, ACROSS, BLACK);
    for (int i = 0; i < count; i++) {
      const Clip k = list.clips[i];
      if (k.track == l.top + r && k.start < last && k.start + k.len > l.first) clip(c, l, k, EDGE, px, by, bh, last, 28);
    }
  }
  if (l.play >= (int32_t)l.first && l.play < (int32_t)last) playLine(c, EDGE + (int)((l.play - l.first) * px), y0 + 5, FOOT);
  if (l.at >= l.first && l.at < last) frame(c, EDGE + (int)((l.at - l.first) * px), y0 + 1, EDGE + (int)((min(l.at + l.width, last) - l.first) * px), FOOT - 1);
  for (int r = 0; r < 4; r++) {   // the names over the frame
    const int ry = rowAt(r);
    const String name = String(l.top + r + 1) + " " + l.name[r];
    c.setFont(&FreeSansBold9pt7b);
    c.fillRect(0, ry + 2, min(widthOf(c, name.c_str()) + 11, 173), 21, WHITE);
    write(c, &FreeSansBold9pt7b, EDGE, ry + 18, name.c_str(), BLACK, 166);
    c.setFont(&FreeSans9pt7b);
    const bool channel = !strncmp(l.about[r], "Channel ", 8);
    const String word = channel ? String("ch ") + (l.about[r] + 8) : String(l.about[r]);
    const int w = widthOf(c, word.c_str()), to = ACROSS - EDGE - tag(c, ACROSS - EDGE, ry + 3, r);
    c.setFont(&FreeSans9pt7b);
    c.fillRect(to - 9 - w, ry + 2, w + 6, 21, WHITE);
    write(c, &FreeSans9pt7b, to - 6 - w, ry + 18, word.c_str());
  }
}

// The numpad as it lies beside the screen, an effect on each key; on top the one that the knob works.
void SongView::uprightFx(GFXcanvas1 &c, const FxLook &l) {
  for (const FxKey &k : FX_KEYS) {
    const int x = EDGE + k.x * 65, y = rowAt(k.y) + 1, w = k.w * 65 - 1, h = (k.y + k.h > 4 ? eink::W - 4 : rowAt(k.y + k.h)) - y - 2;
    const bool on = k.fx < 0 ? l.kept != 0 : l.active >> k.fx & 1;
    const uint16_t ink = on ? WHITE : BLACK;
    if (on) c.fillRoundRect(x, y, w, h, 5, BLACK); else c.drawRoundRect(x, y, w, h, 5, BLACK);
    char name[16];
    strlcpy(name, k.fx < 0 ? "Keep on" : LiveFx::INFO[k.fx].name, sizeof name);
    const bool flat = k.y == 4;
    const int cw = keyCap(c, x + 5, y + (flat ? 21 : 25), k.cap, ink);
    c.setFont(&FreeSans9pt7b);
    char *rest = strpbrk(name, " -");
    if (rest) *rest++ = 0;
    if (flat) eink::printTight(c, name, x + 8 + cw, y + 21, w - cw - 10, ink);   // one line: the first word
    else {
      eink::printTight(c, name, x + 3, y + 60, w - 5, ink);
      if (rest) write(c, &FreeSans9pt7b, x + 3, y + 82, rest, ink, w - 5);
    }
    if (k.fx >= 0 && l.kept >> k.fx & 1) c.fillCircle(x + w - 9, y + 9, 4, WHITE);
  }
  const bool any = l.focus >= 0;
  write(c, &FreeSansBold18pt7b, 7, 40, any ? l.name : "Live FX");
  c.setFont(&FreeSansBold18pt7b);
  const int end = 7 + widthOf(c, any ? l.name : "Live FX");
  c.setFont(&FreeSansBold12pt7b);
  const char *is = any ? l.is : "Hold a key";
  if (end + 10 + widthOf(c, is) <= ACROSS - 8) right(c, &FreeSansBold12pt7b, ACROSS - 8, 39, is);
  else right(c, &FreeSans9pt7b, ACROSS - 8, 39, is);
  auto bar = [&](const char *name, int at, int low, int high, int by) {
    char t[8];
    snprintf(t, sizeof t, "%d%%", at);
    write(c, &FreeSans9pt7b, 8, by, name);
    right(c, &FreeSans9pt7b, ACROSS - 8, by, t);
    static const int X = 8, WIDE = ACROSS - 16;
    c.drawRect(X, by + 7, WIDE, 14, BLACK);
    const int zero = X + WIDE * (0 - low) / (high - low), to = X + WIDE * (at - low) / (high - low);
    c.fillRect(min(zero, to), by + 7, abs(to - zero), 14, BLACK);
    if (low < 0) c.drawFastVLine(zero, by + 3, 22, BLACK);
  };
  if (any) bar("Amount", l.amount, 0, 100, 76); else bar("Resonance", l.djRes, 0, 100, 76);
  bar("DJ filter", l.dj, -100, 100, 130);
  for (int i = 0; i < 3; i++) if (l.keys >> i & 1) {   // the combos: a frame if it is empty, solid while it plays
    const int x = 8 + 50 * i, y = 172;
    const bool on = l.comboDown >> i & 1, has = l.combos >> i & 1;
    const char t[] = {'M', (char)('1' + i), 0};
    if (on) c.fillRoundRect(x, y, 45, 28, 5, BLACK); else c.drawRoundRect(x, y, 45, 28, 5, BLACK);
    write(c, has ? &FreeSansBold9pt7b : &FreeSans9pt7b, x + 5, y + 20, t, on ? WHITE : BLACK);
    if (has) c.fillCircle(x + 38, y + 14, 3, on ? WHITE : BLACK);
  }
  write(c, &FreeSans9pt7b, 158, 192, "combos");
  c.setFont(&FreeSansBold9pt7b);
  c.setTextColor(BLACK);
  eink::printText(c, eink::cutTo(c, l.foot[0], ACROSS - 16, 12), 8, 236, 12, BLACK);
  c.setFont(&FreeSans9pt7b);
  eink::wrapKeys(c, "[Knob] sound, pressed: amount", 8, 266, ACROSS - EDGE, 0, 24, BLACK);
  c.setFont(&FreeSansBold9pt7b);
  c.setTextColor(BLACK);
  eink::printText(c, eink::cutTo(c, l.foot[1], ACROSS - 16, 12), 8, 308, 12, BLACK);
}

// Chords: the one struck last, and the pad with the chord on each key; the row above it shapes them.
void SongView::uprightChords(GFXcanvas1 &c, const ChordLook &l) {
  c.setFont(&FreeSansBold24pt7b);
  const bool fits = widthOf(c, l.name) <= ACROSS - 12;
  write(c, fits ? &FreeSansBold24pt7b : &FreeSansBold18pt7b, 7, 52, l.name, BLACK, ACROSS - 15);
  c.setFont(&FreeSansBold12pt7b);
  write(c, widthOf(c, l.notes) <= ACROSS - 12 ? &FreeSansBold12pt7b : &FreeSansBold9pt7b, 7, 88, l.notes, BLACK, ACROSS - 14);
  write(c, &FreeSans9pt7b, 7, 116, l.sound, BLACK, ACROSS - 14);
  eink::wrapKeys(c, "[Knob] rotates, pressed: color\n[0] bass, [Knob] walks it\n[+] partner scale\n[Enter] major / minor\n[M1] with [Knob]: chord type", 8, 158, ACROSS - EDGE, 0, 33, BLACK);
  static const char *const CAPS[] = {"Num", "/", "*", "-"}, *const DO[] = {"dom 7", "sus", "7th", "lead"};
  const bool morph = *l.key[9];
  for (int i = morph ? 3 : 0; i < 4; i++) {
    const int x = EDGE + i * 65, y = rowAt(0) + 1;
    c.drawRoundRect(x, y, 64, 105, 5, BLACK);
    keyCap(c, x + 6, y + 27, CAPS[i]);
    write(c, &FreeSans9pt7b, x + 6, y + 66, DO[i], BLACK, 58);
  }
  for (int k = 0; k < (morph ? 12 : 9); k++) {
    const bool above = k > 8;
    const int x = EDGE + k % 3 * (above ? 65 : 87), y = rowAt(3 - k / 3) + 1, w = above ? 64 : 86, h = 105;
    const bool on = k == l.struck;
    const uint16_t ink = on ? WHITE : BLACK;
    if (on) c.fillRoundRect(x, y, w, h, 5, BLACK); else c.drawRoundRect(x, y, w, h, 5, BLACK);
    char top[12], under[12] = "";   // the narrow ones: Em7sus4, Bm7b5 in two lines
    strlcpy(top, l.key[k], sizeof top);
    for (const char *end : {"sus", "b5"}) if (char *at = above ? strstr(top, end) : nullptr) { strlcpy(under, at, sizeof under); *at = 0; }
    const GFXfont *f = &FreeSansBold18pt7b;
    for (const GFXfont *g : {&FreeSansBold18pt7b, &FreeSansBold12pt7b, &FreeSansBold9pt7b}) { c.setFont(f = g); if (widthOf(c, top) <= w - 8) break; }
    const int wide = min(widthOf(c, top), w - 6);
    write(c, f, x + (w - wide) / 2, y + (*under ? 34 : 50), top, ink, w - 6);
    if (*under) { c.setFont(&FreeSansBold9pt7b); write(c, &FreeSansBold9pt7b, x + (w - widthOf(c, under)) / 2, y + 58, under, ink, w - 6); }
    const char t[] = {(char)('1' + k), 0};
    keyCap(c, x + (w - (k == 9 ? 47 : 21)) / 2, y + 88, above ? CAPS[k - 9] : t, ink);
  }
  footer(c, l.foot, l.mark);
}

// Above a sound's menus: two waves of it (or, of what is no simple wave, its envelope) and what the filter lets through.
void SongView::uprightSound(GFXcanvas1 &c, int y, int h, const SoundLook &l) {
  typedef SoundLook S;
  const int low = y + h - 4, high = y + 3;
  auto joined = [&](int x0, int x1, auto at) {   // at(x): 0 at the foot, 1 on top
    for (int x = x0, was = -1; x < x1; x++) {
      const int to = low - lroundf(constrain(at(x), 0.0f, 1.0f) * (low - high));
      c.drawFastVLine(x, was < 0 ? to : min(was, to), (was < 0 ? 0 : abs(was - to)) + 2, BLACK);
      was = to;
    }
  };
  auto envelope = [&](int x0, int x1) {          // attack, decay and release as wide as they are set
    const float all = (x1 - x0) / 3.6f, a = x0 + 2 + all * l.v[S::ATTACK], d = a + 4 + all * l.v[S::DECAY], s = x1 - 4 - all * l.v[S::RELEASE], sus = l.v[S::SUSTAIN];
    joined(x0, x1, [&](int x) { return x < a ? (x - x0) / (a - x0) : x < d ? 1 - (1 - sus) * (x - a) / (d - a) : x < s ? sus : sus * (1 - (x - s) / (x1 - s)); });
    c.drawFastHLine(x0, low + 2, x1 - x0, BLACK);
  };
  auto filter = [&](int x0, int x1) {
    const int type = l.v[S::FILTER];             // LP 12, LP 24, band, high, off
    const float cut = l.v[S::CUTOFF], q = 0.7f + 6 * l.v[S::RESONANCE] * l.v[S::RESONANCE];
    auto gain = [&](int x) {
      if (type == 4) return 0.62f;
      const float w = powf(2, 9 * ((float)(x - x0) / (x1 - x0) - 0.05f - 0.85f * cut)), under = sqrtf((1 - w * w) * (1 - w * w) + w * w / q / q);
      const float g = type == 2 ? w / q * 1.2f / under : type == 3 ? w * w / under : 1 / under;
      return 0.62f + 20 * log10f(max(type == 1 ? g * (w > 1 ? 1 / w / w : 1) : g, 1e-4f)) / 44;
    };
    joined(x0, x1, gain);
    for (int x = x0; x < x1; x += 4) { const int to = low - lroundf(constrain(gain(x), 0.0f, 1.0f) * (low - high)); c.drawFastVLine(x, to, low + 2 - to, BLACK); }
    c.drawFastHLine(x0, low + 2, x1 - x0, BLACK);
  };
  const int mode = l.v[S::MODE];
  if (l.filter) { filter(7, 133); envelope(139, 265); return; }
  filter(139, 265);
  if (mode != 0 && mode != 1) { envelope(7, 133); return; }
  float most = 0.01f, wave[130];
  for (int i = 0; i < 130; i++) {
    const float t = i / 65.0f;                   // two rounds of the first one
    auto one = [](int shape, float p) { p -= floorf(p); return shape == 0 ? sinf(2 * (float)M_PI * p) : shape == 1 ? 1 - 4 * fabsf(p - 0.5f) : shape == 2 ? 2 * p - 1 : p < 0.5f ? 1.0f : -1.0f; };
    float v = 0;
    if (mode == 0) for (int o = 0; o < 3; o++) v += l.v[S::LEVEL + o] * one(l.v[S::WAVE + o], t * powf(2, l.v[S::OCTAVE + o] - l.v[S::OCTAVE]));
    else {
      auto ratio = [&](int o) { const float r = l.v[S::RATIO + o]; return r < 1 ? 0.5f : r; };
      v = sinf(2 * (float)M_PI * t * ratio(0) + 4 * l.v[S::FM] * l.v[S::FM] * sinf(2 * (float)M_PI * t * ratio(1)));
    }
    wave[i] = v;
    most = max(most, fabsf(v));
  }
  joined(7, 133, [&](int x) { return 0.5f + 0.48f * wave[x - 7] / most; });
}
