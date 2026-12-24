#include "padplay.h"
#include <initializer_list>
#include <stdio.h>
#include <string.h>
extern "C" {
#include "engine.h"
}

static const uint8_t VELOCITY = 100;
static const uint32_t HOLD_MS = 400;
static const char *const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
enum { KEY_PLUS = 0x57, KEY_1 = 0x59, KEY_0 = 0x62, KEY_DOT = 0x63, KEY_FLIP = 0x53, KEY_SPICE = 0x60, KEY_SPREAD = 0x61, KEYS = 6 };

static uint8_t down[KEYS];
static bool chords;
static struct { uint8_t note, channel; bool on; } single[10];   // what 1-9 and 0 are playing as single notes
static uint32_t plusAt;
static bool plusDown, plusDone;
static uint32_t dotAt;
static bool dotDown, dotDone;
static uint8_t last[K0_KEY_NOTES], lastCount;                   // the notes last struck

// Going up and coming down: a second scale for a key lower than the one before it (as melodic minor is played).
static uint8_t upScale, downScale;                              // downScale: as PAD_DOWN
static int lastKey = -1;                                        // 0-8 for 1-9, -1 for 0
static bool goingDown;
static void useScale() { k0_profile()->scale = goingDown && downScale ? downScale - 1 : upScale; }
static void direction(int key) {
  if (key != lastKey) goingDown = key < lastKey;
  lastKey = key;
  useScale();
}

// What each of the engine's notes sounds as. Smooth chords (an inversion close to the chord before) and the voicing
// move it by octaves, spread doubles it an octave up. Kept until the note ends, so all of it can change under a chord.
static bool smooth;
struct Moved { int8_t base, shift; };                           // base: before the voicing
struct Voice { uint8_t channel, note; Moved by; bool sub, twice; };   // a sub bass stays where it is
static Voice voices[64];
static int voiceCount;
static struct { uint8_t note; Moved by; } plan[K0_KEY_NOTES], ended[K0_KEY_NOTES];   // the chord about to start; what this key has just ended
static uint8_t planCount, endedCount;
static uint8_t before[K0_KEY_NOTES], beforeCount;               // the last chord, without its sub bass and voicing
static bool subKey;                                             // the note about to start is a sub bass
static bool spread;
static int turn;                                                // the voicing: so many times the lowest note went to the top, or - the highest to the bottom
static const int MOST_TURN = 6;

static Voice *voiceOf(uint8_t c, uint8_t note) {
  for (int i = 0; i < voiceCount; i++) if (voices[i].channel == c && voices[i].note == note) return &voices[i];
  return nullptr;
}
static uint8_t lit[16][16];                                     // the notes that are on, a bit each: two voices can leave one note together
static void sound(uint8_t c, int note, uint8_t velocity) {
  if (note > 127) return;
  lit[c][note / 8] |= 1 << note % 8;
  padSend(0x90 | c, note, velocity);
}
static bool sounds(uint8_t c, int note) {
  for (int i = 0; i < voiceCount; i++) {
    const Voice &v = voices[i];
    if (v.channel == c && (v.note + v.by.shift == note || (v.twice && v.note + v.by.shift + 12 == note))) return true;
  }
  return false;
}
static void hush(uint8_t c, int note) {   // once nothing else sounds as it
  if (note > 127 || !(lit[c][note / 8] >> note % 8 & 1) || sounds(c, note)) return;
  lit[c][note / 8] &= ~(1 << note % 8);
  padSend(0x80 | c, note, 0);
}

static int apart(uint8_t note, const uint8_t *list, int count) {
  int best = 127;
  for (int i = 0; i < count; i++) { const int d = note > list[i] ? note - list[i] : list[i] - note; if (d < best) best = d; }
  return best;
}

