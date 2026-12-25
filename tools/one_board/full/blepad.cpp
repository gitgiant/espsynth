// The Keychron K0 Max as a Bluetooth Low Energy keyboard (its switch on BT, in number pad mode:
// Fn + minus; pairing: Fn + Esc for 4 s, once). The keys in the middle play notes or chords on the panel's channel
// (padplay.cpp; . held switches). The top row (Esc, Del, Tab, Backspace) opens the screen's four tabs, again goes back;
// held, the knob is the preset, the channel, the pattern or the volume; with ✕, pressed and turned, the tempo.
// M1-M4 (F13-F16) choose a row of the open tab; at home they are octave down and up, the next channel and Live FX (fxpad.h). The knob scrolls or
// turns a value, its press picks, held down it goes back; at home it is the mod wheel, its press puts it to 0; with M1 held, the chord type, pressed the scale (so M1 acts as it is let go). M5 (Fn) tapped sends F17:
// play / stop. Held alone it is F18 for as long: Record, until then only if something is played (Recorder::press). Found by name, or by its address once paired (NVS).
#include <Arduino.h>
#include "audio.h"
#include "blepad.h"
#include "fxpad.h"
#include "k0.h"
#include "padplay.h"
#include "terminal.h"
#include <NimBLEDevice.h>

String terminalText(int param);                     // a global parameter's value, as text
int terminalPattern();                              // from 0
void terminalSetPattern(int to);
int terminalOpen();                                 // the node that is open
void entryOpen(int what, int back);                 // from entry.inc
void entryClose();
void entryDigit(int digit);
void entryDelete();
void entrySet();
void entryLoop();
bool entryOn();
bool terminalHome();                                // from terminal.cpp (lines build.sh adds to its copy)
void terminalTab(int i);
void terminalPick(int i);
void terminalFx(bool open);                         // the Live FX screen (fx.inc), or home
bool terminalFxOpen();
bool terminalSongKeys();                            // one of the Song tab's screens is open (songs.inc)
void terminalSongRow(int row, int by);              // M1-M4 held, the knob turned
void terminalSongOpen(int row);                     // and pressed
void terminalSongDeep(int by);                      // the knob pressed and turned
bool terminalHelpOver();                            // closes that page: false if it was not open
void terminalHelp();                                // ○ and ✕ together: what the keys do here (help.inc)
void panelTouched();   // panel_here.cpp
void midiInject(uint8_t a, uint8_t b, uint8_t c);   // from midi.cpp (a line build.sh adds to its copy)
void midiSlide(uint8_t ch, uint8_t from, uint8_t to);
void midiDrop(uint8_t ch, uint8_t note);

static NimBLEAddress target;
static volatile bool found, linked;
static volatile uint32_t reports, drops;
static uint8_t held[6], wheel;
static volatile uint8_t channel;              // the panel's channel
static volatile uint32_t pressed;             // what was pressed, a bit each, until loop() has done it: M1-M4, and
static volatile bool atHome = true;            // the home screen is open: the knob is the mod wheel
static volatile int clicks;                    // knob clicks for the menus, clockwise +, until loop() has done them
static volatile int tabClicks[5];              // with ○ △ □ or ✕ held: preset, channel, pattern, volume; ✕ and pressed: tempo
static volatile bool tabUsed;                  // the tab key that is held has been used with the knob: it opens nothing
// A tab's key tapped twice within DOUBLE_MS: a number is typed (entry.inc). Then the keys go to loop() in their order
// and play nothing, until loop() is done with it and they have all been let go.
static const uint32_t DOUBLE_MS = 350;
static volatile bool typing, letGo = true;
static uint32_t tappedAt;                      // when a tab's key was let go, and which
static int tapped = -1;
static uint8_t typed[16];                      // key codes; a tab's number + 1 opens the entry
static volatile uint8_t typedIn, typedOut;
static void type(uint8_t k) { if ((uint8_t)(typedIn - typedOut) < sizeof typed) { typed[typedIn % sizeof typed] = k; typedIn = typedIn + 1; } }
static volatile int types, scales;             // and with M1 held, for the chord type; pressed and turned: the scale
// The knob held down, 0x6E (F19): for HOLD_BACK without being turned it goes back a level in a tab. The mute that the
// numpad sends as it is let go is then not a press.
static const uint32_t HOLD_BACK = 400;
static volatile uint32_t knobAt, knobUpAt;
static volatile bool knobHeld, knobUsed;       // used: turned, or it has gone back
enum : uint32_t { DO_TAB = 0x10 /* and the next three bits */, DO_OK = 0x100, DO_PLAY = 0x200, DO_RECORD = 0x400, DO_HELP = 0x800, DO_OPEN = 0x1000 /* and the next three */,
                  DO_UNDO = 0x10000, DO_KEEP = 0x20000, DO_SAVED = 0x40000 /* and the next two */, DO_RECORD_END = 0x200000 };
