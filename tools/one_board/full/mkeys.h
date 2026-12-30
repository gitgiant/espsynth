// The numpad's keys, all but 0-9 (they play) and M5 (its own Fn), each with a thing for every gesture that its
// owner picks (Setup, Buttons): tapped, tapped twice, held, and held while the knob is turned, pressed and turned,
// clicked or clicked twice. This tells the gestures apart and keeps what was picked; blepad.cpp does it. No Arduino and no clock of its own.
// A tap acts as the key goes down if nothing else is set that it could become; it waits for the key to come up if
// there is, and for a second tap only if a double tap is set and the tap does not just open a tab. Live FX, Record and
// Notes / chords held last as long as the key is down; the others are done once. The keys round the numbers shape what
// is played for as long as they are held (roles): their taps count only if nothing is played meanwhile.
// To add an action: its number at the end of MK_ or MT_, its name in mText, what it does in blepad.cpp (mAct, mTurned).
// To add a gesture: at the end of M_, its name in mHow, and where it is told apart below. The menu, the page, the help and
// what is kept follow by themselves.
#pragma once
#include <stdint.h>

enum : uint8_t { K_M1, K_M4 = 3, K_CIRCLE, K_TRIANGLE, K_SQUARE, K_CROSS, K_ROLES, M_KEYS = K_ROLES + 7 };
inline int mIndex(uint8_t usage) {   // of a key code, or -1
  static const uint8_t CODES[M_KEYS] = {0x68, 0x69, 0x6A, 0x6B, 0x29, 0x4C, 0x2B, 0x2A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x63};
  for (int k = 0; k < M_KEYS; k++) if (CODES[k] == usage) return k;
  return -1;
}
inline const char *mName(int k) {
  static const char *const NAMES[M_KEYS] = {"M1", "M2", "M3", "M4", "○", "△", "□", "✕", "Num", "/", "*", "-", "+", "Enter", "."};
  return NAMES[k];
}
enum : uint8_t { M_TAP, M_DOUBLE, M_HOLD, M_TURN, M_PRESS_TURN, M_CLICK, M_DOUBLE_CLICK, M_GESTURES };
inline const char *mHow(int gesture) { static const char *const HOW[M_GESTURES] = {"Tap", "Double tap", "Hold", "Turn knob", "Press + turn", "Click knob", "Double click"}; return HOW[gesture]; }
const int M_SETTINGS = M_KEYS * M_GESTURES;
// What a key does (tap, double tap, hold), what the knob turns, and the roles. Kept as numbers: new ones go last.
enum : uint8_t { MK_NOTHING, MK_PLAY, MK_RECORD, MK_FX, MK_CHORDS, MK_TYPE, MK_UNDO, MK_KEEP, MK_OCTAVE_DOWN, MK_OCTAVE_UP, MK_CHANNEL, MK_PRESET, MK_PATTERN, MK_MUTE, MK_TEMPO, MK_SILENCE, MK_HELP,
                 MK_TAB /* and the next three: Sound, Mix, Song, Setup */, MK_NUMBER = MK_TAB + 4 /* and the next three: preset, channel, pattern, tempo */, MK_MODE = MK_NUMBER + 4 /* notes, chords, Morph, round */, MK_ASSIGN /* a wired knob to the setting on the screen */, MK_VOTE_UP, MK_VOTE_DOWN, MK_SONG_NEXT, MK_SONG_BACK, MK_ACTIONS };
