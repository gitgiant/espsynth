#include "extras.h"
#include "board.h"
#if BOARD_PANEL
#include "blepad.h"
#include "fxpad.h"
#include "panel_here.h"

static String onOff(int v) { return v ? "On" : "Off"; }
static String wallpaperText(int v) { static const char *const T[] = {"Off", "Moon", "Sunset", "Sound ridges", "Planets", "Beach", "Space flight", "Deep sea, upright", "Rocket, upright", "Northern lights, upright"}; return T[constrain(v, 0, WALLPAPERS - 1)]; }
static_assert(EXTRA_MKEYS - EXTRA_FX == FX_SETTINGS && EXTRA_LIGHTS - EXTRA_MKEYS == M_SETTINGS, "extras.h counts them too");
template <int S> static int fxGet() { return fxSettingGet(S); }
template <int S> static void fxSet(int v) { fxSettingSet(S, v); }
template <int S> static String fxSays(int v) { return fxSettingText(S, v); }
#define FX_ROW(s, most) {"Live FX", nullptr, most, fxGet<s>, fxSet<s>, fxSays<s>}   // fxSettingName has its name
// In the order of the enum.
static const struct Row { const char *group, *name; int most; int (*get)(); void (*set)(int); String (*text)(int); } ROWS[EXTRA_MKEYS] = {
  {"Scale", "Partner for +", -1, partnerGet, partnerSet, partnerText},   // -1: a scale
  {"Scale", "Key change by", 3, keyChangeGet, keyChangeSet, keyChangeText},
  {"Chords", "Smooth chords", 1, [] { return (int)smoothGet(); }, [](int v) { smoothSet(v); }, onOff},
  {"Chords", "Morph", 1, morphGet, morphSet, onOff},
  {"Chords", "Morph keys", 3, morphKeysGet, morphKeysSet, morphKeysText},
  {"Chords", "Bass slide", SLIDE_MOST, slideGet, slideSet, slideText},
  {"Screen", "Wallpaper", WALLPAPERS - 1, panelWallpaper, panelSetWallpaper, wallpaperText},
  {"Screen", "Show keys", 1, [] { return (int)panelKeys(); }, [](int v) { panelSetKeys(v); }, onOff},
  {"Screen", "Picture timing", TIMING_MOST, panelTiming, panelSetTiming, panelTimingText},
  {"Screen", "Dark mode", 1, [] { return (int)panelDark(); }, [](int v) { panelSetDark(v); }, onOff},
  {"Screen", "Flip screen", 1, [] { return (int)panelFlipped(); }, [](int v) { panelFlip(v); }, onOff},
  {"Screen", "Upright", 1, [] { return (int)panelTall(); }, [](int v) { panelSetTall(v); }, onOff},
  {"Key lights", "All lights", 1, [] { return (int)lightsOnGet(); }, [](int v) { lightsOnSet(v); }, onOff},
  {"Buttons", "Preset warning", 1, presetGuardGet, presetGuardSet, onOff},
  FX_ROW(FXS_QUANTIZE, 5), FX_ROW(FXS_GLIDE, 5), FX_ROW(FXS_BUILD, 3), FX_ROW(FXS_TAPE, 3), FX_ROW(FXS_FRESH, 1),
};
int extraCount() { return EXTRA_LIGHTS + LIGHT_ROWS; }
static bool isM(int i) { return i >= EXTRA_MKEYS && i < EXTRA_LIGHTS; }
const char *extraGroup(int i) { return isM(i) ? "Buttons" : i < EXTRA_LIGHTS ? ROWS[i].group : "Key lights"; }
static String howName(int i) { const String how = mHow(i % M_GESTURES); return mKeyName(i / M_GESTURES) + "  " + how; }
String extraName(int i) { return isM(i) ? howName(i - EXTRA_MKEYS) : i >= EXTRA_FX && i < EXTRA_MKEYS ? fxSettingName(i - EXTRA_FX) : i < EXTRA_LIGHTS ? ROWS[i].name : lightName(i - EXTRA_LIGHTS); }
int extraMost(int i) { return isM(i) ? mKeyMost(i - EXTRA_MKEYS) : i >= EXTRA_LIGHTS ? LIGHT_EFFECTS - 1 : ROWS[i].most < 0 ? partnerMax() : ROWS[i].most; }
int extraGet(int i) { return isM(i) ? mKeyGet(i - EXTRA_MKEYS) : i < EXTRA_LIGHTS ? ROWS[i].get() : lightGet(i - EXTRA_LIGHTS); }
void extraSet(int i, int v) {
  v = constrain(v, 0, extraMost(i));
  if (isM(i)) mKeySet(i - EXTRA_MKEYS, v); else if (i < EXTRA_LIGHTS) ROWS[i].set(v); else lightSet(i - EXTRA_LIGHTS, v);
}
String extraText(int i, int v) { return isM(i) ? String(mKeyText(i - EXTRA_MKEYS, v)) : i < EXTRA_LIGHTS ? ROWS[i].text(v) : String(lightText(v)); }
static int sameAs(int i) {   // it has the same choices as that many rows before, 0: as none
  const int m = i - EXTRA_MKEYS;
  if (isM(i)) for (int j = 1; j <= m; j++) if (mList(m / M_GESTURES, m % M_GESTURES) == mList((m - j) / M_GESTURES, (m - j) % M_GESTURES)) return j;
  return i > EXTRA_LIGHTS;
}
size_t extraState(uint8_t *to) {
  size_t n = 0;
  to[n++] = blepadBattery() < 0 ? 255 : blepadBattery();
  to[n++] = extraCount();
  for (int i = 0; i < extraCount(); i++) to[n++] = extraGet(i);
  for (int i = 0; i < 9; i++) {
    const String name = (i ? "\n" : "") + blepadChord(i);
    if (n + name.length() >= EXTRA_MESSAGE - 1) break;
    memcpy(to + n, name.c_str(), name.length());
    n += name.length();
  }
  return n;
}
#else
size_t extraState(uint8_t *) { return 0; }
int extraCount() { return 0; }
const char *extraGroup(int) { return ""; }
String extraName(int) { return ""; }
int extraMost(int) { return 0; }
int extraGet(int) { return 0; }
void extraSet(int, int) {}
String extraText(int, int) { return ""; }
static int sameAs(int) { return 0; }
#endif

String extraNames() {
  String all;
  for (int i = 0; i < extraCount(); i++) {
    if (i) all += '\n';
    all += String(extraGroup(i)) + "\t" + extraName(i) + "\t";
    const int back = sameAs(i);
    if (back) { all += "=" + String(back); continue; }
    for (int v = 0; v <= extraMost(i); v++) all += (v ? "|" : "") + extraText(i, v);
  }
  return all;
}
