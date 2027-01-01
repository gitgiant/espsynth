// The panel's real screens on a computer: build.sh's copies of terminal.cpp, blepad.cpp and the eink library, with key
// reports as the numpad sends them. Checks what the keys do, and writes the screens as PBM files. sh ../screens.sh
#include "blepad.cpp"
#include "board/keys.h"
#include "board/panel.h"
#include "link/link.h"
#include "ui/ui.h"
#include "audio.h"
#include "card.h"
#include "hits.h"
#include "extras.h"
#include "protocol.h"
#include "samples.h"
#include "knobs.h"
#include "midimap.h"
#include "panel_here.h"
#include "spectro.h"
#include "wallpaper.h"
#include "songview.h"
#include "store.h"
#include "playlists.h"
#include "src/engine/history.h"
#include "web.h"
#include <Preferences.h>
#include <deque>

uint32_t simNow = 1000;
SimSerial Serial;
Engine engine;

// ---- the rest of the synth, as far as the screens ask ----
static bool playing_, recording_, flipped_ = true;
static std::string sent;   // notes sent, and what else was asked for
void midiInject(uint8_t a, uint8_t b, uint8_t c) { char t[24]; snprintf(t, sizeof t, "%02x:%d:%d ", a, b, c); sent += t; }
void midiDrop(uint8_t ch, uint8_t note) { char t[24]; snprintf(t, sizeof t, "~%x:%d ", ch, note); sent += t; }
void midiSlide(uint8_t ch, uint8_t from, uint8_t to) { char t[24]; snprintf(t, sizeof t, "~%x:%d:%d ", ch, from, to); sent += t; }
bool panelFlipped() { return flipped_; }
void panelFlip(bool on) { flipped_ = on; }
bool panelTall();
void panelSetTall(bool on);
static int wall_;
String matrixLinkState() { return "Host: the matrix synth is connected"; }
int builds_; void newBuildGet() { builds_++; }
String newBuildVersion() { return "304c0d9 01-01 12:00:00"; }
String newBuildWifi() { return "iPhone,  172.20.10.2"; }
String ensembleLinkState() { return "Second synth plays 1, 2"; }
int panelWallpaper() { return wall_; }
static int timing_ = TIMING_MOST / 2;
static bool showKeys_;
bool panelKeys() { return showKeys_; }
void panelSetKeys(bool on) { showKeys_ = on; }
int panelTiming() { return timing_; }
void panelSetTiming(int v) { timing_ = v; }
String panelTimingText(int v) { return String(v); }
static int cpu_ = 23;
static uint32_t dropouts_ = 0;
void panelLoad(int &cpu, uint32_t &dropouts) { cpu = cpu_; dropouts = dropouts_; }
bool panelDark();
void panelSetDark(bool on);
void webTerminalOpen(bool) {}
uint8_t webRecFlags() { return recording_; }
static uint32_t playTick_;
static bool playSong_;
static void playhead() { uint8_t m[21] = {MSG_PLAYHEAD, playing_}; const uint32_t at = playTick_ << 8; memcpy(m + 3, &at, 4); m[19] = playSong_; m[20] = recording_; terminalFromSynth(m, sizeof m); }
static History history_;
static std::string asked;   // MSG_HISTORY's, in order
static int vote_;
void webTerminalMessage(uint8_t *p, size_t n) {
  history_.tick(simNow);
  if (p[0] == MSG_HISTORY) {
    asked += '0' + p[2];
    const int did = p[2] == 0 ? history_.toggle() : p[2] == 1 ? history_.undo() : p[2] == 2 && history_.redo() ? 2 : 0;
    if (did) terminalUndone(did == 1); else terminalNote(p[2] == 3 ? "Kept 14 notes in pattern 3" : "Nothing to undo");
  }
  if (p[0] == MSG_PARAMS) for (size_t o = 2; o + 5 <= n; o += 5) { float v; memcpy(&v, p + o + 1, 4); engine.setParam(p[1], p[o], v); }
  if (p[0] == MSG_RECORD) { if (p[2] == 2) sent += "hold "; else { recording_ = p[2] == 3 ? !recording_ : p[2]; sent += recording_ ? "arm " : "disarm "; } playhead(); }   // Recorder::press(), nothing playing
  if (p[0] == MSG_PL_EDIT) for (size_t o = 2; o + 13 <= n; o += 13) { Song::ClipOp op; op.add = p[o]; memcpy(&op.c, p + o + 1, 12); engine.song.editList(&op, 1); }
  if (p[0] == MSG_SEQ_EDIT) for (size_t o = 2; o + 11 <= n; o += 11) { Song::Op op; op.add = p[o]; memcpy(&op.n, p + o + 1, 10); engine.song.edit(p[1], &op, 1); }
  if (p[0] == MSG_KIT) for (int i = 0; i < Engine::KIT_PADS; i++) { Engine::KitPad k; memcpy(&k, p + 2 + i * 8, 8); engine.setKitPad(p[1], i, k); }
  if (p[0] == MSG_KIT) hitsSet(p[1], (const char *)p + 130, n - 130);
  if (p[0] == MSG_SEQ_LENGTH) engine.song.setLength(p[1], p[2]);
  if (p[0] == MSG_AUTO) { static Song::Auto a; a.ch = p[2]; a.param = p[3]; a.len = p[4] | p[5] << 8; a.count = (n - 6) / sizeof(AutoPoint); memcpy(a.pts, p + 6, n - 6); engine.song.setAuto(p[1], a); }
  if (p[0] == MSG_TRANSPORT && p[1] != 2) { playSong_ = p[1] == 3; playTick_ = p[1] == 3 ? p[3] | p[4] << 8 | p[5] << 16 : 0; playing_ = !playing_; sent += playing_ ? "play " : "stop "; playhead(); }
  if (p[0] == MSG_VOTE) { vote_ = p[2] - 1; const uint8_t m[] = {MSG_VOTE, p[2]}; terminalFromSynth(m, 2); }
  if (p[0] == MSG_K0) k0Set(p[1], p[2]);
  if (p[0] == MSG_PLAYLISTS) { String t, say; for (size_t i = 2; i < n; i++) t += (char)p[i]; playlistsEdit(t, say); if (say.length()) terminalNote(say); }
}
bool storeInPatch(int id) { return PARAM_INFO[id].scope == PS_PATCH; }
String storeListPatches() { return "Warm bass\nGlass keys\nRain pad\n"; }
String storeListSongs() { return "First song\nNight drive\n"; }
bool storeNameOk(const String &n) { return n.length() && n.length() <= 24; }
bool storeReadText(const String &, String &) { return false; }
bool storeWriteText(const char *, const char *, const String &) { return true; }
Recorder recorder;
static int mapsSent;
void webMidiMapChanged() { mapsSent++; }
bool webLearning() { return false; }
void webMidiHeard(uint8_t, uint8_t, int, uint8_t, bool) {}
void webMidiAction(uint8_t, uint8_t, uint8_t) {}
void webSendParam(int ch, int id, float v, int) { uint8_t m[7] = {MSG_PARAMS, (uint8_t)ch, (uint8_t)id}; memcpy(m + 3, &v, 4); terminalFromSynth(m, sizeof m); }
void webOwnSpot() {}
bool webLoadSong(const String &, int &clips) { clips = 1; return true; }
void webPlaylistsChanged() { const uint8_t m = MSG_PLAYLISTS; terminalFromSynth(&m, 1); }
static String songName_;
static bool songChanged_;
int storeSongVote() { return vote_; }
const String &storeSongName() { return songName_; }
bool storeSongChanged() { return songChanged_; }
String sampleName(int slot) { return slot ? "" : "kick"; }
String sampleLoopText(int slot) { return "loop"; }
bool cardBusy() { return false; }
void cardLoop() {}
void cardStop() {}
bool cardList(const String &) { return true; }
int cardEntries() { return 0; }
const char *cardEntry(int, bool *) { return ""; }
bool cardLoad(const String &, int) { return true; }
bool cardSave(int) { return true; }
bool cardRead(const String &, size_t, void (*)(uint8_t *, size_t)) { return false; }
size_t samplesFileRoom() { return 1 << 20; }
int16_t *samplesDecode(uint8_t *, size_t, uint32_t &, uint32_t &) { return nullptr; }
void cardFromTerminal(const uint8_t *, size_t) {}

// ---- the link and the panel ----
struct Pipe : Stream {
  std::deque<uint8_t> *in, *out;
  using Print::write;
  size_t write(uint8_t c) override { out->push_back(c); return 1; }
  int available() override { return in->size(); }
  int read() override { if (in->empty()) return -1; const int c = in->front(); in->pop_front(); return c; }
  int peek() override { return in->empty() ? -1 : in->front(); }
};
static std::deque<uint8_t> up, downward;
static Pipe host, term;
Stream &panelHereStart() { host.in = &up; host.out = &downward; term.in = &downward; term.out = &up; return host; }
namespace eink {
const int Panel::BYTES;
void Panel::begin(void (*)()) {}
static uint32_t seenAt_;
uint32_t Panel::show(bool, uint32_t at, const bool*) { if (at) seenAt_ = at; partials_ = 0; shownFlip_ = flip_; shownDark_ = dark_; reshaped_ = false; return 1; }
}
static eink::Panel panel;
static eink::Keys keys_;
static eink::Link link_;
static eink::Ui ui;
static Spectro spectro;
static Wallpaper wallpaper;
static SongView songView;
void panelSong(const SongLook &look) { songView.show(look); }
void panelFx(const FxLook *look) { songView.show(look); }
void panelChords(const ChordLook &look) { songView.show(look); }
void panelSound(const SoundLook &look) { songView.show(look); }
bool panelTall() { return panel.isTall(); }
void panelSetTall(bool on) { panel.tall(on); }
void panelSlices(const SliceLook *look) { songView.show(look); }
void panelTouched() { wallpaper.touch(); }
void panelSetWallpaper(int v) {
  wall_ = v;
  wallpaper.begin();
  wallpaper.threaded();
  if (v) wallpaper.scene((Wallpaper::Scene)(v - 1));
}
static std::string foot_;   // the right of the foot, as last sent
static int feet_;
static void onFrame(uint8_t ch, const uint8_t *d, int n) {
  const std::string s((const char *)d, n);
  if (ch == eink::CH_UI && s.find("\"t\":\"bar\"") != s.npos) { foot_ = s; feet_++; }
  if (ch == eink::CH_UI) ui.onMessage(d, n);
}