// On the Song tab's screens M1-M4 act as they are let go, as held they are for the knob: turned rowClicks, pressed DO_OPEN.
// The knob alone, pressed and turned: deepClicks.
static volatile bool songKeys;
static volatile int rowClicks[4], deepClicks;
static volatile int undoClicks;                 // the knob with □ and ✕ held: further back, or forward
static uint8_t rowUsed;                         // a bit for each of M1-M4: nothing more as it is let go
static void want(uint32_t what) { __atomic_fetch_or(&pressed, what, __ATOMIC_RELAXED); }
static bool recordKey;                          // M5 is held for Record (not with □)
static void recordUp() { if (recordKey) { recordKey = false; want(DO_RECORD_END); } }
static unsigned ramBefore, ramAfter;

static unsigned ram() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < 6; i++) if (list[i] == k) return true; return false; }
static SemaphoreHandle_t lock;              // padplay.cpp is used by the Bluetooth task and by loop()
void blepadLock(bool on) { if (on) xSemaphoreTake(lock, portMAX_DELAY); else xSemaphoreGive(lock); }
void k0Restore();                           // from k0_ble.cpp
// The notes it plays, for a pattern that is open on the Song tab (songs.inc): each key, and 128 when all are up again.
static volatile uint8_t heardKeys[32], heardIn, heardOut;
static int keysOn;
static void hear(uint8_t k) { if ((uint8_t)(heardIn - heardOut) < sizeof heardKeys) { heardKeys[heardIn % sizeof heardKeys] = k; heardIn = heardIn + 1; } }
int blepadHeard() {
  if (heardOut == heardIn) return -1;
  const uint8_t k = heardKeys[heardOut % sizeof heardKeys];
  heardOut = heardOut + 1;
  return k;
}
void padSend(uint8_t a, uint8_t b, uint8_t c) {
  if (a >> 4 == 9 && c) { keysOn++; hear(b); }
  else if (a >> 4 == 8 || a >> 4 == 9) { if (keysOn > 0 && !--keysOn) hear(128); }
  midiInject(a, b, c);
}
void padSlide(uint8_t channel, uint8_t from, uint8_t to) { midiSlide(channel, from, to); }
void padDrop(uint8_t channel, uint8_t note) { midiDrop(channel, note); }
// For the foot of the screen: what was played.
String blepadNotes() {
  char t[64];
  xSemaphoreTake(lock, portMAX_DELAY); padNotes(t, sizeof t); xSemaphoreGive(lock);
  return linked ? t : "";
}
String blepadText() {
  if (!linked) return "No numpad";
  char t[96];
  xSemaphoreTake(lock, portMAX_DELAY); padText(t, sizeof t); xSemaphoreGive(lock);
  return t;
}

// For the home screen: the chord (i < 0), or the one on key i.
String blepadChord(int i) {
  xSemaphoreTake(lock, portMAX_DELAY); const String name = i < 0 ? padChord() : padName(i); xSemaphoreGive(lock);
  return name;
}

static volatile bool heard;                    // a key has come since the numpad was switched on
static volatile bool sliced;
static volatile int8_t chordKey = -1;
int blepadChordKey() { return chordKey; }
void blepadSlices(int first, int count) {
  static int wasFirst, wasCount;
  if (first == wasFirst && count == wasCount) return;
  xSemaphoreTake(lock, portMAX_DELAY); padSlices(wasFirst = first, wasCount = count); xSemaphoreGive(lock);
  sliced = count > 0;
}
int blepadSlicePage() { return padSlicePage(); }
int blepadSliceLast() { return padSliceLast(); }
int blepadHelp() {
  if (!linked) return HELP_NO_NUMPAD;
  if (!heard) return HELP_SILENT;
  xSemaphoreTake(lock, portMAX_DELAY); const bool chords = padGet(PAD_CHORDS); xSemaphoreGive(lock);
  if (sliced) return HELP_SLICES;
  return chords ? HELP_CHORDS : HELP_NOTES;
}

