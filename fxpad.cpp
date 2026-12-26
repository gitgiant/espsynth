#include "fxpad.h"
#include "audio.h"
#include "src/engine/platform.h"
#include <Preferences.h>
#include <mutex>

struct Combo { uint16_t mask; uint8_t character[LiveFx::COUNT], amount[LiveFx::COUNT]; };
struct Kept {                          // over a restart. A new version number: the old one is left alone
  uint8_t version, quantize, glide, fresh, character[LiveFx::COUNT], amount[LiveFx::COUNT], djRes;
  Combo combo[FX_COMBOS];
};
static const uint8_t VERSION = 1;
static Kept now_;
static auto &saved = engineBig<Kept>();
static std::mutex busy;
static bool mode, windowOpen;
static uint16_t downBy[FX_HANDS], stays;
static uint8_t comboBy[FX_HANDS];
static int8_t target = LiveFx::MIX, dj;
static uint8_t order[LiveFx::COUNT];   // the effects, the one pressed last first
static const uint16_t GRIDS[] = {0, 12, 24, 48, 96, 384}, GLIDES[] = {0, 24, 48, 96, 192, 384};

static uint16_t held() { return downBy[FX_PAD] | downBy[FX_PAGE]; }
static uint8_t combosDown() { return comboBy[FX_PAD] | comboBy[FX_PAGE]; }
static uint16_t active() {
  uint16_t m = held() | stays;
  for (int i = 0; i < FX_COMBOS; i++) if (combosDown() >> i & 1) m |= now_.combo[i].mask;
  return m;
}
static void tell(int fx) { engine.fx.set(fx, now_.character[fx], now_.amount[fx]); }
static void ask() { engine.fx.arm(mode || windowOpen); engine.fx.hold(active()); }
static void first(int fx) {
  int i = 0;
  while (i < LiveFx::COUNT - 1 && order[i] != fx) i++;
  for (; i > 0; i--) order[i] = order[i - 1];
  order[0] = fx;
}
static int focus() {
  const uint16_t m = active();
  for (uint8_t fx : order) if (m >> fx & 1) return fx;
  return -1;
}
static void begin() {   // the buffers, only once somebody wants them
  if (engine.fx.begin(AUDIO_SAMPLE_RATE)) for (int i = 0; i < LiveFx::COUNT; i++) tell(i);
}
static void middle() { dj = 0; engine.fx.setDj(0, now_.djRes); }

