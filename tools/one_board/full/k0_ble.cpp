// k0.cpp's place on this board: the numpad is on Bluetooth and only sends keys, so its settings are padplay.cpp's.
// The panel's Number pad menu and the page's number pad rows work these. Kept over a restart (NVS).
#include "k0.h"
#include "k0_names.h"
#include "audio.h"
#include "blepad.h"
#include "padplay.h"
#include "terminal.h"
#include <Preferences.h>

static K0State st;
static uint32_t version = 1;
const int KEEP_PADS = 7, KEEP_KEY = KEEP_PADS + sizeof SCALES / sizeof *SCALES,   // and each scale's partner, the key change,
  KEEP_LIGHTS = KEEP_KEY + 1, KEEP_FROM = KEEP_LIGHTS + LIGHT_ROWS,   // and the key lights, which defaults they are from,
  KEEP_SLIDE = KEEP_FROM + 1, KEEP_MKEYS = KEEP_SLIDE + 1, KEEP_MORPH = KEEP_MKEYS + M_SETTINGS, KEEP_LIGHTS_ON = KEEP_MORPH + 2, KEEP_GUARD = KEEP_LIGHTS_ON + 1, KEEP = KEEP_GUARD + 1;   // how long the bass slides, what the keys do, Morph, on and its keys, all the lights, and the preset warning
static uint8_t saved[KEEP];
static uint32_t changedAt, soundAt;
const uint8_t GONE = 255;   // the place of a setting there was once (Going down): padplay.cpp knows no such one
static const uint8_t KEPT[KEEP_PADS] = {PAD_SCALE, PAD_ROOT, PAD_OCTAVE, PAD_CHORD, PAD_CHORDS, GONE, PAD_SMOOTH};   // new ones last: an older save is shorter
static int keptWhat(int i) { return i < KEEP_PADS ? KEPT[i] : i == KEEP_KEY ? PAD_KEY_CHANGE : PAD_PARTNER + i - KEEP_PADS; }
enum : uint8_t { LAYOUT_NOTES = 0, LAYOUT_CHORDS = 3 };   // as the numpad counts its layouts

static const char *const LABELS[K0_SETTINGS] = {"Profile", "Layout", "Scale", "Root", "Octave", "MIDI channel", "Keys", "Chord type",
                                               "Quality", "7th", "9th", "11th", "13th", "Sub bass", "Bass note", "Latch"};
#define LAST(names) (sizeof names / sizeof *names - 1)
static const uint8_t MOST[K0_SETTINGS] = {0, 3, LAST(SCALES), LAST(ROOTS), 9, 8, 1, LAST(CHORDS), LAST(QUALITIES), 1, 1, 1, 1, 1, 1, 0};

static int padWhat(uint8_t what) {   // the setting in padplay.h, or -1
  switch (what) {
    case K0_SCALE: return PAD_SCALE;
    case K0_ROOT: return PAD_ROOT;
    case K0_OCTAVE: return PAD_OCTAVE;
    case K0_CHORD: return PAD_CHORD;
  }
  return what >= K0_QUALITY && what <= K0_BASS ? PAD_QUALITY + (what - K0_QUALITY) : -1;
}

const K0State &k0State() { return st; }
uint32_t k0Version() { return version; }
const char *k0Label(uint8_t what) { return what < K0_SETTINGS ? LABELS[what] : ""; }
int k0Min(uint8_t what) { return what == K0_CHANNEL ? 1 : 0; }
int k0Max(uint8_t what) { return what < K0_SETTINGS ? MOST[what] : 0; }
String k0Text(uint8_t what, int value) {
  if (what >= K0_SETTINGS || value < k0Min(what) || value > k0Max(what)) return "?";
  switch (what) {
    case K0_PROFILE: return "Bluetooth";
    case K0_LAYOUT: return value == LAYOUT_CHORDS ? "Chord" : "Scale";
    case K0_SCALE: return SCALES[value];
    case K0_ROOT: return ROOTS[value];
    case K0_OCTAVE: return String(value - 1);
    case K0_MODE: return "Number pad";
    case K0_CHORD: return CHORDS[value];
    case K0_QUALITY: return QUALITIES[value];
    case K0_CHANNEL: return String(value);
  }
  return value ? "On" : "Off";
}