static const uint8_t TABS[] = {0x29, 0x4C, 0x2B, 0x2A};   // ○ △ □ ✕: Esc, Del, Tab, Backspace
static const uint8_t KEY_M1 = 0x68;
static bool m1Used;                             // for the knob: nothing more as it is let go
// Live FX (fxpad.h): M4 at home opens it, tapped to stay and held for as long as it is. Then the keys are effects, until
// M4 again, which ends them all, or a tab's key: what is kept on (Enter) and the DJ filter then stay.
static const uint8_t KEY_M4 = 0x6B;
static const uint32_t FX_TAP = 350;
static volatile bool fxOn;
static uint32_t fxAt;                           // when M4 opened it; 0: let go since, or pressed to close it
static bool fxPlayed;
bool fxLeft() { const FxState s = fxState(); return s.mode && !fxOn && (s.active || s.dj); }
static int fxOf(uint8_t key) {
  static const uint8_t OF[] = {LiveFx::PHASER, LiveFx::FLANGER, LiveFx::UP, LiveFx::DOWN, LiveFx::BUILD, 255, LiveFx::CHOP, LiveFx::REPEAT, LiveFx::REVERSE, LiveFx::FILTER,
                               LiveFx::TREMOLO, LiveFx::CRUSH, LiveFx::REVERB, LiveFx::ECHO, LiveFx::TAPE, LiveFx::DROP, LiveFx::HALF};   // from Num, 0x53, to ., 0x63
  return key >= 0x53 && key <= 0x63 && OF[key - 0x53] != 255 ? OF[key - 0x53] : -1;
}
static bool anyHeld() { for (uint8_t k : held) if (k) return true; return false; }
static void fxEnd() { fxOn = false; fxAt = 0; letGo = false; fxMode(false); }   // letGo: a key still down plays no note
static void fxKeys(const uint8_t *now) {
  const bool m4 = in(now, KEY_M4), was = in(held, KEY_M4);
  if (m4 && !was) {
    if (fxOn) return fxEnd();
    if (!atHome) return;
    if (in(now, KEY_M1)) { m1Used = true; return; }   // M1, M4 and Fn: the numpad's own shortcuts
    fxMode(true);
    fxOn = true; fxPlayed = false; fxAt = max(millis(), (uint32_t)1);
  }
  if (!fxOn) return;
  for (int i = 0; i < 6; i++) if (const uint8_t k = now[i]; k && !in(held, k)) {
    const int fx = fxOf(k);
    if (fx >= 0) fxKey(FX_PAD, fx, true);
    else if (k == 0x58) fxKeep();
    else if (k >= KEY_M1 && k < KEY_M4 && fxCombo(FX_PAD, k - KEY_M1, true)) want(DO_SAVED << (k - KEY_M1));
    fxPlayed |= fx >= 0;
  }
  for (int i = 0; i < 6; i++) if (const uint8_t k = held[i]; k && !in(now, k)) {
    if (fxOf(k) >= 0) fxKey(FX_PAD, fxOf(k), false);
    else if (k >= KEY_M1 && k < KEY_M4) fxCombo(FX_PAD, k - KEY_M1, false);
  }
  if (!m4 && was && fxAt) { if (fxPlayed || millis() - fxAt >= FX_TAP) fxEnd(); fxAt = 0; }
}
static void onReport(NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) {
  reports = reports + 1;
  heard = true;
  if (n == 8) {
    const uint8_t *now = d + 2;
    static const uint8_t none[6] = {};
    if (!memcmp(now, none, 6)) letGo = true;
    if (!typing) fxKeys(now);
    const bool plays = !typing && letGo && !fxOn;
    xSemaphoreTake(lock, portMAX_DELAY); padKeys(plays ? now : none, channel, millis()); xSemaphoreGive(lock);
    panelTouched();
    if (plays) for (int i = 0; i < 6; i++) if (now[i] >= 0x59 && now[i] <= 0x61 && !in(held, now[i])) chordKey = now[i] - 0x59;
    if (typing) {
      letGo = !memcmp(now, none, 6);
      for (int i = 0; i < 6; i++) if (now[i] && !in(held, now[i])) type(now[i]);
      tabUsed = true;
      memcpy(held, now, 6);
      return;
    }
    if (!songKeys) for (int k = 0; k < 4; k++) if (in(now, KEY_M1 + k) && !in(held, KEY_M1 + k)) rowUsed |= 1 << k;   // if it opens such a screen, letting go is nothing there
    if (songKeys) for (int k = 0; k < 4; k++) {
      const uint8_t key = KEY_M1 + k;
      if (in(now, key) && !in(held, key)) rowUsed &= ~(1 << k);
      if (!in(now, key) && in(held, key) && !(rowUsed & 1 << k)) want(1 << k);
    }
    if (in(now, 0x6E) && !in(held, 0x6E)) {
      for (int k = 0; k < 4; k++) if (in(now, KEY_M1 + k)) knobUsed = true;
      knobAt = millis(); knobUsed = false; knobHeld = true;
      if (in(now, KEY_M1)) knobUsed = m1Used = true;   // for M1: not back
      if (in(now, 0x57)) knobUsed = true;   // for +
      for (uint8_t t : TABS) if (in(now, t)) knobUsed = tabUsed = true;   // for the tab's key: neither back nor the tab
    }
    if (!in(now, 0x6E) && knobHeld) { knobHeld = false; knobUpAt = millis(); }
    for (int t = 0; t < 4; t++) {   // a tab opens as its key is let go: held, it may be for the knob
      if (in(now, TABS[t]) && !in(held, TABS[t])) {
        tabUsed = tapped == t && millis() - tappedAt < DOUBLE_MS;
        if (tabUsed) { letGo = false; type(t + 1); typing = true; }   // in this order: loop() ends typing when nothing waits
        tapped = -1;
      }
      if (!in(now, TABS[t]) && in(held, TABS[t]) && !tabUsed) { want(DO_TAB << t); tapped = t; tappedAt = millis(); }
    }
    if (in(now, TABS[0]) && in(now, TABS[3])) {   // ○ and ✕ together
      if (!in(held, TABS[0]) || !in(held, TABS[3])) want(DO_HELP);
      tabUsed = true;
    } else if (in(now, TABS[2]) && in(now, TABS[3])) {   // □ and ✕ together
      if (!in(held, TABS[2]) || !in(held, TABS[3])) want(DO_UNDO);
      tabUsed = true;
    }
    for (int i = 0; i < 6; i++) if (now[i] && !in(held, now[i])) {
      if (in(now, TABS[2]) && (now[i] == 0x6C || now[i] == 0x6D)) { tabUsed = true; want(DO_KEEP); continue; }   // □ and M5
      if (now[i] == KEY_M1) m1Used = in(now, 0x6E);
      if (!songKeys && !fxOn && now[i] > KEY_M1 && now[i] <= 0x6B && !(atHome && now[i] == KEY_M4)) want(1 << (now[i] - 0x68));
      if (now[i] == 0x6C) want(DO_PLAY);
      if (now[i] == 0x6D) { recordKey = true; want(DO_RECORD); }
    }
    if (!in(now, 0x6D)) recordUp();
    if (!songKeys && !fxOn && !in(now, KEY_M1) && in(held, KEY_M1) && !m1Used) want(1);
    memcpy(held, now, 6);
  } else if (n == 2) {
    const uint16_t use = d[0] | d[1] << 8;
    const int by = use == 0xE9 ? 1 : use == 0xEA ? -1 : 0;   // the knob: volume up and down
    if (knobHeld && use) knobUsed = true;
    if (typing) return;
    if (in(held, TABS[2]) && in(held, TABS[3])) {
      if (by) __atomic_fetch_add(&undoClicks, by, __ATOMIC_RELAXED);
      return;
    }
    if (fxOn) {
      if (in(held, TABS[1])) { if (use) tabUsed = true; if (by) fxTarget(by); return; }
      if (!in(held, TABS[0]) && !in(held, TABS[2]) && !in(held, TABS[3])) {
        if (by) fxTurn(by, knobHeld);
        else if (use == 0xE2 && !(knobUsed && millis() - knobUpAt < 200)) fxKnobPress();
        return;
      }
    }
    if (by && atHome && !fxOn) {   // 0 or - held: the bass or the lead moves, whatever else is held
      xSemaphoreTake(lock, portMAX_DELAY); const bool walked = padWalk(by, knobHeld, millis()); xSemaphoreGive(lock);
      if (walked) {
        if (in(held, KEY_M1)) m1Used = true;
        for (uint8_t t : TABS) if (in(held, t)) tabUsed = true;
        return;
      }
    }
    for (int t = 0; t < 4; t++) if (in(held, TABS[t])) {
      if (use) tabUsed = true;
      if (by) __atomic_fetch_add(&tabClicks[t == 3 && knobHeld ? 4 : t], by, __ATOMIC_RELAXED);
      return;
    }
    if (songKeys) for (int k = 0; k < 4; k++) if (in(held, KEY_M1 + k)) {
      if (use) rowUsed |= 1 << k;
      m1Used = true;
      if (by && !knobHeld) __atomic_fetch_add(&rowClicks[k], by, __ATOMIC_RELAXED);
      else if (use == 0xE2) want(DO_OPEN << k);
      return;
    }
    if (in(held, KEY_M1)) {   // held: the knob goes through the chord types, pressed the scales, on any screen
      if (use) m1Used = true;
      if (by) __atomic_fetch_add(knobHeld ? &scales : &types, by, __ATOMIC_RELAXED);
      return;
    }
    if (in(held, 0x57)) {   // + held: another scale, pressed another key, on any screen
      if (by) { xSemaphoreTake(lock, portMAX_DELAY); knobHeld ? padKeyStep(by, millis()) : padScaleStep(by, millis()); xSemaphoreGive(lock); }
      return;
    }
    if (!atHome) {
      if (by && songKeys && knobHeld) __atomic_fetch_add(&deepClicks, by, __ATOMIC_RELAXED);
      else if (by) __atomic_fetch_add(&clicks, by, __ATOMIC_RELAXED);
      else if (use == 0xE2 && !(knobUsed && millis() - knobUpAt < 200)) want(DO_OK);
      return;
    }
    if (by) {   // a chord held: the knob bends it. 0x6E (F19) is the knob held down
      xSemaphoreTake(lock, portMAX_DELAY); const bool bent = padBend(by, in(held, 0x6E), millis()); xSemaphoreGive(lock);
      if (bent) return;
    }
    if (by) wheel = constrain(wheel + 4 * by, 0, 127);
    else if (use == 0xE2) wheel = 0;
    else return;
    midiInject(0xB0 | channel, 1, wheel);
  }
}