enum : uint8_t { MT_NOTHING, MT_TYPE, MT_SCALE, MT_KEY, MT_OCTAVE, MT_CHANNEL, MT_PRESET, MT_PATTERN, MT_VOLUME, MT_TEMPO, MT_LEVEL, MT_CUTOFF, MT_HISTORY, MT_TURNS };
const int M_ROLE_COUNT = 9;
inline uint8_t mRoleKey(int role) { static const uint8_t KEY[M_ROLE_COUNT] = {0, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x62, 0x63}; return KEY[role]; }   // the key that padplay.cpp has it on
inline bool mRole(int k, int gesture) { return k >= K_ROLES && gesture == M_HOLD; }
inline bool mTurns(int gesture) { return gesture == M_TURN || gesture == M_PRESS_TURN; }
inline int mList(int k, int gesture) { return mRole(k, gesture) ? 1 : !mTurns(gesture) ? 0 : k < K_ROLES ? 2 : 3; }   // the same number: the same choices
inline int mMost(int k, int gesture) { return (mRole(k, gesture) ? M_ROLE_COUNT : mTurns(gesture) ? (int)MT_TURNS : (int)MK_ACTIONS) - 1; }
inline const char *mText(int k, int gesture, int v) {
  static const char *const DOES[MK_ACTIONS] = {"Nothing", "Play / stop", "Record", "Live FX", "Notes / chords", "Next chord type", "Undo", "Keep notes", "Octave down", "Octave up",
                                               "Next channel", "Next preset", "Next pattern", "Mute channel", "Tap tempo", "All notes off", "Help",
                                               "Sound", "Mix", "Song", "Setup", "Type preset", "Type channel", "Type pattern", "Type tempo", "Notes, chords, Morph", "Assign knob", "Vote song up", "Vote song down", "Next song", "Previous song"};
  static const char *const TURNS[MT_TURNS] = {"Nothing", "Chord type", "Scale", "Key", "Octave", "Channel", "Preset", "Pattern", "Volume", "Tempo", "Channel level", "Cutoff", "Undo, redo"};
  static const char *const ROLES[M_ROLE_COUNT] = {"Nothing", "Dominant 7th", "Sus", "7th", "Lead", "Partner scale", "Major / minor", "Bass", "Notes / chords"};
  if (v < 0 || v > mMost(k, gesture)) return "?";
  if (k >= K_ROLES && mTurns(gesture) && !v) return "As held";   // the bass walks, the 7th becomes a 9th...
  return mRole(k, gesture) ? ROLES[v] : mTurns(gesture) ? TURNS[v] : DOES[v];
}

struct MKeys {
  static const uint32_t HOLD_MS = 350, DOUBLE_MS = 350, LONG_MS = 1000;
  uint8_t set[M_KEYS][M_GESTURES] = {   // no double taps on M1-M4, so that no tap waits for one
    {MK_UNDO, MK_NOTHING, MK_KEEP, MT_SCALE, MT_KEY},
    {MK_MODE, MK_NOTHING, MK_ASSIGN, MT_TYPE, MT_OCTAVE},
    {MK_FX, MK_NOTHING, MK_FX, MT_NOTHING, MT_NOTHING},
    {MK_PLAY, MK_NOTHING, MK_RECORD, MT_NOTHING, MT_NOTHING},
    {MK_TAB, MK_NUMBER, MK_NOTHING, MT_PRESET, MT_PRESET},
    {MK_TAB + 1, MK_NUMBER + 1, MK_NOTHING, MT_CHANNEL, MT_CHANNEL},
    {MK_TAB + 2, MK_NUMBER + 2, MK_NOTHING, MT_PATTERN, MT_PATTERN, MK_VOTE_UP, MK_VOTE_DOWN},
    {MK_TAB + 3, MK_NUMBER + 3, MK_NOTHING, MT_VOLUME, MT_TEMPO},
    {0, 0, 1, 0, 0}, {0, 0, 2, 0, 0}, {0, 0, 3, 0, 0}, {0, 0, 4, 0, 0}, {0, 0, 5, 0, 0}, {0, 0, 6, 0, 0}, {0, 0, 8, 0, 0},
  };
  struct Do { uint8_t what; bool held, down; };   // of a hold: held, and down false as it ends
  Do out[16];
  int count = 0;                            // to be done by whoever called; then set to 0

  bool player = false;                      // a playlist runs: M1 and M2 tapped are the song before and the next, unless the user has set them to something else

