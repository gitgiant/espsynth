#include "padplay.h"
#include "k0_names.h"
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
extern "C" {
#include "engine.h"
}

static const uint8_t VELOCITY = 100;
static const uint32_t HOLD_MS = 400;
static const char *const NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
enum { KEY_PLUS = 0x57, KEY_ENTER, KEY_1 = 0x59, KEY_0 = 0x62, KEY_MODE = 0x63, KEY_NUM = 0x53, KEY_SUS, KEY_SEVENTH, KEY_LEAD, KEYS = 6 };

static uint8_t down[KEYS];
static bool chords;
static struct { uint8_t note, channel; bool on; } single[10];   // what 1-9 and 0 are playing as single notes
static uint32_t modeAt;                                         // . held: notes or chords
static bool modeDown, modeDone;
static uint8_t last[K0_KEY_NOTES], lastCount;                   // the notes last struck
static uint32_t now_ms;                                         // as last told

static uint8_t ownScale;                                        // the scale set; the one played can be its partner
// + held: the scale's partner on the same root, until + is let go. PAD_PARTNER changes them. Each differs in a note or two, mostly
// the third, and has as many notes where one does, so a key keeps its place in the scale. K0_SCALES: it has none.
static const uint8_t PARTNERS[K0_SCALES] = {
    [SC_MAJOR] = SC_MINOR, [SC_MINOR] = SC_MAJOR, [SC_HARMONIC_MINOR] = SC_MAJOR, [SC_MELODIC_MINOR] = SC_MAJOR,
    [SC_DORIAN] = SC_MIXOLYDIAN, [SC_PHRYGIAN] = SC_PHRYGIAN_DOMINANT, [SC_LYDIAN] = SC_HUNGARIAN_MINOR,
    [SC_MIXOLYDIAN] = SC_DORIAN, [SC_LOCRIAN] = SC_PHRYGIAN, [SC_MAJOR_PENTATONIC] = SC_MINOR_PENTATONIC,
    [SC_MINOR_PENTATONIC] = SC_MAJOR_PENTATONIC, [SC_BLUES] = SC_MAJOR_PENTATONIC, [SC_WHOLE_TONE] = K0_SCALES,
    [SC_HIRAJOSHI] = SC_KUMOI, [SC_IN] = SC_HIRAJOSHI, [SC_KUMOI] = SC_HIRAJOSHI,
    [SC_PHRYGIAN_DOMINANT] = SC_PHRYGIAN, [SC_DOUBLE_HARMONIC] = SC_HARMONIC_MINOR, [SC_BHAIRAV] = SC_HARMONIC_MINOR,
    [SC_HUNGARIAN_MINOR] = SC_LYDIAN, [SC_CHROMATIC] = K0_SCALES,
};
static uint8_t partners[K0_SCALES];   // as set
static bool partner;
static bool slicing();                         // the keys play a sample's slices
static uint8_t stepped = K0_SCALES;    // with + held, the knob: the scale it has gone to
static void useScale() {
  k0_profile()->scale = partner && stepped < K0_SCALES ? stepped : partner && partners[ownScale] < K0_SCALES ? partners[ownScale] : ownScale;
}
// The families the knob steps through, each from bright to dark: the sum of a scale's notes counted in fifths from the root.
static const uint8_t FAMILIES[][8] = {
    {SC_LYDIAN, SC_MAJOR, SC_MIXOLYDIAN, SC_DORIAN, SC_MINOR, SC_PHRYGIAN, SC_LOCRIAN, K0_SCALES},   // neighbours differ in one note
    {SC_MELODIC_MINOR, SC_HUNGARIAN_MINOR, SC_HARMONIC_MINOR, SC_DOUBLE_HARMONIC, SC_PHRYGIAN_DOMINANT, K0_SCALES},
    {SC_MAJOR_PENTATONIC, SC_KUMOI, SC_HIRAJOSHI, SC_MINOR_PENTATONIC, SC_BLUES, SC_IN, K0_SCALES},
};
static int rung(const uint8_t *family, uint8_t scale) {
  if (scale == SC_BHAIRAV) scale = SC_DOUBLE_HARMONIC;   // the same notes
  for (int i = 0; family[i] < K0_SCALES; i++) if (family[i] == scale) return i;
  return -1;
}
// From where + has gone, if that is in the family of the scale set, else from the scale set. False at an end, or with no family.
static bool stepScale(int by) {
  for (const uint8_t *family : FAMILIES) {
    const int own = rung(family, ownScale), now = rung(family, k0_profile()->scale), at = now < 0 ? own : now;
    if (own < 0) continue;
    const int to = at - by;   // clockwise: brighter
    if (to < 0 || family[to] >= K0_SCALES) return false;
    stepped = family[to];
    return true;
  }
  return false;
}
// PAD_KEY_CHANGE 3: the scale with the same notes on another root, so many semitones up. In the modes it is a minor third
// away, major to minor and back. up 0: this list of scales has none.
struct Relative { uint8_t scale, up; };
static const Relative RELATIVES[K0_SCALES] = {
    [SC_MAJOR] = {SC_MINOR, 9}, [SC_MINOR] = {SC_MAJOR, 3}, [SC_HARMONIC_MINOR] = {SC_PHRYGIAN_DOMINANT, 7}, [SC_MELODIC_MINOR] = {},
    [SC_DORIAN] = {SC_LYDIAN, 3}, [SC_PHRYGIAN] = {SC_MIXOLYDIAN, 3}, [SC_LYDIAN] = {SC_DORIAN, 9},
    [SC_MIXOLYDIAN] = {SC_PHRYGIAN, 9}, [SC_LOCRIAN] = {SC_DORIAN, 3}, [SC_MAJOR_PENTATONIC] = {SC_MINOR_PENTATONIC, 9},
    [SC_MINOR_PENTATONIC] = {SC_MAJOR_PENTATONIC, 3}, [SC_BLUES] = {}, [SC_WHOLE_TONE] = {},
    [SC_HIRAJOSHI] = {SC_IN, 7}, [SC_IN] = {SC_HIRAJOSHI, 5}, [SC_KUMOI] = {},
    [SC_PHRYGIAN_DOMINANT] = {SC_HARMONIC_MINOR, 5}, [SC_DOUBLE_HARMONIC] = {SC_HUNGARIAN_MINOR, 5}, [SC_BHAIRAV] = {SC_HUNGARIAN_MINOR, 5},
    [SC_HUNGARIAN_MINOR] = {SC_DOUBLE_HARMONIC, 7}, [SC_CHROMATIC] = {},
};
static uint8_t keyChange;