static class : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *d) override {
    if (!found && d->isConnectable() && (NimBLEDevice::isBonded(d->getAddress()) || (d->haveName() && d->getName().find("Keychron K0") != std::string::npos))) { target = d->getAddress(); found = true; }
  }
} scanEvents;

static class : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *, int why) override {
    linked = heard = knobHeld = knobUsed = false;
    letGo = true; drops = drops + 1;
    recordUp();
    memset(held, 0, sizeof held);
    xSemaphoreTake(lock, portMAX_DELAY); padRelease(); xSemaphoreGive(lock);   // no hung notes
    fxRelease(FX_PAD);
    Serial.printf("BLE numpad gone, reason %d\n", why);
  }
} clientEvents;

// The numpad's own battery level, by the standard service: -1 if it has not said.
static volatile int battery = -1;
int blepadBattery() { return linked ? battery : -1; }
// What the numpad's key lights show (its docs/PROTOCOL.md, "Over Bluetooth"). It keeps the effects and runs them itself.
// All a host can send a keyboard is its lock lights: Caps Lock is the clock, and the three after it carry a message in six
// steps. Nothing is answered, so each is sent twice. NOT YET TRIED on the numpad: that its Bluetooth module passes these on.
enum { LIGHT_CHORDS = 16, LIGHT_TONE, SAID = LIGHT_ROWS + 9 + LiveFx::COUNT + 11 };
static uint8_t lights[LIGHT_ROWS] = {2, 9, 4, 5, 6, 7, 15, 9, 10, 14};   // by the numpad's order: notes, chords, M1, Num, / * - +, Enter, 0
static const uint8_t LIGHT_OF[LIGHT_ROWS] = {0, 1, 9, 8, 7, 3, 4, 5, 6, 2};   // by the menu's: what is used most first
int lightGet(int row) { return lights[LIGHT_OF[row]]; }
void lightSet(int row, int effect) { lights[LIGHT_OF[row]] = constrain(effect, 0, LIGHT_EFFECTS - 1); }
const char *lightName(int row) {
  static const char *const names[LIGHT_ROWS] = {"Notes", "Chords", "0: bass", "Enter: flip", "+: partner", "Num: dominant", "/: sus", "*: 7th", "-: lead", "M1: type"};
  return names[row];
}
const char *lightText(int effect) {
  static const char *const names[LIGHT_EFFECTS] = {"Off", "Glow", "Ripple", "Bloom", "Rainbow", "Spin", "Breathe", "Sparkle", "Scan", "Rings", "Flip", "Rise", "Pump", "Bounce", "Swell", "Drops"};
  return names[constrain(effect, 0, LIGHT_EFFECTS - 1)];
}
static void lightSteps(int what, int value, uint8_t *to) {
  const int check = (what * 5 + value * 3 + 42) & 63, threes[6] = {what >> 3, what & 7, value >> 3, value & 7, check >> 3, check & 7};
  for (int i = 0; i < 6; i++) to[i] = (i % 2 ? 0 : 2) | threes[i] << 2;
}
static uint8_t said[SAID], sayLeft[SAID];
// What each of them is to the numpad, and its value now. The last one is told first. The live effects' lights (its
// fxlights.h) run by its own keys: it is told what else they go by.
static int lightNow(int i, const FxState &fx) {
  if (i < LIGHT_ROWS) return lights[i];
  i -= LIGHT_ROWS;
  if (i < 9) return fxComboMask(i / 3) >> i % 3 * 6 & 63;
  i -= 9;
  if (i < LiveFx::COUNT) return fx.character[i];
  const int tempo = constrain((int)lroundf(engine.tempoNow() * 10), 100, 4095);
  switch (i - LiveFx::COUNT) {
    case 0: return fxSettingGet(FXS_GLIDE);
    case 1: return fxSettingGet(FXS_QUANTIZE);
    case 2: return tempo & 63;
    case 3: return tempo >> 6;
    case 4: return padGet(PAD_CHORDS);
    case 5: return padTone();
    case 6: return fx.dj / 5 + 20;
    case 7: case 8: case 9: return fxNotByPad() >> (i - LiveFx::COUNT - 7) * 6 & 63;
  }
  return fxOn;
}
static int lightWhat(int i) {
  static const uint8_t REST[] = {39, 38, 36, 35, LIGHT_CHORDS, LIGHT_TONE, 40, 41, 42, 43, 18};
  if (i < LIGHT_ROWS) return i;
  i -= LIGHT_ROWS;
  if (i < 9) return 44 + i;
  i -= 9;
  return i < LiveFx::COUNT ? 19 + i : REST[i - LiveFx::COUNT];
}
static const int SAY_TEMPO = SAID - 9;            // the low half: it counts once that comes, so it follows the high one
// The next thing the numpad has not been told twice.
static bool lightNext(int &what, int &value) {
  const FxState fx = fxState();
  int now[SAID];
  xSemaphoreTake(lock, portMAX_DELAY);
  for (int i = 0; i < SAID; i++) now[i] = lightNow(i, fx);
  xSemaphoreGive(lock);
  for (int i = 0; i < SAID; i++) if (now[i] != said[i]) {
    said[i] = now[i]; sayLeft[i] = 2;
    if (i == SAY_TEMPO + 1) sayLeft[SAY_TEMPO] = 2;
  }
  for (int i = SAID - 1; i >= 0; i--) if (sayLeft[i]) {
    sayLeft[i]--;
    what = lightWhat(i); value = said[i];
    return true;
  }
  return false;
}
static NimBLERemoteCharacteristic *lockLights;   // only the Bluetooth task uses it, while linked
static const int STEP_MS = 25;
// One message, its last step at `end` (millis).
static bool lightSay(int what, int value, uint32_t end) {
  uint8_t steps[6];
  lightSteps(what, value, steps);
  for (int i = 0; i < 6; i++) {
    const int32_t wait = (int32_t)(end - (5 - i) * STEP_MS - millis());
    if (wait > 0) vTaskDelay(pdMS_TO_TICKS(wait));
    if (!linked) return false;
    if (!lockLights->writeValue(&steps[i], 1, !lockLights->canWriteNoResponse())) { Serial.printf("BLE lights: %d = %d not written\n", what, value); return false; }
  }
  vTaskDelay(pdMS_TO_TICKS(110));   // the rest between two messages
  return true;
}
// In FX mode, every 4 s and when it has jumped: which 1/16 of four bars it is, sent so that it ends on that 1/16.
static bool lightBeat() {
  static uint32_t toldAt, toldBeat;
  static bool told;
  if (!fxOn || sayLeft[SAID - 1]) { told = false; return false; }
  const float perMs = engine.tempoNow() * (96 * 256 / 60000.0f);   // 1/256 ticks
  const uint32_t now = millis(), beat = engine.fx.beat(), SIXTEENTH = 24 * 256;
  const int32_t off = (int32_t)(beat - toldBeat - (uint32_t)((now - toldAt) * perMs)) % (64 * (int32_t)SIXTEENTH);
  if (told && now - toldAt < 4000 && abs(off) < 8 * 256) return false;
  const uint32_t line = (beat + (uint32_t)(6 * STEP_MS * perMs)) / SIXTEENTH + 1;
  const uint32_t end = now + (uint32_t)((line * SIXTEENTH - beat) / perMs);
  told = lightSay(37, line & 63, end);
  toldAt = end; toldBeat = line * SIXTEENTH;
  return true;
}
static void lightsLoop() {
  int what, value;
  if (!lockLights || lightBeat() || !lightNext(what, value)) return;
  if (lightSay(what, value, millis() + 5 * STEP_MS)) Serial.printf("BLE lights: %d = %d written\n", what, value);
}