// Applies the voicing to a chord: from by.base to by.shift.
static void voicing(const uint8_t *notes, Moved *const *by, int count) {
  for (int i = 0; i < count; i++) by[i]->shift = by[i]->base;
  for (int t = 0; t < (turn < 0 ? -turn : turn); t++) {
    int at = 0;
    for (int i = 1; i < count; i++) {
      const int a = notes[i] + by[i]->shift, b = notes[at] + by[at]->shift;
      if (turn > 0 ? a < b : a > b) at = i;
    }
    const int to = notes[at] + by[at]->shift + (turn > 0 ? 12 : -12);
    if (to < 0 || to > 127) return;
    by[at]->shift += turn > 0 ? 12 : -12;
  }
}

// The voicing has changed: moves what sounds, by the notes that differ.
static void revoice(uint8_t c) {
  uint8_t notes[64]; Moved was[64], *by[64]; int count = 0;
  for (int i = 0; i < voiceCount; i++) {
    Voice &v = voices[i];
    if (v.channel != c || v.sub) continue;
    notes[count] = v.note; was[count] = v.by; by[count++] = &v.by;
  }
  if (!count) return;
  voicing(notes, by, count);
  for (int i = 0; i < count; i++) {
    if (by[i]->shift == was[i].shift) continue;
    hush(c, notes[i] + was[i].shift);
    if (voiceOf(c, notes[i])->twice) hush(c, notes[i] + was[i].shift + 12);
  }
  for (int i = 0; i < count; i++) {
    if (by[i]->shift == was[i].shift) continue;
    sound(c, notes[i] + by[i]->shift, VELOCITY);
    if (voiceOf(c, notes[i])->twice) sound(c, notes[i] + by[i]->shift + 12, VELOCITY);
  }
}

static void setSpread(bool on) {
  spread = on;
  for (int i = 0; i < voiceCount; i++) {
    Voice &v = voices[i];
    if (v.sub || v.twice == on) continue;
    v.twice = on;
    if (on) sound(v.channel, v.note + v.by.shift + 12, VELOCITY);
    else hush(v.channel, v.note + v.by.shift + 12);
  }
}

// Plans the chord of a pad about to be pressed. Smooth: of its inversions that start within half an octave of the root
// in the octave set, the one whose notes move least. Without that limit a run of chords would wander off.
static void planChord(uint8_t pad) {
  uint8_t notes[K0_KEY_NOTES];
  const int count = k0_pad_notes(pad, notes), first = k0_chord_mods() >> CM_SUB & 1, size = count - first;
  planCount = 0;
  if (size < 2) return;
  for (int i = 0; i < size; i++) plan[i] = {notes[first + i], {0, 0}};
  const int home = 12 * (k0_profile()->octave + 1) + k0_profile()->root;
  int best = -1;
  for (int inversion = 0; smooth && inversion < size; inversion++) {
    int moved[K0_KEY_NOTES];
    uint8_t to[K0_KEY_NOTES];
    for (int i = 0; i < size; i++) moved[i] = notes[first + i];
    for (int t = 0; t < inversion; t++) {   // the lowest goes to the top
      int low = 0;
      for (int i = 1; i < size; i++) if (moved[i] < moved[low]) low = i;
      moved[low] += 12;
    }
    int low = moved[0];
    for (int i = 1; i < size; i++) if (moved[i] < low) low = moved[i];
    int octaves = 0;
    while (low + octaves < home - 5) octaves += 12;
    while (low + octaves >= home + 7) octaves -= 12;
    bool fits = true;
    int cost = 0;
    for (int i = 0; i < size; i++) {
      const int note = moved[i] + octaves;
      if (note < 0 || note > 127 || !apart(note, to, i)) { fits = false; break; }
      to[i] = note;
      if (beforeCount) cost += apart(note, before, beforeCount);
    }
    if (!fits) continue;
    for (int i = 0; i < beforeCount; i++) cost += apart(before[i], to, size);
    if (best >= 0 && cost >= best) continue;
    best = cost;
    for (int i = 0; i < size; i++) plan[i].by.base = to[i] - notes[first + i];
  }
  for (int i = 0; i < size; i++) before[i] = notes[first + i] + plan[i].by.base;
  beforeCount = planCount = size;
  Moved *by[K0_KEY_NOTES];
  for (int i = 0; i < size; i++) by[i] = &plan[i].by;
  voicing(notes + first, by, size);
}