static void look() {   // the state as padplay.cpp has it
  uint8_t v[K0_SETTINGS] = {};
  blepadLock(true);
  for (int i = 0; i < K0_SETTINGS; i++) if (padWhat(i) >= 0) v[i] = padGet(padWhat(i));
  v[K0_LAYOUT] = padGet(PAD_CHORDS) ? LAYOUT_CHORDS : LAYOUT_NOTES;
  blepadLock(false);
  v[K0_CHANNEL] = terminalChannel() + 1;
  v[K0_MODE] = 1;
  if (st.present && !memcmp(v, st.v, sizeof v)) return;
  memcpy(st.v, v, sizeof v);
  st.present = true;
  strcpy(st.names[0], "Bluetooth");
  version++;
}

void k0Set(uint8_t what, uint8_t value) {
  if (what >= K0_SETTINGS || value < k0Min(what) || value > k0Max(what)) { version++; return; }   // the pages show what it is
  if (what == K0_CHANNEL) { if (terminalChannel() != value - 1) terminalSetChannel(value - 1); }
  else if (what == K0_LAYOUT && value != LAYOUT_NOTES && value != LAYOUT_CHORDS) version++;
  else if (what == K0_LAYOUT || padWhat(what) >= 0) {
    blepadLock(true);
    if (what == K0_LAYOUT) padSet(PAD_CHORDS, value == LAYOUT_CHORDS); else padSet(padWhat(what), value);
    blepadLock(false);
  }
  look();
}
// "Smooth chords" is not one of the numpad's own settings, so it has no place in K0State.
bool smoothGet() { blepadLock(true); const bool v = padGet(PAD_SMOOTH); blepadLock(false); return v; }
void smoothSet(bool on) { blepadLock(true); padSet(PAD_SMOOTH, on); blepadLock(false); }
// The scale set has a partner that + held swaps it for: 0 none, or 1 + scale.
int partnerMax() { return MOST[K0_SCALE] + 1; }
int partnerGet() { blepadLock(true); const int v = padGet(PAD_PARTNER + padGet(PAD_SCALE)); blepadLock(false); return v; }
void partnerSet(int v) { blepadLock(true); padSet(PAD_PARTNER + padGet(PAD_SCALE), v); blepadLock(false); }
String partnerText(int v) { return v ? String(SCALES[v - 1]) : String("None"); }
int morphGet() { blepadLock(true); const int v = padGet(PAD_MORPH); blepadLock(false); return v; }
void morphSet(int v) { blepadLock(true); padSet(PAD_MORPH, v); blepadLock(false); }
int morphKeysGet() { blepadLock(true); const int v = padGet(PAD_MORPH_KEYS); blepadLock(false); return v; }
void morphKeysSet(int v) { blepadLock(true); padSet(PAD_MORPH_KEYS, v); blepadLock(false); }
String morphKeysText(int v) { static const char *const how[MORPH_WAYS] = {"7 to 9", "All, steps", "All, thirds", "All, fifths"}; return how[constrain(v, 0, MORPH_WAYS - 1)]; }
int keyChangeGet() { blepadLock(true); const int v = padGet(PAD_KEY_CHANGE); blepadLock(false); return v; }
void keyChangeSet(int v) { blepadLock(true); padSet(PAD_KEY_CHANGE, v); blepadLock(false); }
String keyChangeText(int v) { static const char *const by[] = {"Fifths", "Semitones", "Thirds", "Relative"}; return by[constrain(v, 0, 3)]; }

// How long the bass takes from note to note with 0 held and the knob pressed.
static const uint16_t SLIDES[SLIDE_MOST + 1] = {30, 60, 120, 200, 300, 500, 800, 1200};   // ms
static uint8_t slideAt = 2;
int slideGet() { return slideAt; }
void slideSet(int v) { slideAt = constrain(v, 0, SLIDE_MOST); engine.setSlideTime(SLIDES[slideAt] * 0.001f); }
String slideText(int v) { return String(SLIDES[constrain(v, 0, SLIDE_MOST)] * 0.001f, 2) + " s"; }

