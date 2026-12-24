#include "padplay.h"
#include <stdio.h>
#include <string.h>
extern "C" {
#include "engine.h"
}

static const uint8_t VELOCITY = 100;
static const uint32_t HOLD_MS = 400;
static const char *const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
enum { KEY_PLUS = 0x57, KEY_1 = 0x59, KEY_0 = 0x62, KEY_DOT = 0x63, KEY_FLIP = 0x53, KEYS = 6 };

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

// Smooth chords: the engine's notes moved by octaves, so that a chord lies close to the one before it. What each of the
// engine's notes sounds as is kept until it ends, so the setting can change under a chord.
static bool smooth;
static struct { bool on; int8_t shift; } voice[16][128];        // by channel and the engine's note
static uint8_t users[16][128];                                  // how many of those sound as this note
static struct { uint8_t note; int8_t shift; } plan[K0_KEY_NOTES], ended[K0_KEY_NOTES];   // the chord about to start; what this key has just ended
static uint8_t planCount, endedCount;
static uint8_t before[K0_KEY_NOTES], beforeCount;               // the last chord as it sounded, without its sub bass
static bool subKey;                                             // the note about to start is a sub bass: it stays down there

static void engineKey(uint8_t slot, bool on, uint32_t ms) {
  endedCount = 0;
  subKey = slot == S_P0;
  k0_key(slot, on, ms);
  subKey = false;
}

static int apart(uint8_t note, const uint8_t *list, int count) {
  int best = 127;
  for (int i = 0; i < count; i++) { const int d = note > list[i] ? note - list[i] : list[i] - note; if (d < best) best = d; }
  return best;
}

// Plans the chord of a pad about to be pressed: of its inversions that start within half an octave of the root in
// the octave set, the one whose notes move least. Without that limit a run of chords would wander off.
static void planChord(uint8_t pad) {
  uint8_t notes[K0_KEY_NOTES];
  const int count = k0_pad_notes(pad, notes), first = k0_chord_mods() >> CM_SUB & 1, size = count - first;
  planCount = 0;
  if (!smooth || size < 2) return;
  const int home = 12 * (k0_profile()->octave + 1) + k0_profile()->root;
  int best = -1;
  for (int turn = 0; turn < size; turn++) {
    int moved[K0_KEY_NOTES];
    uint8_t to[K0_KEY_NOTES];
    for (int i = 0; i < size; i++) moved[i] = notes[first + i];
    for (int t = 0; t < turn; t++) {   // the lowest goes to the top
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
    planCount = size;
    for (int i = 0; i < size; i++) plan[i] = {notes[first + i], (int8_t)(to[i] - notes[first + i])};
  }
}

// How far to move a note that starts: as planned, or with a chord key as its nearest neighbour in the chord.
static int shiftOf(uint8_t c, uint8_t note) {
  for (int i = 0; i < planCount; i++) if (plan[i].note == note) return plan[i].shift;
  if (planCount || subKey) return 0;
  int best = 128, shift = 0;
  auto look = [&](int n, int s) { const int d = n > note ? n - note : note - n; if (d < best) { best = d; shift = s; } };
  for (int i = 0; i < endedCount; i++) look(ended[i].note, ended[i].shift);
  for (int n = 0; n < 128; n++) if (voice[c][n].on) look(n, voice[c][n].shift);
  return note + shift < 0 || note + shift > 127 ? 0 : shift;
}

static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < KEYS; i++) if (list[i] == k) return true; return false; }

// The engine's key for a key code. The top row and M1-M4 work the screen, so what shapes chords is on the row above
// 7 8 9 and on 0, and only while it is held (padBegin). The rest (dim, 11th, 13th, bass only) is in the menu.
static uint8_t slotOf(uint8_t k) {
  static const uint8_t pads[] = {S_P1, S_P2, S_P3, S_P4, S_P5, S_P6, S_P7, S_P8, S_P9};
  if (k >= KEY_1 && k < KEY_1 + 9) return pads[k - KEY_1];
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
static bool flipDown;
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
  flipSlot = K0_NO_SLOT;
}

static void press(uint8_t k, uint8_t channel, uint32_t ms) {
  if (k == KEY_PLUS) { plusDown = true; plusDone = false; plusAt = ms; return; }
  if (k == KEY_DOT) { dotDown = true; dotDone = false; dotAt = ms; return; }
  if (!chords) {
    if (k >= KEY_1 && k <= KEY_0) { direction(k == KEY_0 ? -1 : k - KEY_1); singleOn(k - KEY_1, channel); }
    return;
  }
  if (k == KEY_FLIP) {
    flipDown = true;
    flipBase = padGet(PAD_QUALITY);
    if (lastPad != 0xFF) flip(lastPad, ms);
    return;
  }
  const uint8_t slot = slotOf(k);
  if (slot == K0_NO_SLOT) return;
  const bool pad = k >= KEY_1 && k < KEY_1 + 9;
  if (pad) { direction(k - KEY_1); lastPad = k - KEY_1; if (flipDown) flip(lastPad, ms); }
  k0_profile()->channel = channel + 1;
  if (pad) planChord(k - KEY_1);
  engineKey(slot, true, ms);
  planCount = 0;
  if (!pad) return;
  lastCount = k0_pad_notes(k - KEY_1, last);
  const int first = k0_chord_mods() >> CM_SUB & 1;
  for (int i = 0; i < lastCount; i++) if (voice[channel][last[i]].on) last[i] += voice[channel][last[i]].shift;
  if (lastCount - first > 1) memcpy(before, last + first, beforeCount = lastCount - first);
  for (int i = 1; i < lastCount; i++)   // from the lowest up, to be read
    for (int j = i; j && last[j] < last[j - 1]; j--) { const uint8_t t = last[j]; last[j] = last[j - 1]; last[j - 1] = t; }
}

