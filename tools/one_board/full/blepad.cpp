// The Keychron K0 Max as a Bluetooth Low Energy keyboard (its switch on BT, in number pad mode:
// Fn + minus; pairing: Fn + Esc for 4 s, once). The keys in the middle play notes or chords on the panel's channel
// (padplay.cpp; . held switches). The top row (Esc, Del, Tab, Backspace) opens the screen's four tabs, again goes back;
// held, the knob is the preset, the channel, the pattern or the volume; with ✕, pressed and turned, the tempo.
// What each key does, but for 1-9, is set in Setup, Buttons (mkeys.h); what is said here is how it comes. M1-M4 are F13-F16. In Mix, Song, notes and slices, Num / * - do what
// the four boxes on the screen say; they are the "rows" below. The knob scrolls or turns a value, its press picks, held
// down it goes back; at home it is the mod wheel, its press puts it to 0. M5 is the numpad's own Fn: what it sends
// (F17 tapped, F18 held) does nothing. Found by name, or by its address once paired (NVS).
#include <Arduino.h>
#include "audio.h"
#include "blepad.h"
#include "fxpad.h"
#include "k0.h"
#include "mkeys.h"
#include "playlists.h"
#include "padplay.h"
#include "terminal.h"
#include <NimBLEDevice.h>

String terminalText(int param, int strip = 0);      // a parameter's value, as text
int terminalStrip();                                // the channel, or the strip picked in Mix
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
bool terminalWork();                                // a screen with four boxes that Num / * - press
bool terminalSongKeys();                            // one of the Song tab's screens is open (songs.inc)
void terminalSongRow(int row, int by);              // a row key held, the knob turned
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
static volatile uint32_t reports, drops, reportAt;
static uint8_t held[6], wheel;
static volatile uint8_t channel;              // the panel's channel
static volatile uint32_t pressed;             // what was pressed, a bit each, until loop() has done it: the row keys, and
static volatile bool atHome = true;            // the home screen is open: the knob is the mod wheel
static volatile int clicks;                    // knob clicks for the menus, clockwise +, until loop() has done them
static volatile int tabClicks[5];              // preset, channel, pattern, volume, tempo: what the knob turns with a key held
// A tab's key tapped twice: a number is typed (entry.inc). Then the keys go to loop() in their order
// and play nothing, until loop() is done with it and they have all been let go.
static volatile bool typing, letGo = true;
static uint8_t typed[16];                      // key codes; a tab's number + 1 opens the entry
static volatile uint8_t typedIn, typedOut;
static void type(uint8_t k) { if ((uint8_t)(typedIn - typedOut) < sizeof typed) { typed[typedIn % sizeof typed] = k; typedIn = typedIn + 1; } }
// The knob held down, 0x6E (F19): for HOLD_BACK without being turned it goes back a level in a tab. The mute that the
// numpad sends as it is let go is then not a press.
static const uint32_t HOLD_BACK = 400;
static volatile uint32_t knobAt, knobUpAt;
static volatile bool knobHeld, knobUsed;       // used: turned, or it has gone back
enum : uint32_t { DO_OK = 0x100, DO_HELP = 0x800, DO_OPEN = 0x1000 /* and the next three */,
                  DO_UNDO = 0x10000, DO_KEEP = 0x20000, DO_SAVED = 0x40000 /* and the next two */ };