  uint8_t hold(int k) const { return k < K_ROLES ? set[k][M_HOLD] : 0; }
  bool does(int k, uint8_t what) const { return set[k][M_TAP] == what || set[k][M_DOUBLE] == what || hold(k) == what; }
  uint8_t tap(int k) const {   // the way into the menus cannot be lost: ✕, if no key has it
    if (k == K_CROSS) { bool any = false; for (int i = 0; i < M_KEYS; i++) any |= does(i, MK_TAB + 3); if (!any) return MK_TAB + 3; }
    if (player && k == K_M1 && set[k][M_TAP] == MK_UNDO) return MK_SONG_BACK;
    if (player && k == K_M1 + 1 && set[k][M_TAP] == MK_MODE) return MK_SONG_NEXT;
    return set[k][M_TAP];
  }
  int down() const {   // the key that the knob is for
    for (int k = 0; k < M_KEYS; k++) if (key[k].down && (k < K_ROLES || knobs(k))) return k;
    return -1;
  }
  bool knobs(int k) const { return k >= 0 && (set[k][M_TURN] || set[k][M_PRESS_TURN] || set[k][M_CLICK] || set[k][M_DOUBLE_CLICK]); }
  // The key goes down. `mine`: false if it does something else here, and nothing of this until it is let go.
  void press(int k, uint32_t now, bool mine = true) {
    const bool second = waits == k && now - waitsFrom < DOUBLE_MS;
    others(second ? k : -1);
    waits = -1;
    Key &a = key[k];
    bool alone = true;
    for (int i = 0; i < M_KEYS; i++) if (Key &b = key[i]; b.down && i != k) {   // two together are something else
      alone = false;
      if (k < K_ROLES && i < K_ROLES) end(b);
      b.used = true;
    }
    a = {true, !mine || !alone, 0, now, false};
    if (a.used) return;
    if (second) { emit(set[k][M_DOUBLE]); a.used = true; return; }
    const uint8_t first = tap(k), held = hold(k);
    const bool twice = set[k][M_DOUBLE], free = !twice && !knobs(k) && k < K_ROLES;
    if (free && first == MK_FX && held == MK_FX) start(a, MK_FX);   // at once: whether it stays shows later
    else if (free && first && !held) { emit(first); a.used = true; }
    else if (free && !first && held) start(a, held);
  }
  void release(int k, uint32_t now) {
    Key &a = key[k];
    if (!a.down) return;
    a.down = false;
    clicked();
    if (a.holds) {   // Live FX by a tap: it stays
      if (a.holds == MK_FX && set[k][M_TAP] == MK_FX && !a.played && now - a.at < HOLD_MS) a.holds = 0;
      end(a);
      return;
    }
    if (a.used || (knobs(k) && now - a.at >= LONG_MS)) return;   // or held for the knob, which was not turned
    const uint8_t first = tap(k);
    const bool opens = first >= MK_TAB && first < MK_TAB + 4;
    if (set[k][M_DOUBLE]) { waits = k; waitsFrom = now; said = opens; }
    if (!set[k][M_DOUBLE] || opens) emit(first);
  }
  // A key that plays went down: a waiting tap is just that, and a key that is down is held.
  void other() {
    others(-1);
    for (int k = 0; k < M_KEYS; k++) if (key[k].down) {
      if (!key[k].used && !key[k].holds && whileHeld(hold(k))) start(key[k], hold(k));
      key[k].played = true;
      if (!key[k].holds) key[k].used = true;
    }
  }
  int turn(bool pressed) {   // the knob: what it turns, 0 if no key is down that has it do something
    const int k = down();
    knob();
    return k < 0 ? 0 : set[k][pressed ? M_PRESS_TURN : M_TURN];
  }
  bool click(uint32_t now) {   // the knob pressed and let go; true: that was for a key
    const int k = down();
    if (k < 0) return false;
    knob();
    const uint8_t *s = set[k];
    if (clicks == k && now - clicksFrom < DOUBLE_MS) { clicks = -1; emit(s[M_DOUBLE_CLICK]); }
    else if (s[M_DOUBLE_CLICK]) { clicked(); clicks = k; clicksFrom = now; }
    else emit(s[M_CLICK]);
    return k < K_ROLES || s[M_CLICK] || s[M_DOUBLE_CLICK];
  }
  void knob() { for (Key &a : key) if (a.down) a.used = true; }   // also pressed alone
  void tick(uint32_t now) {
    if (clicks >= 0 && (int32_t)(now - clicksFrom) >= (int32_t)DOUBLE_MS) clicked();
    if (waits >= 0 && (int32_t)(now - waitsFrom) >= (int32_t)DOUBLE_MS) others(-1);
    for (int k = 0; k < K_ROLES; k++) if (Key &a = key[k]; a.down && !a.used && !a.holds && hold(k) && (int32_t)(now - a.at) >= (int32_t)HOLD_MS) start(a, hold(k));
  }
  void clear() { for (Key &a : key) { end(a); a = {}; } waits = clicks = -1; }

 private:
  struct Key { bool down, used; uint8_t holds; uint32_t at; bool played; } key[M_KEYS] = {};
  int waits = -1;                           // this key's tap, until it is known to be only one
  bool said = false;                        // it has been done already
  uint32_t waitsFrom = 0;
  int clicks = -1;                          // the knob was clicked with this key held, until it is known to be only once
  uint32_t clicksFrom = 0;
  void clicked() { if (clicks >= 0) { emit(set[clicks][M_CLICK]); clicks = -1; } }
  static bool whileHeld(uint8_t what) { return what == MK_FX || what == MK_RECORD || what == MK_CHORDS; }
  void emit(uint8_t what, bool held = false, bool on = true) { if (what && count < 16) out[count++] = {what, held, on}; }
  void start(Key &a, uint8_t what) { emit(what, true); a.holds = what; }
  void end(Key &a) { if (a.holds) emit(a.holds, true, false); a.holds = 0; }
  void others(int but) { if (waits >= 0 && waits != but) { if (!said) emit(tap(waits)); waits = -1; } }
};