// Morph: which of the scale's chords 1-9 are. For each way and key: whether it stays, how far it is from the chord played
// last, in steps of the scale and in fifths (as near as the scale has one), and how much richer it is.
static bool morph;
static uint8_t morphKeys;                                       // PAD_MORPH_KEYS
static int centre, struck;                                      // what they go by; the one played last, which they go by next
static const struct Move { int8_t steps, fifths; bool moves; uint8_t rich; } MORPHS[MORPH_WAYS][PAD_COUNT] = {
    {{0}, {1}, {2}, {3}, {4}, {5}, {1, 0, true, 1}, {0, -1, true, 1}, {-2, 0, true, 1}},
    {{-4, 0, true}, {-3, 0, true}, {-2, 0, true}, {-1, 0, true}, {0, 0, true}, {1, 0, true}, {2, 0, true}, {3, 0, true}, {4, 0, true}},
    {{-8, 0, true}, {-6, 0, true}, {-4, 0, true}, {-2, 0, true}, {0, 0, true}, {2, 0, true}, {4, 0, true}, {6, 0, true}, {8, 0, true}},
    {{-1, -1, true}, {0, -1, true}, {1, -1, true}, {-1, 0, true}, {0, 0, true}, {1, 0, true}, {-1, 1, true}, {0, 1, true}, {1, 1, true}},
};
static const Move ABOVE[PAD_MORPHS - PAD_COUNT] = {{-1, 0, true, 2}, {0, 1, true, 2}, {2, 0, true, 2}};   // Num / *, in every way
static const Move &moveAt(int key) { return key < PAD_COUNT ? MORPHS[morphKeys][key] : ABOVE[key - PAD_COUNT]; }
static int richAt(int key) { return morph ? moveAt(key).rich : 0; }
static uint8_t chordAt(int key) {   // the engine's pad
  if (!morph) return key;
  const Move &m = moveAt(key);
  if (!m.moves) return m.steps;
  int n = 0, fifth = 0, nearest = 12;
  for (int s = 0; s < 12; s++) if (k0_scale_masks[k0_profile()->scale] >> s & 1) {
    if (abs(s - 7) < nearest) { nearest = abs(s - 7); fifth = n; }
    n++;
  }
  return ((centre + m.steps + m.fifths * fifth) % n + n) % n;
}
static void goHome() { centre = struck = 0; }

// What each of the engine's notes sounds as. Smooth chords (an inversion close to the chord before) and the voicing
// move it by octaves. Kept until the note ends, so all of it can change under a chord.
static bool smooth;
struct Moved { int8_t base, shift; };                           // base: before the voicing
struct Voice {
  uint8_t channel, note; Moved by;
  bool sub;                                                     // a sub bass (PAD_SUB) stays where it is
  bool added; int8_t octaves;                                   // a 7th or higher, which * and the knob take through the octaves
  int at() const { return note + by.shift + octaves; }          // what sounds
};
static int stackAt;                                             // * held, the knob: 7th, 9th, 11th, 13th; + 4 is an octave higher
static int stack() { return stackAt & 3; }
static int8_t stackOctaves() { return 12 * (stackAt >> 2); }
static Voice voices[64];
static int voiceCount;
static struct { uint8_t note; Moved by; } plan[K0_KEY_NOTES], ended[K0_KEY_NOTES];   // the chord about to start; what this key has just ended
static uint8_t planCount, endedCount;
static uint8_t before[K0_KEY_NOTES], beforeCount;               // the last chord, without its sub bass and voicing
static bool subKey;                                             // the note about to start is a sub bass
static int turn;                                                // the voicing: so many times the lowest note went to the top, or - the highest to the bottom

static Voice *voiceOf(uint8_t c, uint8_t note) {
  for (int i = 0; i < voiceCount; i++) if (voices[i].channel == c && voices[i].note == note) return &voices[i];
  return nullptr;
}
static uint8_t lit[16][16];                                     // the notes that are on, a bit each: two voices can leave one note together
struct Walker { bool wanted, struck, on, apart; uint8_t channel, note; int from, steps; };   // see walkTo(). from: its start, over the chord's root. apart: it slid here, so where a chord has this note too it sounds twice
static Walker walkers[2], &bass = walkers[0], &lead = walkers[1];
static void sound(uint8_t c, int note, uint8_t velocity) {
  if (note < 0 || note > 127) return;
  for (Walker &w : walkers) if (w.channel == c && w.note == note) w.apart = false;   // struck again: one note for both
  lit[c][note / 8] |= 1 << note % 8;
  padSend(0x90 | c, note, velocity);
}
static bool latest;                                             // of the two, the one asked for last
static uint8_t chordRoot;                                       // of the chord struck last
static uint16_t chordMask;                                      // and its notes, a bit each from C
static bool sounds(uint8_t c, int note) {
  for (const Walker &w : walkers) if (w.on && w.channel == c && w.note == note) return true;
  for (int i = 0; i < voiceCount; i++) {
    const Voice &v = voices[i];
    if (v.channel == c && v.at() == note) return true;
  }
  return false;
}
static void hush(uint8_t c, int note) {   // once nothing else sounds as it
  if (bass.on && bass.apart && bass.channel == c && bass.note == note) {   // the bass slid onto it: two notes, of which the chord's ends
    bass.on = false;
    const bool shared = sounds(c, note);
    bass.on = true;
    if (!shared) { padDrop(c, note); bass.apart = false; }
    return;
  }
  if (note < 0 || note > 127 || !(lit[c][note / 8] >> note % 8 & 1) || sounds(c, note)) return;
  lit[c][note / 8] &= ~(1 << note % 8);
  padSend(0x80 | c, note, 0);
}

static int apart(uint8_t note, const uint8_t *list, int count) {
  int best = 127;
  for (int i = 0; i < count; i++) { const int d = note > list[i] ? note - list[i] : list[i] - note; if (d < best) best = d; }
  return best;
}