// How far to move a note that starts: as planned, or with a chord key as its nearest neighbour in the chord.
static Moved moveOf(uint8_t c, uint8_t note) {
  for (int i = 0; i < planCount; i++) if (plan[i].note == note) return plan[i].by;
  Moved by = {0, 0};
  if (planCount) return by;
  int best = 128;
  auto look = [&](int n, Moved m) { const int d = n > note ? n - note : note - n; if (d < best) { best = d; by = m; } };
  for (int i = 0; i < endedCount; i++) look(ended[i].note, ended[i].by);
  for (int i = 0; i < voiceCount; i++) if (voices[i].channel == c && !voices[i].sub) look(voices[i].note, voices[i].by);
  for (int to : {note + by.shift, note + by.base}) if (to < 0 || to > 127) return {0, 0};
  return by;
}

// A key of the engine that more than one thing here can hold: a key of the numpad, the knob, spice.
static uint8_t holds[K0_KEYS];
static bool holding[K0_KEYS];    // by its own key of the numpad
static void engineKey(uint8_t slot, bool on, uint32_t ms) {
  if (on ? holds[slot]++ : !holds[slot] || --holds[slot]) return;
  endedCount = 0;
  subKey |= slot == S_P0;
  k0_key(slot, on, ms);
  subKey = false;
}

static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < KEYS; i++) if (list[i] == k) return true; return false; }

// The engine's key for a key code. The top row and M1-M4 work the screen, so what shapes chords is on the row above
// 7 8 9 and on 0, and only while it is held (padBegin). The rest (dim, 11th, 13th, bass only) is on the knob or in
// the menu. The chords are on 1 to 7, a scale's own; 8 and 9 are spice and spread.
static bool isPad(uint8_t k) { return k >= KEY_1 && k < KEY_1 + PAD_COUNT; }
static uint8_t slotOf(uint8_t k) {
  static const uint8_t pads[PAD_COUNT] = {S_P1, S_P2, S_P3, S_P4, S_P5, S_P6, S_P7};
  if (isPad(k)) return pads[k - KEY_1];
  switch (k) {
    case 0x54: return S_TAB;    // sus
    case 0x55: return S_NUM;    // 7th
    case 0x56: return S_SLASH;  // 9th
    case KEY_0: return S_P0;    // sub bass
  }
  return K0_NO_SLOT;
}

// Num flips a chord: major becomes minor, anything else major. Which one depends on the pad, so the engine's own
// major or minor key is pressed for it when a pad is.
static bool flipDown, flipBent;   // by its key, by the knob
static uint8_t flipSlot = K0_NO_SLOT, flipBase, lastPad = 0xFF;   // flipBase: the quality set in the menu
static void flipOff(uint32_t ms) { if (flipSlot != K0_NO_SLOT) engineKey(flipSlot, false, ms); flipSlot = K0_NO_SLOT; }
static bool majorThird(uint8_t pad) {
  if (flipBase == 1 || flipBase == 2 || flipBase == 5) return flipBase == 1;
  const uint8_t type = k0_profile()->chord;
  if (type >= CH_MAJOR) return type != CH_MINOR && type != CH_DIM && type != CH_MIN7;
  uint8_t steps[12]; int n = 0;
  for (int s = 0; s < 12; s++) if (k0_scale_masks[k0_profile()->scale] & 1 << s) steps[n++] = s;
  return 12 * ((pad + 2) / n) + steps[(pad + 2) % n] - 12 * (pad / n) - steps[pad % n] == 4;
}
static void flip(uint8_t pad, uint32_t ms) {
  const uint8_t want = majorThird(pad) ? S_DEL : S_ESC;
  if (want == flipSlot) return;
  flipOff(ms);
  engineKey(flipSlot = want, true, ms);
}