static bool beatOn_;
static uint32_t latest_;   // the wallpaper's steps with music: how far off the bar the worst was meant to be seen,
static int early_;         // and the shortest time the panel had for one
static void run(int ms = 400) {
  for (int t = 0; t < ms; t += 5) {
    simNow += 5;
    link_.poll();
    eink::KeyEvent e;
    while (keys_.poll(e)) ui.onKey(e);
    if (simNow % 200 == 0) wallpaper.work();   // on the board a task of its own: a picture takes a while
    wallpaper.beat(2000, beatOn_ ? simNow / 2000.0f : -1);
    ui.tick();
    if (static uint32_t n; wallpaper.steps() != n) { n = wallpaper.steps(); if (beatOn_) { const int off = eink::seenAt_ % 2000; latest_ = max(latest_, (uint32_t)min(off, 2000 - off)); early_ = min(early_, (int)(eink::seenAt_ - simNow)); } }
    terminalLoop();   // calls blepadLoop() itself, as on the board: do not call it here
    k0Loop();
    fxpadLoop();
  }
}
static void report(std::initializer_list<uint8_t> k, int ms) {
  uint8_t r[8] = {}; int i = 2;
  for (uint8_t x : k) r[i++] = x;
  onReport(nullptr, r, 8, true);
  run(ms);
}
bool terminalWork(); bool terminalFxOpen(); void terminalPick(int row);
// M1-M4 stand for the first four rows of a menu, or the four boxes: there the knob picks, or Num / * - press.
static void press(uint8_t k, int ms = 60) { report({k}, ms); report({}, 400); }
static void tap(uint8_t k, int ms = 60) {
  if (k >= 0x68 && k <= 0x6B && !terminalHome() && !terminalFxOpen()) { if (terminalWork()) k -= 0x15; else { terminalPick(k - 0x68); run(ms + 400); return; } }
  report({k}, ms); report({}, 400); }
static void knob(int clicks) { for (int i = 0; i < abs(clicks); i++) { uint8_t r[2] = {(uint8_t)(clicks > 0 ? 0xE9 : 0xEA), 0}; onReport(nullptr, r, 2, true); run(120); } }
static void knobPress() { uint8_t r[2] = {0xE2, 0}; onReport(nullptr, r, 2, true); run(); }

// As the numpad's firmware does it: F19 while the knob is down, then mute if it was not turned.
static void knobHold(int ms) { report({0x6E}, ms); report({}, 5); knobPress(); }

static int checks, failed;
static void is(bool ok, const char *what) { checks++; if (!ok) { failed++; printf("FAIL %s   (sent: %s)\n", what, sent.c_str()); } sent = ""; }
bool panelDark() { return panel.isDark(); }
void panelSetDark(bool on) { panel.dark(on); }
static void shot(const char *name) {
  run();
  FILE *f = fopen((std::string(name) + ".pbm").c_str(), "wb");
  fprintf(f, "P4\n%d %d\n", panel.canvas.width(), panel.canvas.height());
  for (int i = 0; i < eink::Panel::BYTES; i++) fputc((uint8_t)(panel.isDark() ? 0 : 0xFF) ^ panel.canvas.getBuffer()[i], f);
  fclose(f);
}
// Sound for the wallpapers, by the engine itself: plays `keys` on the channel for `on` slices of `len`.
static int16_t mix_[Spectro::HEARD];
static void play(std::initializer_list<int> keys, int on, int len) {
  static int16_t part[2 * 64];
  for (int k : keys) engine.noteOn(terminalChannel(), k, 100);
  for (int i = 0; i < len; i++) {
    if (i == on) for (int k : keys) engine.noteOff(terminalChannel(), k);
    for (int n = 0; n < 4410; n += 64) {
      engine.render(part, 64);
      memmove(mix_, mix_ + 64, sizeof mix_ - 128);
      for (int j = 0; j < 64; j++) mix_[Spectro::HEARD - 64 + j] = (part[2 * j] + part[2 * j + 1]) >> 1;
    }
    spectro.slice(mix_, 44100);
    if (wall_ && wallpaper.hears()) wallpaper.sound(spectro.newest());
    run(100);
  }
}
static int ink(int y0, int y1) {   // black pixels in those rows
  int n = 0;
  for (int i = y0 * panel.canvas.width() / 8; i < y1 * panel.canvas.width() / 8; i++) n += 8 - __builtin_popcount(panel.canvas.getBuffer()[i]);
  return n;
}
static const bool UP = getenv("UPRIGHT");   // the upright panel: more rows, other places
static const int BAND = UP ? 490 : 140, BAND_END = UP ? 745 : 236;
static void wired(int i, int v) { if (!terminalKnob(i, v)) midimapHandle(0xB0, KNOB_MIDI_CH, KNOB_FIRST_CC + i, v, 0); }   // a knob on the board: knobs.cpp
static float value(int param) { return engine.getParam(terminalChannel(), param); }

enum : uint8_t { CIRCLE = 0x29, TRIANGLE = 0x4C, SQUARE = 0x2B, CROSS = 0x2A, M1 = 0x68, M2, M3, M4, M5_TAP, M5_HELD,
                 NUM = 0x53, SLASH, STAR, MINUS, PLUS, ENTER, K1, K2, K3, K4, K5, K6, K7, K8, K9, K0, DOT };

bool terminalHas(int param);
int terminalPresetAt();
void terminalNudge(int param, int clicks);
String terminalSoundName();
String terminalText(int param, int strip);