// Applies the voicing to a chord: from by.base to by.shift. False if MIDI's notes end before it does.
static bool voicing(const uint8_t *notes, Moved *const *by, int count) {
  for (int i = 0; i < count; i++) by[i]->shift = by[i]->base;
  for (int t = 0; t < (turn < 0 ? -turn : turn); t++) {
    int at = 0;
    for (int i = 1; i < count; i++) {
      const int a = notes[i] + by[i]->shift, b = notes[at] + by[at]->shift;
      if (turn > 0 ? a < b : a > b) at = i;
    }
    const int to = notes[at] + by[at]->shift + (turn > 0 ? 12 : -12);
    if (to < 0 || to > 127) return false;
    by[at]->shift += turn > 0 ? 12 : -12;
  }
  return true;
}

// The voicing has changed: moves what sounds, by the notes that differ.
static bool revoice(uint8_t c) {
  uint8_t notes[64]; int was[64]; Voice *of[64]; Moved *by[64]; int count = 0;
  for (int i = 0; i < voiceCount; i++) {
    Voice &v = voices[i];
    if (v.channel != c || v.sub) continue;
    notes[count] = v.note; was[count] = v.at(); of[count] = &v; by[count++] = &v.by;
    v.octaves = v.added ? stackOctaves() : 0;
  }
  if (!count) return false;
  const bool fits = voicing(notes, by, count);
  for (int i = 0; i < count; i++) {
    if (of[i]->at() != was[i]) hush(c, was[i]);
  }
  for (int i = 0; i < count; i++) {
    if (of[i]->at() != was[i]) sound(c, of[i]->at(), VELOCITY);
  }
  return fits;
}

// The scale a bass walks along under a chord, a bit per note from C: where the chord has a note from outside the scale
// (flipped, dominant, sus), it stands in for the scale's own. notes[0] is the chord's sub bass, an octave under its root.
static uint16_t scaleNotes(const uint8_t *notes = nullptr, int count = 0) {
  static const uint8_t insteadOf[12] = {0, 2, 1, 4, 3, 6, 7, 6, 7, 8, 11, 10};   // semitones over the chord's root
  uint16_t scale = 0, chord = 0;
  for (int s = 0; s < 12; s++) if (k0_scale_masks[k0_profile()->scale] >> s & 1) scale |= 1 << (s + k0_profile()->root) % 12;
  for (int i = 0; i < count; i++) chord |= 1 << notes[i] % 12;
  uint16_t to = scale | chord;
  for (int s = 1; s < 12; s++) {
    const uint16_t note = 1 << (notes ? notes[0] + s : 0) % 12, own = 1 << (notes ? notes[0] + insteadOf[s] : 0) % 12;
    if (chord & note && !(scale & note) && !(chord & own)) to &= ~own;
  }
  return to;
}
// The note so many steps along them from this one, or -1 past MIDI's ends.
static int walk(int note, int steps, uint16_t mask) {
  for (; steps; steps -= steps > 0 ? 1 : -1)
    do note += steps > 0 ? 1 : -1; while (note >= 0 && note <= 127 && !(mask >> note % 12 & 1));
  return note < 0 || note > 127 ? -1 : note;
}
// 0 held: a bass note of its own, an octave under the root of the chord struck last; - held: a lead, on the root above
// that chord. The knob walks them along the scale. They go on when the chord is let go, until their key is, and the next
// chord takes them to its own root. With the knob pressed, the bass slides from note to note.
static bool sliding;
static void walkTo(Walker &w, int to, bool again = false) {   // -1: off
  if (w.on && to == w.note && !again) return;
  const bool was = w.on;
  w.on = false;
  const bool shared = was && sounds(w.channel, w.note);
  if (sliding && was && to >= 0 && (!shared || w.apart)) {
    if (!shared) lit[w.channel][w.note / 8] &= ~(1 << w.note % 8);
    padSlide(w.channel, w.note, to);
    lit[w.channel][to / 8] |= 1 << to % 8;
    w.apart = sounds(w.channel, to);
    w.on = true;
    w.note = to;
    return;
  }
  if (shared && w.apart) padDrop(w.channel, w.note);
  else if (was) hush(w.channel, w.note);
  w.apart = false;
  if (to < 0) return;
  w.on = true;
  w.note = to;
  sound(w.channel = k0_profile()->channel - 1, to, VELOCITY);
}

// Plans the chord of a pad about to be pressed. Smooth: of its inversions that start within half an octave of the root
// in the octave set, the one whose notes move least. Without that limit a run of chords would wander off.
static void planChord(uint8_t pad) {
  uint8_t notes[K0_KEY_NOTES];
  const int count = k0_pad_notes(pad, notes), first = k0_chord_mods() >> CM_SUB & 1, size = count - first;
  planCount = 0;
  if (size < 2) return;
  chordRoot = notes[first];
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

// A key of the engine that more than one thing here can hold: a key of the numpad, the knob, the chord type.
static uint8_t holds[K0_KEYS];
static bool holding[K0_KEYS];    // by its own key of the numpad
static void engineKey(uint8_t slot, bool on, uint32_t ms) {
  if (on ? holds[slot]++ : !holds[slot] || --holds[slot]) return;
  endedCount = 0;
  k0_key(slot, on, ms);
  subKey = false;
}

static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < KEYS; i++) if (list[i] == k) return true; return false; }

// The engine's key for a key code. The top row and M1-M4 work the screen, so what shapes chords is on the row above
// 7 8 9 (Num / *, see setDominant() and shape()), and only while it is held (padBegin); 0 and - are walkTo(). The rest (dim, 11th, 13th, bass
// only) is on the knob or in the menu. The chords are on 1 to 9: a scale's seven, and the first two an octave up.
static bool isAbove(uint8_t k) { return morph && k >= PAD_ABOVE && k < PAD_ABOVE + PAD_MORPHS - PAD_COUNT; }
static bool isPad(uint8_t k) { return (k >= KEY_1 && k < KEY_1 + PAD_COUNT) || isAbove(k); }
static int padOf(uint8_t k) { return isAbove(k) ? PAD_COUNT + k - PAD_ABOVE : k - KEY_1; }
static uint8_t slotOf(uint8_t k) {
  static const uint8_t pads[PAD_MORPHS] = {S_P1, S_P2, S_P3, S_P4, S_P5, S_P6, S_P7, S_P8, S_P9, S_M1, S_M2, S_M3};   // the last three: free here
  return isPad(k) ? pads[padOf(k)] : K0_NO_SLOT;
}