// The knob while a chord is held, as a joystick would do it: - changes the chord's colour, + makes it richer. Every
// step is the engine's own keys held; the new ones go down before the old ones come up, so nothing is struck between.
static int bend;
static void flipHeld(uint32_t ms) {
  if (!flipDown && !flipBent) { flipOff(ms); return; }
  if (lastPad != 0xFF) flip(lastPad, ms);
}
static void setBend(int to, uint32_t ms) {
  static const uint8_t keys[][3] = {{S_BKSP}, {}, {S_TAB}, {}, {S_NUM}, {S_NUM, S_SLASH}, {S_NUM, S_SLASH, S_MINUS}};   // S_ESC is 1: 0 is no key here
  static_assert(S_KNOB_PRESS == 0, "0 is taken for none");
  if (to < -3 || to > 3 || to == bend) return;
  const uint8_t *was = keys[bend + 3], *now = keys[to + 3];
  bend = to;
  if (to == -2) { flipBent = true; flipHeld(ms); }
  for (int i = 0; i < 3; i++) if (now[i] && now[i] != was[i]) engineKey(now[i], true, ms);
  for (int i = 0; i < 3; i++) if (was[i] && now[i] != was[i]) engineKey(was[i], false, ms);
  if (to != -2 && flipBent) { flipBent = false; flipHeld(ms); }
}

// Spice: a seventh, a ninth and what goes on top of them, an 11th over a minor chord and a 13th over a major one.
static bool spiceDown;
static uint8_t spiceTop = K0_NO_SLOT;
static void spice(bool on, uint32_t ms) {
  const uint8_t top = !on ? K0_NO_SLOT : lastPad != 0xFF && !majorThird(lastPad) ? S_STAR : S_MINUS;
  if (on != (spiceTop != K0_NO_SLOT)) { engineKey(S_NUM, on, ms); engineKey(S_SLASH, on, ms); }
  if (top == spiceTop) return;
  if (top != K0_NO_SLOT) engineKey(top, true, ms);
  if (spiceTop != K0_NO_SLOT) engineKey(spiceTop, false, ms);
  spiceTop = top;
}

// What the panel shows: the chord that was struck last, as it is now, and its name.
static char name[16];
static void nameOf(const uint8_t *notes, int count, char *to, int size) {
  uint32_t has = 0;   // by semitones over the root, two octaves
  for (int i = 0; i < count; i++) if (notes[i] >= notes[0] && notes[i] < notes[0] + 24) has |= 1u << (notes[i] - notes[0]);
  auto h = [&](int s) { return (has >> s & 1) != 0; };
  if (!count) { *to = 0; return; }
  const char *root = NAMES[notes[0] % 12];
  if (count == 1) { snprintf(to, size, "%s", root); return; }
  const bool minor = h(3) && !h(4), dim = minor && h(6) && !h(7), aug = h(4) && h(8) && !h(7);
  const bool dim7 = dim && h(9), seventh = h(10) || h(11) || dim7;
  const char *top = h(20) || h(21) ? "13" : h(17) || h(18) ? "11" : h(13) || h(14) ? "9" : "7";
  const char *third = dim ? (h(10) ? "m" : "dim") : minor ? "m" : aug ? "aug" : "";
  const char *sus = h(3) || h(4) ? "" : h(5) ? "sus4" : h(2) ? "sus2" : h(17) || h(18) ? "" : count == 2 || !seventh ? "5" : "";
  if (seventh) snprintf(to, size, "%s%s%s%s%s%s", root, third, h(11) ? "maj" : "", top, sus, dim && h(10) ? "b5" : "");
  else if (*top != '7') snprintf(to, size, "%s%s%sadd%s", root, third, sus, top);
  else snprintf(to, size, "%s%s%s", root, third, sus);
}
static void look() {
  if (!chords || lastPad == 0xFF) return;
  const int count = k0_pad_notes(lastPad, last), first = count > 1 ? k0_chord_mods() >> CM_SUB & 1 : 0;
  nameOf(last + first, count - first, name, sizeof name);
  for (int i = first; i < count; i++) if (const Voice *v = voiceOf(k0_profile()->channel - 1, last[i])) last[i] += v->by.shift;
  lastCount = count;
  for (int i = 1; i < lastCount; i++)   // from the lowest up, to be read
    for (int j = i; j && last[j] < last[j - 1]; j--) { const uint8_t t = last[j]; last[j] = last[j - 1]; last[j - 1] = t; }
}
const char *padChord() { return chords ? name : ""; }

