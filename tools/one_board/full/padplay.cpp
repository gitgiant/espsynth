#include "padplay.h"
#include <stdio.h>
#include <string.h>
extern "C" {
#include "engine.h"
}

static const uint8_t VELOCITY = 100;
static const uint32_t HOLD_MS = 400;
static const char *const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
enum { KEY_PLUS = 0x57, KEY_1 = 0x59, KEY_0 = 0x62, KEYS = 6 };

static uint8_t down[KEYS];
static bool chords;
static struct { uint8_t note, channel; bool on; } single[10];   // what 1-9 and 0 are playing as single notes
static uint32_t plusAt;
static bool plusDown, plusDone;
static uint8_t last[K0_KEY_NOTES], lastCount;                   // the notes last struck

static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < KEYS; i++) if (list[i] == k) return true; return false; }

// The engine's key for a key code, as on the numpad, except sus: on Enter, as Tab opens the menu.
static uint8_t slotOf(uint8_t k) {
  static const uint8_t pads[] = {S_P1, S_P2, S_P3, S_P4, S_P5, S_P6, S_P7, S_P8, S_P9};
  if (k >= KEY_1 && k < KEY_1 + 9) return pads[k - KEY_1];
  switch (k) {
    case 0x29: return S_ESC;    // major
    case 0x4C: return S_DEL;    // minor
    case 0x58: return S_TAB;    // sus
    case 0x2A: return S_BKSP;   // diminished
    case 0x53: return S_NUM;    // 7th, 9th, 11th, 13th
    case 0x54: return S_SLASH;
    case 0x55: return S_STAR;
    case 0x56: return S_MINUS;
    case KEY_0: return S_P0;    // sub bass
    case 0x63: return S_DOT;    // bass
  }
  return K0_NO_SLOT;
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
}

static void press(uint8_t k, uint8_t channel, bool home, uint32_t ms) {
  if (k == KEY_PLUS) { plusDown = true; plusDone = false; plusAt = ms; return; }
  if (!chords) { if (k >= KEY_1 && k <= KEY_0) singleOn(k - KEY_1, channel); return; }
  const uint8_t slot = slotOf(k);
  if (slot == K0_NO_SLOT || (!home && (slot == S_ESC || slot == S_TAB))) return;
  k0_profile()->channel = channel + 1;
  k0_key(slot, true, ms);
  if (k >= KEY_1 && k < KEY_1 + 9) lastCount = k0_pad_notes(k - KEY_1, last);
}

static void release(uint8_t k, uint32_t ms) {
  if (k == KEY_PLUS) {
    if (plusDown && !plusDone) k0_profile()->root = (k0_profile()->root + 1) % 12;
    plusDown = false;
    return;
  }
  if (k >= KEY_1 && k <= KEY_0) singleOff(k - KEY_1);
  if (const uint8_t slot = slotOf(k); slot != K0_NO_SLOT) k0_key(slot, false, ms);   // nothing if it was not pressed as a chord key
}

void padBegin() {
  k0_init();
  k0_select_profile(LAY_CHORD);   // the factory's chord profile
  k0_profile()->velocity = VELOCITY;
  chords = false;
}

void padKeys(const uint8_t *now, uint8_t channel, bool home, uint32_t ms) {
  for (int i = 0; i < KEYS; i++) if (now[i] == 1) return;   // more keys than it can say: wait for a real list
  uint8_t was[KEYS];
  memcpy(was, down, KEYS);
  memcpy(down, now, KEYS);
  for (int i = 0; i < KEYS; i++) if (was[i] && !in(now, was[i])) release(was[i], ms);
  for (int pads = 0; pads < 2; pads++)   // what shapes a chord goes before the chord
    for (int i = 0; i < KEYS; i++)
      if (now[i] && !in(was, now[i]) && (now[i] >= KEY_1 && now[i] < KEY_1 + 9) == (pads == 1)) press(now[i], channel, home, ms);
}

void padTick(uint32_t ms) {
  if (!plusDown || plusDone || (int32_t)(ms - plusAt) < (int32_t)HOLD_MS) return;   // a press can be later than ms: another task's clock
  plusDone = true;
  padSet(PAD_CHORDS, !chords);
}

void padRelease() {
  padSilence();
  for (uint8_t slot = 0; slot < K0_KEYS; slot++) k0_key(slot, false, 0);   // no release will come: be ready for the next press
  memset(down, 0, sizeof down);
  plusDown = false;
}

int padGet(int what) {
  const k0_profile_t *p = k0_profile();
  const uint16_t on = k0_chord_mods();
  switch (what) {
    case PAD_SCALE: return p->scale;
    case PAD_ROOT: return p->root;
    case PAD_OCTAVE: return p->octave + 1;
    case PAD_CHORD: return p->chord;
    case PAD_CHORDS: return chords;
    case PAD_QUALITY: return on & 1 << CM_MAJOR ? 1 : on & 1 << CM_MINOR ? 2 : on & 1 << CM_DIM ? 5 : !(on & 1 << CM_SUS) ? 0 : on & K0_MOD_SUS2 ? 4 : 3;
  }
  return what >= PAD_7 && what <= PAD_BASS ? on >> (CM_SEVENTH + what - PAD_7) & 1 : 0;
}

void padSet(int what, int value) {
  static const uint8_t most[] = {K0_SCALES - 1, 11, 9, K0_CHORDS - 1, 1, 5, 1, 1, 1, 1, 1, 1};
  if (what < 0 || what > PAD_BASS || value < 0 || value > most[what]) return;
  k0_profile_t *p = k0_profile();
  switch (what) {
    case PAD_SCALE: p->scale = value; return;
    case PAD_ROOT: p->root = value; return;
    case PAD_OCTAVE: p->octave = value - 1; return;
    case PAD_CHORD: p->chord = value; return;
    case PAD_CHORDS: if (chords != (value == 1)) { padSilence(); chords = value; lastCount = 0; } return;
  }
  // The engine only knows taps of the shaping keys (sus: sus4, sus2, off). A key held down wins: give up then.
  static const uint8_t keys[] = {0, CM_MAJOR, CM_MINOR, CM_SUS, CM_SUS, CM_DIM};
  for (int i = 0; i < 3 && padGet(what) != value; i++)
    k0_run({ACT_CHORD_MOD, 0, what == PAD_QUALITY ? keys[value ? value : padGet(what)] : (uint8_t)(CM_SEVENTH + what - PAD_7), 0});
}

void padText(char *to, int size) {
  int n = snprintf(to, size, "%s %s ", chords ? "Chords" : "Notes", NAMES[k0_profile()->root]);
  auto add = [&](const char *t) { if (n < size) n += snprintf(to + n, size - n, "%s ", t); };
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
void k0_port_note_on(uint8_t c, uint8_t n, uint8_t v) { padSend(0x90 | (c - 1), n, v); }
void k0_port_note_off(uint8_t c, uint8_t n) { padSend(0x80 | (c - 1), n, 0); }
void k0_port_cc(uint8_t, uint8_t, uint8_t) {}
void k0_port_program(uint8_t, uint8_t) {}
void k0_port_transport(uint8_t) {}
void k0_port_numpad(void) {}
void k0_port_read(uint16_t, void *data, uint16_t size) { memset(data, 0xFF, size); }
void k0_port_write(uint16_t, const void *, uint16_t) {}
void k0_port_storage_new(void) {}
}