// / * and -: sus, the 7th and the 9th. They add it to the chord, or take it out where the chord type (M1
// and the knob) or the bend has it already: a key that does nothing seems broken. So the engine gets the type without its
// 7th and 9th, and those as its own keys held.
static uint8_t type;                                      // the chord type set, as PAD_CHORD
static bool set7, set9;                                   // PAD_7, PAD_9
static bool numDown;                                      // Num: see setDominant
static uint8_t typeNow() { return numDown ? (uint8_t)CH_DOM7 : type; }
static bool susDown, seventhDown;              // the keys
static bool morphSus;                                     // the chord on a key of Morph is a sus4: see enrich
static bool without7;                                     // held, it takes it out
static int bend;                                          // see setBend
static bool shaped[5];                                    // what this holds of the engine's sus, 7th, 9th, 11th and 13th
static bool has7() { const uint8_t t = typeNow(); return set7 || bend > 0 || t == CH_SEVENTH || t == CH_NINTH || t == CH_MAJ7 || t == CH_MIN7 || t == CH_DOM7; }
static bool has9() { const uint8_t t = typeNow(); return set9 || bend > 1 || t == CH_NINTH || t == CH_ADD9; }
static void follow() {   // the chords held change to what their keys would play now, by the notes that differ
  endedCount = 0;
  for (int i = 0; i < 2; i++) k0_run({ACT_CHORD_MOD, 0, CM_BASS, 0});   // on and off
}
static void shape() {
  static const uint8_t slots[5] = {S_TAB, S_NUM, S_SLASH, S_STAR, S_MINUS};
  const uint8_t type = typeNow();
  const bool sus = type == CH_SUS2 || type == CH_SUS4;
  const bool seventh = seventhDown ? stackAt || !without7 : has7();
  const bool want[5] = {(susDown || morphSus) && !sus, seventh && !(numDown && !susDown),   // the engine's dominant chord has its own
                        has9() || stack(), stack() == 2, stack() == 3};   // a 13th without the 11th, which would clash with the 3rd
  uint8_t plain = type;
  if (type == CH_SEVENTH || type == CH_NINTH || type == CH_ADD9 || (sus && susDown)) plain = CH_TRIAD;
  if (type == CH_MAJ7 || (type == CH_DOM7 && !seventh)) plain = CH_MAJOR;
  if (type == CH_MIN7) plain = CH_MINOR;
  for (int i = 0; i < 5; i++) if (shaped[i] && !want[i]) engineKey(slots[i], shaped[i] = false, now_ms);
  if (k0_profile()->chord != plain) {
    k0_profile()->chord = plain;
    follow();
  }
  for (int i = 4; i >= 0; i--) if (want[i] && !shaped[i]) engineKey(slots[i], shaped[i] = true, now_ms);
}