// The names on the keys, as they are with nothing held.
static char padNames[PAD_COUNT][12];
static void namePads() {
  if (bend || flipDown || spiceDown) return;
  for (uint8_t h : holds) if (h) return;
  flipBase = padGet(PAD_QUALITY);
  for (int i = 0; i < PAD_COUNT; i++) {
    uint8_t notes[K0_KEY_NOTES];
    const int count = k0_pad_notes(i, notes), first = count > 1 ? k0_chord_mods() >> CM_SUB & 1 : 0;
    nameOf(notes + first, count - first, padNames[i], sizeof padNames[i]);
  }
}
const char *padName(int i) { return i >= 0 && i < PAD_COUNT ? padNames[i] : ""; }

static bool padHeld() { for (uint8_t k : down) if (isPad(k)) return true; return false; }
bool padBend(int by, bool pressed, uint32_t ms) {
  if (!chords || !padHeld()) return false;
  if (!pressed) setBend(bend + by, ms);
  else if (turn + by >= -MOST_TURN && turn + by <= MOST_TURN) { turn += by; revoice(k0_profile()->channel - 1); }
  look();
  return true;
}
// The chord is let go: the joystick springs back.
static void spring(uint32_t ms) { if (!padHeld()) { setBend(0, ms); turn = 0; } }

static void singleOn(int i, uint8_t channel) {
  // 1-9 are the scale's first nine notes, 0 the one below the first.
  uint8_t steps[12]; int n = 0;
  for (int s = 0; s < 12; s++) if (k0_scale_masks[k0_profile()->scale] & 1 << s) steps[n++] = s;
  const int at = i == 9 ? n - 1 : i, note = 12 * (k0_profile()->octave + 2) + k0_profile()->root + (i == 9 ? -12 : 12 * (at / n)) + steps[at % n];
  if (note < 0 || note > 127) return;
  single[i] = {(uint8_t)note, channel, true};
  last[0] = single[i].note; lastCount = 1;
  padSend(0x90 | channel, single[i].note, VELOCITY);
}
static void singleOff(int i) {
  if (!single[i].on) return;
  single[i].on = false;
  for (const auto &o : single) if (o.on && o.note == single[i].note && o.channel == single[i].channel) return;   // the root was moved under it
  padSend(0x80 | single[i].channel, single[i].note, 0);
}

void padSilence() {
  for (int i = 0; i < 10; i++) singleOff(i);
  k0_release_all();
  for (uint8_t slot = 0; slot < K0_KEYS; slot++) k0_key(slot, false, 0);   // keys still down count for nothing now
  memset(holds, 0, sizeof holds);
  memset(holding, 0, sizeof holding);
  flipSlot = spiceTop = K0_NO_SLOT;
  flipBent = spiceDown = spread = false;
  bend = turn = 0;
}

static void press(uint8_t k, uint8_t channel, uint32_t ms) {
  if (k == KEY_PLUS) { plusDown = true; plusDone = false; plusAt = ms; return; }
  if (k == KEY_DOT) { dotDown = true; dotDone = false; dotAt = ms; return; }
  if (!chords) {
    if (k >= KEY_1 && k <= KEY_0) { direction(k == KEY_0 ? -1 : k - KEY_1); singleOn(k - KEY_1, channel); }
    return;
  }
  if (k == KEY_FLIP) { flipDown = true; flipHeld(ms); return; }
  if (k == KEY_SPICE) { spice(spiceDown = true, ms); return; }
  if (k == KEY_SPREAD) { setSpread(true); return; }
  const uint8_t slot = slotOf(k);
  if (slot == K0_NO_SLOT || holding[slot]) return;
  holding[slot] = true;
  const bool pad = isPad(k);
  if (pad) {
    direction(k - KEY_1);
    lastPad = k - KEY_1;
    if (flipDown || flipBent) flip(lastPad, ms);
    if (spiceDown) spice(true, ms);
  }
  k0_profile()->channel = channel + 1;
  if (pad) { planChord(k - KEY_1); subKey = !planCount; }   // a lone bass note is not moved either
  engineKey(slot, true, ms);
  planCount = 0;
}