static void readBattery(NimBLEClient *c) {
  NimBLERemoteService *b = c->getService("180F");
  NimBLERemoteCharacteristic *l = b ? b->getCharacteristic("2A19") : nullptr;
  if (!l) { Serial.println("BLE battery: not offered"); return; }
  const NimBLEAttValue v = l->readValue();
  if (v.size()) battery = v.data()[0];
  Serial.printf("BLE battery %d%% (%u bytes, notifies %d)\n", battery, (unsigned)v.size(), l->canNotify());
}

static bool join(NimBLEClient *c) {
  if (!c->connect(target) || !c->secureConnection()) return false;
  NimBLERemoteService *h = c->getService("1812");
  if (!h) return false;
  int n = 0;
  lockLights = nullptr;
  memset(sayLeft, 2, sizeof sayLeft);   // it may be another numpad, or have missed something
  for (NimBLERemoteCharacteristic *r : h->getCharacteristics(true)) {
    if (r->getUUID() == NimBLEUUID((uint16_t)0x2A4D) && (r->canWrite() || r->canWriteNoResponse())) lockLights = r;
    if (r->getUUID() == NimBLEUUID((uint16_t)0x2A4D) && r->canNotify() && r->subscribe(true, onReport)) n++;
  }
  Serial.printf("BLE lights: %s\n", !lockLights ? "no report to write to" : lockLights->canWriteNoResponse() ? "report found" : "report found, answered writes only");
  return n > 0;
}

