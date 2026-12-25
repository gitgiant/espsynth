// The number keys' notes and chords, on this computer: sh tools/one_board/full/padplay_test.sh
#include "padplay.h"
#include "k0_names.h"
extern "C" const uint16_t k0_scale_masks[];
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

static std::string got;
static int sounding[16][128], checks, failed;
void padSend(uint8_t a, uint8_t b, uint8_t c) {
  const bool on = (a & 0xF0) == 0x90;
  got += (on ? "+" : "-") + std::to_string(b) + " ";
  // Struck again while another chord holds it is right (one release ends it); a release of nothing is not.
  int &n = sounding[a & 15][b];
  if (n > 1 && !on) { failed++; printf("FAIL both notes on %d end\n", b); }
  if (!on && !n) { failed++; printf("FAIL note %d let go but not sounding\n", b); }
  n = on;
}
void padSlide(uint8_t c, uint8_t from, uint8_t to) {
  got += "~" + std::to_string(from) + ">" + std::to_string(to) + " ";
  if (!sounding[c][from]) { failed++; printf("FAIL note %d slides but is not sounding\n", from); }
  sounding[c][from]--; sounding[c][to]++;   // the engine moves one voice, so there can be two on a note
}
void padDrop(uint8_t c, uint8_t note) {
  got += "/" + std::to_string(note) + " ";
  if (sounding[c][note] < 2) { failed++; printf("FAIL note %d dropped, but not two\n", note); }
  sounding[c][note]--;
}
static uint32_t t = 1000;
static uint8_t channel = 0;
static void keys(std::initializer_list<uint8_t> k, int ms = 50) {
  uint8_t r[6] = {}; int i = 0;
  for (uint8_t x : k) r[i++] = x;
  padKeys(r, channel, t);
  for (int j = 0; j < ms; j += 10) padTick(t += 10);
}
static void is(const char *what, const char *want) {
  checks++;
  if (got != want) { failed++; printf("FAIL %s\n  want %s\n  got  %s\n", what, want, got.c_str()); }
  got = "";
}
static void text(const char *want) { char b[96], n[64]; padText(b, sizeof b); padNotes(n, sizeof n); got = std::string(b) + " | " + n; is("text", want); }
static void silent(const char *what) {
  checks++;
  for (auto &c : sounding) for (int n : c) if (n) { failed++; printf("FAIL %s: a note is left\n", what); return; }
}
enum : uint8_t { ESC = 0x29, BKSP, TAB, DEL = 0x4C, NUM = 0x53, SLASH, STAR, MINUS, PLUS, ENTER, K1, K2, K3, K4, K5, K6, K7, K8, K9, K0, DOT };