// On the Song tab's screens the row keys act as they are let go, as held they are for the knob: turned rowClicks, pressed DO_OPEN.
// The knob alone, pressed and turned: deepClicks.
static volatile bool songKeys, workKeys;        // workKeys: Num / * - are the row keys
static volatile int rowClicks[4], deepClicks;
static volatile int undoClicks;                 // the knob with □ and ✕ held: further back, or forward
static uint8_t rowUsed;                         // a bit for each row key: nothing more as it is let go
static void want(uint32_t what) { __atomic_fetch_or(&pressed, what, __ATOMIC_RELAXED); }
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
static volatile bool drumKit;
void blepadSlices(int first, int count, bool drums) {
  static int wasFirst, wasCount;
  if (first == wasFirst && count == wasCount && drums == drumKit) return;
  xSemaphoreTake(lock, portMAX_DELAY); padSlices(wasFirst = first, wasCount = count, drumKit = drums); xSemaphoreGive(lock);
  sliced = count > 0;
}
int blepadSlicePage() { return padSlicePage(); }
int blepadSliceLast() { return padSliceLast(); }
int blepadHelp() {
  if (!linked) return HELP_NO_NUMPAD;
  if (!heard) return HELP_SILENT;
  xSemaphoreTake(lock, portMAX_DELAY); const bool chords = padGet(PAD_CHORDS); xSemaphoreGive(lock);
  if (sliced) return drumKit ? HELP_DRUMS : HELP_SLICES;
  return chords ? HELP_CHORDS : HELP_NOTES;
}

static const uint8_t TABS[] = {0x29, 0x4C, 0x2B, 0x2A};   // ○ △ □ ✕: Esc, Del, Tab, Backspace
static const uint8_t KEY_ROW = 0x68, KEY_COMBO = 0x70;   // codes of our own: the row keys (Num / * -), and an M key that is a saved combo

// What is set for each key (mkeys.h). Its gestures are told apart in the Bluetooth task and, by the clock, in loop().
static MKeys mkeys;
static SemaphoreHandle_t mLock;
static volatile uint8_t toDo[16], toDoIn, toDoOut;   // for loop(): MK_..., and HELD, ENDS
enum : uint8_t { HELD = 0x40, ENDS = 0x80 };
static bool types(uint8_t what) { return what >= MK_NUMBER && what < MK_NUMBER + 4; }   // a number is typed: not for loop()
static volatile int turned[MT_TURNS];
int mKeyGet(int i) { return mkeys.set[i / M_GESTURES][i % M_GESTURES]; }
void mKeySet(int i, int v) {
  if (v < 0 || v > mMost(i / M_GESTURES, i % M_GESTURES) || v == mKeyGet(i)) return;
  xSemaphoreTake(mLock, portMAX_DELAY); mkeys.set[i / M_GESTURES][i % M_GESTURES] = v; xSemaphoreGive(mLock);
}
int mKeyMost(int i) { return mMost(i / M_GESTURES, i % M_GESTURES); }
const char *mKeyText(int i, int v) { return mText(i / M_GESTURES, i % M_GESTURES, v); }
String mKeyName(int k) { return mName(k); }
int mKeyFor(int what) { for (int k = 0; k < M_KEYS; k++) if (mkeys.does(k, what)) return k; return -1; }