static void release(uint8_t k, uint32_t ms) {
  if (k == KEY_PLUS) {
    plusDown = false;   // a tap does nothing
    return;
  }
  if (k == KEY_DOT) { if (dotDown && !dotDone) padTransport(false); dotDown = false; return; }
  if (k == KEY_FLIP) { flipDown = false; flipOff(ms); return; }
  if (k == KEY_1 + lastPad) lastPad = 0xFF;
  if (k >= KEY_1 && k <= KEY_0) singleOff(k - KEY_1);
  if (const uint8_t slot = slotOf(k); slot != K0_NO_SLOT) engineKey(slot, false, ms);   // nothing if it was not pressed as a chord key
}

void padBegin() {
  k0_init();
  k0_select_profile(LAY_CHORD);   // the factory's chord profile
  k0_profile()->velocity = VELOCITY;
  k0_profile()->hold_10ms = 0;    // no tap leaves a chord key on
  chords = false;
  upScale = k0_profile()->scale;
  downScale = 0;
  smooth = false;
  beforeCount = 0;
  goingDown = false;
  lastKey = -1;
}

void padKeys(const uint8_t *now, uint8_t channel, uint32_t ms) {
  for (int i = 0; i < KEYS; i++) if (now[i] == 1) return;   // more keys than it can say: wait for a real list
  uint8_t was[KEYS];
  memcpy(was, down, KEYS);
  memcpy(down, now, KEYS);
  for (int i = 0; i < KEYS; i++) if (was[i] && !in(now, was[i])) release(was[i], ms);
  for (int pads = 0; pads < 2; pads++)   // what shapes a chord goes before the chord
    for (int i = 0; i < KEYS; i++)
      if (now[i] && !in(was, now[i]) && (now[i] >= KEY_1 && now[i] < KEY_1 + 9) == (pads == 1)) press(now[i], channel, ms);
}

void padTick(uint32_t ms) {
  if (dotDown && !dotDone && (int32_t)(ms - dotAt) >= (int32_t)HOLD_MS) { dotDone = true; padTransport(true); }
  if (!plusDown || plusDone || (int32_t)(ms - plusAt) < (int32_t)HOLD_MS) return;   // a press can be later than ms: another task's clock
  plusDone = true;
  padSet(PAD_CHORDS, !chords);
}

void padRelease() {
  padSilence();
  for (uint8_t slot = 0; slot < K0_KEYS; slot++) engineKey(slot, false, 0);   // no release will come: be ready for the next press
  memset(down, 0, sizeof down);
  plusDown = dotDown = flipDown = false;
  flipSlot = K0_NO_SLOT; lastPad = 0xFF;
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

void padSet(int what, int value) {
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
    case PAD_CHORDS: if (chords != (value == 1)) { padSilence(); chords = value; lastCount = beforeCount = 0; } return;
  }
  // The engine only knows taps of the shaping keys (sus: sus4, sus2, off). A key held down wins: give up then.
  static const uint8_t keys[] = {0, CM_MAJOR, CM_MINOR, CM_SUS, CM_SUS, CM_DIM};
  endedCount = 0;
  subKey = what == PAD_SUB;
  for (int i = 0; i < 3 && padGet(what) != value; i++)
    k0_run({ACT_CHORD_MOD, 0, what == PAD_QUALITY ? keys[value ? value : padGet(what)] : (uint8_t)(CM_SEVENTH + what - PAD_7), 0});
  subKey = false;
}

void padText(char *to, int size) {
  int n = snprintf(to, size, "%s %s ", chords ? "Chords" : "Notes", NAMES[k0_profile()->root]);
  auto add = [&](const char *t) { if (n < size) n += snprintf(to + n, size - n, "%s ", t); };
  if (goingDown && downScale) add("down");
  if (chords) {
    static const char *const mods[K0_CHORD_MODS] = {"major", "minor", "sus4", "dim", "7", "9", "11", "13", "sub", "bass"};
    const uint16_t on = k0_chord_mods();
    for (int i = 0; i < K0_CHORD_MODS; i++) if (on & 1 << i) add(i == CM_SUS && on & K0_MOD_SUS2 ? "sus2" : mods[i]);
  }
  if (lastCount) add("|");
  for (int i = 0; i < lastCount; i++) {
    char t[8];
    snprintf(t, sizeof t, "%s%d", NAMES[last[i] % 12], last[i] / 12 - 1);
    add(t);
  }
}

// What the engine asks for. Only notes are wanted: its other actions are on no key here, and nothing is stored.
extern "C" {
void k0_port_note_on(uint8_t c, uint8_t n, uint8_t v) {
  auto &it = voice[--c][n];
  if (!it.on) {   // one that another chord holds stays where it is
    const int8_t shift = shiftOf(c, n);
    it = {true, shift};
    users[c][n + shift]++;
  }
  padSend(0x90 | c, n + it.shift, v);
}
void k0_port_note_off(uint8_t c, uint8_t n) {
  auto &it = voice[--c][n];
  if (!it.on) return;
  it.on = false;
  if (endedCount < K0_KEY_NOTES) ended[endedCount++] = {n, it.shift};
  if (!--users[c][n + it.shift]) padSend(0x80 | c, n + it.shift, 0);
}
void k0_port_cc(uint8_t, uint8_t, uint8_t) {}
void k0_port_program(uint8_t, uint8_t) {}
void k0_port_transport(uint8_t) {}
void k0_port_numpad(void) {}
void k0_port_read(uint16_t, void *data, uint16_t size) { memset(data, 0xFF, size); }
void k0_port_write(uint16_t, const void *, uint16_t) {}
void k0_port_storage_new(void) {}
}