// One click of the knob in a menu. The panel queues 8 keys, so they go one at a time, 5 ms apart.
static void menuKnob() {
  static uint32_t sentAt, clickAt;
  if (!clicks || millis() - sentAt < 5) return;
  const uint32_t gap = millis() - clickAt;
  const bool up = clicks > 0;
  sentAt = clickAt = millis();
  __atomic_fetch_add(&clicks, up ? -1 : 1, __ATOMIC_RELAXED);
  const int param = terminalEditing() ? terminalCursorParam() : -1;
  const int steps = terminalSteps(param), by = steps < 24 || gap >= 90 ? 1 : steps < 100 ? (gap < 40 ? 3 : 1) : gap < 40 ? 8 : 4;
  if (by > 1) { terminalNudge(param, up ? by : -by); return; }   // spun fast on a long range: further a click
  const bool more = terminalEditing();   // clockwise is down a list, but more of a value
  terminalKey(up == more ? "up" : "down");
}

// The knob with a tab's key held.
static void tabKnob() {
  auto taken = [](int t) { return __atomic_exchange_n(&tabClicks[t], 0, __ATOMIC_RELAXED); };
  if (const int by = taken(0)) terminalPreset(by);
  if (const int by = taken(1)) {
    terminalSetChannel(constrain(terminalChannel() + by, 0, 7));
    terminalNote("Channel " + String(terminalChannel() + 1));
  }
  if (const int by = taken(2)) terminalSetPattern(terminalPattern() + by);
  if (const int by = taken(4)) { terminalNudge(P_tempo, by); terminalNote("Tempo " + terminalText(P_tempo)); }
  if (const int by = taken(3)) { terminalNudge(P_volume, 4 * by); terminalNote("Volume " + terminalText(P_volume)); }
}