// Enter flips a chord: major becomes minor, anything else major. Which one depends on the pad, so the engine's own
// major or minor key is pressed for it when a pad is.
static bool enterDown, flipBent;   // by Enter, by the knob
static bool flipping() { return (enterDown || flipBent) && !numDown; }
static uint8_t flipSlot = K0_NO_SLOT, flipBase, lastPad = 0xFF, lastPadKey;   // flipBase: the quality set in the menu
static void flipOff(uint32_t ms) { if (flipSlot != K0_NO_SLOT) engineKey(flipSlot, false, ms); flipSlot = K0_NO_SLOT; }
static bool majorThird(uint8_t pad) {
  if (flipBase == 1 || flipBase == 2 || flipBase == 5) return flipBase == 1;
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
static void flipHeld(uint32_t ms) {
  if (!flipping()) { flipOff(ms); return; }
  if (lastPad != 0xFF) flip(lastPad, ms);
}
static void look();
static void namePads();
static void setPartner(bool on, uint32_t ms) {
  if (partner == on) return;
  partner = on;
  stepped = K0_SCALES;
  useScale();
  follow();
  flipHeld(ms);
}
bool padScaleStep(int by, uint32_t ms) {
  if (!partner) return false;
  now_ms = ms;
  for (; by; by -= by > 0 ? 1 : -1) if (!stepScale(by > 0 ? 1 : -1)) break; else useScale();
  follow();
  flipHeld(ms);
  look();
  namePads();
  return true;
}
bool padKeyStep(int by, uint32_t ms) {
  if (!partner) return false;
  now_ms = ms;
  k0_profile_t *p = k0_profile();
  static const uint8_t semitones[] = {7, 1, 4};   // fifths, semitones, thirds
  if (keyChange < sizeof semitones) by *= semitones[keyChange];
  else if (const Relative to = RELATIVES[ownScale]; by % 2 && to.up) { ownScale = to.scale; by = to.up; }   // there, or back again
  else by = 0;
  p->root = ((p->root + by) % 12 + 12) % 12;   // within the octave set: the pitch does not wander off
  stepped = ownScale;                          // heard in the scale that stays, not in its partner
  useScale();
  follow();
  flipHeld(ms);
  look();
  namePads();
  return true;
}
static void setBend(int to, uint32_t ms) {
  static const uint8_t keys[][3] = {{S_BKSP}, {}, {S_TAB}, {}, {}, {}, {S_MINUS}};   // the 7th and 9th: shape() is 1: 0 is no key here
  static_assert(S_KNOB_PRESS == 0, "0 is taken for none");
  if (to < (numDown ? 0 : -3) || to > 3 || to == bend) return;
  const uint8_t *was = keys[bend + 3], *now = keys[to + 3];
  bend = to;
  shape();
  if (to == -2) { flipBent = true; flipHeld(ms); }
  for (int i = 0; i < 3; i++) if (now[i] && now[i] != was[i]) engineKey(now[i], true, ms);
  for (int i = 0; i < 3; i++) if (was[i] && now[i] != was[i]) engineKey(was[i], false, ms);
  if (to != -2 && flipBent) { flipBent = false; flipHeld(ms); }
}

// A chord on a key of Morph made richer, as the knob would, until it is let go.
static void enrich(int by, uint8_t pad, uint32_t ms) {
  if (bend || !by) return;
  uint8_t steps[12]; int n = 0;
  for (int s = 0; s < 12; s++) if (k0_scale_masks[k0_profile()->scale] >> s & 1) steps[n++] = s;
  const auto over = [&](int more) { const int at = pad % n + more; return 12 * (at / n) + steps[at % n] - steps[pad % n]; };   // semitones over its root
  const bool grates = by > 1 && over(1) == 1;                       // its 9th would
  morphSus = grates && over(3) == 5 && over(4) == 7 && over(6) == 10;   // where the scale has no such 7sus4: just the 7th, as Bm7b5
  setBend(by > 1 ? (grates ? 1 : 2) : has7() ? 2 : 1, ms);
}
static void plain(uint32_t ms) { morphSus = false; if (bend) setBend(0, ms); else shape(); }

// Num makes any chord a dominant 7th: the engine's own, with no quality set in the menu or by Enter over it.
// (The engine's major quality with a 7th is a major 7th.)
static uint8_t baseQuality;   // the menu's, meanwhile
static void set(int what, int value);
static void setDominant(bool on, uint32_t ms) {
  if (numDown == on) return;
  if (on) {   // the quality goes last, so that nothing between sounds
    if (bend < 0) setBend(0, ms);
    numDown = true;
    shape();
    flipHeld(ms);
    numDown = false; baseQuality = padGet(PAD_QUALITY); set(PAD_QUALITY, 0); numDown = true;
  } else {
    numDown = false;
    set(PAD_QUALITY, baseQuality);
    shape();
    flipHeld(ms);
  }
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
  const bool flat5 = !strncmp(sus, "sus", 3) && h(6) && !h(7);   // B E F: sus4 on a scale step without a perfect 5th
  if (seventh) snprintf(to, size, "%s%s%s%s%s%s", root, third, h(11) ? "maj" : "", top, sus, (dim && h(10)) || flat5 ? "b5" : "");
  else if (*top != '7') snprintf(to, size, "%s%s%sadd%s", root, third, sus, top);
  else snprintf(to, size, "%s%s%s%s", root, third, sus, flat5 ? "b5" : "");
}
// The bass and the lead as the chord has them now. notes: the chord's; root: which of them is its root.
static void walkersFollow(const uint8_t *notes, int count, int root) {
  const uint16_t mask = scaleNotes(notes, count);
  chordRoot = notes[root];
  chordMask = 0;
  for (int i = 0; i < count; i++) chordMask |= 1 << notes[i] % 12;
  for (Walker &w : walkers) {
    if (!w.wanted) continue;
    if (w.struck) {
      w.from = -12;
      if (&w == &lead) {   // over the chord as it sounds
        int top = 0;
        for (int i = 0; i < count; i++) if (const Voice *v = voiceOf(k0_profile()->channel - 1, notes[i]); v && v->at() > top) top = v->at();
        for (w.from = 12; chordRoot + w.from <= top; ) w.from += 12;
      }
    }
    const int from = chordRoot + w.from;
    walkTo(w, from < 0 || from > 127 ? -1 : walk(from, w.steps, mask), w.struck);
    w.struck = false;
  }
}
static void look() {
  if (!chords || lastPad == 0xFF) return;
  const int count = k0_pad_notes(lastPad, last), first = count > 1 ? k0_chord_mods() >> CM_SUB & 1 : 0;
  nameOf(last + first, count - first, name, sizeof name);
  walkersFollow(last, count, first);
  if (bass.on && (bass.note - last[first]) % 12) {   // C/E
    const size_t n = strlen(name);
    snprintf(name + n, sizeof name - n, "/%s", NAMES[bass.note % 12]);
  }
  for (int i = 0; i < count; i++) if (const Voice *v = voiceOf(k0_profile()->channel - 1, last[i])) last[i] = v->at() < 0 ? 0 : v->at() > 127 ? 127 : v->at();
  lastCount = count;
  for (const Walker &w : walkers) if (w.on && lastCount < K0_KEY_NOTES) last[lastCount++] = w.note;
  for (int i = 1; i < lastCount; i++)   // from the lowest up, to be read
    for (int j = i; j && last[j] < last[j - 1]; j--) { const uint8_t t = last[j]; last[j] = last[j - 1]; last[j - 1] = t; }
}
const char *padChord() { return chords ? name : ""; }

static bool padHeld() { for (uint8_t k : down) if (isPad(k)) return true; return false; }

// The names on the keys, as they are with nothing held.
static char padNames[PAD_MORPHS][12];
static void namePads() {
  if (bend || enterDown || numDown || susDown || seventhDown || padHeld()) return;
  flipBase = padGet(PAD_QUALITY);
  for (int i = 0; i < PAD_MORPHS; i++) {
    if (i >= PAD_COUNT && !morph) { *padNames[i] = 0; continue; }
    if (richAt(i)) { plain(now_ms); enrich(richAt(i), chordAt(i), now_ms); }
    uint8_t notes[K0_KEY_NOTES];
    const int count = k0_pad_notes(chordAt(i), notes), first = count > 1 ? k0_chord_mods() >> CM_SUB & 1 : 0;
    nameOf(notes + first, count - first, padNames[i], sizeof padNames[i]);
  }
  if (morph) plain(now_ms);
}
const char *padName(int i) { return i >= 0 && i < PAD_MORPHS ? padNames[i] : ""; }

bool padBend(int by, bool pressed, uint32_t ms) {
  if (slicing()) return false;
  const bool stacks = seventhDown && !pressed;
  if (!chords || (!padHeld() && !stacks)) return false;
  now_ms = ms;
  if (stacks) {
    static const uint8_t highest[4] = {11, 14, 18, 21};
    for (const int one = by > 0 ? 1 : -1; by; by -= one) {   // as far as it is of use: not into the mud, not to a whistle
      const int to = stackAt + one, octaves = 12 * (to >> 2);
      if (one < 0 ? to < 0 && chordRoot + 10 + octaves < 36 : to > 3 && chordRoot + highest[to & 3] + octaves > 103) break;
      stackAt = to;
    }
    shape();
    flipHeld(ms);
    revoice(k0_profile()->channel - 1);
    look();
    return true;
  }
  if (pressed) setBend(bend + by, ms);
  else for (; by; by -= by > 0 ? 1 : -1) {   // no limit but MIDI's lowest and highest note
    const int was = turn;
    turn += by > 0 ? 1 : -1;
    if (!revoice(k0_profile()->channel - 1)) { turn = was; revoice(k0_profile()->channel - 1); break; }
  }
  look();
  return true;
}
// The chord is let go: the joystick springs back.
static void spring(uint32_t ms) { if (!padHeld()) { plain(ms); turn = 0; } }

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

bool padWalk(int by, bool pressed, uint32_t ms) {
  if (slicing()) return false;
  const bool zero = in(down, KEY_0), both = bass.wanted && lead.wanted;
  if (pressed ? !zero && !lead.on : !zero && !lead.on) return false;
  now_ms = ms;
  const int one = by > 0 ? 1 : -1;
  if (!chords) {
    for (; by && single[9].on; by -= one) {
      const int to = walk(single[9].note, one, scaleNotes());
      if (to < 0) break;
      bool shared = false;
      for (int i = 0; i < 9; i++) shared |= single[i].on && single[i].channel == single[9].channel && (single[i].note == single[9].note || single[i].note == to);
      if (pressed && !shared) padSlide(single[9].channel, single[9].note, to);
      else { singleOff(9); padSend(0x90 | single[9].channel, to, VELOCITY); }
      single[9].note = to; single[9].on = true;
      last[0] = to; lastCount = 1;
    }
    return true;
  }
  Walker &w = both ? walkers[latest ^ pressed] : lead.wanted ? lead : bass;
  const uint16_t stops = pressed && &w == &lead && !both ? chordMask : 0xFFF;   // the lead alone, pressed: only the chord's notes
  if (!w.on) return true;
  sliding = pressed && !both && &w == &bass;
  if (lastPad != 0xFF) {
    uint8_t notes[K0_KEY_NOTES];
    const uint16_t mask = scaleNotes(notes, k0_pad_notes(lastPad, notes));
    for (; by; by -= one) {
      int steps = w.steps, to;
      do to = walk(chordRoot + w.from, steps += one, mask); while (to >= 0 && !(stops >> to % 12 & 1));
      if (to < 0) break;
      w.steps = steps;
      look();
    }
    return sliding = false, true;
  }
  for (; by; by -= one) if (const int to = walk(w.note, one, stops == 0xFFF ? scaleNotes() : stops); to >= 0) walkTo(w, to); else break;   // the chord is gone
  sliding = false;
  snprintf(name, sizeof name, "%s", NAMES[w.note % 12]);
  lastCount = 0;
  for (const Walker &o : walkers) if (o.on) last[lastCount++] = o.note;
  return true;
}
static void sliceSilence();
void padSilence() {
  sliceSilence();
  for (int i = 0; i < 10; i++) singleOff(i);
  for (Walker &w : walkers) { w.wanted = false; walkTo(w, -1); }
  k0_release_all();
  for (uint8_t slot = 0; slot < K0_KEYS; slot++) k0_key(slot, false, 0);   // keys still down count for nothing now
  memset(holds, 0, sizeof holds);
  memset(holding, 0, sizeof holding);
  memset(shaped, 0, sizeof shaped);
  flipSlot = K0_NO_SLOT;
  flipBent = susDown = seventhDown = partner = false;
  stepped = K0_SCALES;
  useScale();
  bend = turn = stackAt = 0;
  morphSus = false;
  shape();
}

static bool *shaper(uint8_t k) { return k == KEY_SUS ? &susDown : k == KEY_SEVENTH ? &seventhDown : nullptr; }

// ---- slices ----
// The Drum synth on the keys, as DRUM_NAMES counts: 1-9, then 0 . Enter + (sliceKey): 1 kick 2 snare 3 clap, 4 and 5 the hats 6 rim, 7-9 the toms.
static const uint8_t DRUM_KEYS[] = {0, 2, 3, 6, 10, 1, 5, 7, 9, 0, 8, 11, 4};
static struct { int first, count, page, last = -1; bool drums; struct { uint8_t key, note, channel; } held[KEYS]; } slices;
static bool slicing() { return slices.count; }
static int sliceKey(uint8_t k) {
  static const uint8_t REST[] = {KEY_0, KEY_MODE, KEY_ENTER, KEY_PLUS, KEY_LEAD, KEY_SEVENTH, KEY_SUS};
  if (k >= KEY_1 && k < KEY_0) return k - KEY_1;
  for (int i = 0; i < 7; i++) if (k == REST[i]) return 9 + i;
  return -1;
}
static void slicePress(uint8_t k, uint8_t channel) {
  if (k == KEY_NUM) { slices.page = slices.page + SLICE_KEYS < slices.count ? slices.page + SLICE_KEYS : 0; return; }
  const int i = sliceKey(k), n = !slices.drums ? slices.page + i : i >= 0 && i < (int)sizeof DRUM_KEYS ? DRUM_KEYS[i] : slices.count;
  if (i < 0 || n >= slices.count || slices.first + n > 127) return;
  for (auto &h : slices.held) if (!h.key) {
    h = {k, (uint8_t)(slices.first + n), channel};
    slices.last = n;
    last[0] = h.note; lastCount = 1;
    padSend(0x90 | channel, h.note, VELOCITY);
    return;
  }
}
static bool sliceRelease(uint8_t k) {
  for (auto &h : slices.held) if (h.key == k) {
    h.key = 0;
    for (auto &o : slices.held) if (o.key && o.note == h.note && o.channel == h.channel) return true;   // the same slice from another page
    padSend(0x80 | h.channel, h.note, 0);
    return true;
  }
  return false;
}
void padSlices(int first, int count, bool drums) {
  if (count && slices.count && first == slices.first && drums == slices.drums) { slices.count = count; if (slices.page >= count) slices.page = 0; if (slices.last >= count) slices.last = -1; return; }
  if (!count && !slices.count) return;
  padSilence();
  modeDown = false;
  slices.drums = drums; slices.first = first; slices.count = count; slices.page = 0; slices.last = -1;
}
static void sliceSilence() { for (auto &h : slices.held) if (h.key) sliceRelease(h.key); }
int padSlicePage() { return slices.page; }
int padSliceLast() { return slices.last; }

static void press(uint8_t k, uint8_t channel, uint32_t ms) {
  if (slices.count) { slicePress(k, channel); return; }
  if (k == KEY_MODE) { modeDown = true; modeDone = false; modeAt = ms; return; }
  if (k == KEY_PLUS) { setPartner(true, ms); return; }
  if (!chords) {
    if (k >= KEY_1 && k <= KEY_0) singleOn(k - KEY_1, channel);
    return;
  }
  if (k == KEY_ENTER) { enterDown = true; flipHeld(ms); return; }
  if (k == KEY_0 || k == KEY_LEAD) {
    latest = k == KEY_LEAD;
    Walker &w = walkers[latest];
    for (uint8_t held : down) if (lastPad == 0xFF && isPad(held)) { lastPad = k0_profile()->slots[slotOf(held)].tap.a; lastPadKey = held; }
    w.wanted = w.struck = true;
    w.steps = 0;
    if (lastPad == 0xFF && walkers[!latest].on) walkTo(w, chordRoot + (latest ? 12 : -12));   // no chord, but the other one still sounds
    return;
  }
  if (k == KEY_NUM) { setDominant(true, ms); return; }
  if (bool *key = shaper(k)) {
    if (key == &seventhDown) without7 = has7();
    if (key == &seventhDown) stackAt = 0;
    *key = true;
    shape();
    return;
  }
  const uint8_t slot = slotOf(k);
  if (slot == K0_NO_SLOT || holding[slot]) return;
  holding[slot] = true;
  const bool pad = isPad(k);
  if (pad) {
    k0_profile()->slots[slot].tap.a = lastPad = struck = chordAt(padOf(k));
    lastPadKey = k;
    enrich(richAt(padOf(k)), lastPad, ms);
    for (Walker &w : walkers) { w.struck = true; w.steps = 0; }
    if (flipping()) flip(lastPad, ms);
  }
  k0_profile()->channel = channel + 1;
  if (pad) { planChord(lastPad); subKey = !planCount; }   // a lone bass note is not moved either
  engineKey(slot, true, ms);
  planCount = 0;
}

static void release(uint8_t k, uint32_t ms) {
  if (sliceRelease(k)) return;
  if (k == KEY_MODE) { modeDown = false; return; }   // a tap does nothing
  if (k == KEY_PLUS) { setPartner(false, ms); return; }
  if (k == KEY_ENTER) { enterDown = false; flipHeld(ms); return; }
  if (k == KEY_NUM) { setDominant(false, ms); return; }
  if (bool *key = shaper(k)) { *key = false; const bool moved = key == &seventhDown && stackAt >> 2; if (key == &seventhDown) stackAt = 0; shape(); if (moved) revoice(k0_profile()->channel - 1); return; }
  if (k == lastPadKey) lastPad = 0xFF;
  if (k >= KEY_1 && k <= KEY_0) singleOff(k - KEY_1);
  if (k == KEY_0 || k == KEY_LEAD) { Walker &w = walkers[k == KEY_LEAD]; w.wanted = false; walkTo(w, -1); }
  if (const uint8_t slot = slotOf(k); slot != K0_NO_SLOT && holding[slot]) { holding[slot] = false; engineKey(slot, false, ms); }
}

void padBegin() {
  k0_init();
  memcpy(partners, PARTNERS, sizeof partners);
  k0_select_profile(LAY_CHORD);   // the factory's chord profile
  k0_profile()->velocity = VELOCITY;
  for (uint8_t slot : {S_M1, S_M2, S_M3}) { k0_profile()->slots[slot] = {}; k0_profile()->slots[slot].tap.type = ACT_PAD; }
  k0_profile()->hold_10ms = 0;    // no tap leaves a chord key on
  chords = false;
  *name = 0;
  type = k0_profile()->chord;
  set7 = set9 = false;
  shape();
  ownScale = k0_profile()->scale;
  smooth = false;
  keyChange = 0;
  beforeCount = 0;
  morph = false;
  morphKeys = MORPH_TOP;
  goHome();
  namePads();
}

void padKeys(const uint8_t *now, uint8_t channel, uint32_t ms) {
  for (int i = 0; i < KEYS; i++) if (now[i] == 1) return;   // more keys than it can say: wait for a real list
  now_ms = ms;
  uint8_t was[KEYS];
  memcpy(was, down, KEYS);
  memcpy(down, now, KEYS);
  for (int pads = 1; pads >= 0; pads--)   // a chord goes before what shapes it: let go together, it must not change first
    for (int i = 0; i < KEYS; i++) if (was[i] && !in(now, was[i]) && isPad(was[i]) == (pads == 1)) release(was[i], ms);
  bool still = false;   // a number key that goes on: the keys stay where they are
  for (uint8_t k : was) still |= isPad(k) && in(now, k);
  if (!still) centre = struck;
  for (int pads = 0; pads < 2; pads++)   // what shapes a chord goes before the chord
    for (int i = 0; i < KEYS; i++)
      if (now[i] && !in(was, now[i]) && isPad(now[i]) == (pads == 1)) press(now[i], channel, ms);
  spring(ms);
  look();
  namePads();
}

void padTick(uint32_t ms) {
  now_ms = ms;
  if (!modeDown || modeDone || (int32_t)(ms - modeAt) < (int32_t)HOLD_MS) return;   // a press can be later than ms: another task's clock
  modeDone = true;
  padSet(PAD_CHORDS, !chords);
}


void padRelease() {
  padSilence();
  memset(down, 0, sizeof down);
  modeDown = enterDown = false;
  setDominant(false, now_ms);
  lastPad = 0xFF;
}

int padTone() {
  uint8_t notes[K0_KEY_NOTES];
  const bool chord = chords && lastPad != 0xFF;
  const int count = chord ? k0_pad_notes(lastPad, notes) : 0, first = count > 1 ? k0_chord_mods() >> CM_SUB & 1 : 0;
  if (count > first) notes[0] = notes[first];   // its root, for scaleNotes()
  const uint16_t mask = scaleNotes(count ? notes : nullptr, count);
  const auto has = [&](int s) { return mask >> (s + k0_profile()->root) % 12 & 1; };
  int sum = 0;   // where the notes stand in the circle of fifths from the root: Lydian 21, major 14, Dorian 0, Locrian -21
  for (int s = 1; s < 12; s++) {
    int fifths = 7 * s % 12;
    if (fifths > 6 || (s == 6 && (!has(7) || has(5)))) fifths -= 12;   // a sharp 4th only beside a 5th and with no 4th
    if (has(s)) sum += fifths;
  }
  const int tone = PAD_TONE_MAX / 2 + (int)lroundf(sum / 3.5f) + (chord ? bend : 0);
  return tone < 0 ? 0 : tone > PAD_TONE_MAX ? PAD_TONE_MAX : tone;
}

int padGet(int what) {
  if (what >= PAD_PARTNER && what < PAD_PARTNER + K0_SCALES) { const uint8_t to = partners[what - PAD_PARTNER]; return to < K0_SCALES ? to + 1 : 0; }
  const k0_profile_t *p = k0_profile();
  const uint16_t on = k0_chord_mods();
  switch (what) {
    case PAD_SCALE: return ownScale;
    case PAD_SMOOTH: return smooth;
    case PAD_KEY_CHANGE: return keyChange;
    case PAD_MORPH: return morph;
    case PAD_MORPH_KEYS: return morphKeys;
    case PAD_ROOT: return p->root;
    case PAD_OCTAVE: return p->octave + 1;
    case PAD_CHORD: return type;
    case PAD_7: return set7;
    case PAD_9: return set9;
    case PAD_CHORDS: return chords;
    case PAD_QUALITY: return numDown ? baseQuality : on & 1 << CM_MAJOR ? 1 : on & 1 << CM_MINOR ? 2 : on & 1 << CM_DIM ? 5 : !(on & 1 << CM_SUS) ? 0 : on & K0_MOD_SUS2 ? 4 : 3;
  }
  return what >= PAD_7 && what <= PAD_BASS ? on >> (CM_SEVENTH + what - PAD_7) & 1 : 0;
}

static void set(int what, int value) {
  static const uint8_t most[] = {K0_SCALES - 1, 11, 9, K0_CHORDS - 1, 1, 5, 1, 1, 1, 1, 1, 1, 1, 3, 1, MORPH_WAYS - 1};
  if (what >= PAD_PARTNER && what < PAD_PARTNER + K0_SCALES && value >= 0 && value <= K0_SCALES) { partners[what - PAD_PARTNER] = value ? value - 1 : K0_SCALES; return; }
  if (what < 0 || what > PAD_MORPH_KEYS || value < 0 || value > most[what]) return;
  k0_profile_t *p = k0_profile();
  if (what == PAD_QUALITY && numDown) { baseQuality = value; return; }
  switch (what) {
    case PAD_SCALE: ownScale = value; useScale(); goHome(); return;
    case PAD_KEY_CHANGE: keyChange = value; return;
    case PAD_MORPH:
      if (morph == (value == 1)) return;
      if (value && !chords) set(PAD_CHORDS, 1);
      padSilence();
      morph = value; goHome();
      return;
    case PAD_MORPH_KEYS: morphKeys = value; goHome(); return;
    case PAD_SMOOTH: smooth = value; beforeCount = 0; return;
    case PAD_ROOT: p->root = value; goHome(); return;
    case PAD_OCTAVE: p->octave = value - 1; return;
    case PAD_CHORD: type = value; shape(); return;
    case PAD_7: set7 = value; shape(); return;
    case PAD_9: set9 = value; shape(); return;
    case PAD_CHORDS: set(PAD_MORPH, 0); if (chords != (value == 1)) { padSilence(); chords = value; lastCount = beforeCount = 0; *name = 0; } return;
  }
  // The engine only knows taps of the shaping keys (sus: sus4, sus2, off). A key held down wins: give up then.
  static const uint8_t keys[] = {0, CM_MAJOR, CM_MINOR, CM_SUS, CM_SUS, CM_DIM};
  endedCount = 0;
  subKey = what == PAD_SUB;
  for (int i = 0; i < 3 && padGet(what) != value; i++)
    k0_run({ACT_CHORD_MOD, 0, what == PAD_QUALITY ? keys[value ? value : padGet(what)] : (uint8_t)(CM_SEVENTH + what - PAD_7), 0});
  subKey = false;
}

void padSet(int what, int value) { set(what, value); if (padHeld()) look(); namePads(); }

void padText(char *to, int size) {
  if (slices.count && slices.drums) { snprintf(to, size, "Drums"); return; }
  if (slices.count) { snprintf(to, size, "Slices %d-%d of %d", slices.page + 1, slices.page + SLICE_KEYS < slices.count ? slices.page + SLICE_KEYS : slices.count, slices.count); return; }
  const uint8_t t = typeNow();
  int n = snprintf(to, size, "%s %s | %s", NAMES[k0_profile()->root], SCALES[k0_profile()->scale], chords ? CHORDS[t] : "Notes");
  if (morph && n < size) n += snprintf(to + n, size - n, " Morph");
  if (!chords) return;
  auto add = [&](const char *what) { if (n < size) n += snprintf(to + n, size - n, " %s", what); };
  static const char *const mods[K0_CHORD_MODS] = {"major", "minor", "sus4", "dim", "", "", "+11", "+13", "sub", "bass"};
  const uint16_t on = k0_chord_mods();
  for (int i = CM_MAJOR; i <= CM_DIM; i++) if (on & 1 << i) add(i == CM_SUS && on & K0_MOD_SUS2 ? "sus2" : mods[i]);
  const bool own7 = t == CH_SEVENTH || t == CH_NINTH || t == CH_MAJ7 || t == CH_MIN7 || t == CH_DOM7, own9 = t == CH_NINTH || t == CH_ADD9;
  const bool now7 = seventhDown ? stackAt || !without7 : has7(), now9 = has9() || stack();
  if (now7 != own7) add(now7 ? "+7" : "no 7");
  if (now9 != own9) add(now9 ? "+9" : "no 9");
  for (int i = CM_NINTH + 1; i < K0_CHORD_MODS; i++) if (on & 1 << i) add(mods[i]);
  if (bass.on) add("bass");
  if (lead.on) add("lead");
}
void padNotes(char *to, int size) {
  int n = 0;
  *to = 0;
  for (int i = 0; i < lastCount && n < size; i++) n += snprintf(to + n, size - n, "%s%s%d", i ? " " : "", NAMES[last[i] % 12], last[i] / 12 - 1);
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
    const bool added = !sub && n >= chordRoot + 9;
    voices[voiceCount] = {c, n, sub ? Moved{0, 0} : moveOf(c, n), sub, added, added ? stackOctaves() : (int8_t)0};
    v = &voices[voiceCount++];
  }
  sound(c, v->at(), velocity);
}
void k0_port_note_off(uint8_t c, uint8_t n) {
  Voice *v = voiceOf(--c, n);
  if (!v) return;
  const Voice was = *v;
  *v = voices[--voiceCount];
  if (!was.sub && endedCount < K0_KEY_NOTES) ended[endedCount++] = {n, was.by};
  hush(c, was.at());
}
void k0_port_cc(uint8_t, uint8_t, uint8_t) {}
void k0_port_program(uint8_t, uint8_t) {}
void k0_port_transport(uint8_t) {}
void k0_port_numpad(void) {}
void k0_port_read(uint16_t, void *data, uint16_t size) { memset(data, 0xFF, size); }
void k0_port_write(uint16_t, const void *, uint16_t) {}
void k0_port_storage_new(void) {}
}
