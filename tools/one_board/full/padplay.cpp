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
  static const uint8_t scale[] = {60, 62, 64, 65, 67, 69, 71, 72, 74, 59};
  single[i] = {(uint8_t)(scale[i] + k0_profile()->root), channel, true};
  last[0] = single[i].note; lastCount = 1;
  padSend(0x90 | channel, single[i].note, VELOCITY);
}
static void singleOff(int i) {
  if (!single[i].on) return;
  single[i].on = false;
  for (const auto &o : single) if (o.on && o.note == single[i].note && o.channel == single[i].channel) return;   // the root was moved under it
  padSend(0x80 | single[i].channel, single[i].note, 0);
}

static void silence() {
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
  silence();
  chords = !chords;
  lastCount = 0;
}

void padRelease() {
  silence();
  for (uint8_t slot = 0; slot < K0_KEYS; slot++) k0_key(slot, false, 0);   // no release will come: be ready for the next press
  memset(down, 0, sizeof down);
  plusDown = false;
}

bool padChords() { return chords; }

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