static void release(uint8_t k, uint32_t ms) {
  if (k == KEY_PLUS) {
    plusDown = false;   // a tap does nothing
    return;
  }
  if (k == KEY_DOT) { if (dotDown && !dotDone) padTransport(false); dotDown = false; return; }
  if (k == KEY_FLIP) { flipDown = false; flipHeld(ms); return; }
  if (k == KEY_SPICE && spiceDown) { spice(spiceDown = false, ms); return; }
  if (k == KEY_SPREAD && spread) { setSpread(false); return; }
  if (k == KEY_1 + lastPad) lastPad = 0xFF;
  if (k >= KEY_1 && k <= KEY_0) singleOff(k - KEY_1);
  if (const uint8_t slot = slotOf(k); slot != K0_NO_SLOT && holding[slot]) { holding[slot] = false; engineKey(slot, false, ms); }
}

void padBegin() {
  k0_init();
  k0_select_profile(LAY_CHORD);   // the factory's chord profile
  k0_profile()->velocity = VELOCITY;
  k0_profile()->hold_10ms = 0;    // no tap leaves a chord key on
  chords = false;
  *name = 0;
  upScale = k0_profile()->scale;
  downScale = 0;
  smooth = false;
  beforeCount = 0;
  goingDown = false;
  lastKey = -1;
  namePads();
}

void padKeys(const uint8_t *now, uint8_t channel, uint32_t ms) {
  for (int i = 0; i < KEYS; i++) if (now[i] == 1) return;   // more keys than it can say: wait for a real list
  uint8_t was[KEYS];
  memcpy(was, down, KEYS);
  memcpy(down, now, KEYS);
  for (int i = 0; i < KEYS; i++) if (was[i] && !in(now, was[i])) release(was[i], ms);
  for (int pads = 0; pads < 2; pads++)   // what shapes a chord goes before the chord
    for (int i = 0; i < KEYS; i++)
      if (now[i] && !in(was, now[i]) && isPad(now[i]) == (pads == 1)) press(now[i], channel, ms);
  spring(ms);
  look();
  namePads();
}

void padTick(uint32_t ms) {
  if (dotDown && !dotDone && (int32_t)(ms - dotAt) >= (int32_t)HOLD_MS) { dotDone = true; padTransport(true); }
  if (!plusDown || plusDone || (int32_t)(ms - plusAt) < (int32_t)HOLD_MS) return;   // a press can be later than ms: another task's clock
  plusDone = true;
  padSet(PAD_CHORDS, !chords);
}

void padRelease() {
  padSilence();
  memset(down, 0, sizeof down);
  plusDown = dotDown = flipDown = false;
  lastPad = 0xFF;
}

int padGet(int what) {
  const k0_profile_t *p = k0_profile();
  const uint16_t on = k0_chord_mods();
  switch (what) {
    case PAD_SCALE: return upScale;
    case PAD_DOWN: return downScale;
    case PAD_SMOOTH: return smooth;
    case PAD_ROOT: return p->root;
    case PAD_OCTAVE: return p->octave + 1;
    case PAD_CHORD: return p->chord;
    case PAD_CHORDS: return chords;
    case PAD_QUALITY: return on & 1 << CM_MAJOR ? 1 : on & 1 << CM_MINOR ? 2 : on & 1 << CM_DIM ? 5 : !(on & 1 << CM_SUS) ? 0 : on & K0_MOD_SUS2 ? 4 : 3;
  }
  return what >= PAD_7 && what <= PAD_BASS ? on >> (CM_SEVENTH + what - PAD_7) & 1 : 0;
}