void fxMode(bool on) {
  std::lock_guard<std::mutex> l(busy);
  if (on == mode) return;
  if (on) begin();
  mode = on;
  if (!on) { downBy[FX_PAD] = 0; comboBy[FX_PAD] = 0; stays = 0; middle(); }
  ask();
}
void fxOpen(bool on) {
  std::lock_guard<std::mutex> l(busy);
  if (on == windowOpen) return;
  if (on) begin();
  windowOpen = on;
  if (!on) { downBy[FX_PAGE] = 0; comboBy[FX_PAGE] = 0; if (!mode) { stays = 0; middle(); } }
  ask();
}
void fxKey(FxHand hand, int fx, bool down) {
  if (fx < 0 || fx >= LiveFx::COUNT) return;
  std::lock_guard<std::mutex> l(busy);
  const uint16_t bit = 1 << fx;
  if (!down) downBy[hand] &= ~bit;
  else {
    if (now_.fresh && !(active() & bit)) { now_.character[fx] = LiveFx::INFO[fx].first; now_.amount[fx] = LiveFx::INFO[fx].amount; tell(fx); }
    downBy[hand] |= bit;
    stays &= ~bit;                     // one that is kept ends with its own key
    first(fx);
  }
  ask();
}
void fxKeep() {
  std::lock_guard<std::mutex> l(busy);
  if (held() || combosDown()) stays = active(); else stays = 0;
  ask();
}
bool fxCombo(FxHand hand, int i, bool down) {
  if (i < 0 || i >= FX_COMBOS) return false;
  std::lock_guard<std::mutex> l(busy);
  Combo &c = now_.combo[i];
  if (!down) { comboBy[hand] &= ~(1 << i); ask(); return false; }
  if (held()) {
    c.mask = active();
    memcpy(c.character, now_.character, sizeof c.character);
    memcpy(c.amount, now_.amount, sizeof c.amount);
    return true;
  }
  comboBy[hand] |= 1 << i;
  for (int fx = LiveFx::COUNT - 1; fx >= 0; fx--) if (c.mask >> fx & 1) {
    now_.character[fx] = c.character[fx];
    now_.amount[fx] = c.amount[fx];
    tell(fx);
    first(fx);
  }
  ask();
  return false;
}
void fxClear() {
  std::lock_guard<std::mutex> l(busy);
  stays = 0;
  middle();
  ask();
}
void fxRelease(FxHand hand) {
  std::lock_guard<std::mutex> l(busy);
  downBy[hand] = 0;
  comboBy[hand] = 0;
  ask();
}
static int within(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
void fxTurn(int by, bool pressed) {
  std::lock_guard<std::mutex> l(busy);
  const int fx = focus();
  if (fx < 0) {
    if (pressed) now_.djRes = within(now_.djRes + 5 * by, 0, 100); else dj = within(dj + 5 * by, -100, 100);
    engine.fx.setDj(dj, now_.djRes);
    return;
  }
  if (pressed) now_.amount[fx] = within(now_.amount[fx] + 5 * by, 0, 100);
  else now_.character[fx] = within(now_.character[fx] + by, 0, LiveFx::INFO[fx].most);
  tell(fx);
}
void fxKnobPress() {
  std::lock_guard<std::mutex> l(busy);
  if (focus() < 0) middle();
}
static void aim(int to) { target = within(to, LiveFx::MIX, Engine::NUM_CHANNELS - 1); engine.fx.setTarget(target); }
void fxTarget(int by) { std::lock_guard<std::mutex> l(busy); aim(target + by); }
void fxPut(int what, int fx, int value) {
  std::lock_guard<std::mutex> l(busy);
  if (what < 2 && (fx < 0 || fx >= LiveFx::COUNT)) return;
  switch (what) {
    case 0: now_.character[fx] = within(value, 0, LiveFx::INFO[fx].most); tell(fx); break;
    case 1: now_.amount[fx] = within(value, 0, 100); tell(fx); break;
    case 2: dj = within(value, -100, 100); engine.fx.setDj(dj, now_.djRes); break;
    case 3: now_.djRes = within(value, 0, 100); engine.fx.setDj(dj, now_.djRes); break;
    case 4: aim(value - 1); break;
  }
}

uint16_t fxComboMask(int i) { std::lock_guard<std::mutex> l(busy); return i >= 0 && i < FX_COMBOS ? now_.combo[i].mask : 0; }
uint16_t fxNotByPad() { std::lock_guard<std::mutex> l(busy); return stays | downBy[FX_PAGE]; }
FxState fxState() {
  std::lock_guard<std::mutex> l(busy);
  FxState s = {};
  s.mode = mode; s.open = windowOpen; s.active = active(); s.kept = stays; s.comboDown = combosDown();
  for (int i = 0; i < FX_COMBOS; i++) if (now_.combo[i].mask) s.combos |= 1 << i;
  s.target = target; s.focus = focus(); s.dj = dj; s.djRes = now_.djRes;
  memcpy(s.character, now_.character, sizeof s.character);
  memcpy(s.amount, now_.amount, sizeof s.amount);
  return s;
}

static String timeText(int ticks) {
  switch (ticks) {
    case 0: return "At once";
    case 6: return "1/64";
    case 12: return "1/32";
    case 16: return "1/16 triplet";
    case 24: return "1/16";
    case 32: return "1/8 triplet";
    case 48: return "1/8";
    case 64: return "1/4 triplet";
    case 72: return "1/8 dotted";
    case 96: return "1/4";
    case 144: return "1/4 dotted";
    case 192: return "1/2";
    case 384: return "1 bar";
  }
  return String(ticks / 384) + " bars";
}
String fxText(int fx, int c) {
  if (fx < 0 || fx >= LiveFx::COUNT) return "";
  c = within(c, 0, LiveFx::INFO[fx].most);
  if (const uint16_t *ticks = LiveFx::ticksOf(fx)) return timeText(ticks[c]);
  switch (fx) {
    case LiveFx::FILTER: return fxDjText((c - 20) * 5);
    case LiveFx::CRUSH: return String(c * 10) + " % grit";
    case LiveFx::REVERB: return String(exp2f(c * 0.4f), 1) + " s";
    case LiveFx::DROP: { static const char *const LEFT[] = {"All silent", "Bass stays", "Top stays"}; return LEFT[c]; }
  }
  return (fx == LiveFx::UP ? "+" : "-") + String(c + 1) + " keys";
}
String fxDjText(int at) { return !at ? String("Off") : (at < 0 ? "Dark " : "Thin ") + String(abs(at)) + " %"; }
String fxTargetText(int t) { return t < 0 ? String("Whole mix") : t == Engine::JAM ? String("Jam") : "Channel " + String(t + 1); }
String fxNames() {
  String all;
  for (int fx = 0; fx < LiveFx::COUNT; fx++) {
    all += String(fx ? "\n" : "") + LiveFx::INFO[fx].name + "\t";
    for (int c = 0; c <= LiveFx::INFO[fx].most; c++) all += (c ? "|" : "") + fxText(fx, c);
  }
  return all;
}

const char *fxSettingName(int s) {
  static const char *const N[] = {"Start and stop on", "Filter glide", "Build-up length", "Tape stop time", "Turned effects"};
  return s >= 0 && s < FX_SETTINGS ? N[s] : "";
}
int fxSettingMost(int s) {
  switch (s) {
    case FXS_BUILD: return LiveFx::INFO[LiveFx::BUILD].most;
    case FXS_TAPE: return LiveFx::INFO[LiveFx::TAPE].most;
    case FXS_FRESH: return 1;
  }
  return 5;
}
int fxSettingGet(int s) {
  std::lock_guard<std::mutex> l(busy);
  switch (s) {
    case FXS_QUANTIZE: return now_.quantize;
    case FXS_GLIDE: return now_.glide;
    case FXS_BUILD: return now_.character[LiveFx::BUILD];
    case FXS_TAPE: return now_.character[LiveFx::TAPE];
    case FXS_FRESH: return now_.fresh;
  }
  return 0;
}
void fxSettingSet(int s, int v) {
  v = within(v, 0, fxSettingMost(s));
  std::lock_guard<std::mutex> l(busy);
  switch (s) {
    case FXS_QUANTIZE: engine.fx.setQuantize(GRIDS[now_.quantize = v]); break;
    case FXS_GLIDE: engine.fx.setGlide(GLIDES[now_.glide = v]); break;
    case FXS_BUILD: now_.character[LiveFx::BUILD] = v; tell(LiveFx::BUILD); break;
    case FXS_TAPE: now_.character[LiveFx::TAPE] = v; tell(LiveFx::TAPE); break;
    case FXS_FRESH: now_.fresh = v; break;
  }
}
String fxSettingText(int s, int v) {
  switch (s) {
    case FXS_QUANTIZE: return timeText(GRIDS[within(v, 0, 5)]);
    case FXS_GLIDE: return timeText(GLIDES[within(v, 0, 5)]);
    case FXS_BUILD: return fxText(LiveFx::BUILD, v);
    case FXS_TAPE: return fxText(LiveFx::TAPE, v);
  }
  return v ? "Start fresh" : "Stay as turned";
}

void fxpadStart() {
  now_ = {VERSION, 2, 2, 0};
  now_.djRes = 20;
  for (int i = 0; i < LiveFx::COUNT; i++) { order[i] = i; now_.character[i] = LiveFx::INFO[i].first; now_.amount[i] = LiveFx::INFO[i].amount; }
  Kept was;
  Preferences p;
  if (p.begin("livefx", true) && p.getBytes("set", &was, sizeof was) == sizeof was && was.version == VERSION) now_ = was;
  p.end();
  for (int i = 0; i < LiveFx::COUNT; i++) {   // what an older version may have had more choices of
    now_.character[i] = within(now_.character[i], 0, LiveFx::INFO[i].most);
    now_.amount[i] = within(now_.amount[i], 0, 100);
  }
  saved = now_;
  engine.fx.setQuantize(GRIDS[now_.quantize = within(now_.quantize, 0, 5)]);
  engine.fx.setGlide(GLIDES[now_.glide = within(now_.glide, 0, 5)]);
  engine.fx.setDj(0, now_.djRes);
}
// Written as store.cpp writes: 3 s after the last change, and only when the synth has been silent for 3 s.
void fxpadLoop() {
  static uint32_t lookedAt, changedAt, soundAt;
  static auto &was = engineBig<Kept>();
  const uint32_t ms = millis();
  if (ms - lookedAt < 200) return;
  lookedAt = ms;
  Kept k;
  { std::lock_guard<std::mutex> l(busy); k = now_; }
  if (memcmp(&k, &was, sizeof k)) { was = k; changedAt = ms; }
  if (!engine.quiet() || engine.playing()) soundAt = ms;
  if (!memcmp(&k, &saved, sizeof k) || ms - changedAt < 3000 || ms - soundAt < 3000) return;
  Preferences p;
  if (p.begin("livefx", false)) p.putBytes("set", &k, sizeof k);
  p.end();
  saved = k;
}