void blepadLoop() {
  atHome = terminalHome();
  if (atHome) clicks = 0;
  menuKnob();
  if (knobHeld && !knobUsed && !atHome && !fxOn && millis() - knobAt >= HOLD_BACK) { knobUsed = true; if (!terminalHelpOver()) terminalKey("back"); }
  tabKnob();
  songKeys = terminalSongKeys();
  for (int k = 0; k < 4; k++) if (const int by = __atomic_exchange_n(&rowClicks[k], 0, __ATOMIC_RELAXED)) terminalSongRow(k, by);
  if (const int by = __atomic_exchange_n(&deepClicks, 0, __ATOMIC_RELAXED)) terminalSongDeep(by);
  entryLoop();
  static bool fxWas, fxSeen;
  static uint32_t fxLeftAt;
  if (fxOn != fxWas) {
    fxWas = fxOn;
    fxSeen = false;
    fxLeftAt = millis();
    if (fxOn) terminalFx(true); else if (terminalFxOpen()) terminalFx(false);
  }
  if (fxOn && terminalFxOpen()) fxSeen = true;
  // A tab, help or a number to type has taken its place. Home by that way: the keys play notes again.
  if (fxOn && fxSeen && !terminalFxOpen()) { fxOn = fxWas = false; fxAt = 0; letGo = !anyHeld(); fxLeftAt = millis(); fxRelease(FX_PAD); }
  if (!fxOn && terminalFxOpen() && millis() - fxLeftAt > 600) { fxMode(true); fxOn = fxWas = fxSeen = true; }   // and back from there
  if (const int by = __atomic_exchange_n(&scales, 0, __ATOMIC_RELAXED)) {
    const int n = k0Max(K0_SCALE) + 1, scale = ((k0State().v[K0_SCALE] + by) % n + n) % n;
    k0Set(K0_SCALE, scale);
    terminalNote("Scale: " + k0Text(K0_SCALE, scale));
  }
  if (const int by = __atomic_exchange_n(&types, 0, __ATOMIC_RELAXED)) {
    // Only the types that follow the scale: the fixed ones (CH_MAJOR on, in the menu) play one shape on every key.
    const int n = 7, was = k0State().v[K0_CHORD], type = was >= n ? (by > 0 ? 0 : n - 1) : ((was + by) % n + n) % n;
    if (blepadHelp() == HELP_CHORDS) {
      k0Set(K0_CHORD, type);
      terminalNote("Chord type: " + k0Text(K0_CHORD, type));
    }
  }
  xSemaphoreTake(lock, portMAX_DELAY); padTick(millis()); xSemaphoreGive(lock);
  const uint32_t todo = __atomic_exchange_n(&pressed, 0, __ATOMIC_RELAXED);
  for (int k = 0; k < 3; k++) if (todo & DO_SAVED << k) terminalNote("Saved on M" + String(k + 1));
  if (todo & DO_PLAY) terminalPlayStop();
  if (todo & DO_RECORD) terminalRecordHeld(true);
  if (todo & DO_RECORD_END) terminalRecordHeld(false);
  if (todo & DO_HELP) terminalHelp();
  if (todo & DO_KEEP) terminalHistory(3);
  if (todo & DO_UNDO) terminalHistory(0);
  for (int by = __atomic_exchange_n(&undoClicks, 0, __ATOMIC_RELAXED); by; by += by > 0 ? -1 : 1) terminalHistory(by > 0 ? 2 : 1);
  for (int k = 0; k < 4; k++) if (todo & DO_OPEN << k) terminalSongOpen(k);
  static int before;   // what was open before the tap: a second one goes back there when the number is in
  for (int t = 0; t < 4; t++) if (todo & DO_TAB << t) { before = terminalOpen(); terminalTab(t); }
  while (typedOut != typedIn) {
    const uint8_t k = typed[typedOut % sizeof typed];
    typedOut = typedOut + 1;
    if (k <= 4) entryOpen(k - 1, before);
    else if (k >= 0x59 && k <= 0x62) entryDigit((k - 0x58) % 10);
    else if (k == 0x58) entrySet();
    else if (k == TABS[3]) entryDelete();
    else if (k == TABS[0]) entryClose();
    if (!entryOn()) typing = false;
  }
  if (typing && typedOut == typedIn && !entryOn()) typing = false;   // left alone for too long
  if (atHome) {
    if (todo & 3) {
      const int octave = k0State().v[K0_OCTAVE] + (todo & 1 ? -1 : 1);
      if (octave >= k0Min(K0_OCTAVE) && octave <= k0Max(K0_OCTAVE)) k0Set(K0_OCTAVE, octave);
      terminalNote("Octave " + k0Text(K0_OCTAVE, k0State().v[K0_OCTAVE]));
    }
    if (todo & 4) terminalSetChannel((terminalChannel() + 1) % 8);
  } else {
    for (int r = 0; r < 4; r++) if (todo & 1 << r) terminalPick(r);
    if (todo & DO_OK) terminalKey("ok");
  }
  channel = terminalChannel();
  if (todo) Serial.printf("BLE keys %lx: channel %d, record %d\n", (unsigned long)todo, channel + 1, terminalRecordOn());
}

