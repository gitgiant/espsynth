#include "control.h"
#include "audio.h"
#include "favs.h"
#include "k0.h"
#include "terminal.h"
#include "web.h"

namespace {

// The numpad's slots (k0.h).
enum : uint8_t { KNOB, ESC, DEL, TAB, BKSP, M1, NUM, SLASH, STAR, MINUS, M2, P7, P8, P9, PLUS, M3, P4, P5, P6, M4, P1, P2, P3,
                 FN, P0, DOT, ENTER };
const int CHANNELS = Engine::NUM_CHANNELS;
const uint32_t ASSIGN_MS = 1000;   // a pad held this long in the menu takes the parameter under the cursor
const uint32_t FLASH_MS = 120;     // the tempo keys' flash on the beat

bool active = false;
int sel = 6;                       // the favourite the knob turns: pad 7
bool fine = false;                 // 0 held
uint32_t padDownAt[FAVS];          // 0: not held
bool padUsed[FAVS];                // its hold has done its work (or it is not held)
uint32_t lastClick = 0;
int lastK0Channel = 0;
int32_t lastBeat = -1;
uint32_t flashAt = 0;

int placeOf(uint8_t key) {
  switch (key) {
    case P1: return 0; case P2: return 1; case P3: return 2;
    case P4: return 3; case P5: return 4; case P6: return 5;
    case P7: return 6; case P8: return 7; case P9: return 8;
  }
  return -1;
}
const uint8_t PAD_KEYS[FAVS] = {P1, P2, P3, P4, P5, P6, P7, P8, P9};

// ---------- lights ----------

struct Light {
  uint8_t r, g, b, effect, rate;
  bool operator==(const Light &o) const { return r == o.r && g == o.g && b == o.b && effect == o.effect && rate == o.rate; }
};
Light shown[K0_KEYS];
bool shownValid[K0_KEYS];

Light rgb(int r, int g, int b, uint8_t effect = 0, uint8_t rate = 0) { return {(uint8_t)r, (uint8_t)g, (uint8_t)b, effect, rate}; }
Light scaled(int r, int g, int b, float level) { return rgb(r * level, g * level, b * level); }

bool channelOn(int param) { return engine.getParam(terminalChannel(), param) > 0.5f; }

// What every key should show now.
void wanted(Light *l) {
  for (int k = 0; k < K0_KEYS; k++) l[k] = rgb(0, 0, 0);
  // Favourites: cyan, as bright as the value is far along; the selected one white.
  for (int place = 0; place < FAVS; place++) {
    const float f = 0.12f + 0.88f * terminalFraction(favParam(terminalChannel(), place));
    l[PAD_KEYS[place]] = place == sel ? scaled(127, 127, 127, 0.25f + 0.75f * f) : scaled(0, 110, 127, f);
  }
  // Moving about: white; the presets violet; Esc bright while it can undo a browse.
  l[TAB] = terminalInMenu() ? rgb(127, 127, 127) : rgb(35, 35, 35);
  l[ENTER] = terminalInMenu() ? rgb(60, 60, 60) : rgb(10, 10, 10);
  l[ESC] = terminalBrowsing() ? rgb(127, 127, 127) : rgb(35, 35, 35);   // bright while it can undo a browse
  l[DEL] = l[BKSP] = rgb(50, 0, 80);
  // Channel and its strip: amber; mute red and solo yellow when on.
  l[M1] = l[M2] = rgb(90, 45, 0);
  l[M3] = channelOn(P_mute) ? rgb(127, 0, 0) : rgb(30, 15, 0);
  l[M4] = channelOn(P_solo) ? rgb(127, 110, 0) : rgb(30, 15, 0);
  // Transport: play green, Record red (blinking while it waits, solid while it records).
  const uint8_t rec = webRecFlags();
  l[NUM] = webPlaying() ? rgb(0, 127, 0) : rgb(0, 25, 0);
  l[SLASH] = rec & 4 ? rgb(127, 0, 0) : rec & 3 ? rgb(127, 0, 0, 1, 25) : rgb(25, 0, 0);
  l[STAR] = terminalSongModeOn() ? rgb(0, 100, 70) : rgb(0, 25, 18);
  // Tempo: blue, flashing on the beat.
  l[MINUS] = l[PLUS] = millis() - flashAt < FLASH_MS ? rgb(60, 60, 127) : rgb(0, 0, 45);
  l[P0] = fine ? rgb(127, 127, 127) : rgb(18, 18, 18);
  l[DOT] = rgb(45, 30, 0);
  l[FN] = rgb(18, 18, 18);
}

void drawLights() {
  Light l[K0_KEYS];
  wanted(l);
  int sent = 0;
  for (int k = 1; k < K0_KEYS && sent < 4; k++) {   // a few a pass: the numpad's link is shared
    if (shownValid[k] && shown[k] == l[k]) continue;
    if (!k0Light(k, l[k].r, l[k].g, l[k].b, l[k].effect, l[k].rate)) return;
    shown[k] = l[k];
    shownValid[k] = true;
    sent++;
  }
}

// ---------- doing ----------

void pickFav(int place) {
  sel = place;
  terminalSelectFav(place);
}

void setChannel(int ch) {
  ch = (ch + CHANNELS) % CHANNELS;
  terminalSetChannel(ch);
  k0Set(K0_CHANNEL, ch + 1);   // the channel edited is the channel played
  lastK0Channel = ch + 1;
  terminalNote("Channel " + String(ch + 1));
}

void start() {
  active = true;
  memset(shownValid, 0, sizeof shownValid);
  memset(padDownAt, 0, sizeof padDownAt);
  fine = false;
  terminalShowFavs(true);
  terminalSelectFav(sel);
  terminalNote("Control: Fn + knob press to play");
}

void stop() {
  active = false;
  terminalBrowseEnd();
  terminalShowFavs(false);
}

}  // namespace