void k0Save() {}   // by itself, below
void k0Panic() {
  blepadLock(true); padSilence(); blepadLock(false);
  engine.allNotesOff(255);
}

static int mKept(int i) { return i % M_GESTURES * M_KEYS + i / M_GESTURES; }   // gesture by gesture, so that a new one goes at the end: after KEEP_MORPH, which must stay where it is (two bytes)
static void kept(uint8_t *v) {
  v[KEEP_MORPH] = morphGet(); v[KEEP_MORPH + 1] = morphKeysGet(); v[KEEP_LIGHTS_ON] = lightsOnGet(); v[KEEP_GUARD] = presetGuardGet();
  for (int i = 0; i < M_SETTINGS; i++) v[KEEP_MKEYS + mKept(i)] = mKeyGet(i);
  blepadLock(true); for (int i = 0; i < KEEP_LIGHTS; i++) v[i] = padGet(keptWhat(i)); blepadLock(false); for (int i = 0; i < LIGHT_ROWS; i++) v[KEEP_LIGHTS + i] = lightGet(i); v[KEEP_FROM] = 4; v[KEEP_SLIDE] = slideAt; }

void k0Restore() {   // from blepadStart()
  uint8_t v[KEEP];
  size_t had = 0;
  kept(v);   // what an older save does not have stays as it is
  Preferences p;
  if (p.begin("numpad", true) && (had = p.getBytes("set", v, KEEP)) >= 5) {
    blepadLock(true); for (int i = 0; i < KEEP_LIGHTS; i++) padSet(keptWhat(i), v[i]); blepadLock(false);
    for (int i = 0; i < LIGHT_ROWS; i++) lightSet(i, v[KEEP_LIGHTS + i]);
    slideSet(v[KEEP_SLIDE]);
    morphKeysSet(v[KEEP_MORPH + 1]); morphSet(v[KEEP_MORPH]); lightsOnSet(v[KEEP_LIGHTS_ON]); presetGuardSet(v[KEEP_GUARD]);
    for (int i = 0; i < M_SETTINGS; i++) mKeySet(i, v[KEEP_MKEYS + mKept(i)]);
    // Defaults that have changed since: the bass (row 2) and the lead (8), then the chords (1). What was chosen stays.
    const int from = had <= KEEP_FROM ? 0 : v[KEEP_FROM];
    if (from < 1 && lightGet(2) == 11) lightSet(2, 14);
    if (from < 1 && lightGet(8) == 8) lightSet(8, 15);
    if (from < 2 && lightGet(1) == 3) lightSet(1, 9);
    const int hold = (K_M1 + 1) * M_GESTURES + M_HOLD;   // M2 held did nothing before it assigned a wired knob
    if (from < 3 && mKeyGet(hold) == MK_NOTHING) mKeySet(hold, MK_ASSIGN);
    const int click = K_SQUARE * M_GESTURES + M_CLICK;   // and □ with the knob clicked, before there were votes
    if (from < 4 && mKeyGet(click) == MK_NOTHING && mKeyGet(click + 1) == MK_NOTHING) { mKeySet(click, MK_VOTE_UP); mKeySet(click + 1, MK_VOTE_DOWN); }
  }
  p.end();
  kept(saved);
  look();
}

// Written as store.cpp writes: 3 s after the last change, and only when the synth has been silent for 3 s.
void k0Loop() {
  const uint32_t now = millis();
  static uint32_t lookedAt;
  static uint8_t was[KEEP];
  if (now - lookedAt < 50) return;
  lookedAt = now;
  look();
  uint8_t v[KEEP] = {};
  kept(v);
  if (memcmp(v, was, KEEP)) { memcpy(was, v, KEEP); changedAt = now; }
  if (!engine.quiet() || engine.playing()) soundAt = now;
  if (!memcmp(v, saved, KEEP) || now - changedAt < 3000 || now - soundAt < 3000) return;
  Preferences p;
  if (p.begin("numpad", false)) p.putBytes("set", v, KEEP);
  p.end();
  memcpy(saved, v, KEEP);
  Serial.println("BLE numpad settings saved");
}