int main() {
  engine.init(44100);
  history_.init(&engine.song);
  recorder.init(&engine, nullptr);
  fxpadStart();
  blepadStart();
  terminalStart();
  link_.begin(term, onFrame);
  ui.begin(panel, link_, keys_);
  if (getenv("UPRIGHT")) panel.tall(true);   // the same keys on the upright panel
  ui.picture(&wallpaper);
  ui.picture(&songView, 1);
  spectro.begin();
  panelSetKeys(true);
  run(3000);
  shot("00-no-numpad");
  linked = true; battery = 87;
  run(); shot("01-silent");
  tap(K1); is(sent.find("90:60:100") == 0, "1 plays a note"); shot("02-home-notes");
  const int unmuted = ink(UP ? 755 : 235, UP ? 792 : 272);
  engine.setParam(0, P_mute, 1); run(400); is(ink(UP ? 755 : 235, UP ? 792 : 272) != unmuted, "home says that the channel is muted"); shot("02a-muted"); engine.setParam(0, P_mute, 0); run(400);
  { // Morph: M2 goes round notes, chords, Morph
    press(M2); run(400); is(blepadHelp() == HELP_CHORDS && !morphGet(), "M2: chords"); press(M2); run(400); is(morphGet() && blepadHelp() == HELP_CHORDS, "and Morph"); shot("02b-morph");
    tap(K5); run(400); is(blepadChord(4) == "G" && blepadChord(7) == "Cmaj7", "after V the top row goes home"); shot("02c-morph-moved");
    is(blepadChord(9) == "Fmaj9" && blepadChord(10) == "Dm9" && blepadChord(11) == "Bm7b5", "the row above, the other way round"); sent = "";
    report({SLASH}, 200); is(sent.find("90:50") != std::string::npos && blepadChord(-1) == "Dm9" && blepadChordKey() == 10, "/ plays its chord"); report({}, 400); shot("02e-morph-above");
    morphKeysSet(3); tap(K8); run(400); is(blepadChord(4) == "G", "all of them, by fifths"); shot("02d-morph-fifths"); morphKeysSet(0);
    press(M2); run(400); is(blepadHelp() == HELP_NOTES && !morphGet(), "and notes"); sent = ""; }
  report({DOT}, 600); report({}, 100); sent = "";
  report({K1, STAR}, 300); is(sent.find("90:59") != std::string::npos, "7th with a chord"); shot("03-home-chords"); report({}, 100);
  report({K1}, 100); sent = ""; report({K1, ENTER}, 100); is(sent.find("90:51") != std::string::npos, "Enter: C becomes minor"); shot("03d-enter-flip"); sent = ""; report({K1}, 100); is(sent.find("90:52") != std::string::npos, "and back");
  sent = ""; report({K1, PLUS}, 900); is(sent.find("90:51") != std::string::npos && k0State().v[K0_SCALE] == 0, "+ with a chord: the partner scale, still chords"); shot("03e-partner"); report({}, 100);
  report({K1, PLUS}, 300); knob(1); run(400); shot("03g-scale-step"); is(blepadText().startsWith("C Dorian | Triad"), "+ held and the knob: a brighter scale"); knob(-3); is(blepadText().startsWith("C Locrian"), "and darker"); report({}, 100); is(k0State().v[K0_SCALE] == 0, "let go: the scale set");
  report({K1, PLUS}, 100); report({K1, PLUS, 0x6E}, 600); knob(1); run(400); shot("03h-key-step"); is(blepadText().startsWith("G Major"), "+ held, the knob pressed and turned: a fifth up"); knob(-1); report({K1, PLUS}, 60); knobPress(); report({}, 100);
  is(terminalHome() && k0State().v[K0_ROOT] == 0, "and down again");
  sent = ""; report({K1, NUM}, 300); is(sent.find("90:58") != std::string::npos, "Num with a chord: a dominant 7th"); shot("03f-dominant"); report({}, 100);
  report({K1, ENTER}, 100); sent = ""; knob(1); is(k0State().v[K0_CHORD] == 0 && sent.find("90:60") != std::string::npos, "Enter and the knob with a chord held: rotated, the type stays"); report({}, 100);
  report({K1, M2}, 100); knob(1); is(k0State().v[K0_CHORD] == 1, "M2 and the knob with a chord held: the type"); run(400); is(blepadChord(-1) == "Cmaj7", "and its name"); shot("03i-m1-type"); knob(-1); report({}, 100); is(k0State().v[K0_CHORD] == 0, "and back to triads"); sent = "";
  report({K1}, 100); sent = ""; report({K1, K0}, 100); is(sent.find("90:36") != std::string::npos, "0: the sub bass"); sent = ""; knob(2); run(400); is(k0State().v[K0_CHORD] == 0 && blepadChord(-1) == "C/E" && sent.find("90:60") == std::string::npos, "and the knob moves it, not the chord"); shot("03j-bass"); report({K1, K0, PLUS}, 100); knob(1); is(blepadChord(-1) == "Cm/F", "+ too: 0 has the knob"); report({}, 100); sent = "";
  report({K4, 0x6E}, 100); knob(1); shot("03b-chord-bent"); sent = ""; report({K4}, 100); knob(1); is(sent.find("80:53") == 0 && sent.find("90:65") != std::string::npos, "the knob turned: voicing"); report({K4}, 100); report({}, 100);
  sent = ""; knob(1); is(sent == "b0:1:4 ", "no chord held: the mod wheel"); knob(-1); report({K9, STAR}, 100); shot("03c-chord-9"); report({}, 100); sent = "";
  { const String was = blepadText(); press(M2); press(M2); run(200); is(blepadText() != was, "M2 tapped twice from chords: notes"); press(M2); run(200); is(blepadText() == was, "and chords again"); sent = ""; }
  const int octave = k0State().v[K0_OCTAVE];
  report({M2}, 100); report({M2, 0x6E}, 600); knob(1); is(k0State().v[K0_OCTAVE] == octave + 1, "M2, the knob pressed and turned: octave up"); shot("04-octave"); knob(-1); report({M2}, 60); knobPress(); report({}, 100); is(k0State().v[K0_OCTAVE] == octave && terminalHome(), "and down"); sent = "";
  tap(M4); is(sent == "play ", "M4 tapped: play"); tap(DOT); is(sent == "", ". tapped: nothing"); tap(M4); is(sent == "stop ", "M4 again: stop");
  report({M4}, 200); is(sent == "", "M4 down: not yet known"); report({M4}, 400); is(sent == "hold ", "M4 held: record"); report({}, 200); is(sent == "arm ", "let go: armed"); report({M4}, 600); report({}, 200); is(sent.find("disarm ") != std::string::npos, "again: off");
  report({M4}, 600); is(sent == "hold ", "M4 held: record is held"); report({M4, K1}, 60); report({M4}, 60); is(sent.find("90:") != std::string::npos && sent.find("arm") == std::string::npos && terminalHome(), "keys play meanwhile"); report({}, 200); is(sent.find("arm ") != std::string::npos, "let go"); report({M4}, 600); report({}, 200);
  sent = ""; report({M1}, 60); report({M1, M3}, 400); report({}, 200); is(!fxState().mode && sent == "", "M1 and M3 together: nothing");
  { // Every gesture, on a key that has something for each, and what waits for what.
    auto did = [](int k, int g, int v) { const int i = k * M_GESTURES + g, was = mKeyGet(i); mKeySet(i, v); return was; };
    int was[M_SETTINGS]; for (int i = 0; i < M_SETTINGS; i++) was[i] = mKeyGet(i);
    did(K_M1, M_TAP, MK_CHANNEL); did(K_M1, M_DOUBLE, MK_PLAY); did(K_M1, M_HOLD, MK_PATTERN); did(K_M1, M_TURN, MT_OCTAVE); did(K_M1, M_CLICK, MK_CHANNEL); did(K_M1, M_DOUBLE_CLICK, MK_PLAY);
    const int c = terminalChannel(), p = terminalPattern(); sent = "";
    report({M1}, 60); report({}, 200); is(terminalChannel() == c, "a tap waits if there is a double tap"); run(300); is(terminalChannel() == c + 1 && sent == "", "then it is one");
    report({M1}, 60); report({}, 60); report({M1}, 60); report({}, 500); is(sent == "play " && terminalChannel() == c + 1, "twice: only the double tap");
    report({M1}, 500); is(terminalPattern() == p + 1, "held"); report({}, 500); is(terminalPattern() == p + 1 && terminalChannel() == c + 1, "and no tap after it");
    report({M1}, 60); report({M1, 0x6E}, 60); report({M1}, 5); { uint8_t r[2] = {0xE2, 0}; onReport(nullptr, r, 2, true); run(100); } is(terminalChannel() == c + 1, "a click waits too"); run(500); is(terminalChannel() == c + 2 && terminalPattern() == p + 1, "held with the knob clicked");
    sent = ""; { uint8_t r[2] = {0xE2, 0}; onReport(nullptr, r, 2, true); run(100); onReport(nullptr, r, 2, true); run(500); } is(sent == "stop " && terminalChannel() == c + 2, "and clicked twice"); report({}, 500); is(terminalChannel() == c + 2 && terminalHome(), "nothing more as it is let go");
    did(K_CROSS, M_TAP, MK_NOTHING); press(CROSS); run(400); is(!terminalHome(), "the way into Setup cannot be lost"); while (!terminalHome()) { run(500); tap(CROSS); }
    did(K_ROLES, M_HOLD, 2); did(K_ROLES + 1, M_HOLD, 1); sent = ""; report({K1, SLASH}, 300); is(sent.find(":58:") != std::string::npos, "the dominant 7th moved to /"); report({}, 200);
    did(K_ROLES, M_TAP, MK_CHANNEL); report({K1, NUM}, 100); report({K1}, 60); report({}, 400); is(terminalChannel() == c + 2, "a role with notes is no tap"); press(NUM); is(terminalChannel() == c + 3, "alone it is");
    for (int i = 0; i < M_SETTINGS; i++) mKeySet(i, was[i]); terminalSetChannel(c); terminalSetPattern(p); sent = ""; run(500); }
  // □ with ✕ and with M4: undo and keep.
  { Song::Op o{1, {0, 24, 0, 60, 100, 0, 0, 0}}; history_.tick(simNow); engine.song.edit(9, &o, 1); run(900); history_.tick(simNow); o.n.start = 96; engine.song.edit(9, &o, 1); run(900); sent = "";
    auto count = [] { return (int)engine.song.get(9).count; };
    const float bpm = value(P_tempo), loud = value(P_volume); const int at = terminalPattern();
    report({SQUARE}, 60); report({SQUARE, CROSS}, 100); is(asked == "0" && count() == 1, "square and X: undo"); shot("04b-undone"); report({SQUARE}, 60); report({SQUARE, CROSS}, 100); is(asked == "00" && count() == 2, "X again with square held: back");
    knob(-2); is(asked == "0011" && count() == 0, "the knob with both held: further back"); knob(2); is(asked == "001122" && count() == 2, "and forward");
    report({CROSS}, 60); report({}, 200); is(terminalHome() && terminalPattern() == at && value(P_tempo) == bpm && value(P_volume) == loud && sent == "", "no tab opens, nothing else changes");
    asked = ""; report({CROSS}, 60); report({CROSS, SQUARE}, 60); report({}, 200); is(asked == "0" && terminalHome(), "X first is the same"); run(500);
    asked = ""; report({SQUARE}, 60); report({SQUARE, M4}, 60); report({SQUARE}, 60); report({}, 200); is(asked == "3" && sent == "" && terminalHome(), "square and M4: keep, play goes on"); shot("04c-kept");
    asked = ""; report({SQUARE}, 60); report({SQUARE, M4}, 60); report({}, 200); is(asked == "3" && sent == "", "M4 held long: the same"); run(7000);
    report({CIRCLE}, 60); report({CIRCLE, CROSS}, 60); report({}, 200); is(asked == "3" && !terminalHome(), "circle and X is still help"); report({CIRCLE}, 60); report({CIRCLE, CROSS}, 60); report({}, 500); is(terminalHome(), "and closes");
    engine.song.clear(9); history_.clear(); asked = ""; sent = ""; }
  knob(3); is(sent == "b0:1:4 b0:1:8 b0:1:12 ", "the knob at home: mod wheel"); knobPress(); sent = "";
  const int octaveWas = k0State().v[K0_OCTAVE];
  report({K5, STAR}, 100); knob(1); run(400); is(blepadChord(-1) == "G9", "* and the knob: the 9th"); shot("03l-star"); report({}, 100); sent = "";
  report({K1}, 100); sent = ""; report({K1, MINUS}, 100); is(sent.find("90:60") != std::string::npos, "- with a chord: the lead"); knob(2); shot("03k-lead"); is(sent.find("90:64") != std::string::npos, "up the scale"); report({}, 100); sent = "";
  report({M2}, 100); knob(2); is(k0State().v[K0_CHORD] == 2 && sent == "", "M2 held: the knob is the chord type"); shot("05-chord-type"); knob(-2);
  sent = ""; report({M1}, 100); knob(1); is(k0State().v[K0_SCALE] == 1 && k0State().v[K0_CHORD] == 0 && sent == "", "M1 held: the knob is the scale"); shot("05b-scale"); knob(-2); is(k0State().v[K0_SCALE] > 10, "round to the last"); knob(1); is(k0State().v[K0_SCALE] == 0, "and the first");
  report({M1}, 60); knobPress(); report({}, 100); is(terminalHome() && sent == "" && k0State().v[K0_OCTAVE] == octaveWas, "let go: nothing more");
  tap(SQUARE); tap(SQUARE); tap(M2); { const int open = terminalOpen(); report({M1}, 60); report({M1, 0x6E}, 700); knob(1); is(terminalOpen() == open && k0State().v[K0_ROOT] == 7, "from a menu too, which stays"); knob(-1); report({}, 60); knobPress(); is(terminalOpen() == open && !terminalEditing(), "whichever is let go first"); }
  run(500); tap(SQUARE); run(500); tap(SQUARE); is(terminalHome(), "home"); report({M2}, 100); knob(-1);
  is(k0State().v[K0_CHORD] == 6, "round to the last that follows the scale"); knob(1); report({}, 100); is(k0State().v[K0_CHORD] == 0, "and back");
  report({CIRCLE}, 100); is(terminalHome(), "a tab waits for its key to be let go"); const float mode = value(P_mode); knob(1); shot("06-preset"); knob(2); report({}, 100);
  is(terminalHome() && terminalPresetAt() == 2, "circle held: the knob is the preset, and no tab opens"); (void)mode;
  { // The preset warning: the first turn on a channel that the song uses only says so.
    const Song::Op op = {1, {0, 48, 0, 60, 100, 0, 0, 0}}; engine.song.edit(terminalPattern(), &op, 1);
    const int at = terminalPresetAt(); auto turn = [&](int by) { report({CIRCLE}, 100); knob(by); report({}, 100); };
    const bool song = terminalSongModeOn(); terminalSongOpened(false); presetGuardSet(1);
    turn(1); is(terminalPresetAt() == at + 1, "nothing plays: no warning"); tap(M4); turn(2); shot("06b-preset-warning"); is(terminalPresetAt() == at + 1, "while it plays, a turn only warns");
    run(700); turn(1); turn(1); is(terminalPresetAt() == at + 3, "again: it changes, and then freely");
    terminalSongOpened(false); turn(-1); is(terminalPresetAt() == at + 3, "another song: warned again"); run(11000); turn(-1); is(terminalPresetAt() == at + 3, "and after a while"); presetGuardSet(0); turn(-3); is(terminalPresetAt() == at, "off: at once");
    tap(M4); Song::Op gone = op; gone.add = 0; engine.song.edit(terminalPattern(), &gone, 1); terminalSongOpened(song);
    const int p = terminalPattern(), c = terminalChannel(); terminalOwnSpot(Engine::JAM, 15); run(); shot("06c-jam"); is(terminalHome() && terminalChannel() == Engine::JAM && terminalPattern() == 15, "a song opened: on Jam, and its pattern"); terminalSongOpened(false); is(terminalChannel() == 0, "a new song: on channel 1");
    terminalOwnSpot(c, p); terminalSongOpened(song); }
  report({TRIANGLE}, 100); knob(2); shot("07-channel"); is(terminalChannel() == 2, "triangle held: the channel"); knob(-3); report({}, 100); is(terminalHome() && terminalChannel() == 0, "and down, to the first");
  const float bpm = value(P_tempo), loud = value(P_volume);
  report({SQUARE}, 100); knob(3); shot("08-pattern"); is(terminalPattern() == 3, "square held: the pattern"); knob(-5); report({}, 100); is(terminalHome() && terminalPattern() == 0, "down to the first");
  report({CROSS}, 100); knob(-3); shot("09-volume"); report({}, 100); is(terminalHome() && value(P_volume) < loud, "X held: the volume");
  report({CROSS}, 100); report({CROSS, 0x6E}, 600); knob(3); shot("08b-tempo"); report({CROSS}, 100); knobPress(); report({}, 100); is(terminalHome() && terminalText(P_tempo) == "123 bpm" && value(P_volume) < loud, "X held, the knob pressed and turned: the tempo");
  run(500); tap(CROSS); tap(M1); const int open = terminalOpen(); report({CROSS}, 100); report({CROSS, 0x6E}, 900); is(terminalOpen() == open, "no going back with X held"); knob(-3); report({CROSS}, 60); knobPress(); report({}, 200); is(terminalOpen() == open && terminalText(P_tempo) == "120 bpm", "the tempo from a menu, which stays");
  while (!terminalHome()) { run(500); tap(CROSS); }
  sent = ""; tap(ENTER); is(sent == "" && k0State().v[K0_CHORD] == 0, "Enter tapped: nothing");
  // A number typed after a double tap.
  auto twice = [](uint8_t k) { run(500); report({k}, 60); report({}, 60); report({k}, 60); report({}, 200); };
  auto digits = [](const char *d) { for (; *d; d++) tap(*d == '0' ? 0x62 : 0x58 + *d - '0'); };
  sent = ""; twice(CROSS); is(entryOn(), "X twice: a tempo to type"); digits("80"); is(sent == "", "typing plays nothing"); shot("60-type-tempo");
  tap(ENTER); is(!entryOn() && terminalHome() && terminalText(P_tempo) == "80 bpm", "80 and Enter: the tempo, and home"); sent = "";
  tap(K1); is(sent.find("90:") == 0, "and the keys play again");
  twice(CROSS); digits("999"); tap(ENTER); is(entryOn() && terminalText(P_tempo) == "80 bpm", "999 is refused"); shot("61-type-refused");
  digits("125"); tap(CROSS); is(entryOn(), "X deletes a digit"); digits("19"); tap(ENTER); is(!entryOn() && terminalText(P_tempo) == "121 bpm", "12, then 1");
  twice(TRIANGLE); digits("3"); shot("62-type-channel"); tap(ENTER); is(terminalChannel() == 2, "channel 3"); twice(TRIANGLE); digits("1"); tap(ENTER); is(terminalChannel() == 0, "channel 1");
  twice(SQUARE); digits("12"); shot("63-type-pattern"); tap(ENTER); is(terminalPattern() == 11, "pattern 12"); twice(SQUARE); digits("17"); tap(ENTER); is(entryOn() && terminalPattern() == 11, "there are 16"); digits("1"); tap(ENTER); is(terminalPattern() == 0, "pattern 1");
  for (int n = 20; n <= 300; n++) { entryOpen(3, terminalOpen()); for (char c : std::to_string(n)) entryDigit(c - '0'); entrySet(); if (terminalText(P_tempo) != (String(n) + " bpm")) is(false, ("tempo " + std::to_string(n)).c_str()); }
  run(500); twice(CROSS); digits("120"); tap(ENTER); is(terminalText(P_tempo) == "120 bpm", "every tempo is what was typed");
  twice(CIRCLE); digits("5"); shot("64-type-preset"); tap(ENTER); is(terminalPresetAt() == 4 && terminalSoundName() == "Tape Keys", "preset 5"); shot("65-preset-set"); report({DOT}, 900); report({}, 400); shot("66-home-preset"); report({DOT}, 900); report({}, 400);
  twice(CIRCLE); digits("9"); tap(CIRCLE); is(!entryOn() && terminalPresetAt() == 4 && terminalHome(), "circle cancels");
  twice(CIRCLE); tap(CROSS); is(!entryOn(), "X with no digits closes"); twice(SQUARE); run(21000); is(!entryOn(), "left alone: closes"); sent = ""; tap(K1); is(sent.find("90:") == 0, "and plays");
  tap(SQUARE); run(500); tap(M3); const int was = terminalOpen(); twice(CIRCLE); tap(ENTER); is(terminalOpen() == was, "from a menu: back to it"); while (!terminalHome()) { run(500); tap(CROSS); }
  { // Live FX (fxpad.h): M3 at home
    auto on = [](int fx) { return fxState().active >> fx & 1; };
    while (!terminalHome()) { run(500); tap(CROSS); }
    sent = ""; tap(M3); run(300); is(fxState().mode && terminalFxOpen(), "M3 at home: Live FX"); shot("70-fx");
    report({K1}, 300); is(on(LiveFx::CHOP) && sent == "", "1 is an effect, no note"); knob(1); is(fxState().character[LiveFx::CHOP] == 5, "the knob: its speed"); report({K1, 0x6E}, 100); knob(-2); report({K1}, 60); knobPress(); is(fxState().amount[LiveFx::CHOP] == 90, "pressed and turned: how much");
    report({K1, K7}, 300); is(on(LiveFx::REVERB) && fxState().focus == LiveFx::REVERB, "two at once"); shot("71-fx-two"); report({K1}, 100); is(!on(LiveFx::REVERB) && fxState().focus == LiveFx::CHOP, "one let go");
    report({K1, M1}, 100); run(400); is(fxState().combos == 1, "M1: saved"); shot("72-fx-saved"); report({}, 200); is(!fxState().active, "all let go"); report({M1}, 300); is(on(LiveFx::CHOP), "M1 later plays it"); shot("73-fx-combo"); report({}, 200);
    report({K8}, 60); report({K8, ENTER}, 60); report({}, 400); is(on(LiveFx::ECHO), "Enter keeps it on"); shot("74-fx-kept"); report({K3}, 100); is(on(LiveFx::ECHO) && on(LiveFx::REVERSE), "with another"); report({}, 100); tap(ENTER); is(!fxState().active, "Enter again: off");
    knob(-8); is(fxState().dj == -40, "nothing held: the DJ filter"); shot("75-fx-dj"); knobPress(); is(fxState().dj == 0, "pressed: off");
    report({TRIANGLE}, 100); knob(2); report({}, 300); is(fxState().target == 1 && terminalFxOpen() && terminalChannel() == 0, "triangle and the knob: one channel"); shot("76-fx-channel"); report({TRIANGLE}, 100); knob(-3); report({}, 300); is(fxState().target == -1, "and the whole mix");
    sent = ""; tap(M4); is(sent == "play ", "M4 plays"); shot("77-fx-playing"); tap(M4);
    report({CIRCLE}, 60); report({CIRCLE, CROSS}, 60); report({}, 500); shot("78-fx-help"); is(!terminalFxOpen(), "help"); report({CIRCLE}, 60); report({CIRCLE, CROSS}, 60); report({}, 1000); is(terminalFxOpen(), "and back"); report({K1}, 100); is(on(LiveFx::CHOP), "where the keys are effects again"); report({}, 100);
    report({K8}, 60); report({K8, ENTER}, 60); report({}, 100); tap(CROSS); is(!terminalFxOpen() && !terminalHome() && on(LiveFx::ECHO), "a tab opens, what is kept stays"); sent = ""; tap(K1); is(sent.find("90:") == 0, "the keys play notes there"); tap(M2); run(400); shot("79-setup-live-fx"); is(!terminalHome(), "Setup, Live FX");
    tap(M1); knob(1); is(fxSettingGet(FXS_QUANTIZE) == 3, "start and stop on 1/8"); knob(-1); knobPress(); while (!terminalHome()) { run(500); tap(CROSS); } shot("79b-home-kept");
    tap(M3); tap(M3); run(700); is(terminalHome() && !fxState().mode && !fxState().active, "M3 twice: all off"); sent = ""; tap(K1); is(sent.find("90:") == 0, "and notes at home");
    report({M3}, 600); is(fxState().mode, "M3 held"); report({M3, K0}, 300); is(on(LiveFx::DROP), "a drop"); report({M3}, 100); report({}, 900); is(!fxState().mode && terminalHome(), "let go: home"); report({M3}, 100); report({M3, K0}, 60); report({M3}, 60); report({}, 900); is(!fxState().mode, "a short hold with a key played is a hold too");
    tap(M3); report({K1}, 100); tap(M3, 60); run(700); sent = ""; report({}, 100); is(sent == "" && terminalHome(), "closed with a key down: no note");
    run(500); }
  tap(CIRCLE); is(!terminalHome(), "circle opens Sound"); shot("10-sound");
  report({K1}, 200); is(sent.find("90:48") != std::string::npos, "the middle plays with a tab open"); report({}, 100); sent = "";
  tap(M1); shot("14-presets"); tap(M2); tap(M1); is(!terminalHome(), "a preset picked"); shot("15-preset-picked");
  tap(CIRCLE); is(!terminalHome(), "back to the tab's top"); tap(M2); shot("16-voice"); const int type = value(P_mode);
  { // Voice shows what the sound's type uses
    terminalNudge(P_mode, 0 - (int)value(P_mode)); run(700); tap(M2); shot("17b-oscillator-1");
    static const char *const TYPES[] = {"analog", "fm", "pluck", "wavetable", "sampler", "kit", "formant", "modal", "granular", "voice"};
    const int osc = terminalOpen();
    terminalNudge(P_mode, 3 - (int)value(P_mode)); run(700); is(terminalOpen() == osc, "a wavetable has the oscillator too"); shot("17c-wavetable-osc");
    terminalNudge(P_mode, 1 - (int)value(P_mode)); run(700); is(terminalOpen() != osc && !terminalHome(), "FM has none: back in Voice");
    for (int m = 0; m < 10; m++) { terminalNudge(P_mode, m - (int)value(P_mode)); run(700); shot((std::string("17-voice-") + TYPES[m]).c_str()); }
    terminalNudge(P_mode, 4 - (int)value(P_mode)); run(700); tap(M2); shot("17d-card"); is(terminalOpen() != osc, "the card, one level down"); tap(CIRCLE);
    tap(M1); is(terminalEditing(), "the type turned"); knob(-1); run(700); is(terminalEditing() && value(P_mode) == 3, "and still being turned when the rows change"); knobPress();
    terminalNudge(P_mode, type - (int)value(P_mode)); run(700); }
  run(500); tap(CIRCLE); tap(M3); shot("11-filter-envelope");
  const float cut = value(P_cutoff);
  { // M2 held on a setting, and a wired knob turned: it is that knob's, on whichever channel is played.
    const int ch = terminalChannel(), type = k0State().v[K0_CHORD], other = (ch + 1) % 8;
    midimapLoad(); tap(M1); report({M2}, 600); shot("11b-assign");
    wired(0, 40); wired(0, 41); is(!mapsSent && value(P_cutoff) == cut, "a knob's noise is no turn"); wired(0, 50); is(mapsSent == 1 && fabsf(value(P_cutoff) - 50 / 127.0f) < 0.001f, "the wired knob is the cutoff's"); shot("11c-assigned");
    wired(0, 60); is(mapsSent == 1, "once"); wired(1, 9); wired(1, 90); is(mapsSent == 2, "a second knob with it"); report({}, 400); is(k0State().v[K0_CHORD] == type && blepadHelp() != HELP_NO_NUMPAD, "M2 let go: nothing else");
    const float left = value(P_cutoff); terminalSetChannel(other); wired(0, 100); is(fabsf(value(P_cutoff) - 100 / 127.0f) < 0.001f && engine.getParam(ch, P_cutoff) == left, "it follows the channel"); terminalSetChannel(ch);
    knobPress(); engine.setParam(ch, P_cutoff, cut); engine.setParam(other, P_cutoff, cut); midimapLoad(); mapsSent = 0; }
  tap(M1); knob(-5); is(terminalEditing() && value(P_cutoff) < cut, "the cutoff turned"); shot("12-cutoff-turned");
  tap(M2); is(terminalEditing(), "another row while turning"); tap(M2); is(!terminalEditing(), "the same row again: done");
  knob(4); shot("13-filter-scrolled"); knob(9); shot("13b-filter-env"); is(terminalHas(P_fAttack), "its envelope in the same list");
  tap(CIRCLE); tap(M4); shot("18-movement"); tap(CIRCLE); tap(CIRCLE); is(terminalHome(), "and home");
  std::string missing;
  for (int i = 0; i < PARAM_COUNT; i++) if (PARAM_INFO[i].scope == PS_PATCH && i != P_smpSlice && i != P_smpDetail && !terminalHas(i)) missing += std::string(PARAM_INFO[i].name) + " ";   // (those two: the Slices screen)
  is(missing.empty(), ("every setting of a sound is in the tabs, but for: " + missing).c_str()); missing = "";
  { // Voice, a drum kit (kit.inc): the pad struck on the numpad is the one its rows show
    const int type = value(P_mode);
    terminalNudge(P_mode, 5 - type); run(700);
    sent = ""; report({K3}, 200); report({}, 500); is(sent.find("90:50") != std::string::npos, "3 plays the third pad");
    tap(CIRCLE); tap(M2); run(400); shot("18-kit");
    tap(M4); is(terminalEditing(), "what it plays"); knob(-11); run(700); is(engine.kitPad(0, 2).slot == Engine::SYNTH_PAD + 1, "a snare of its own"); knobPress(); run(700); shot("18b-kit-snare");
    hitSet(0, 2, "Retro Drums/Roland TR-808/808 Snare 01", 38); run(700); shot("18c-kit-card");
    tap(M4); knob(1); run(700); is(!*hitName(0, 2) && engine.kitPad(0, 2).slot != Engine::SYNTH_PAD + 1, "another in its place"); knobPress(); run(700);
    engine.setKitPad(0, 2, Engine::kitDefault(2));
    terminalNudge(P_mode, type - 5); while (!terminalHome()) { run(500); tap(CIRCLE); }
  }
  { // Voice, Slices (slicer.inc): two bars at 126 bpm, a hit on every eighth
    const int step = 10500, n = 16 * step;
    int16_t *d = (int16_t *)ps_malloc(n * 2);
    for (int i = 0; i < n; i++) { const int k = i / step; d[i] = (int16_t)((k % 4 == 0 ? 20000 : k % 4 == 2 ? 12000 : 5000) * exp(-(i % step) / (k % 4 ? 700.0 : 1800.0)) * (k % 4 == 0 ? sin((i % step) * 0.012) + 0.2 * (rand() % 200 - 100) / 100.0 : (rand() % 200 - 100) / 100.0)); }
    engine.setSample(0, d, n, 44100);
    is(fabs(engine.sample(0)->loop.bpm - 126) < 0.1, "a loop at 126");
    const int type = value(P_mode);
    terminalNudge(P_mode, 4 - type); run(700);
    tap(CIRCLE); tap(M2); run(400);
    const int voice = terminalOpen(); tap(M4); run(700); const int slices = terminalOpen(); is(slices != voice, "the Slices screen"); shot("19-slices-off");
    tap(M1); run(700); is(value(P_smpSlice) == 1, "M1: cut at the hits"); shot("19b-slices");
    uint32_t at[SLICES_MAX + 1]; is(engine.slices(0, at) == 16, "16 of them");
    sent = ""; report({K5}, 200); run(500); is(sent.find("90:64") != std::string::npos, "5 plays the fifth"); shot("19c-slice-5"); report({}, 100); is(sent.find("80:64") != std::string::npos, "and lets it go");
    sent = ""; report({PLUS}, 200); report({}, 100); is(sent.find("90:72") != std::string::npos, "+ the thirteenth");
    auto away = [] { while (!terminalHome()) { run(500); tap(CIRCLE); } sent = ""; }; auto back = [] { run(500); tap(CIRCLE); tap(M2); run(400); tap(M4); run(700); };
    away(); report({SLASH}, 200); report({}, 100); is(sent.find("90:75") != std::string::npos, "at home / the sixteenth"); back(); is(terminalOpen() == slices, "and here again");
    knob(-3); run(400); is(engine.getParam(0, P_smpDetail) < 0.4f && engine.getParam(0, P_smpDetail) > 0.3f, "the knob: detail"); knob(3);
    report({NUM}, 60); knob(1); knob(1); knob(1); report({}, 100); run(700); is(value(P_smpSlice) == 4 && engine.slices(0, at) == 32, "Num and the knob: sixteenths"); away(); tap(NUM); run(700); shot("19d-next-16"); tap(K1); is(sent.find("90:76") != std::string::npos, "at home Num, 1: the 17th"); back();
    report({NUM}, 60); knob(-3); report({}, 100); is(value(P_smpSlice) == 1, "and back to the hits"); run(400);
    tap(M3); is(value(P_smpLoop) == 1, "M3: repeat"); tap(M3); is(value(P_smpLoop) == 3, "and once");
    const int had = terminalPattern();
    tap(M4); run(700); shot("19e-notes");
    { const Song::Buf &p = engine.song.get(terminalPattern()); int mine = 0; bool right = true; for (int i = 0; i < p.count; i++) if (p.notes[i].ch == 0) { mine++; right &= abs(p.notes[i].start % 48) <= 1 || p.notes[i].start % 48 >= 47; }
      is(mine >= 16 && right && p.len == 2 * Song::BAR, "M4: 16 notes on the eighths, two bars"); if (mine < 16 || p.len != 2 * Song::BAR) printf("%d notes, %d ticks\n", mine, p.len);
      Song::Buf *copy = new Song::Buf(p); for (int i = 0; i < copy->count; i++) if (copy->notes[i].ch == 0) { Song::Op op; op.add = 0; op.n = copy->notes[i]; engine.song.edit(terminalPattern(), &op, 1); } delete copy; }
    terminalSetPattern(had);
    report({CIRCLE, CROSS}, 100); report({}, 400); shot("19f-help"); report({CIRCLE, CROSS}, 100); report({}, 400);
    knobHold(600); run(400); is(terminalOpen() == voice, "the knob held: back in Voice"); while (!terminalHome()) { run(500); tap(CIRCLE); }
    run(700); shot("19g-home-slices");
    terminalNudge(P_smpSlice, -1); run(700); sent = ""; tap(K1); is(sent.find("90:64") == std::string::npos, "not sliced: notes again");
    terminalNudge(P_mode, type - 4); run(700);
    engine.setSample(0, nullptr, 0, 0);
  }
  // The Mix tab (mixer.inc).
  auto par = [](int strip, int p) { return engine.getParam(strip, p); };
  auto chain = [&](int strip) { std::string t; for (int i = 0; i < 6; i++) t += std::to_string((int)par(strip, P_fx1 + i)); return t; };
  tap(TRIANGLE); shot("20-mix");
  knob(2); is(terminalChannel() == 2, "the knob in the mixer: the channel");
  tap(M1); is(terminalEditing(), "M1: the level"); knob(-8); is(par(2, P_level) < 0.77f && terminalChannel() == 2, "turned"); shot("21-level");
  knobPress(); is(!terminalEditing() && !terminalHome(), "pressed: done with it"); tap(M2); knob(-5); is(par(2, P_pan) < 0.5f, "M2: pan"); knobHold(600); is(!terminalEditing() && !terminalHome(), "the knob held: done with it");
  tap(M3); is(par(2, P_mute) == 1, "M3: mute"); shot("22-muted"); tap(M3); tap(M4); is(par(2, P_mute) == 0 && par(2, P_solo) == 1, "M4: solo"); tap(M4);
  auto foot = [](const char *t) { return foot_.find(t) != foot_.npos; };
  is(foot(UP ? "CPU 23%  Drop 0" : "CPU 23%   Dropouts 0"), "how busy it is, in the foot of the mixer");
  run(5000); const int feet = feet_; for (int i = 0; i < 40; i++) { cpu_ = 20 + i % 8; run(250); } is(feet_ == feet, "a small move of it does not have the panel redraw");
  cpu_ = 64; run(1000); is(foot("CPU 64%") && feet_ == feet + 1, "a big one does"); dropouts_ = 3; run(500); is(foot(UP ? "Drop 3" : "Dropouts 3"), "a dropout at once"); shot("22-busy"); cpu_ = 23; dropouts_ = 0; run(5000);
  knobPress(); shot("23-no-effects"); tap(M1); shot("24-add"); tap(M1); is(chain(2) == "100000" && par(2, P_drvOn) == 1, "distortion added"); is(!terminalHome(), "and back in the mixer");
  knob(1); knobPress(); tap(M4); is(chain(2) == "150000" && par(2, P_echoOn) == 1, "the fourth of those left: echo");
  knob(1); tap(M1); knob(4); knobPress(); shot("25-chain"); is(chain(2) == "157000", "a filter, picked with the knob");
  tap(M3); knob(-1); shot("26-moving"); is(chain(2) == "175000" || chain(2) == "175000", "moved up one"); knob(-3); is(chain(2) == "715000", "to the top, and no further"); knobPress();
  tap(M2); is(par(2, P_fltOn) == 0, "off"); shot("27-off"); tap(M2); is(par(2, P_fltOn) == 1, "and on");
  tap(M1); shot("28-filter"); tap(M2); const float hz = par(2, P_fltCut); knob(-4); shot("28a"); is(par(2, P_fltCut) < hz, "its cutoff turned"); report({M2}, 600); wired(2, 10); wired(2, 90); report({}, 400); is(fabsf(par(2, P_fltCut) - 90 / 127.0f) < 0.001f, "a wired knob for it: this strip's"); knobPress(); midimapLoad();
  tap(TRIANGLE); is(!terminalHome(), "back to the chain"); shot("28b-back"); tap(M4); is(chain(2) == "150000" && par(2, P_fltOn) == 0, "removed");
  bool same = true;
  for (int ms = 0; ms < 300; ms += 50) {  // a page empties the chain while the cursor is at its end: a key pressed at once changes nothing
    knob(9); run(ms); engine.setParam(2, P_fx1, 0); engine.setParam(2, P_fx1 + 1, 0);
    float was[PARAM_COUNT]; for (int i = 0; i < PARAM_COUNT; i++) was[i] = par(2, i);
    tap(M2); for (int i = 0; i < PARAM_COUNT; i++) same &= par(2, i) == was[i];
    engine.setParam(2, P_fx1, 1); engine.setParam(2, P_fx1 + 1, 5); run(); knob(-9);
  }
  is(same, "a chain emptied elsewhere");
  knob(3); shot("29-send"); tap(M1); knob(10); is(par(2, P_send1) > 0.04f && par(2, P_send2) == 0, "how much goes to FX 1"); knobPress(); knob(1); tap(M1); knob(4); is(par(2, P_send2) > 0, "and to FX 2"); knobPress();
  tap(TRIANGLE); is(!terminalHome(), "triangle: out of the effects first"); knob(7); is(terminalChannel() == 8, "on the FX channels the numpad's channel stays");
  knobPress(); tap(M1); shot("29b-add-to-fx"); for (int i = 0; i < 5; i++) knob(1); knobPress(); is(chain(9) == "600000" && par(9, P_reverbSend) == 1, "a reverb on FX 1, all of it"); shot("29c-fx1");
  tap(TRIANGLE); knob(1); knobPress(); tap(M1); for (int i = 0; i < 5; i++) knob(1); knobPress(); is(chain(10) == "600000", "and one on FX 2"); shot("29d-two-reverbs"); tap(M4); is(chain(10) == "000000", "off it"); tap(TRIANGLE); tap(M1); knob(-5); is(par(10, P_level) < 0.8f && par(7, P_level) == PARAM_INFO[P_level].def, "an FX channel's own level"); knobPress();
  tap(M4); is(par(10, P_solo) == 0, "no solo there");
  knob(3); const float vol = par(0, P_volume); tap(M1); knob(-4); is(par(0, P_volume) < vol, "the master"); shot("29e-master"); knobPress();
  knobPress(); tap(M1); shot("29e-add-to-master"); for (int i = 0; i < 10; i++) knob(1); knobPress(); is(chain(11) == "1100000" && par(11, P_limOn) == 1 && par(0, P_limOn) == 0, "a limiter on the master");
  knob(1); tap(M1); knob(1); knobPress(); is(chain(11) == "1120000", "and an EQ"); tap(M3); knob(-1); knobPress(); is(chain(11) == "2110000", "moved before it"); shot("29e-master-chain");
  tap(M1); tap(M1); const float low = par(11, P_eqLow); knob(4); is(par(11, P_eqLow) > low && par(7, P_eqLow) == PARAM_INFO[P_eqLow].def, "the master's own settings"); knobPress(); tap(TRIANGLE);
  tap(M4); is(chain(11) == "1100000", "removed"); knob(1); tap(M1); for (int i = 0; i < 5; i++) knob(1); knobPress(); is(chain(11) == "1160000" && par(11, P_reverbOn) == 1, "a reverb on the master"); shot("29e-master-reverb");
  tap(TRIANGLE); knob(-2); knobPress(); shot("29e-fx1"); tap(TRIANGLE); knob(2); knobPress(); knob(1); tap(M4); is(chain(11) == "1100000", "and off it"); tap(TRIANGLE);
  report({TRIANGLE}, 100); knob(-6); report({}, 100); is(!terminalHome() && terminalChannel() == 2, "triangle held: the channel, also here"); shot("29f-channel");
  tap(TRIANGLE); is(terminalHome(), "triangle: home");
  for (int i = 0; i < PARAM_COUNT; i++) if (PARAM_INFO[i].scope == PS_MIXER && strcmp(PARAM_INFO[i].group, "Mixer") && strcmp(PARAM_INFO[i].group, "Chain") && strcmp(PARAM_INFO[i].label, "Effect") && !terminalHas(i)) missing += std::string(PARAM_INFO[i].name) + " ";
  is(missing.empty(), ("every setting of an effect is in the Mix tab, but for: " + missing).c_str());
  terminalSetChannel(0);
  // A mix as it might be, for a picture.
  { static const float SEND[8][2] = {{.5f, .2f}, {.3f, 0}, {.4f, .6f}, {0, 0}, {.25f, .1f}, {0, .35f}, {0, 0}, {.7f, 0}}, LEVEL[8] = {.72f, .64f, .8f, .56f, .8f, .6f, .8f, .48f};
    float was[Engine::STRIPS][PARAM_COUNT];
    for (int ch = 0; ch < Engine::STRIPS; ch++) for (int i = 0; i < PARAM_COUNT; i++) was[ch][i] = engine.getParam(ch, i);
    static const int SOUND[8] = {17, 49, 4, 6, 24, 12, 33, 9};
    for (int ch = 0; ch < 8; ch++) {
      terminalSetChannel(ch); twice(CIRCLE); digits(std::to_string(SOUND[ch]).c_str()); tap(ENTER);
      engine.setParam(ch, P_level, LEVEL[ch]); engine.setParam(ch, P_send1, SEND[ch][0]); engine.setParam(ch, P_send2, SEND[ch][1]);
      for (int i = 0; i < 6; i++) engine.setParam(ch, P_fx1 + i, 0);
    }
    engine.setParam(9, P_fx1, 6); engine.setParam(9, P_reverbSend, 1); engine.setParam(9, P_reverbOn, 1); engine.setParam(10, P_fx1, 5); engine.setParam(10, P_echoOn, 1); engine.setParam(10, P_echoSend, 1); engine.setParam(10, P_fx2, 7); engine.setParam(10, P_fltOn, 1);
    engine.setParam(0, P_fx1, 1); engine.setParam(0, P_drvOn, 1); engine.setParam(0, P_fx2, 7); engine.setParam(0, P_fltOn, 1); engine.setParam(0, P_fx3, 3); engine.setParam(0, P_cpOn, 1); engine.setParam(0, P_cpKey, 2);
    terminalSetChannel(0); tap(TRIANGLE); shot("29m-mix"); knobPress(); knob(4); tap(M1); shot("29n-send"); knobPress(); tap(TRIANGLE); knob(10); knobPress(); shot("29o-fx2"); tap(TRIANGLE); tap(TRIANGLE);
    for (int ch = 0; ch < Engine::STRIPS; ch++) for (int i = 0; i < PARAM_COUNT; i++) engine.setParam(ch, i, was[ch][i]);
    terminalSetChannel(0); is(terminalHome(), "home from the picture"); }
  { // The Song tab: a small song, seen and edited.
    for (int p = 0; p < 16; p++) engine.song.clear(p);
    while (engine.song.list().count) { Song::ClipOp o = {}; o.c = engine.song.list().clips[0]; engine.song.editList(&o, 1); }
    static float was[8][PARAM_COUNT]; for (int ch = 0; ch < 8; ch++) for (int i = 0; i < PARAM_COUNT; i++) was[ch][i] = engine.getParam(ch, i);
    static const int SOUND[] = {12, 9, 5, 20, 25};
    for (int ch = 0; ch < 5; ch++) { terminalSetChannel(ch); twice(CIRCLE); digits(std::to_string(SOUND[ch]).c_str()); tap(ENTER); }
    auto put = [](int p, int start, int len, int ch, int key) { Song::Op o; o.add = 1; o.n = {(uint16_t)start, (uint16_t)len, (uint8_t)ch, (uint8_t)key, 100, 0, 0, 0}; engine.song.edit(p, &o, 1); };
    auto clip = [](int t, int kind, int index, int bar, int bars) { Song::ClipOp o; o.add = 1; o.c = {(uint32_t)bar * 384, (uint16_t)(bars * 384), 0, (uint8_t)t, (uint8_t)kind, (uint8_t)index, 0}; engine.song.editList(&o, 1); };
    auto clips = [](int t) { int n = 0; const Song::List &l = engine.song.list(); for (int i = 0; i < l.count; i++) n += l.clips[i].track == t; return n; };
    for (int i = 0; i < 4; i++) { put(0, i * 96, 24, 0, 60); put(1, i * 96 + 48, 12, 1, 60); }
    engine.song.setLength(2, 4); engine.song.setLength(3, 4);
    static const int BASS[] = {36, 36, 48, 36, 32, 32, 44, 32, 41, 41, 53, 41, 43, 43, 55, 46}, ROOT[] = {60, 56, 53, 55};
    for (int i = 0; i < 16; i++) { put(2, i * 96 + 24, 60, 2, BASS[i]); }
    for (int b = 0; b < 4; b++) for (int k : {0, 3, 7, 10}) put(3, b * 384, 360, 3, ROOT[b] + k);
    static const int LEAD[] = {72, 75, 79, 77, 75, 74, 72, 67}; for (int i = 0; i < 8; i++) put(4, i * 48, 40, 4, LEAD[i]);
    clip(0, 0, 0, 0, 32); clip(1, 0, 1, 4, 12); clip(1, 0, 1, 20, 12); clip(2, 0, 2, 8, 24); clip(3, 0, 3, 0, 16); clip(3, 0, 3, 24, 8); clip(4, 0, 4, 16, 8);
    terminalSetChannel(0); tap(SQUARE); shot("30a-song"); knob(2); knobPress(); shot("30b-song-frame"); knobPress(); knobPress(); knobPress(); 
    is(clips(0) == 1, "the song as it is"); tap(M1); is(clips(0) == 2 && engine.song.list().clips[0].len == 8 * 384, "Num takes the frame out of a block"); shot("30c-song-cut"); tap(M1); is(clips(0) == 2 && engine.song.list().clips[0].len == 12 * 384, "and puts it back in, joined");
    report({SLASH}, 100); knob(1); report({}, 200); { bool ok = false; const Song::List &l = engine.song.list(); for (int i = 0; i < l.count; i++) ok |= l.clips[i].track == 1 && l.clips[i].index == 2 && l.clips[i].start == 8 * 384 && l.clips[i].len == 4 * 384; is(ok, "/ held and the knob: the next pattern"); } shot("30d-song-other"); report({SLASH}, 100); knob(-1); report({}, 200);
    is(sent.find("90:") == std::string::npos, "nothing sounds"); tap(K1); is(sent.find("90:") != std::string::npos, "the keys play");
    report({0x6E}, 100); knob(1); report({}, 100); shot("30e-song-down");
    report({MINUS}, 100); { report({MINUS, 0x6E}, 60); report({MINUS}, 5); knobPress(); } report({}, 200); shot("30f-pattern"); { const int notes = engine.song.get(4).count;
      is(terminalChannel() == 4, "a pattern opened: its channel"); is(clips(4) == 2, "in a block that was put there"); tap(K1); is((int)engine.song.get(4).count == notes + 3, "a chord key puts its notes"); tap(M1); report({0x6E}, 5); report({}, 5); shot("30g-pattern-note");
      knob(-1); tap(M1); is((int)engine.song.get(4).count == notes - 1, "Num deletes all of them there"); tap(M4); is(engine.song.get(4).len == 2 * 384, "twice as long"); terminalTake(3); shot("30g2-take"); report({SQUARE}, 60); report({SQUARE, CROSS}, 60); report({}, 200); shot("30g3-undone"); report({SQUARE}, 60); report({SQUARE, CROSS}, 60); report({}, 200); run(7000); tap(M4); shot("30h-pattern-long"); }
    press(M4); is(sent.find("play") != std::string::npos, "M4 plays it"); run(600); shot("30i-pattern-plays"); press(M4); sent = ""; knobHold(700); run(400);
    tap(SQUARE); shot("30j-song-menu"); knob(UP ? 30 : 5); knob(-1); knobPress(); shot("30k-line"); is(engine.song.getAuto(0).count == 2, "an automation of the last setting"); { report({0x6E}, 100); knob(-20); report({}, 100); knob(6); knobPress(); report({0x6E}, 100); knob(12); report({}, 100); is(engine.song.getAuto(0).count == 3, "a point by turning"); knob(9); tap(M3); tap(M3); is(engine.song.getAuto(0).count == 4, "or by M3"); shot("30l-line-points"); knob(-4); report({NUM}, 100); knob(6); report({}, 200); shot("30la-line-bent"); { bool bent = false; const Song::Auto &a = engine.song.getAuto(0); for (int i = 0; i < a.count; i++) bent |= a.pts[i].tension == 60; is(bent, "Num held and the knob: bent"); }
    report({NUM}, 100); { report({NUM, 0x6E}, 60); report({NUM}, 5); knobPress(); } report({}, 200); shot("30lb-line-double"); is(engine.song.getAuto(0).count == 4, "no point was put in"); knob(4); tap(M1); is(engine.song.getAuto(0).count == 3, "Num takes it out"); tap(M1); }
    knobHold(700); run(400); shot("30m-song-line"); is(clips(5) == 1, "on a track of its own"); press(M4); run(500); shot("30n-song-plays"); press(M4);
    { static Song::Auto a = engine.song.getAuto(0); a.len = 4 * 384; a.count = 4;   // automation beside notes
      const AutoPoint P[] = {{0, 6000, 50, 0}, {768, 60000, 0, 0}, {960, 30000, -40, 0}, {1535, 6000, 0, 0}}; memcpy(a.pts, P, sizeof P); engine.song.setAuto(1, a);
      Song::ClipOp o = {1, {0, 8 * 384, 0, 5, CLIP_AUTO, 1}}; engine.song.editList(&o, 1); o.c.start = 12 * 384; o.c.len = 4 * 384; engine.song.editList(&o, 1); run(400); tap(SQUARE); tap(SQUARE); tap(SQUARE); run(500); shot("30r-song-automation"); }
    report({CIRCLE}, 50); report({CIRCLE, CROSS}, 100); report({CROSS}, 50); report({}, 400); shot("30o-help-song"); report({CIRCLE, CROSS}, 100); report({}, 400);
    tap(SQUARE); tap(SQUARE); is(terminalHome(), "square: the settings, then home");
    for (int t = 0; t < 16; t++) while (clips(t)) { const Song::List &l = engine.song.list(); Song::ClipOp o = {}; for (int i = 0; i < l.count; i++) if (l.clips[i].track == t) o.c = l.clips[i]; engine.song.editList(&o, 1); }
    for (int p = 0; p < 16; p++) engine.song.clear(p);
    tap(SQUARE); shot("30p-song-empty"); tap(M1); is(clips(2) == 1, "a first block"); shot("30q-song-first"); tap(M1); tap(SQUARE); knob(-5); tap(SQUARE);
    for (bool chords : {false, true}) { if (chords) { report({DOT}, 600); report({}, 100); } report({CIRCLE, CROSS}, 100); report({}, 400); shot(chords ? "38b-help-chords" : "38a-help-home"); knobPress(); is(terminalHome(), "help, and back"); } report({DOT}, 600); report({}, 100);
    tap(TRIANGLE); report({CROSS, CIRCLE}, 100); report({}, 400); shot("38c-help-mix"); knobHold(700); run(500); tap(CROSS); report({CROSS, CIRCLE}, 100); report({}, 400); shot("38d-help-menu"); knobPress(); tap(CROSS); is(terminalHome(), "home again");
    for (int ch = 0; ch < 8; ch++) for (int i = 0; i < PARAM_COUNT; i++) engine.setParam(ch, i, was[ch][i]); terminalSetChannel(0); terminalSetPattern(0); run(7000); }
  tap(SQUARE); tap(SQUARE); shot("30-song"); tap(M1); shot("31-pattern"); tap(M2); knob(1); is(terminalSongModeOn(), "plays the song"); tap(SQUARE); shot("32-song-mode");
  tap(M2); shot("34-scale"); tap(M1); knob(2); is(k0State().v[K0_ROOT] == 2, "the root in the menu"); 
  is(partnerGet() == 2, "major's partner is minor"); tap(M3); knob(3); is(partnerGet() == 5, "now Dorian"); shot("34c-partner"); knobPress(); tap(M2); knob(1); run(400); is(partnerGet() == 1, "minor's own is still major"); shot("34d-partner-minor"); knob(-1); knobPress(); is(partnerGet() == 5, "major's is kept"); tap(M3); knob(-3); knobPress(); tap(M4); knob(3); is(keyChangeGet() == 3, "the key change"); shot("34e-key-change"); knob(-3); knobPress(); tap(SQUARE); tap(M3); tap(M2); knob(1); is(morphGet(), "Morph in the menu"); knob(-1); is(!morphGet(), "and off"); knobPress(); tap(M4); knob(1); is(smoothGet(), "smooth chords on"); shot("35-chord-shape"); knobPress(); knob(1); knobPress(); is(slideText(slideGet()) == "0.12 s", "the bass slides in an eighth of a second"); knob(2); is(slideText(slideGet()) == "0.30 s", "or slower"); shot("35b-bass-slide"); knobPress(); tap(SQUARE); shot("36-song-root"); tap(M4); shot("37-load-song");
  tap(CROSS); knob(-20); knob(UP ? 12 : 4); knobPress(); shot("40b-synth-link"); knob(2); knobPress(); knob(1); knobPress(); is(par(0, P_ensOn) == 1, "ensemble on");
  knob(2); knobPress(); shot("40c-second-synth"); knob(1); knobPress(); knob(1); knobPress(); is(par(1, P_ensCh) == 1 && par(0, P_ensCh) == 0, "channel 2 to the second synth"); shot("40d-picked");
  engine.setParam(1, P_ensCh, 0); engine.setParam(0, P_ensOn, 0); while (!terminalHome()) { run(500); tap(CROSS); }
  tap(SQUARE); tap(SQUARE); knob(-30); knob(UP ? 13 : 4); shot("40e0-song-setup"); knobPress(); shot("40e-playlists"); knob(7); knobPress(); knobPress(); shot("40f-all-songs"); is(playlistsPlace("Night drive") == 2, "all songs has them all"); knobHold(700); run(400);
  knob(1); knobPress(); is(playlistsChosen() == "Playlist 1" && !playlistsSongs().length(), "a new playlist"); knob(-1); knobPress(); knob(1); knobPress(); knob(-1); knobPress(); is(playlistsSongs() == "Night drive\nFirst song\n", "its songs, in the order they were picked"); shot("40g-songs-in-it");
  knobPress(); is(playlistsSongs() == "Night drive\n", "and out again"); knobHold(700); run(400); shot("40h-a-playlist"); knob(2); knobPress(); is(playlistsChosen() == "Playlist 1", "asks first"); knobPress(); is(!playlistsChosen().length(), "deleted"); while (!terminalHome()) { run(500); tap(SQUARE); }
  tap(CROSS); knob(-20); shot("40-setup"); tap(M1); shot("41-display"); tap(M4); knob(2); is(timing_ == TIMING_MOST / 2 + 2, "picture timing"); knob(-2); knobPress(); knob(2); knobPress(); knob(-1); is(!flipped_, "flip screen"); shot("41-screen"); knobPress();
  knob(-1); knobPress(); knob(1); is(panelDark(), "dark mode"); shot("41b-dark"); knobPress(); tap(CROSS); tap(CROSS); shot("41c-dark-home"); tap(CROSS); tap(M1); knob(40); knob(-2); knobPress(); knob(-1); is(!panelDark(), "and light again"); knobPress(); knob(-40);
  tap(M1); shot("41d-key-lights"); is(lightGet(0) == 2, "notes ripple"); is(lightsOnGet(), "all lights are on"); tap(M1); knob(-1); is(!lightsOnGet(), "all off"); shot("41d2-lights-off"); knob(1); is(lightsOnGet(), "and on"); knobPress(); tap(M4); is(lightGet(2) == 14 && lightGet(8) == 15, "0 and - have their own"); knob(-3); is(lightGet(2) == 11, "0 has another effect"); is(lightGet(0) == 2 && lightGet(1) == 9, "and nothing else"); knob(9); is(lightGet(2) == 15, "up, to the last"); knob(-1); knobPress(); knob(7); shot("41e-key-lights-end"); tap(CROSS);
  { // A save from before 0 and - had effects of their own: the old defaults go, other choices stay.
    run(7000); std::string &save = Preferences::all()["set"]; const std::string now = save; const int row = now.size() - 16 - M_SETTINGS;   // the last four: Morph, all the lights and the preset warning
    is(now.size() > 12 && now[row + 2] == 14, "saved");
    save = now.substr(0, now.size() - 6 - M_SETTINGS); save[row + 2] = 11; save[row + 8] = 8; save[row + 1] = 11; k0Restore(); is(lightGet(2) == 14 && lightGet(8) == 15 && lightGet(1) == 11, "an old save");
    save = now; save[row + 2] = 11; k0Restore(); is(lightGet(2) == 11, "a new one is as it was set"); save[row + 11 - 1] = 1; save[row + 1] = 3; k0Restore(); is(lightGet(2) == 11 && lightGet(1) == 9, "one in between: the chords ripple"); save = now; save[row + 1] = 3; k0Restore(); is(lightGet(1) == 3, "Bloom, chosen since"); save = now; slideSet(0); k0Restore(); is(lightGet(2) == 14 && lightGet(1) == 9 && slideGet() == 4, "back, the slide too"); slideSet(2);
    save[row + 11 - 1] = 2; save[row + 12 + (int)M_HOLD * M_KEYS + 1] = 0; k0Restore(); is(mKeyGet(M_GESTURES + M_HOLD) == MK_ASSIGN, "M2 held, from before it assigned a knob"); save = now; k0Restore();
    { const int click = K_SQUARE * M_GESTURES + M_CLICK; save[row + 11 - 1] = 3; save[row + 12 + (int)M_CLICK * M_KEYS + K_SQUARE] = save[row + 12 + (int)M_DOUBLE_CLICK * M_KEYS + K_SQUARE] = 0; k0Restore(); is(mKeyGet(click) == MK_VOTE_UP && mKeyGet(click + 1) == MK_VOTE_DOWN, "square and the knob clicked, from before votes"); save = now; k0Restore(); }
    mKeySet(M_TAP, MK_HELP); mKeySet(M_SETTINGS - 1, MK_PLAY); run(7000); const std::string set = save; save = now; k0Restore(); is(mKeyGet(M_TAP) == MK_UNDO && mKeyGet(M_SETTINGS - 1) == 0, "a key's tap as it was"); save = set; k0Restore(); is(mKeyGet(M_TAP) == MK_HELP && mKeyGet(M_SETTINGS - 1) == MK_PLAY, "what the keys do is kept"); save = now; k0Restore(); run(7000); }
  { // What the numpad is told, put together again as its firmware does it (lights.c, k0_lights_link).
    int what, value, heardOf[64], n = 0; uint8_t s[6]; bool ok = true;
    memset(heardOf, -1, sizeof heardOf); memset(sayLeft, 2, sizeof sayLeft);
    while (lightNext(what, value) && n++ < 99) {
      lightSteps(what, value, s);
      int got[6]; for (int i = 0; i < 6; i++) { got[i] = s[i] >> 2 & 7; ok &= (s[i] >> 1 & 1) == !(i % 2) && !(s[i] & ~0x1E); }
      const int w = got[0] << 3 | got[1], v = got[2] << 3 | got[3];
      ok &= (got[4] << 3 | got[5]) == ((w * 5 + v * 3 + 42) & 63);
      heardOf[w] = v;
    }
    is(ok && n == 2 * SAID, "everything, twice each"); is(heardOf[18] == 0 && heardOf[19] == fxState().character[0] && heardOf[34] == fxState().character[15] && (heardOf[35] << 6 | heardOf[36]) == lroundf(engine.tempoNow() * 10) && heardOf[38] == 2 && heardOf[40] == 20 && heardOf[41] == 0, "the live effects too"); is(heardOf[0] == 2 && heardOf[9] == 14 && heardOf[6] == 15 && heardOf[2] == 4 && heardOf[16] == 1 && heardOf[17] == padTone() && heardOf[53] == 1, "and the right ones");
    lightSet(0, 5); is(lightNext(what, value) && what == 0 && value == 5 && lightNext(what, value) && !lightNext(what, value), "a change alone"); lightSet(0, 2);
    while (lightNext(what, value)) {}
    fxPut(0, LiveFx::ECHO, 1); is(lightNext(what, value) && what == 19 + LiveFx::ECHO && value == 1, "an effect turned"); fxPut(0, LiveFx::ECHO, 4); while (lightNext(what, value)) {}
    fxKey(FX_PAGE, LiveFx::HALF, true); is(lightNext(what, value) && what == 43 && value == 8, "held on a page: the numpad can't know"); fxKey(FX_PAGE, LiveFx::HALF, false); while (lightNext(what, value)) {}
    }
  knob(UP ? -30 : -6);
  tap(M2); knob(1); is(wall_ == 1, "the wallpaper"); shot("42b-wallpaper"); knob(-1); is(!wall_, "and off"); knobPress(); tap(CROSS); knob(-20); knob(UP ? 12 : 4); knobPress(); shot("42c-link"); tap(CROSS); knob(UP ? 3 : 1); knobPress(); knob(2); knobPress(); is(builds_ == 1, "Update looks for a new build"); is(terminalHas(P_cpuLimit), "the last row of the menus has room"); shot("42-system"); tap(CROSS);
  knob(-20); knob(UP ? 6 : 2); knobPress(); shot("43a-buttons"); knob(1); knobPress(); shot("43b-button"); knobPress(); knob(1); is(mKeyGet(M_TAP) == MK_UNDO + 1, "what a tap does, in the menu"); knob(-1); knobPress(); tap(CROSS); tap(CROSS); is(!terminalHome(), "back in Setup");
  knob(-20); knob(UP ? 9 : 3); knobPress(); shot("43-numpad"); tap(M2); shot("44-keys"); knob(30); shot("45-keys-end"); tap(CROSS); tap(CROSS);
  tap(CROSS); is(terminalHome(), "home from Setup"); press(M4); report({K1}, 200); shot("50-playing"); report({}, 100);
  { const bool chords = blepadHelp() == HELP_CHORDS;
    auto single = [&](bool on) { if ((blepadHelp() == HELP_CHORDS) == on) { report({DOT}, 700); report({}, 400); } };
    single(true);
    static const int TUNE[] = {48, 60, 64, 67, 72, 67, 76, 72, 53, 65, 69, 72, 77, 72, 81, 77};
    twice(CIRCLE); digits("17"); tap(ENTER); sent = "";
    panelSetWallpaper(1); run(700); tap(CROSS); shot("74-setup-over"); is(!terminalHome(), "a tab opens over a wallpaper"); while (!terminalHome()) { run(500); tap(CROSS); }
    panelSetWallpaper(0);
    linked = false; run(700); shot("75-no-numpad"); is(ink(0, 236) > 500, "without the numpad: how to get it going");
    linked = true; run(700); panelSetWallpaper(1); linked = false; run(700); shot("75c-moon-no-numpad"); is(ink(UP ? 300 : 100, BAND_END) > 6000, "without the numpad: the wallpaper all the same"); linked = true; battery = 14; songName_ = "Jazzy Chords"; songChanged_ = true; run(700); shot("75d-low-unsaved"); report({DOT}, 600); report({}, 700); shot("75e-low-chords"); report({DOT}, 600); report({}, 100); battery = 87; songName_ = ""; songChanged_ = false; run(700);
    // The wallpapers, with the texts over them.
    panel.dark(true); engine.setParam(terminalChannel(), P_mode, 0);   // Voice would need words
    static const char *const NAMES[] = {"moon", "sunset", "ridges", "planets", "beach", "flight", "deep", "rocket", "aurora"};
    for (int s = 0; s < (UP ? 9 : 6); s++) {
      panelSetWallpaper(1 + s); single(true); run(300);
      const std::string name = std::string("77-") + NAMES[s];
      if (wallpaper.hears()) { for (int k : TUNE) play({k - 12, k, k + 7}, 5, 7); play({36, 48, 60, 64, 67, 72}, 20, 24); }
      shot((name + "-notes").c_str());
      static uint8_t was[eink::Panel::BYTES]; memcpy(was, panel.canvas.getBuffer(), sizeof was);
      auto same = [&] { return !memcmp(was, panel.canvas.getBuffer(), sizeof was); };
      if (wallpaper.hears()) { for (int i = 0; i < 90; i++) play({}, 0, 1); memcpy(was, panel.canvas.getBuffer(), sizeof was); play({}, 0, 30); is(same(), "silence: it stands still"); play({60, 67}, 10, 14); is(!same(), "and goes on with a sound"); }
      else { report({}, 100); run(2600); is(!same(), "it moves"); run(s == 5 ? 164000 : s == 4 ? 122000 : 62000); memcpy(was, panel.canvas.getBuffer(), sizeof was); run(9000); is(same(), "and stops a while after the last key");
        if (s == 4 || s == 5) { report({DOT}, 100); report({}, 100); for (int i = 0; i < (s == 4 ? 60 : 81); i++) { run(1600); char n[24]; snprintf(n, sizeof n, "beach/%c%02d", s == 4 ? 'b' : 'f', i); shot(n); } } }
      { report({}, 100); beatOn_ = true; run(1500); latest_ = 0; early_ = 9999; const uint32_t n = wallpaper.steps(); if (wallpaper.hears()) play({60, 67}, 60, 80); else run(8000); is(wallpaper.steps() - n >= 3 && latest_ <= 5 && early_ >= 760, "with the music: steps, all on the beat"); beatOn_ = false; }
      single(false); report({K1, STAR}, 300); shot((name + "-chords").c_str()); report({}, 100);
    }
    // "Show keys" off, as it is at first: the wallpaper in every mode, with a line of text.
    panelSetKeys(false); panelSetWallpaper(1); single(true); run(700); report({}, 100); run(63000); shot("79a-keys-off-notes");
    { const int from = UP ? 130 : 100, notes = ink(from, BAND_END); single(false); run(63000); shot("79b-keys-off-chords"); is(abs(ink(from, BAND_END) - notes) < (UP ? 1000 : 300), "chords, keys off: the wallpaper as with notes");
      report({K1}, 600); shot("79c-keys-off-chord"); report({}, 100);
      tap(M3); run(63000); is(terminalFxOpen(), "Live FX, keys off"); shot("79d-keys-off-fx"); is(abs(ink(from, BAND_END) - notes) < (UP ? 1000 : 300), "the wallpaper there too");
      report({K1}, 600); shot("79e-keys-off-fx-on"); report({}, 100); panelSetKeys(true); run(700); shot("79f-keys-on-fx"); is(abs(ink(from, BAND_END) - notes) > (UP ? 3000 : 1000), "keys on: the pad"); panelSetKeys(false); panelSetWallpaper(0); run(700); shot("79g-fx-no-wallpaper"); twice(M3); run(900); if (!terminalHome()) tap(M3); run(700); is(terminalHome(), "and home"); report({}, 700);
      const int foot = ink(BAND_END, UP ? 792 : 272); report({K2}, 700); is(ink(BAND_END, UP ? 792 : 272) > foot + 60, "the chord's name in the foot"); shot("79h-chords-no-wallpaper"); report({}, 100); }
    panelSetKeys(true);
    panel.dark(false); shot("77-beach-light");
    panelSetWallpaper(0); run(700); shot("76-wallpaper-off"); single(!chords); sent = ""; }
  // Every setting of the synth is somewhere in the tabs, but for the displays this board does not have.
  sent = "";
  srand(1);
  const uint8_t any[] = {CIRCLE, TRIANGLE, SQUARE, CROSS, M1, M2, M3, M4, K1, K5, NUM, STAR, PLUS, DOT};
  for (int i = 0; i < 3000; i++) { if (rand() % 4) press(any[rand() % sizeof any], 20); else if (rand() % 3) knob(rand() % 9 - 4); else if (rand() % 2) knobPress(); else knobHold(rand() % 800); }
  if (!terminalHome()) { tap(CROSS); while (!terminalHome()) tap(CROSS); }
  is(terminalHome(), "3000 random presses, and home again");
  printf("%d checks, %d failed\n", checks, failed);
  return failed != 0;
}