static void blepadTask(void *) {
  ramBefore = ram();
  NimBLEDevice::setScanDuplicateCacheSize(20);
  NimBLEDevice::init("ESP Synth");
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEClient *c = NimBLEDevice::createClient();
  c->setClientCallbacks(&clientEvents, false);
  NimBLEScan *s = NimBLEDevice::getScan();
  s->setScanCallbacks(&scanEvents, true);
  s->setActiveScan(true); s->setInterval(160); s->setWindow(40); s->setMaxResults(0);   // a quarter of the radio
  s->start(0);
  ramAfter = ram();
  for (uint32_t last = 0;; vTaskDelay(pdMS_TO_TICKS(fxOn ? 20 : 100))) {
    if (found) {
      s->stop();
      linked = join(c) && c->isConnected();
      Serial.printf("BLE numpad %s, interval %.2f ms, internal RAM %u\n", linked ? "ready" : "not joined", c->getConnInfo().getConnInterval() * 1.25, ram());
      if (linked) readBattery(c);
      else { c->disconnect(); vTaskDelay(pdMS_TO_TICKS(2000)); }
      found = false;
    }
    if (linked && !c->isConnected()) linked = false;   // it went while join() was still busy
    if (!linked && !found && !s->isScanning()) s->start(0);
    if (linked) lightsLoop();
    static uint32_t batteryAt;
    if (linked && millis() - batteryAt > 60000) { if (batteryAt) readBattery(c); batteryAt = millis(); }
    if (millis() - last > 5000) { last = millis(); Serial.printf("BLE linked %d ram %u to %u reports %lu drops %lu\n", linked, ramBefore, ramAfter, (unsigned long)reports, (unsigned long)drops); }
  }
}
void blepadStart() { lock = xSemaphoreCreateMutex(); padBegin(); k0Restore(); xTaskCreatePinnedToCore(blepadTask, "blepad", 5120, nullptr, 1, nullptr, 0); }