// Live FX (fxpad.h): the M key that is set for it opens it, tapped to stay or held for as long as it is. Then the keys are effects, until
// that key again, which ends them all, or a tab's key: what is kept on (Enter) and the DJ filter then stay. Meanwhile a
// key set for Play or Record is still that, the others of M1-M3 are the saved combos.
// What a key is set to do, for the hints, the help and the menu: "[M1] undo, hold: keep notes, [Knob] scale".
// most: what would make it longer than that is left out. caps: the key in front, and the knob as a cap.
String mKeyLine(int k, int most, bool caps) {
  static const char *const HOW[] = {"", "twice: ", "hold: ", "[Knob] ", "pressed: ", "click: ", "2 clicks: "};
  String line;
  for (int at = 0; at <= M_GESTURES; at++) {   // hold: assign knob comes last, if there is room
    const int g = at < M_GESTURES ? at : M_HOLD, v = caps && g == M_TAP ? mkeys.tap(k) : mkeys.set[k][g];   // caps: as it is now, in a playlist too
    if ((at == M_GESTURES) != (g == M_HOLD && !mRole(k, g) && v == MK_ASSIGN)) continue;
    if ((!v && !mRole(k, g)) || (g == M_PRESS_TURN && v == mkeys.set[k][M_TURN]) || (g == M_HOLD && !mRole(k, g) && v == mkeys.set[k][M_TAP])) continue;
    if (mRole(k, g) && caps) continue;
    String is = mText(k, g, v);
    if (is != "Live FX") is.setCharAt(0, tolower(is[0]));
    const String more = (line.length() ? ", " : "") + String(g == M_TURN && !caps ? "knob: " : HOW[g]) + is;
    if ((int)(line.length() + more.length()) <= most) line += more;
  }
  return line.length() && caps ? "[" + mKeyName(k) + "] " + line : line;
}
bool mKeyCombo(int k) { return k < 3 && !mkeys.does(k, MK_FX) && !mkeys.does(k, MK_PLAY) && !mkeys.does(k, MK_RECORD); }
static volatile bool fxOn;
bool fxLeft() { const FxState s = fxState(); return s.mode && !fxOn && (s.active || s.dj); }
static int fxOf(uint8_t key) {
  static const uint8_t OF[] = {LiveFx::PHASER, LiveFx::FLANGER, LiveFx::UP, LiveFx::DOWN, LiveFx::BUILD, 255, LiveFx::CHOP, LiveFx::REPEAT, LiveFx::REVERSE, LiveFx::FILTER,
                               LiveFx::TREMOLO, LiveFx::CRUSH, LiveFx::REVERB, LiveFx::ECHO, LiveFx::TAPE, LiveFx::DROP, LiveFx::HALF};   // from Num, 0x53, to ., 0x63
  return key >= 0x53 && key <= 0x63 && OF[key - 0x53] != 255 ? OF[key - 0x53] : -1;
}
static bool anyHeld() { for (uint8_t k : held) if (k) return true; return false; }
static void fxEnd() { if (!fxOn) return; fxOn = false; letGo = false; fxMode(false); }   // letGo: a key still down plays no note
static void fxBegin() { if (typing || fxOn) return; fxMode(true); fxOn = true; }
static void fxKeys(const uint8_t *now) {
  if (!fxOn) return;
  for (int i = 0; i < 6; i++) if (const uint8_t k = now[i]; k && !in(held, k)) {
    const int fx = fxOf(k);
    if (fx >= 0) fxKey(FX_PAD, fx, true);
    else if (k == 0x58) fxKeep();
    else if (k >= KEY_COMBO && k < KEY_COMBO + 3 && fxCombo(FX_PAD, k - KEY_COMBO, true)) want(DO_SAVED << (k - KEY_COMBO));
  }
  for (int i = 0; i < 6; i++) if (const uint8_t k = held[i]; k && !in(now, k)) {
    if (fxOf(k) >= 0) fxKey(FX_PAD, fxOf(k), false);
    else if (k >= KEY_COMBO && k < KEY_COMBO + 3) fxCombo(FX_PAD, k - KEY_COMBO, false);
  }
}
// What the gestures have come to: Live FX and a number to type at once, as the next key is for them; the rest in loop().
static void mDo() {
  xSemaphoreTake(mLock, portMAX_DELAY);
  MKeys::Do now[16];
  const int n = mkeys.count;
  memcpy(now, mkeys.out, sizeof now);
  mkeys.count = 0;
  for (int i = 0; i < n; i++) if (now[i].what != MK_FX && !types(now[i].what) && (uint8_t)(toDoIn - toDoOut) < sizeof toDo) {
    toDo[toDoIn % sizeof toDo] = now[i].what | (now[i].held ? HELD : 0) | (now[i].down ? 0 : ENDS);
    toDoIn = toDoIn + 1;
  }
  xSemaphoreGive(mLock);
  for (int i = 0; i < n; i++) {
    if (now[i].what == MK_FX) { if (now[i].down) fxBegin(); else fxEnd(); }
    if (types(now[i].what) && now[i].down && !typing) { letGo = false; type(now[i].what - MK_NUMBER + 1); typing = true; }   // in this order: loop() ends typing when nothing waits
  }
}
// The numpad's report as the rest here takes it: without M1-M4, with Num / * - as the row keys on the screens that have
// them, and else each key round the numbers as the one whose role it has been given. The gestures are followed here.
// What a key is counts from when it goes down.
static void meant(const uint8_t *raw, uint8_t *now) {
  static uint8_t was[6], as[M_KEYS];
  const uint32_t ms = millis();
  bool leave = false, notes = false;
  xSemaphoreTake(lock, portMAX_DELAY); const bool morph = padGet(PAD_MORPH); xSemaphoreGive(lock);
  xSemaphoreTake(mLock, portMAX_DELAY);
  for (int i = 0; i < 6; i++) {
    if (const int m = mIndex(was[i]); m >= 0 && !in(raw, was[i])) mkeys.release(m, ms);
    notes |= (raw[i] >= 0x59 && raw[i] <= 0x62) || (morph && raw[i] >= 0x53 && raw[i] <= 0x55 && !workKeys);
  }
  for (int i = 0; i < 6; i++) {
    const uint8_t k = raw[i];
    const bool fresh = k && !in(was, k);
    const int m = mIndex(k);
    uint8_t is = k == 0x6C || k == 0x6D ? 0 : k;
    if (m < 0) { if (fresh && k >= 0x59 && k <= 0x62) mkeys.other(); }
    else if (fresh) {
      bool mine = !typing;
      if (m < K_ROLES) {
        const bool ends = fxOn && mkeys.does(m, MK_FX), combo = fxOn && mKeyCombo(m), keep = m <= K_M4 && mkeys.does(m, MK_PLAY) && in(raw, TABS[2]);
        leave |= ends;
        if (keep && !typing) want(DO_KEEP);
        mine &= !combo && !ends && !keep;
        if (keep) mkeys.knob();   // □: no tab
        if (m <= K_M4) is = combo ? KEY_COMBO + m : 0;
      } else if (m >= K_ROLES) {
        const bool row = workKeys && !fxOn && !typing && k < 0x57;
        const bool chord = morph && k <= 0x55 && !row && !typing && !fxOn && !sliced;   // Num / * play
        mine &= !notes && !row && !fxOn && !sliced && !chord;
        if (fxOn || chord) mkeys.other();
        if (row) is = KEY_ROW + k - 0x53;
        else if (chord) is = PAD_ABOVE + k - 0x53;
        else if (!typing && !fxOn && !sliced) is = mRoleKey(mkeys.set[m][M_HOLD]);
      }
      mkeys.press(m, ms, mine);
      as[m] = is;
    } else is = as[m];
    now[i] = 0;
    now[i] = is && !in(now, is) ? is : 0;
  }
  memcpy(was, raw, 6);
  xSemaphoreGive(mLock);
  if (leave) fxEnd();
  mDo();
}
static void mKnob() { xSemaphoreTake(mLock, portMAX_DELAY); mkeys.knob(); xSemaphoreGive(mLock); }
static int mTurn() { xSemaphoreTake(mLock, portMAX_DELAY); const int what = mkeys.turn(knobHeld); xSemaphoreGive(mLock); return what; }
static bool knobTurned;                         // since it was pressed: letting it go is no click
static bool mClick() {
  if (knobTurned) return mkeys.down() >= 0;
  xSemaphoreTake(mLock, portMAX_DELAY); const bool was = mkeys.click(millis()); xSemaphoreGive(mLock);
  mDo();
  return was;
}
static void onReport(NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) {
  reports = reports + 1; reportAt = millis();
  heard = true;
  if (n == 8) {
    uint8_t now[6] = {};
    const bool typed = typing;
    meant(d + 2, now);
    static const uint8_t none[6] = {};
    if (!memcmp(now, none, 6)) letGo = true;
    if (!typing) fxKeys(now);
    const bool plays = !typing && letGo && !fxOn;
    xSemaphoreTake(lock, portMAX_DELAY); padKeys(plays ? now : none, channel, millis()); xSemaphoreGive(lock);
    panelTouched();
    if (plays) for (int i = 0; i < 6; i++) if (now[i] >= 0x59 && now[i] <= 0x61 && !in(held, now[i])) chordKey = now[i] - 0x59; else if (now[i] >= PAD_ABOVE && now[i] < PAD_ABOVE + 3 && !in(held, now[i])) chordKey = 9 + now[i] - PAD_ABOVE;
    if (typing) {
      letGo = !memcmp(now, none, 6);
      for (int i = 0; i < 6; i++) if (typed && now[i] && !in(held, now[i])) type(now[i]);   // the key that began it is not typed
      memcpy(held, now, 6);
      return;
    }
    if (!songKeys) for (int k = 0; k < 4; k++) if (in(now, KEY_ROW + k) && !in(held, KEY_ROW + k)) rowUsed |= 1 << k;   // if it opens such a screen, letting go is nothing there
    if (songKeys) for (int k = 0; k < 4; k++) {
      const uint8_t key = KEY_ROW + k;
      if (in(now, key) && !in(held, key)) rowUsed &= ~(1 << k);
      if (!in(now, key) && in(held, key) && !(rowUsed & 1 << k)) want(1 << k);
    }
    if (in(now, 0x6E) && !in(held, 0x6E)) {
      for (int k = 0; k < 4; k++) if (in(now, KEY_ROW + k)) knobUsed = true;
      knobAt = millis(); knobUsed = knobTurned = false; knobHeld = true;
      if (mkeys.down() >= 0) { knobUsed = true; mKnob(); }   // for a key that is held: neither back nor what the key does
      if (in(now, 0x57)) knobUsed = true;   // for +
    }
    if (!in(now, 0x6E) && knobHeld) { knobHeld = false; knobUpAt = millis(); }
    if (in(now, TABS[0]) && in(now, TABS[3])) {   // ○ and ✕ together
      if (!in(held, TABS[0]) || !in(held, TABS[3])) want(DO_HELP);
    } else if (in(now, TABS[2]) && in(now, TABS[3])) {   // □ and ✕ together
      if (!in(held, TABS[2]) || !in(held, TABS[3])) want(DO_UNDO);
    }
    for (int i = 0; i < 6; i++) if (now[i] && !in(held, now[i])) {
      if (!songKeys && !fxOn && now[i] >= KEY_ROW && now[i] < KEY_ROW + 4) want(1 << (now[i] - KEY_ROW));
    }
    memcpy(held, now, 6);
  } else if (n == 2) {
    const uint16_t use = d[0] | d[1] << 8;
    const int by = use == 0xE9 ? 1 : use == 0xEA ? -1 : 0;   // the knob: volume up and down
    if (knobHeld && use) knobUsed = true;
    if (by && knobHeld) knobTurned = true;
    if (typing) return;
    if (in(held, TABS[2]) && in(held, TABS[3])) {
      if (by) __atomic_fetch_add(&undoClicks, by, __ATOMIC_RELAXED);
      return;
    }
    if (fxOn) {
      if (in(held, TABS[1])) { if (use) mKnob(); if (by) fxTarget(by); return; }
      if (!in(held, TABS[0]) && !in(held, TABS[2]) && !in(held, TABS[3])) {
        if (by) fxTurn(by, knobHeld);
        else if (use == 0xE2 && !(knobUsed && millis() - knobUpAt < 200)) fxKnobPress();
        return;
      }
    }
    if (by && atHome && !fxOn) {   // 0 or - held: the bass or the lead moves, whatever else is held
      xSemaphoreTake(lock, portMAX_DELAY); const bool walked = padWalk(by, knobHeld, millis()); xSemaphoreGive(lock);
      if (walked) {
        mKnob();
        return;
      }
    }
    if (songKeys) for (int k = 0; k < 4; k++) if (in(held, KEY_ROW + k)) {
      if (use) rowUsed |= 1 << k;
      if (by && !knobHeld) __atomic_fetch_add(&rowClicks[k], by, __ATOMIC_RELAXED);
      else if (use == 0xE2) want(DO_OPEN << k);
      return;
    }
    // A key held, on any screen: what is set for it.
    if (by) { if (const int what = mTurn()) { __atomic_fetch_add(&turned[what], by, __ATOMIC_RELAXED); return; } }
    else if (use == 0xE2 && mClick()) return;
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
    xSemaphoreTake(mLock, portMAX_DELAY); mkeys.clear(); xSemaphoreGive(mLock);
    mDo();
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
enum { LIGHT_CHORDS = 16, LIGHT_TONE, LIGHT_ALL = 53, SAID = LIGHT_ROWS + 1 + 9 + LiveFx::COUNT + 11 };
static uint8_t lights[LIGHT_ROWS] = {2, 9, 4, 5, 6, 7, 15, 9, 10, 14};   // by the numpad's order: notes, chords, M1, Num, / * - +, Enter, 0
static const uint8_t LIGHT_OF[LIGHT_ROWS] = {0, 1, 9, 8, 7, 3, 4, 5, 6, 2};   // by the menu's: what is used most first
static bool lightsOn = true;
bool lightsOnGet() { return lightsOn; }
void lightsOnSet(bool on) { lightsOn = on; }
int lightGet(int row) { return lights[LIGHT_OF[row]]; }
void lightSet(int row, int effect) { lights[LIGHT_OF[row]] = constrain(effect, 0, LIGHT_EFFECTS - 1); }
const char *lightName(int row) {
  static const char *const names[LIGHT_ROWS] = {"Notes", "Chords", "0: bass", "Enter: flip", "+: partner", "Num: dominant", "/: sus", "*: 7th", "-: lead", "M1 held"};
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
  if (!i--) return lightsOn;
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
  if (!i--) return LIGHT_ALL;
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
static const uint32_t LIGHTS_REST = 120000;   // its lights go off this long after the last key (its config.h), and it sleeps: each message would wake it
// In FX mode, every 4 s and when it has jumped: which 1/16 of four bars it is, sent so that it ends on that 1/16.
static bool lightBeat() {
  static uint32_t toldAt, toldBeat;
  static bool told;
  if (!fxOn || !lightsOn || sayLeft[SAID - 1] || millis() - reportAt > LIGHTS_REST) { told = false; return false; }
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
    terminalSetChannel(constrain(terminalChannel() + by, 0, Engine::NUM_CHANNELS - 1));
    terminalNote(channelName(terminalChannel()));
  }
  if (const int by = taken(2)) terminalSetPattern(terminalPattern() + by);
  if (const int by = taken(4)) { terminalNudge(P_tempo, by); terminalNote("Tempo " + terminalText(P_tempo)); }
  if (const int by = taken(3)) { terminalNudge(P_volume, 4 * by); terminalNote("Volume " + terminalText(P_volume)); }
}

static int around(int v, int by, int n) { return ((v + by) % n + n) % n; }
static void nextType(int by) {   // only the types that follow the scale: the fixed ones (CH_MAJOR on, in the menu) play one shape on every key
  if (blepadHelp() != HELP_CHORDS) { terminalNote("Chords are off"); return; }
  const int n = 7, was = k0State().v[K0_CHORD], type = was >= n ? (by > 0 ? 0 : n - 1) : around(was, by, n);
  k0Set(K0_CHORD, type);
  terminalNote("Chord type: " + k0Text(K0_CHORD, type));
}
static void octave(int by) {
  k0Set(K0_OCTAVE, constrain(k0State().v[K0_OCTAVE] + by, k0Min(K0_OCTAVE), k0Max(K0_OCTAVE)));
  terminalNote("Octave " + k0Text(K0_OCTAVE, k0State().v[K0_OCTAVE]));
}
static void tapTempo() {   // the mean of the last taps
  static uint32_t taps[5];
  static int n;
  const uint32_t now = millis();
  if (n && now - taps[n - 1] > 2000) n = 0;
  if (n == 5) { memmove(taps, taps + 1, sizeof taps - sizeof *taps); n--; }
  taps[n++] = now;
  if (n < 3) { terminalNote("Tap the tempo"); return; }
  terminalNudge(P_tempo, lroundf(60000.0f * (n - 1) / (now - taps[0]) - engine.getParam(0, P_tempo)));
  terminalNote("Tempo " + terminalText(P_tempo));
}
// What an M key is set to do. HELD: for as long as the key is down, until it comes again with ENDS.
static int before;                              // what was open before a tab was: a number typed goes back there
static void mAct(uint8_t what) {
  const bool holds = what & HELD, ends = what & ENDS;
  what &= 0x3F;
  if (what == MK_RECORD) { if (holds) terminalRecordHeld(!ends); else terminalRecord(); return; }
  if (what == MK_CHORDS) { const bool on = blepadHelp() == HELP_CHORDS; k0Set(K0_LAYOUT, on ? 0 : 3); return; }   // LAYOUT_NOTES, LAYOUT_CHORDS
  if (what == MK_ASSIGN) { terminalAssign(!ends, holds); return; }
  if (ends) return;
  if (what >= MK_TAB && what < MK_TAB + 4) { before = terminalOpen(); terminalTab(what - MK_TAB); return; }
  switch (what) {
    case MK_PLAY: terminalPlayStop(); break;
    case MK_TYPE: nextType(1); break;
    case MK_UNDO: terminalHistory(0); break;
    case MK_KEEP: terminalHistory(3); break;
    case MK_OCTAVE_DOWN: octave(-1); break;
    case MK_OCTAVE_UP: octave(1); break;
    case MK_CHANNEL: terminalSetChannel((terminalChannel() + 1) % Engine::NUM_CHANNELS); terminalNote(channelName(terminalChannel())); break;
    case MK_PRESET: terminalPreset(1); break;
    case MK_PATTERN: terminalSetPattern(terminalPattern() + 1); break;
    case MK_MUTE: {
      const int strip = terminalStrip();
      const bool on = engine.getParam(strip, P_mute) < 0.5f;
      terminalNudge(P_mute, on ? 1 : -1);
      terminalNote((strip < Engine::NUM_CHANNELS ? channelName(strip) : String("Bus")) + (on ? " muted" : " on"));
      break;
    }
    case MK_TEMPO: tapTempo(); break;
    case MK_SILENCE: k0Panic(); terminalNote("All notes off"); break;
    case MK_HELP: terminalHelp(); break;
    case MK_VOTE_UP: terminalVote(1); break;
    case MK_VOTE_DOWN: terminalVote(-1); break;
    case MK_SONG_NEXT: terminalSkip(1); break;
    case MK_SONG_BACK: terminalSkip(-1); break;
    case MK_MODE:
      if (morphGet()) k0Set(K0_LAYOUT, 0); else if (blepadHelp() == HELP_CHORDS) morphSet(1); else k0Set(K0_LAYOUT, 3);
      terminalNote(morphGet() ? "Morph" : blepadHelp() == HELP_CHORDS ? "Chords" : "Notes");
      break;
  }
}
static void mTurned(int what, int by) {
  static const uint8_t TAB_OF[MT_TURNS] = {0, 0, 0, 0, 0, 1, 0, 2, 3, 4};   // the same as with a tab's key held
  switch (what) {
    case MT_TYPE: nextType(by); break;
    case MT_SCALE: { const int scale = around(k0State().v[K0_SCALE], by, k0Max(K0_SCALE) + 1); k0Set(K0_SCALE, scale); terminalNote("Scale: " + k0Text(K0_SCALE, scale)); break; }
    case MT_KEY: {   // by what Scale > Key change by says
      static const uint8_t STEP[] = {7, 1, 4, 1};
      const int root = around(k0State().v[K0_ROOT], by * STEP[constrain(keyChangeGet(), 0, 3)], 12);
      k0Set(K0_ROOT, root); terminalNote("Key: " + k0Text(K0_ROOT, root)); break;
    }
    case MT_OCTAVE: octave(by); break;
    case MT_CHANNEL: case MT_PRESET: case MT_PATTERN: case MT_VOLUME: case MT_TEMPO: __atomic_fetch_add(&tabClicks[TAB_OF[what]], by, __ATOMIC_RELAXED); break;
    case MT_LEVEL: terminalNudge(P_level, 4 * by); terminalNote("Level " + terminalText(P_level, terminalStrip())); break;
    case MT_CUTOFF: terminalNudge(P_cutoff, 2 * by); terminalNote("Cutoff " + terminalText(P_cutoff, terminalStrip())); break;
    case MT_HISTORY: __atomic_fetch_add(&undoClicks, by, __ATOMIC_RELAXED); break;
  }
}

void blepadLoop() {
  mkeys.player = playlistsRunning();
  atHome = terminalHome();
  if (atHome) clicks = 0;
  menuKnob();
  if (knobHeld && !knobUsed && !atHome && !fxOn && millis() - knobAt >= HOLD_BACK) { knobUsed = true; if (!terminalHelpOver()) terminalKey("back"); }
  tabKnob();
  songKeys = terminalSongKeys();
  workKeys = terminalWork();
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
  if (fxOn && fxSeen && !terminalFxOpen()) { fxOn = fxWas = false; letGo = !anyHeld(); fxLeftAt = millis(); fxRelease(FX_PAD); }
  if (!fxOn && terminalFxOpen() && millis() - fxLeftAt > 600) { fxMode(true); fxOn = fxWas = fxSeen = true; }   // and back from there
  xSemaphoreTake(mLock, portMAX_DELAY); mkeys.tick(millis()); xSemaphoreGive(mLock);
  mDo();
  for (; toDoOut != toDoIn; toDoOut = toDoOut + 1) mAct(toDo[toDoOut % sizeof toDo]);
  for (int what = 1; what < MT_TURNS; what++) if (const int by = __atomic_exchange_n(&turned[what], 0, __ATOMIC_RELAXED)) mTurned(what, by);
  xSemaphoreTake(lock, portMAX_DELAY); padTick(millis()); xSemaphoreGive(lock);
  const uint32_t todo = __atomic_exchange_n(&pressed, 0, __ATOMIC_RELAXED);
  for (int k = 0; k < 3; k++) if (todo & DO_SAVED << k) terminalNote("Saved on M" + String(k + 1));
  if (todo & DO_HELP) terminalHelp();
  if (todo & DO_KEEP) terminalHistory(3);
  if (todo & DO_UNDO) terminalHistory(0);
  for (int by = __atomic_exchange_n(&undoClicks, 0, __ATOMIC_RELAXED); by; by += by > 0 ? -1 : 1) terminalHistory(by > 0 ? 2 : 1);
  for (int k = 0; k < 4; k++) if (todo & DO_OPEN << k) terminalSongOpen(k);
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
  if (!atHome) {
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
void blepadStart() { lock = xSemaphoreCreateMutex(); mLock = xSemaphoreCreateMutex(); padBegin(); k0Restore(); xTaskCreatePinnedToCore(blepadTask, "blepad", 5120, nullptr, 1, nullptr, 0); }