bool controlActive() { return active; }

void controlFavPicked(int place) { if (place >= 0 && place < FAVS) sel = place; }
void controlChannelPicked(int ch) {
  if (k0State().present && k0State().v[K0_CHANNEL] <= CHANNELS) { k0Set(K0_CHANNEL, ch + 1); lastK0Channel = ch + 1; }
}

void controlKey(uint8_t key, bool down) {
  if (!active) return;
  const int place = placeOf(key);
  if (!down) {
    if (key == P0) fine = false;
    if (place >= 0 && padDownAt[place]) {
      // A tap in the menu goes back to the grid with that favourite.
      if (!padUsed[place] && terminalInMenu()) { terminalShowFavs(true); pickFav(place); }
      padDownAt[place] = 0;
    }
    return;
  }
  if (key != DEL && key != BKSP && key != ESC) terminalBrowseEnd();
  if (place >= 0) {
    padDownAt[place] = millis() | 1;
    padUsed[place] = !terminalInMenu();
    if (!terminalInMenu()) pickFav(place);
    return;
  }
  const bool menu = terminalInMenu();
  switch (key) {
    case ESC:
      if (terminalPresetUndo()) break;
      if (menu) terminalKey("back");   // out of the top menu: the grid (terminal.cpp), not home
      break;
    case DEL: terminalPreset(-1); break;
    case BKSP: terminalPreset(1); break;
    case TAB: if (menu) terminalShowFavs(true); else terminalMenu(); break;
    case ENTER: case KNOB: if (menu) terminalKey("ok"); break;
    case M1: setChannel(terminalChannel() - 1); break;
    case M2: setChannel(terminalChannel() + 1); break;
    case M3: terminalNudge(P_mute, channelOn(P_mute) ? -1 : 1); break;
    case M4: terminalNudge(P_solo, channelOn(P_solo) ? -1 : 1); break;
    case NUM: terminalPlayStop(); break;
    case SLASH: terminalRecord(); break;
    case STAR: terminalSongMode(); break;
    case MINUS: terminalNudge(P_tempo, -1); break;
    case PLUS: terminalNudge(P_tempo, 1); break;
    case P0: fine = true; break;
    case DOT: terminalReset(favParam(terminalChannel(), sel)); break;
  }
}

void controlKnob(bool clockwise) {
  if (!active) return;
  if (terminalInMenu()) {
    // As the panel's dial: while a value is turned, up is more; otherwise down the list.
    terminalKey(terminalEditing() ? (clockwise ? "up" : "down") : (clockwise ? "down" : "up"));
    return;
  }
  terminalBrowseEnd();   // what was browsed to is kept once it is played with
  const uint32_t now = millis(), gap = now - lastClick;
  lastClick = now;
  const int param = favParam(terminalChannel(), sel);
  int step = 1;
  if (!fine) {
    const int steps = terminalSteps(param);
    if (steps >= 100) step = gap < 40 ? 8 : gap < 90 ? 4 : 2;   // spun fast: further a click
    else if (steps >= 24) step = gap < 40 ? 3 : 1;
  }
  terminalNudge(param, clockwise ? step : -step);
}

void controlLoop() {
  const bool hosting = k0Hosting();
  if (hosting != active) { if (hosting) start(); else stop(); }
  // The numpad's channel and the panel's are one (MIDI channels 1-8 play synth channels 1-8).
  const K0State &k = k0State();
  if (k.present && k.v[K0_CHANNEL] != lastK0Channel) {
    lastK0Channel = k.v[K0_CHANNEL];
    if (lastK0Channel >= 1 && lastK0Channel <= CHANNELS && lastK0Channel - 1 != terminalChannel()) terminalSetChannel(lastK0Channel - 1);
  }
  if (!active) return;
  const int32_t beat = webBeat();
  if (beat != lastBeat) { if (beat >= 0) flashAt = millis(); lastBeat = beat; }
  for (int place = 0; place < FAVS; place++) {
    if (!padDownAt[place] || padUsed[place] || millis() - padDownAt[place] < ASSIGN_MS) continue;
    padUsed[place] = true;
    const int param = terminalCursorParam();
    if (param < 0) { terminalNote("Put the cursor on a setting first"); continue; }
    favSet(terminalChannel(), place, param);
    sel = place;
    terminalNote("Pad " + String(place + 1) + ": " + PARAM_INFO[param].label);
  }
  drawLights();
}