static void set(int what, int value) {
  static const uint8_t most[] = {K0_SCALES - 1, 11, 9, K0_CHORDS - 1, 1, 5, 1, 1, 1, 1, 1, 1, K0_SCALES, 1};
  if (what < 0 || what > PAD_SMOOTH || value < 0 || value > most[what]) return;
  k0_profile_t *p = k0_profile();
  switch (what) {
    case PAD_SCALE: upScale = value; useScale(); return;
    case PAD_DOWN: downScale = value; useScale(); return;
    case PAD_SMOOTH: smooth = value; beforeCount = 0; return;
    case PAD_ROOT: p->root = value; return;
    case PAD_OCTAVE: p->octave = value - 1; return;
    case PAD_CHORD: p->chord = value; return;
    case PAD_CHORDS: if (chords != (value == 1)) { padSilence(); chords = value; lastCount = beforeCount = 0; *name = 0; } return;
  }
  // The engine only knows taps of the shaping keys (sus: sus4, sus2, off). A key held down wins: give up then.
  static const uint8_t keys[] = {0, CM_MAJOR, CM_MINOR, CM_SUS, CM_SUS, CM_DIM};
  endedCount = 0;
  subKey = what == PAD_SUB;
  for (int i = 0; i < 3 && padGet(what) != value; i++)
    k0_run({ACT_CHORD_MOD, 0, what == PAD_QUALITY ? keys[value ? value : padGet(what)] : (uint8_t)(CM_SEVENTH + what - PAD_7), 0});
  subKey = false;
}

void padSet(int what, int value) { set(what, value); namePads(); }

void padText(char *to, int size) {
  int n = snprintf(to, size, "%s %s ", chords ? "Chords" : "Notes", NAMES[k0_profile()->root]);
  auto add = [&](const char *t) { if (n < size) n += snprintf(to + n, size - n, "%s ", t); };
  if (goingDown && downScale) add("down");
  if (chords) {
    static const char *const mods[K0_CHORD_MODS] = {"major", "minor", "sus4", "dim", "7", "9", "11", "13", "sub", "bass"};
    const uint16_t on = k0_chord_mods();
    for (int i = 0; i < K0_CHORD_MODS; i++) if (on & 1 << i) add(i == CM_SUS && on & K0_MOD_SUS2 ? "sus2" : mods[i]);
  }
  if (chords && spread) add("spread");
  if (lastCount) add("|");
  for (int i = 0; i < lastCount; i++) {
    char t[8];
    snprintf(t, sizeof t, "%s%d", NAMES[last[i] % 12], last[i] / 12 - 1);
    add(t);
  }
}

// What the engine asks for. Only notes are wanted: its other actions are on no key here, and nothing is stored.
extern "C" {
void k0_port_note_on(uint8_t c, uint8_t n, uint8_t velocity) {
  Voice *v = voiceOf(--c, n);
  if (!v) {   // one that another chord holds stays where it is
    if (voiceCount == sizeof voices / sizeof *voices) return;
    bool planned = false;
    for (int i = 0; i < planCount; i++) planned |= plan[i].note == n;
    const bool sub = subKey || (planCount && !planned);
    voices[voiceCount] = {c, n, sub ? Moved{0, 0} : moveOf(c, n), sub, spread && !sub};
    v = &voices[voiceCount++];
  }
  const int note = n + v->by.shift;
  sound(c, note, velocity);
  if (v->twice) sound(c, note + 12, velocity);
}
void k0_port_note_off(uint8_t c, uint8_t n) {
  Voice *v = voiceOf(--c, n);
  if (!v) return;
  const Voice was = *v;
  *v = voices[--voiceCount];
  if (!was.sub && endedCount < K0_KEY_NOTES) ended[endedCount++] = {n, was.by};
  hush(c, n + was.by.shift);
  if (was.twice) hush(c, n + was.by.shift + 12);
}
void k0_port_cc(uint8_t, uint8_t, uint8_t) {}
void k0_port_program(uint8_t, uint8_t) {}
void k0_port_transport(uint8_t) {}
void k0_port_numpad(void) {}
void k0_port_read(uint16_t, void *data, uint16_t size) { memset(data, 0xFF, size); }
void k0_port_write(uint16_t, const void *, uint16_t) {}
void k0_port_storage_new(void) {}
}