static void is_other(bool want, int s) {   // whether the text names a partner scale
  char b[96]; padText(b, sizeof b); checks++;
  if ((std::string(b).find("C " + std::string(SCALES[s]) + " |") != 0) != want) { failed++; printf("FAIL partner: %s\n", b); }
}
int main() {
  padBegin();
  keys({K1}); keys({K1, K3}); keys({K3}); keys({}); is("single notes as before", "+60 +64 -60 -64 ");
  keys({K0}); keys({}); is("0 is a note", "+59 -59 ");
  keys({ESC}); keys({}); keys({DEL}); keys({}); is("the other keys play nothing", "");
  keys({K1}); keys({K1, DOT}, 600); keys({K1}); keys({}); is("holding . stops what sounds", "+60 -60 ");
  text("C Major | Triad | ");
  keys({DOT}, 600); keys({}); keys({PLUS}); keys({PLUS, K3}, 600); is("notes, + held: the partner scale", "+63 "); text("C Minor | Notes | D#4"); keys({K3}); keys({}); is("the note is let go", "-63 "); keys({DOT}, 600); keys({}); got = "";
  keys({K1}); is("I", "+48 +52 +55 "); keys({}); is("I off", "-48 -52 -55 ");
  keys({K2}); keys({}); is("ii", "+50 +53 +57 -50 -53 -57 ");
  keys({K1}); keys({K1, K3}); keys({K3}); keys({}); silent("chords sharing notes"); got = "";
  keys({STAR, K1}); is("a 7th in the same report", "+48 +52 +55 +59 "); keys({STAR}, 300); keys({}); got = "";
  keys({K1}); is("held 7th is gone again", "+48 +52 +55 "); keys({}); got = "";
  for (uint8_t k : {NUM, SLASH, STAR, MINUS, K0, ENTER, PLUS, ESC, DEL, TAB, BKSP}) { keys({k}); keys({}); }
  keys({K1}); is("no tap leaves anything on", "+48 +52 +55 "); keys({}); got = "";
  keys({K1}); got = ""; keys({K1, ENTER}, 300); is("flip: minor while it sounds", "-52 +51 "); keys({K1}); is("and back", "-51 +52 "); keys({}); got = "";
  keys({ENTER, K2}); is("flip on ii: major", "+50 +54 +57 "); keys({ENTER}); keys({ENTER, K1}); got = ""; keys({}); got = "";
  keys({ENTER}); keys({ENTER, K1}); is("flip, next pad: minor", "+48 +51 +55 "); keys({}); got = "";
  keys({ENTER}); keys({ENTER, K2}); is("Enter first, then ii: major", "+50 +54 +57 "); keys({ENTER}); keys({ENTER, K1}); got = ""; keys({}); keys({K1}); is("let go together: ends as it is, and not flipped after", "-48 -51 -55 +48 +52 +55 "); keys({}); got = "";
  keys({K1}); got = ""; keys({K1, PLUS}, 900); is("+ with a chord: C minor", "-52 +51 "); text("C Minor | Triad | C3 D#3 G3");
  keys({K2, PLUS}); is("the next chord too", "-48 -51 -55 +50 +53 +56 "); keys({K2}); is("let go: major again", "-56 +57 "); keys({}); got = "";
  keys({PLUS}, 100); keys({PLUS, K6}, 900); is("+ just before the chord", "+56 +60 +63 "); keys({PLUS}, 900); keys({}); got = ""; text("C Major | Triad | G#3 C4 D#4");
  keys({K1, PLUS}); is("both at once", "+48 +51 +55 "); keys({K1, PLUS, ENTER}); is("and Enter: major", "-51 +52 "); keys({K1, ENTER}); is("Enter in the scale's own major: minor", "-52 +51 "); keys({}); got = "";
  for (int s = 0; s < 21; s++) {
    padSet(PAD_SCALE, s); keys({K1}); keys({K1, K3}); keys({K1, K3, PLUS}); is_other(s != 12 && s != 20, s); keys({K3}); keys({}); silent("a partner scale"); got = "";
    checks++; if (padGet(PAD_SCALE) != s) { failed++; printf("FAIL scale %d is not kept\n", s); }
  }
  padSet(PAD_SCALE, 0); got = "";
  keys({SLASH, K1}); is("sus4", "+48 +53 +55 "); keys({SLASH}, 300); keys({}); got = "";
  keys({K0, K1}); is("bass", "+48 +52 +55 +36 "); keys({}); got = "";
  auto bass = [&](int by) { checks++; if (!padWalk(by, false, t)) { failed++; printf("FAIL 0 is held\n"); } };
  auto over = [&](const char *want) { got = padChord(); is("the chord with its bass", want); };
  keys({K1}); checks++; if (padWalk(1, false, t)) { failed++; printf("FAIL 0 is not held\n"); }
  got = ""; keys({K1, K0}); is("0 with the chord held", "+36 "); bass(1); is("the bass, a step up", "-36 +38 "); over("C/D"); bass(1); is("and another", "-38 +40 "); over("C/E"); text("C Major | Triad bass | E2 C3 E3 G3");
  bass(5); got = ""; over("C"); bass(2); is("onto a note of the chord", "+50 -50 +52 "); got = ""; bass(1); is("which goes on sounding", "+53 "); bass(-12); got = ""; over("C/A");
  keys({K1}); is("0 let go", "-33 "); over("C"); got = ""; keys({K1, K0}); is("from the root again", "+36 "); bass(2); got = ""; keys({K1, K0, PLUS}); is("+: the bass goes along", "-52 +51 -40 +39 "); over("Cm/D#"); keys({K1, K0}); got = ""; over("C/E");
  keys({K0}); is("the chord let go: the bass stays", "-48 -52 -55 "); bass(1); is("and walks on", "-40 +41 "); over("F"); text("C Major | Triad bass | F2"); keys({K0, PLUS}); bass(-1); is("along the partner scale", "-41 +39 "); keys({K0}); bass(1); got = ""; keys({K0, K4}); is("the next chord: its root", "+53 +57 +60 -40 +41 "); bass(-1); is("a step down", "-41 +40 "); over("F/E"); keys({}); silent("a moved bass");
  keys({K1, K0}); bass(2); keys({K1, K0, K5}); got = ""; keys({K0, K5}); is("one chord into the next", "-48 -52 "); bass(1); is("one bass", "-43 +45 "); keys({K5}); is("0 goes first", "-45 "); keys({}); got = "";
  keys({K1, K0}); keys({K0}); got = ""; keys({K0, K1}); is("the same chord again strikes it again", "+48 +52 +55 -36 +36 "); keys({K0}); got = ""; keys({}); is("0 last", "-36 ");
  keys({K1, K0}); keys({K0}); padSilence(); silent("stopped"); got = ""; keys({K0, PLUS}); keys({}); is("and it stays so", "");
  keys({MINUS}); is("- alone plays nothing", ""); checks++; if (padWalk(1, false, t)) { failed++; printf("FAIL no lead yet\n"); } keys({});
  keys({K1}); got = ""; keys({K1, MINUS}); is("the lead, over the chord", "+60 "); bass(2); is("up the scale", "-60 +62 -62 +64 "); over("C"); text("C Major | Triad lead | C3 E3 G3 E4"); keys({K1, MINUS, ENTER}); is("flipped: E flat", "-52 +51 -64 +63 "); keys({K1, MINUS});
  got = ""; keys({MINUS}); is("it goes on without the chord", "-48 -52 -55 "); bass(1); is("and walks", "-64 +65 "); over("F"); keys({MINUS, K5}); is("the next chord: over its root", "+55 +59 +62 -65 +67 "); keys({}); silent("a lead"); got = "";
  keys({K1, K0}); keys({K1, K0, MINUS}); got = ""; bass(1); is("both: the last one", "-60 +62 "); padWalk(1, true, t); is("knob pressed: the other", "-36 +38 "); text("C Major | Triad bass lead | D2 C3 E3 G3 D4"); keys({K0, MINUS}); got = ""; padWalk(1, true, t); bass(1); is("without the chord too", "-38 +40 -62 +64 "); text("C Major | Triad bass lead | E2 E4");
  keys({MINUS}); got = ""; bass(-1); is("one is left", "-64 +62 "); keys({MINUS, K0}); is("the bass again", "+36 "); bass(1); is("which has the knob", "-36 +38 "); keys({}); silent("bass and lead"); got = "";
  padSet(PAD_9, 1); keys({K1, MINUS}); is("over a 9th", "+48 +52 +55 +62 +72 "); bass(99); bass(-99); keys({}); padSet(PAD_9, 0); silent("a lead to both ends"); got = "";
  auto slide = [&](int by) { checks++; if (!padWalk(by, true, t)) { failed++; printf("FAIL the bass has the pressed knob\n"); } };
  keys({K1, K0}); got = ""; slide(1); is("0 and the knob pressed: the bass slides", "~36>38 "); over("C/D"); slide(2); is("on along the scale", "~38>40 ~40>41 "); bass(1); is("turned: a step", "-41 +43 ");
  slide(2); got = ""; slide(1); is("onto a note of the chord", "~47>48 "); slide(1); is("and off it: the chord keeps its own", "~48>50 "); slide(1); got = ""; keys({K0}); is("the chord let go: the bass keeps its note", "-48 /52 -55 "); slide(-1); is("it still slides", "~52>50 "); keys({}); is("0 let go", "-50 "); keys({K1, K0}); slide(7); got = ""; keys({K1}); is("0 let go on a note of the chord", "/48 "); keys({}); is("which goes with it", "-48 -52 -55 "); silent("a slid bass");
  keys({K1, K0}); bass(7); got = ""; slide(1); is("off a note struck for both: struck", "+50 "); keys({K2, K0}); got = ""; keys({}); silent("a slide and a new chord"); got = "";
  keys({K1, K0, MINUS}); got = ""; slide(1); is("with the lead: pressed moves the other, in steps", "-36 +38 "); keys({}); silent("both"); got = "";
  auto rich = [&](int by) { checks++; if (!padBend(by, false, t)) { failed++; printf("FAIL * has the knob\n"); } };
  keys({K5, STAR}); over("G7"); got = ""; rich(1); is("* and the knob: the 9th", "+69 "); over("G9"); rich(1); over("G11"); got = ""; rich(1); over("G13"); got = ""; text("C Major | Triad +7 +9 +13 | G3 B3 D4 F4 A4 E5"); rich(-1); over("G11"); rich(-2); over("G7"); got = "";
  rich(4); over("G7"); text("C Major | Triad +7 | G3 B3 D4 F5"); rich(1); got = ""; over("G9"); text("C Major | Triad +7 +9 | G3 B3 D4 F5 A5"); rich(-1); got = ""; rich(-1); is("down again from there", "+76 +69 -77 +65 "); rich(-3); got = "";
  rich(-1); is("below the 7th: the 13th an octave lower", "+64 +57 -65 +53 "); over("G13"); rich(-9); got = ""; over("G7"); text("C Major | Triad +7 | F2 G3 B3 D4"); rich(40); rich(-1); rich(1); got = ""; text("C Major | Triad +7 | G3 B3 D4 F7"); keys({K5}); over("G"); keys({K5, STAR}); rich(2);
  got = ""; keys({STAR}); keys({STAR, K2}); over("Dm11"); keys({K2}); over("Dm"); keys({K2, STAR}); over("Dm7"); keys({}); silent("a stacked chord"); got = "";
  keys({STAR}); rich(1); keys({STAR, K1}); over("Cmaj9"); keys({STAR, K1, K0}); got = ""; padWalk(1, false, t); is("0 has the knob before *", "-36 +38 "); keys({}); padSet(PAD_CHORD, 6); keys({K1, STAR}); rich(2); over("Cmaj11"); keys({K1}); over("Cmaj9"); keys({}); padSet(PAD_CHORD, 0); keys({K1}); over("C"); keys({}); silent("and from a type"); got = "";
  auto jump = [&](int by) { checks++; if (!padWalk(by, true, t)) { failed++; printf("FAIL the lead has the pressed knob\n"); } };
  keys({K1, MINUS}); got = ""; jump(1); is("the lead, knob pressed: the chord's next note", "-60 +64 "); jump(2); is("and on", "-64 +67 -67 +72 "); bass(1); is("turned: the scale from there", "-72 +74 "); jump(-1); is("back to the chord", "-74 +72 "); keys({MINUS}); got = ""; jump(-1); is("without the chord too", "-72 +67 "); keys({}); silent("a jumping lead"); got = "";
  padSet(PAD_CHORD, 1); keys({K5, STAR}); rich(5); keys({K5}); over("G7"); text("C Major | Seventh | G3 B3 D4 F4"); keys({}); silent("the type's own 7th comes back"); padSet(PAD_CHORD, 0); got = "";
  keys({K1, K0}); bass(99); bass(-99); keys({}); silent("to both ends"); got = "";
  keys({K1, K0, ENTER}); got = ""; bass(2); is("flipped to minor: E flat, not E", "-36 +38 -38 +39 "); over("Cm/D#"); keys({K1, K0}); got = ""; over("C/E"); keys({}); got = "";
  keys({K1, K0, NUM}); got = ""; bass(-1); is("dominant: B flat, not B", "-36 +34 "); keys({}); keys({K2, K0, ENTER}); got = ""; bass(2); is("D major: F sharp", "-38 +40 -40 +42 "); over("D/F#"); keys({}); got = "";
  keys({K1, K0, PLUS}); got = ""; bass(5); is("+: along the partner scale", "-36 +38 -38 +39 -39 +41 -41 +43 -43 +44 "); keys({}); silent("a bass under other keys"); got = "";
  auto tone = [&](const char *what, int want) { checks++; if (padTone() != want) { failed++; printf("FAIL tone, %s: %d\n", what, padTone()); } };
  tone("major", 11); for (auto [scale, want] : {std::pair{6, 13}, {7, 9}, {4, 7}, {1, 5}, {5, 3}, {8, 1}}) { padSet(PAD_SCALE, scale); tone(SCALES[scale], want); padSet(PAD_ROOT, 7); tone("on G", want); padSet(PAD_ROOT, 0); } padSet(PAD_SCALE, 0);
  keys({K1}); tone("its chord", 11); keys({K1, K0}); tone("with the bass", 11); keys({K1, ENTER}); tone("flipped", 9); keys({K1, PLUS}); tone("the partner", 5); keys({K1}); padBend(1, true, t); tone("richer", 12); padBend(-1, true, t); keys({}); keys({K2, ENTER}); tone("ii flipped to major", 13); keys({}); got = "";
  padSet(PAD_CHORDS, 0); keys({K0}); bass(2); is("notes: 0 moves too", "+59 -59 +60 -60 +62 "); text("C Major | Notes | D4"); keys({K0, K2}); got = ""; keys({K2}); is("another key may hold it", ""); keys({}); is("until it goes", "-62 "); keys({K0}); is("from the start again", "+59 "); keys({}); silent("notes"); padSet(PAD_CHORDS, 1); got = "";
  padSet(PAD_9, 1); keys({K1}); text("C Major | Triad +9 | C3 E3 G3 D4"); keys({}); padSet(PAD_9, 0); got = "";
  padSet(PAD_QUALITY, 2); keys({ENTER, K1}); is("flip of a minor set in the menu", "+48 +52 +55 "); keys({}); padSet(PAD_QUALITY, 0); got = "";
  keys({DOT}); keys({}); keys({DOT}, 300); keys({}); keys({K1}); is(". tapped: still chords", "+48 +52 +55 "); keys({}); got = "";
  keys({K1}); got = ""; keys({K1, NUM}, 900); is("Num: a dominant 7th", "+58 "); got = padChord(); is("its name", "C7"); keys({K1}); is("and back", "-58 "); keys({}); got = "";
  padSet(PAD_PARTNER, 5); keys({K1, PLUS}); text("C Dorian | Triad | C3 D#3 G3"); keys({}); padSet(PAD_PARTNER, 0); got = ""; keys({K1, PLUS}); is("no partner", "+48 +52 +55 "); keys({}); padSet(PAD_PARTNER, 22);
  checks++; if (padGet(PAD_PARTNER) != 0 || padGet(PAD_PARTNER + 1) != 1) { failed++; puts("FAIL partners"); } padSet(PAD_PARTNER, 2); got = "";
  keys({K1, PLUS}); got = ""; padScaleStep(1, t); text("C Dorian | Triad | C3 D#3 G3"); padScaleStep(1, t); is("Mixolydian: major again", "-51 +52 "); padScaleStep(2, t); text("C Lydian | Triad | C3 E3 G3");
  padScaleStep(1, t); text("C Lydian | Triad | C3 E3 G3"); padScaleStep(-9, t); text("C Locrian | Triad | C3 D#3 F#3"); got = ""; keys({K1}); is("+ let go: major", "-51 -54 +52 +55 "); text("C Major | Triad | C3 E3 G3"); keys({}); keys({PLUS, K1}); text("C Minor | Triad | C3 D#3 G3"); keys({}); got = "";
  keys({K1, PLUS}); got = ""; padKeyStep(1, t); text("G Major | Triad | G3 B3 D4"); keys({K1}); is("the key stays", ""); keys({}); keys({K1}); is("and next time", "-55 -59 -62 +55 +59 +62 ");
  keys({K1, PLUS}); padKeyStep(-2, t); text("F Major | Triad | F3 A3 C4"); padKeyStep(1, t); padKeyStep(12, t); text("C Major | Triad | C3 E3 G3"); keys({}); silent("keys"); got = "";
  checks++; if (padGet(PAD_ROOT) != 0 || padGet(PAD_SCALE) != 0 || padKeyStep(1, t)) { failed++; puts("FAIL the key"); }
  auto key = [&](int way, int by, const char *want) { padSet(PAD_KEY_CHANGE, way); keys({K1, PLUS}); padKeyStep(by, t); keys({}); got = ""; keys({K1}); is("key change", want); keys({}); got = ""; padSet(PAD_ROOT, 0); padSet(PAD_SCALE, 0); };
  key(1, 2, "+50 +54 +57 "); key(1, -1, "+59 +63 +66 "); key(2, 1, "+52 +56 +59 "); key(2, -1, "+56 +60 +63 "); key(3, 1, "+57 +60 +64 "); key(3, -1, "+57 +60 +64 "); key(3, 2, "+48 +52 +55 ");
  for (int s = 0; s < 21; s++) {   // the relative has the same notes
    padSet(PAD_KEY_CHANGE, 3); padSet(PAD_SCALE, s); keys({PLUS}); padKeyStep(1, t); keys({});
    const int root = padGet(PAD_ROOT), to = padGet(PAD_SCALE), m = k0_scale_masks[to], was = k0_scale_masks[s];
    checks++; if ((m << root | m >> (12 - root)) % 4096 != was) { failed++; printf("FAIL relative of scale %d\n", s); }
    padSet(PAD_ROOT, 0);
  }
  padSet(PAD_SCALE, 0); padSet(PAD_KEY_CHANGE, 0); got = "";
  checks++; if (padScaleStep(1, t)) { failed++; puts("FAIL a step without +"); }
  for (int s = 0; s < 21; s++) {
    padSet(PAD_SCALE, s); keys({K1, PLUS}); for (int i = 0; i < 8; i++) padScaleStep(1, t); for (int i = 0; i < 16; i++) padScaleStep(-1, t); keys({K1}); keys({}); silent("stepped"); got = ""; keys({K3});
    const std::string own = got; keys({}); got = ""; keys({K3}); is("the scale is back", own.c_str()); keys({}); got = "";
  }
  padSet(PAD_SCALE, 5); keys({K1, PLUS}); padScaleStep(1, t); text("C Minor | Triad | C3 D#3 G3"); keys({}); padSet(PAD_SCALE, 0); got = "";   // Phrygian's partner is of another family: from itself
  keys({K0}); padSet(PAD_CHORD, 1); got = padName(0); is("the names follow with 0 held", "Cmaj7"); padSet(PAD_CHORD, 0); keys({}); got = "";
  keys({K2, NUM}); is("on ii", "+50 +54 +57 +60 "); keys({K2, NUM, ENTER}); is("Enter does nothing to it", ""); keys({K2, NUM, SLASH}); is("with sus", "-54 +55 "); keys({}); silent("dominant"); got = "";
  auto dominant = [&](const char *what) {   // whatever is set: 4, 7 and 10 over the root, and nothing left behind
    for (int k = 0; k < 9; k++) {
      const uint8_t key = K1 + k; keys({key}); keys({}); keys({key, NUM}); int low = 0; while (low < 128 && !sounding[0][low]) low++;
      uint32_t has = 0; for (int n = low; n < 128 && n < low + 24; n++) if (sounding[0][n]) has |= 1u << (n - low);
      checks++; if (has != 0x491) { failed++; printf("FAIL %s, key %d: not a dominant 7th (%x)\n", what, k + 1, (unsigned)has); }
      keys({key}); keys({}); got = ""; silent(what);
    }
  };
  for (int c = 0; c < 14; c++) { padSet(PAD_CHORD, c); dominant("chord type"); keys({K1, NUM}); keys({K1}); keys({}); checks++; if (padGet(PAD_CHORD) != c) { failed++; printf("FAIL type %d is not kept\n", c); } }
  padSet(PAD_CHORD, 0);
  for (int s = 0; s < 21; s++) { padSet(PAD_SCALE, s); dominant("scale"); }
  padSet(PAD_SCALE, 0);
  for (int q = 0; q < 6; q++) {
    padSet(PAD_QUALITY, q); dominant("quality"); keys({K1, NUM}); checks++; if (padGet(PAD_QUALITY) != q) { failed++; printf("FAIL quality %d while Num is held\n", q); }
    keys({}); checks++; if (padGet(PAD_QUALITY) != q) { failed++; printf("FAIL quality %d is not kept\n", q); }
  }
  padSet(PAD_QUALITY, 0); got = ""; keys({K1}); is("as before", "+48 +52 +55 "); padBend(-1, true, t); keys({K1, NUM}); is("Num over a bent chord", "-52 +53 -53 +52 +58 "); keys({}); silent("bent"); got = "";
  keys({K1}); channel = 3; keys({}); is("channel changed under a chord", "+48 +52 +55 -48 -52 -55 "); silent("on its own channel"); channel = 0;
  padSet(PAD_ROOT, 2); keys({K1}); is("root D", "+50 +54 +57 "); keys({}); got = "";
  keys({DOT}, 600); keys({}); silent("back to notes"); got = "";
  keys({K1}); keys({}); is("notes follow the root", "+62 -62 ");
  keys({DOT}, 600); keys({}); keys({K1, K2, K3}); padRelease(); silent("the numpad gone"); got = "";
  keys({}); keys({K1}); keys({1, 1, 1, 1, 1, 1}); keys({K1}); keys({}); is("too many keys", "+50 +54 +57 -50 -54 -57 ");
  channel = 0; got = "";
  padSet(PAD_ROOT, 0); padSet(PAD_CHORDS, 1);
  padSet(PAD_SCALE, 1);
  keys({K1}); keys({}); is("minor scale: i", "+48 +51 +55 -48 -51 -55 ");
  padSet(PAD_CHORD, 1); keys({K5}); is("sevenths: v7", "+55 +58 +62 +65 "); keys({}); got = "";
  padSet(PAD_CHORD, 13); keys({K4}); is("dominant 7th on 4", "+53 +57 +60 +63 "); keys({}); got = "";
  keys({K1}); padSet(PAD_SCALE, 5); padSet(PAD_CHORD, 0); padSet(PAD_OCTAVE, 7); keys({}); silent("settings changed under a chord"); got = "";
  padSet(PAD_OCTAVE, 4); padSet(PAD_SCALE, 9); padSet(PAD_CHORDS, 0);
  for (uint8_t k : {K1, K5, K6, K9, K0}) { keys({k}); keys({}); }
  is("major pentatonic as notes", "+60 -60 +69 -69 +72 -72 +79 -79 +57 -57 ");
  padSet(PAD_SCALE, 0); padSet(PAD_CHORDS, 1); padSet(PAD_SMOOTH, 1); got = "";
  keys({K1}); is("smooth: I", "+48 +52 +55 "); keys({}); got = "";
  keys({K4}); is("IV keeps the C", "+53 +57 +48 "); text("C Major | Triad | C3 F3 A3"); keys({}); is("IV off", "-53 -57 -48 ");
  keys({K5}); is("V moves by steps", "+55 +47 +50 "); keys({}); got = "";
  keys({K1}); is("I again", "+48 +52 +55 "); keys({}); got = "";
  keys({K4}); got = ""; keys({K4, ENTER}, 300); is("flip inside a turned chord", "-57 +56 "); keys({K4}); is("and back", "-56 +57 ");
  keys({K4, STAR}, 300); is("7th added next to its neighbour", "+52 "); keys({K4}); got = ""; keys({K4, K0}, 300); is("sub bass stays low", "+41 "); keys({}); silent("smooth"); got = "";
  keys({K4}); padSet(PAD_SMOOTH, 0); keys({}); silent("switched off under a chord"); got = "";
  keys({K4}); is("off: as before", "+53 +57 +60 "); keys({}); got = "";
  padSet(PAD_SMOOTH, 1);
  for (int i = 0; i < 3000; i++) {   // it never wanders off
    const uint8_t k = K1 + rand() % 7; keys({k});
    checks++; for (int n = 0; n < 128; n++) if (sounding[0][n] && (n < 43 || n > 66)) { failed++; printf("FAIL smooth chord reaches %d\n", n); }
    keys({});
  }
  got = ""; padSet(PAD_SMOOTH, 0);
  // the knob as a joystick
  auto named = [](const char *want) { got = padChord(); is("name", want); };
  got = padName(0); for (int i = 1; i < 9; i++) got += std::string(" ") + padName(i); is("the nine", "C Dm Em F G Am Bdim C Dm");
  checks++; if (padBend(1, true, t)) { failed++; printf("FAIL the knob bends nothing\n"); }
  keys({K1}); got = "";
  padBend(1, true, t); is("richer: 7th", "+59 "); named("Cmaj7"); padBend(1, true, t); is("9th", "+62 "); named("Cmaj9");
  padBend(1, true, t); is("13th", "+69 "); named("Cmaj13"); padBend(1, true, t); is("no further", "");
  for (int i = 0; i < 3; i++) padBend(-1, true, t);
  is("back to plain", "-69 -62 -59 "); named("C");
  padBend(-1, true, t); is("sus", "-52 +53 "); named("Csus4"); padBend(-1, true, t); is("minor", "-53 +51 "); named("Cm");
  padBend(-1, true, t); is("dim", "-55 +54 "); named("Cdim"); padBend(1, true, t); is("minor again", "-54 +55 "); named("Cm");
  keys({}); is("let go", "-48 -51 -55 "); keys({K1}); is("sprung back", "+48 +52 +55 ");
  padBend(1, false, t); is("voicing up", "-48 +60 "); padBend(1, false, t); is("and up", "-52 +64 "); named("C"); text("C Major | Triad | G3 C4 E4");
  padBend(1, true, t); is("7th in the turned chord", "+59 "); got = ""; keys({}); silent("turned"); got = "";
  keys({K2}); padBend(-1, false, t); is("voicing down", "+50 +53 +57 -57 +45 "); keys({K2, K3}); keys({K3}); keys({}); silent("turned, two chords"); got = "";
  keys({K8}); is("8: I an octave up", "+60 +64 +67 "); named("C"); keys({}); got = ""; keys({K9}); is("9: ii", "+62 +65 +69 "); named("Dm"); keys({K9, STAR}); is("with its 7th", "+72 "); keys({}); got = "";
  // a chord type that has the 7th or the 9th: the key takes it out
  padSet(PAD_CHORD, 1); keys({K1}); is("type 7th", "+48 +52 +55 +59 "); keys({K1, STAR}); is("* takes it out", "-59 "); named("C"); keys({K1}); is("and it is back", "+59 ");
  keys({K1}); got = ""; keys({K1, ENTER}); is("Enter keeps the 7th", "-52 -59 +51 +58 "); named("Cm7"); keys({}); got = "";
  keys({STAR, K5}); is("* first", "+55 +59 +62 "); keys({K5}); is("then let go", "+65 "); keys({}); got = "";
  padSet(PAD_CHORD, 6); keys({K1}); is("type 9th", "+48 +52 +55 +59 +62 "); keys({K1, STAR}); is("* takes the 7th out", "-59 "); keys({}); got = "";
  padSet(PAD_CHORD, 3); keys({K1}); is("type sus4", "+48 +53 +55 "); keys({K1, SLASH}); is("/ takes it out", "-53 +52 "); keys({}); got = "";
  padSet(PAD_CHORD, 13); keys({K1}); is("type dominant 7th", "+48 +52 +55 +58 "); keys({K1, STAR}); is("* takes it out", "-58 "); keys({K1}); is("and back", "+58 "); keys({}); got = "";
  padSet(PAD_CHORD, 0); keys({K1}); got = ""; padSet(PAD_CHORD, 1); is("the type under a chord", "+59 "); padSet(PAD_CHORD, 0); is("and back", "-59 "); keys({}); got = "";
  keys({K1}); padBend(1, true, t); got = ""; keys({K1, STAR}); is("* takes the knob's 7th out", "-59 "); keys({K1}); is("and back", "+59 "); padBend(-1, true, t); got = "";
  keys({K1, STAR}); is("* adds it", "+59 "); padBend(1, true, t); is("the knob leaves it", ""); padBend(1, true, t); is("and adds the 9th", "+62 "); keys({}); silent("* and the knob"); got = "";
  // the voicing goes as far as there are notes, and one click back always moves it
  for (int way : {1, -1}) {
    keys({K1}); int clicks = 0;
    for (got = "x"; got.length() && clicks < 100; clicks++) { got = ""; padBend(way, false, t); }
    checks++; if (clicks < 10 || clicks > 40) { failed++; printf("FAIL voicing %d: %d clicks\n", way, clicks); }
    padBend(-way, false, t); checks++; if (!got.length()) { failed++; printf("FAIL stuck at the end\n"); }
    named("C"); keys({}); silent("far voicing"); got = "";
  }
  keys({STAR, K5}); named("G7"); keys({STAR, K7}); named("Bm7b5"); padSet(PAD_9, 1); keys({K4}); named("Fadd9"); padSet(PAD_9, 0); keys({SLASH, STAR, K5}); named("G7sus4"); keys({}); got = "";
  padSet(PAD_CHORD, 4); keys({K1}); named("C5"); keys({}); padSet(PAD_CHORD, 0); got = "";
  padSet(PAD_CHORDS, 0); padSet(PAD_SCALE, 9);
  for (int w = PAD_SCALE; w <= PAD_MORPH_KEYS; w++) for (int pass = 0; pass < 2; pass++) for (int v = 0; v < 22; v++) {
    const int was = padGet(w), most[] = {20, 11, 9, 13, 1, 5, 1, 1, 1, 1, 1, 1, 1, 3, 1, 3};
    padSet(w, pass ? v : 21 - v); checks++;
    const int asked = pass ? v : 21 - v;
    if (padGet(w) != (asked <= most[w] ? asked : was)) { failed++; printf("FAIL setting %d: %d gave %d\n", w, asked, padGet(w)); }
  }
  // Morph
  auto names = [](const char *want) { got = padName(0); for (int i = 1; i < 9; i++) got += std::string(" ") + padName(i); is("on the keys", want); };
  auto tap = [&](std::initializer_list<uint8_t> k) { for (uint8_t x : k) { keys({x}); keys({}); } };
  padRelease(); padBegin(); keys({}); padSet(PAD_MORPH, 1); checks++; if (!padGet(PAD_CHORDS) || !padGet(PAD_MORPH)) { failed++; printf("FAIL Morph is on\n"); } got = "";
  tap({K1}); is("I", "+48 +52 +55 -48 -52 -55 "); names("C Dm Em F G Am Dm7 Fmaj7 Am7"); auto above = [](const char *want) { got = std::string(padName(9)) + " " + padName(10) + " " + padName(11); is("on Num / *", want); }; above("Bm7b5 G9 E7sus4"); tap({K5}); names("C Dm Em F G Am Am7 Cmaj7 Em7"); text("C Major | Triad Morph | G3 B3 D4");
  tap({K8}); is("V to I, with its 7th", "+48 +52 +55 +59 -48 -52 -55 -59 "); tap({K1}); is("the lower ones stay plain", "+48 +52 +55 -48 -52 -55 ");
  padSet(PAD_CHORD, 1); names("Cmaj7 Dm7 Em7 Fmaj7 G7 Am7 Dm9 Fmaj9 Am9"); padSet(PAD_CHORD, 0); keys({K8}); padBend(-1, true, t); got = padChord(); is("the knob takes it back", "F"); keys({K8, K1}); keys({K1}); keys({}); silent("top row"); got = "";
  tap({K2}); keys({K8}); keys({K8, STAR}); got = padChord(); is("* takes its 7th out", "G"); keys({}); silent("top row, *");
  const uint8_t A1 = PAD_ABOVE, A2 = A1 + 1, A3 = A1 + 2;
  tap({K1}); keys({A2}); got = padChord(); is("/: V, a 9th", "G9"); keys({}); above("Fmaj9 Dm9 Bm7b5"); keys({A2, K1}); keys({K1}); keys({}); silent("above and below"); above("Bm7b5 G9 E7sus4");
  keys({A3}); got = padChord(); is("*: iii, no flat 9th", "E7sus4"); keys({}); tap({K1}); got = ""; tap({K1}); is("and I is plain after it", "+48 +52 +55 -48 -52 -55 ");
  keys({A1, STAR}); keys({A1, NUM}); keys({A2, ENTER}); keys({A3, K0}); keys({}); silent("above, with what shapes chords"); tap({K1});
  padSet(PAD_MORPH_KEYS, MORPH_STEPS); names("F G Am Bdim C Dm Em F G"); tap({K6}); keys({K6}); checks++; if (strcmp(padName(4), "Dm")) { failed++; printf("FAIL the names move under a held key\n"); }
  got = ""; keys({K6, K7}); is("they stay while one is held", "+53 +57 +60 "); keys({}); names("Bdim C Dm Em F G Am Bdim C"); keys({K6}); got = ""; keys({K5}); is("one straight after the other: moved", "-55 -59 -62 +55 +59 +62 "); keys({}); silent("steps");
  padSet(PAD_MORPH_KEYS, MORPH_THIRDS); names("Bdim Dm F Am C Em G Bdim Dm");
  padSet(PAD_MORPH_KEYS, MORPH_FIFTHS); names("Em F G Bdim C Dm F G Am"); got = ""; tap({K8}); is("V", "+55 +59 +62 -55 -59 -62 "); names("Bdim C Dm F G Am C Dm Em");
  tap({K2}); is("and home", "+48 +52 +55 -48 -52 -55 ");
  keys({K7}); keys({K7, K2}); got = ""; keys({K2}); is("one chord on two keys", ""); keys({K2, K0}); is("the bass under it", "+41 "); keys({}); silent("two keys");
  keys({K5}); padSet(PAD_ROOT, 2); keys({}); silent("another key under a chord"); padSet(PAD_ROOT, 0);
  for (int s = 0; s < 21; s++) for (int root : {0, 6}) for (int last = K1; last <= K6; last++) {   // nothing outside the scale, and "sus4" is one (scales of five have no such names for theirs)
    padSet(PAD_SCALE, s); padSet(PAD_ROOT, root); padSet(PAD_MORPH_KEYS, MORPH_TOP); tap({(uint8_t)last});
    for (uint8_t k : std::initializer_list<uint8_t>{K7, K8, K9, A1, A2, A3}) {
      keys({(uint8_t)last}); keys({}); keys({k}); checks++;
      uint16_t mask = 0; for (int n = 0; n < 128; n++) if (sounding[0][n]) { mask |= 1 << n % 12; if (!(k0_scale_masks[s] >> (n + 12 - root) % 12 & 1)) { failed++; printf("FAIL scale %d: %s has %d\n", s, padChord(), n); } }
      const std::string name = padChord(); const int at = std::string("C C#D D#E F F#G G#A A#B ").find(name.substr(0, name[1] == '#' ? 2 : 1)) / 2;
      const auto has = [&](int n) { return mask >> (at + n) % 12 & 1; };
      if (__builtin_popcount(k0_scale_masks[s]) == 7 && name.find("sus4") != name.npos && !(has(5) && (has(7) || name.find("b5") != name.npos))) { failed++; printf("FAIL scale %d: %s is none\n", s, name.c_str()); }
      if (name != padName(k >= A1 ? 9 + k - A1 : k - K1)) { failed++; printf("FAIL %s is not on the key\n", name.c_str()); }
      keys({});
    }
  }
  padSet(PAD_ROOT, 0); got = "";
  for (int s = 0; s < 21; s++) for (int way = 0; way < MORPH_WAYS; way++) { padSet(PAD_SCALE, s); padSet(PAD_MORPH_KEYS, way); for (int i = 0; i < 60; i++) tap({(uint8_t)(K1 + rand() % 9)}); silent("every scale"); }
  padSet(PAD_SCALE, 0); keys({K5}); padSet(PAD_CHORDS, 1); keys({}); silent("out of it under a chord"); names("C Dm Em F G Am Bdim C Dm"); checks++; if (padGet(PAD_MORPH)) { failed++; printf("FAIL chords end Morph\n"); }
  got = ""; keys({A1}); keys({}); is("Num / * are no chords outside Morph", "");
  padSet(PAD_MORPH, 1); padSet(PAD_CHORDS, 0); got = ""; tap({K1, K3, K0}); is("notes as before", "+60 -60 +64 -64 +59 -59 ");
  uint8_t all[] = {ESC, BKSP, TAB, DEL, NUM, SLASH, STAR, MINUS, PLUS, ENTER, K1, K2, K3, K4, K5, K6, K7, K8, K9, K0, DOT, PAD_ABOVE, PAD_ABOVE + 1, PAD_ABOVE + 2};
  srand(1);
  for (int i = 0; i < 200000; i++) {   // anything, in any order: none left
    uint8_t r[6] = {}; int n = rand() % 7;
    for (int j = 0; j < n; j++) { uint8_t k = all[rand() % sizeof all]; bool dup = false; for (int q = 0; q < j; q++) dup |= r[q] == k; r[j] = dup ? 0 : k; }
    channel = rand() % 8;
    if (i % 7 == 0) padSet(rand() % (PAD_MORPH_KEYS + 1), rand() % 3 ? rand() % 2 : rand() % 22);
    padKeys(r, channel, t); padTick(t += rand() % 300);
    if (rand() % 2) padBend(rand() % 2 ? 1 : -1, rand() % 2, t);
    if (rand() % 2) padWalk(rand() % 9 - 4, rand() % 2, t);
    padChord(); got = "";
    char b[96]; padText(b, sizeof b);
    if (i % 50 == 0) { uint8_t none[6] = {}; padKeys(none, channel, t); silent("random keys"); }
  }
  printf("%d checks, %d failed\n", checks, failed);
  return failed != 0;
}
