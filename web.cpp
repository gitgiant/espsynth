#include "board.h"
#include "matrixlink.h"
#include "ensemblelink.h"
#include "pins.h"
#include "display.h"
#include "web.h"
#include <Arduino.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_core_dump.h>
#include "audio.h"
#include "k0.h"
#include "extras.h"
#include "newbuild.h"
#include "fxpad.h"
#include "protocol.h"
#include "page_gz.h"   // made by tools/build.py from web/
#include "secrets.h"
#include "store.h"
#include "words.h"
#include "hits.h"
#include "playlists.h"
#include "samples.h"
#include "card.h"
#include "slices.h"
#include "midimap.h"
#include "terminal.h"
#if BOARD_PANEL
#include "panel_here.h"
#endif
#include "src/engine/platform.h"

static WebServer http(80);
static WebSocketsServer ws(81);
static void sendAuto(int client, int index);
static void sendPlayhead();
static void sendNotice(int client, const String &text, bool problem = false);

// ---------- WebSocket ----------

static const int CHANNELS = Engine::NUM_CHANNELS;
// A page is a WebSocket connection, or the e-ink terminal (terminal.cpp), which is reached inside
// the firmware: it takes the last number. Everything below treats them alike.
static const int WS_CLIENTS = WEBSOCKETS_SERVER_CLIENT_MAX;
static const int TERMINAL = WS_CLIENTS;
static const int CLIENTS = WS_CLIENTS + 1;
static_assert(CLIENTS <= 8, "silentBy and listenBy hold a bit per page");
static bool terminalOpen = false;
static bool pageOpen(int client) {
  return client == TERMINAL ? terminalOpen : client >= 0 && client < WS_CLIENTS && ws.clientIsConnected(client);
}
static void toPage(int client, const uint8_t *msg, size_t len) {
  if (client == TERMINAL) { if (terminalOpen) terminalFromSynth(msg, len); }
  else ws.sendBIN(client, msg, len);
}
static void toAll(const uint8_t *msg, size_t len) {
  ws.broadcastBIN(msg, len);
  if (terminalOpen) terminalFromSynth(msg, len);
}

// Which notes each page is holding, so that a page that goes away releases its own notes
// and nobody else's (one bit per note).
static uint8_t heldBy[CLIENTS][CHANNELS][16];
static uint16_t bentBy[CLIENTS];   // a bit per channel whose pitch bend this page moved
static int scopeClient = -1;      // the page waiting for a snapshot of the output
static uint8_t silentBy;          // a bit per page that asked for silence at the amp (tests)
static Engine::Stats lastStats;  // the last meter's (where the sequencer is)
static int learnClient = -1;      // the page waiting to hear a MIDI control (MSG_MIDI_LEARN)
static int activeClient = -1;     // the page that sent something last (it gets MIDI actions)
static uint8_t listenBy;          // a bit per page that plays the sound itself (MSG_LISTEN)

// Silence at the amp lasts while any page that asked for it is still connected.
static void setSilent(int client, bool on) {
  const uint8_t was = silentBy;
  if (on) silentBy |= 1 << client; else silentBy &= ~(1 << client);
  if (!was == !silentBy) return;
  audioSilent(silentBy != 0);
  Serial.println(silentBy ? "Silent: a test is running" : "Sound back on");
}

static uint32_t fxOpenBy;                  // the pages with their Live FX window open, a bit each
static int recordBy = -1;                  // whose Record button is held down
static void releaseClient(int client) {
  if (fxOpenBy >> client & 1) { fxRelease(FX_PAGE); fxOpen(fxOpenBy &= ~(1u << client)); }
  const int64_t now = audioHeardSample(esp_timer_get_time());
  for (int ch = 0; ch < CHANNELS; ch++) {
    for (int n = 0; n < 128; n++) if (heldBy[client][ch][n >> 3] & (1 << (n & 7))) { engine.noteOff(ch, n); recorder.noteOff(ch, n, now); }
    if (bentBy[client] & (1 << ch)) engine.setBend(ch, 0);
  }
  if (recordBy == client) { recordBy = -1; recorder.letGo(now); }
  memset(heldBy[client], 0, sizeof(heldBy[client]));
  bentBy[client] = 0;
  setSilent(client, false);
  listenBy &= ~(1 << client);
  if (learnClient == client) learnClient = -1;
}

static void sendToOthers(const uint8_t *msg, size_t len, int exceptClient) {
  for (int i = 0; i < CLIENTS; i++)
    if (i != exceptClient && pageOpen(i)) toPage(i, msg, len);
}

void webSendParam(int channel, int id, float value, int exceptClient) {
  uint8_t msg[7] = {MSG_PARAMS, (uint8_t)channel, (uint8_t)id};
  memcpy(msg + 3, &value, 4);
  sendToOthers(msg, sizeof(msg), exceptClient);
}

// ---------- recording ----------

// What the recorder changes goes to every page.
static struct : Recorder::Out {
  int takes = 0;                               // times round recorded in this pattern, for the panel
  void notes(int pattern, uint16_t group, int32_t exact8, const SeqNote *n, int count) override {
    static int lastPattern = -1, lastGroup = -1;
    if (pattern != lastPattern) { lastPattern = pattern; takes = 0; }
    if (group != lastGroup) { lastGroup = group; takes++; if (recorder.recording()) terminalTake(takes); }
    uint8_t msg[8 + Recorder::NOTES * sizeof(SeqNote)] = {MSG_REC_NOTES, (uint8_t)pattern};
    memcpy(msg + 2, &group, 2);
    memcpy(msg + 4, &exact8, 4);
    count = min(count, (int)Recorder::NOTES);
    memcpy(msg + 8, n, count * sizeof(SeqNote));
    toAll(msg, 8 + count * sizeof(SeqNote));
  }
  void clips(const Song::ClipOp *ops, int count) override {
    uint8_t msg[2 + Recorder::OUT_CLIPS * 13] = {MSG_PL_EDIT, 0};
    size_t len = 2;
    for (int i = 0; i < count && i < Recorder::OUT_CLIPS; i++, len += 13) {
      msg[len] = ops[i].add;
      memcpy(msg + len + 1, &ops[i].c, sizeof(Clip));
    }
    toAll(msg, len);
  }
  void length(int pattern) override {
    const uint8_t msg[3] = {MSG_SEQ_LENGTH, (uint8_t)pattern, (uint8_t)(engine.song.get(pattern).len / Song::BAR)};
    toAll(msg, 3);
  }
  void automation(int index) override { sendAuto(-1 - 255, index); }
  void notice(const char *text) override { sendNotice(-1, text, true); }
} recOut;
Recorder recorder;
History history;

// A page's stamp (the board's microseconds, the low 32 bits) as a sample heard; the moment the
// message came if it has none or it makes no sense (more than 2 s old or over 100 ms ahead). A
// stamp a little ahead is the page's clock sync being a few ms off: kept, so the note goes where
// the page heard it rather than early.
static int64_t stampOf(const uint8_t *p, size_t len, size_t at) {
  const int64_t now = esp_timer_get_time();
  if (len < at + 4) return audioHeardSample(now);
  uint32_t low;
  memcpy(&low, p + at, 4);
  const int64_t t = now - (int32_t)((uint32_t)now - low);
  return audioHeardSample(t - now > 100000 || now - t > 2000000 ? now : t);
}

// One channel's settings, to one page (or to all of them with client = -1).
// To one page, or to every page (client -1).
static void sendTo(int client, const uint8_t *msg, size_t len) { if (client < 0) toAll(msg, len); else toPage(client, msg, len); }

static void sendChannel(int client, int ch) {
  uint8_t state[2 + 4 * PARAM_COUNT] = {MSG_STATE, (uint8_t)ch};
  for (int i = 0; i < PARAM_COUNT; i++) {
    const float v = engine.getParam(ch, i);
    memcpy(state + 2 + 4 * i, &v, 4);
  }
  sendTo(client, state, sizeof(state));
}

static void sendPatchList(int client) {
  String msg;
  msg += (char)MSG_PATCH_LIST;
  msg += storeListPatches();
  sendTo(client, (const uint8_t *)msg.c_str(), msg.length());
}
static void sendNotice(int client, const String &text, bool problem) {
  uint8_t msg[2 + 120] = {MSG_NOTICE, (uint8_t)(problem ? 1 : 0)};
  const size_t n = min((size_t)text.length(), (size_t)120);
  memcpy(msg + 2, text.c_str(), n);
  sendTo(client, msg, 2 + n);
  if (!problem) terminalNote(text);   // saved, loaded, deleted: the panel says so too
}

static void sendVote(int client) {
  const uint8_t msg[] = {MSG_VOTE, (uint8_t)(storeSongVote() + 1)};
  sendTo(client, msg, sizeof msg);
}
static void sendSongList(int client) {
  String msg;
  msg += (char)MSG_SONG_LIST;
  msg += storeSongName() + "\n" + storeListSongs();
  sendTo(client, (const uint8_t *)msg.c_str(), msg.length());
  sendVote(client);
}

static void sendPlaylists(int client) {
  const String msg = String((char)MSG_PLAYLISTS) + playlistsText();
  sendTo(client, (const uint8_t *)msg.c_str(), msg.length());
}
void webPlaylistsChanged() { sendPlaylists(-1); }

void webSendLists() { sendPatchList(-1); sendSongList(-1); }

static void sendSampleList(int client) {
  static auto &msg = engineBig<uint8_t[5 + Engine::SAMPLE_SLOTS * 34]>();
  size_t n = samplesList(msg, sizeof(msg));
  sendTo(client, msg, n);
  n = tablesList(msg, sizeof(msg));
  sendTo(client, msg, n);
}
void webSendSampleList() { sendSampleList(-1); }

// One pattern's notes, in parts of at most 200 (2 KB each), to one page or to all (client = -1).
static void sendPattern(int client, int pattern) {
  static auto &msg = engineBig<uint8_t[5 + 200 * sizeof(SeqNote)]>();
  const Song::Buf &b = engine.song.get(pattern);
  int at = 0;
  do {
    const int n = min(200, b.count - at);
    msg[0] = MSG_PATTERN;
    msg[1] = pattern;
    memcpy(msg + 2, &b.len, 2);
    msg[4] = (at == 0 ? 1 : 0) | (at + n >= b.count ? 2 : 0);
    memcpy(msg + 5, b.notes + at, n * sizeof(SeqNote));
    sendTo(client, msg, 5 + n * sizeof(SeqNote));
    at += n;
  } while (at < b.count);
}

// The playlist, in parts of at most 200 clips (2.4 KB each), to one page or to all (client = -1).
static void sendPlaylist(int client) {
  static auto &msg = engineBig<uint8_t[4 + 200 * sizeof(Clip)]>();
  const Song::List &l = engine.song.list();
  int at = 0;
  do {
    const int n = min(200, l.count - at);
    msg[0] = MSG_PLAYLIST;
    msg[1] = (at == 0 ? 1 : 0) | (at + n >= l.count ? 2 : 0);
    memcpy(msg + 2, &l.mute, 2);
    memcpy(msg + 4, l.clips + at, n * sizeof(Clip));
    sendTo(client, msg, 4 + n * sizeof(Clip));
    at += n;
  } while (at < l.count);
}

// One automation, to one page or to all but one (client = -1 - except).
static void sendAuto(int client, int index) {
  static auto &msg = engineBig<uint8_t[6 + Song::MAX_POINTS * sizeof(AutoPoint)]>();
  const Song::Auto &a = engine.song.getAuto(index);
  msg[0] = MSG_AUTO; msg[1] = index; msg[2] = a.ch; msg[3] = a.param;
  memcpy(msg + 4, &a.len, 2);
  memcpy(msg + 6, a.pts, a.count * sizeof(AutoPoint));
  const size_t len = 6 + a.count * sizeof(AutoPoint);
  if (client >= 0) toPage(client, msg, len); else sendToOthers(msg, len, -1 - client);
}

// An automation from a page: the whole of it. Passed on as it came; if refused, the sender gets the board's.
static void onAuto(uint8_t client, uint8_t *p, size_t len) {
  if (len < 6) return;
  static auto &a = engineBig<Song::Auto>();
  a.ch = p[2]; a.param = p[3];
  memcpy(&a.len, p + 4, 2);
  a.count = min((len - 6) / sizeof(AutoPoint), (size_t)Song::MAX_POINTS);
  memcpy(a.pts, p + 6, a.count * sizeof(AutoPoint));
  if (a.param < PARAM_COUNT && engine.song.setAuto(p[1], a)) sendToOthers(p, len, client);
  else if (p[1] < Song::AUTOS) sendAuto(client, p[1]);
}

// Parameters that automation clips moved since the last call, to every page (with the meter, so
// about 10 times a second while a song plays): one MSG_PARAMS per channel.
static void sendAutoMoves() {
  for (int ch = 0; ch < Engine::STRIPS; ch++) {
    static auto &msg = engineBig<uint8_t[2 + 5 * PARAM_COUNT]>();
    msg[0] = MSG_PARAMS; msg[1] = ch;
    size_t len = 2;
    for (int w = 0; w < Engine::MARK_WORDS; w++) {
      for (uint32_t bits = engine.takeAutoMarks(ch, w); bits; bits &= bits - 1) {
        const int id = w * 32 + __builtin_ctz(bits);
        const float v = engine.getParam(ch, id);
        msg[len] = id;
        memcpy(msg + len + 1, &v, 4);
        len += 5;
      }
    }
    if (len > 2) toAll(msg, len);
  }
}

// ---------- MIDI mappings ----------

static void sendMidiMap(int client) {
  const size_t room = 2 + MidiMap::MAX * MidiMap::WIRE;
  uint8_t *msg = (uint8_t *)heap_caps_malloc(room, MALLOC_CAP_SPIRAM);   // internal RAM is for Wi-Fi
  if (!msg) return;
  msg[0] = MSG_MIDI_MAP; msg[1] = 0;
  const size_t n = 2 + midimapToWire(msg + 2, room - 2);
  sendTo(client, msg, n);
  free(msg);
}

void webMidiMapChanged() { sendMidiMap(-1); }
bool webLearning() { return learnClient >= 0; }

void webMidiHeard(uint8_t src, uint8_t num, int midiCh, uint8_t value, bool learning) {
  const uint8_t msg[6] = {MSG_MIDI_HEARD, src, num, (uint8_t)midiCh, value, learning};
  if (learning) { toPage(learnClient, msg, sizeof(msg)); return; }
  static uint16_t last[2][128];        // millis(), low bits
  const uint16_t now = millis();
  if ((uint16_t)(now - last[src & 1][num]) < 80) return;
  last[src & 1][num] = now;
  toAll(msg, sizeof(msg));
}

void webMidiAction(uint8_t action, uint8_t ch, uint8_t value) {
  int to = activeClient >= 0 && ws.clientIsConnected(activeClient) ? activeClient : -1;
  for (int i = 0; i < WS_CLIENTS && to < 0; i++) if (ws.clientIsConnected(i)) to = i;
  if (to >= 0) {
    const uint8_t msg[4] = {MSG_MIDI_ACTION, action, ch, value};
    ws.sendBIN(to, msg, sizeof(msg));
    return;
  }
  // No page: play what was played last (the pattern, or the song), and Record.
  if (action == MidiMap::ACT_PLAY) {
    if (engine.playing()) engine.seqStop();
    else if (!playlistsHold()) {
      if (recorder.armed()) engine.seqCountIn(Recorder::COUNT_IN_BARS);
      if (lastStats.songMode) engine.seqPlaySong(0); else engine.seqPlay(lastStats.pattern, 0);
    }
  } else if (action == MidiMap::ACT_RECORD) recorder.arm(!recorder.armed());
}

void webTransport(bool play) {
  if (!play) engine.seqStop();
  else if (lastStats.songMode) engine.seqPlaySong(0);
  else engine.seqPlay(lastStats.pattern, 0);
}

// A page that connects gets the protocol version, the board's current settings, the patch list
// and the patterns and playlist. (Where the sequencer is comes with the next meter, in MSG_PLAYHEAD.)
// The number pad's settings (k0.h), to one page or to all.
static void sendK0(int client) {
  const K0State &k = k0State();
  uint8_t msg[4 + K0_SETTINGS + sizeof k.names] = {MSG_K0, k.present, k.firmware[0], k.firmware[1]};
  memcpy(msg + 4, k.v, K0_SETTINGS);
  size_t n = 4 + K0_SETTINGS;
  for (int i = 0; i < K0_PROFILES; i++) {
    if (i) msg[n++] = '\n';
    memcpy(msg + n, k.names[i], strlen(k.names[i]));
    n += strlen(k.names[i]);
  }
  sendTo(client, msg, n);
}

// The e-ink board's own settings (extras.h): to a page that connects, then to all when one changes. The panel looks for itself.
static void sendExtras(int client) {
  if (!extraCount() || client == TERMINAL) return;
  String names;
  names += (char)MSG_EXTRA_NAMES;
  names += extraNames();
  toPage(client, (const uint8_t *)names.c_str(), names.length());
  uint8_t msg[EXTRA_MESSAGE] = {MSG_EXTRAS};
  toPage(client, msg, 1 + extraState(msg + 1));
}
static void followExtras() {
  static uint32_t at;
  static uint8_t was[EXTRA_MESSAGE];
  static size_t wasLong;
  if (!extraCount() || !ws.connectedClients() || millis() - at < 200) return;
  at = millis();
  uint8_t msg[EXTRA_MESSAGE] = {MSG_EXTRAS};
  const size_t n = 1 + extraState(msg + 1);
  if (n == wasLong && !memcmp(msg, was, n)) return;
  memcpy(was, msg, wasLong = n);
  ws.broadcastBIN(msg, n);
}

// Live FX: to a page that connects, then to all when something changes.
static size_t liveState(uint8_t *to) {
  const FxState s = fxState();
  size_t n = 0;
  auto put = [&](uint8_t b) { to[n++] = b; };
  put(MSG_LIVEFX); put(s.mode);
  put(s.active); put(s.active >> 8); put(s.kept); put(s.kept >> 8);
  put(s.combos); put(s.comboDown); put(s.target); put(s.focus); put(s.dj); put(s.djRes);
  for (int i = 0; i < FX_SETTINGS; i++) put(fxSettingGet(i));
  for (uint8_t c : s.character) put(c);
  for (uint8_t a : s.amount) put(a);
  return n;
}
const int LIVE_MESSAGE = 12 + FX_SETTINGS + 2 * LiveFx::COUNT;
static void sendLive(int client) {
  if (client == TERMINAL) return;
  String names;
  names += (char)MSG_LIVEFX_NAMES;
  names += fxNames();
  for (int i = 0; i < FX_SETTINGS; i++) {
    names += String("\n") + fxSettingName(i) + "\t";
    for (int v = 0; v <= fxSettingMost(i); v++) names += (v ? "|" : "") + fxSettingText(i, v);
  }
  toPage(client, (const uint8_t *)names.c_str(), names.length());
  uint8_t msg[LIVE_MESSAGE];
  toPage(client, msg, liveState(msg));
}
static void followLive() {
  static uint32_t at;
  static uint8_t was[LIVE_MESSAGE];
  if (!ws.connectedClients() || millis() - at < 40) return;
  at = millis();
  uint8_t msg[LIVE_MESSAGE];
  const size_t n = liveState(msg);
  if (!memcmp(msg, was, n)) return;
  memcpy(was, msg, n);
  ws.broadcastBIN(msg, n);
}
static void onLive(int client, const uint8_t *p, size_t len) {
  const int a = len > 3 ? p[3] : 0, b = len > 4 ? p[4] : 0, c = len > 5 ? p[5] : 0;
  switch (p[2]) {
    case 0: fxKey(FX_PAGE, a, b); break;
    case 1: fxKeep(); break;
    case 2: fxCombo(FX_PAGE, a, b); break;
    case 3: fxPut(a, b, a == 2 ? (int8_t)c : c); break;
    case 4: fxSettingSet(a, b); break;
    case 5: if (a) fxOpenBy |= 1u << client; else fxOpenBy &= ~(1u << client); fxOpen(fxOpenBy); break;
    case 6: fxClear(); break;
  }
}

// A channel's drum kit, to one page, or (client < 0) to every page but `except`.
static void sendKit(int client, int ch, int except = -1) {
  static_assert(sizeof(Engine::KitPad) == 8, "protocol.h, MSG_KIT");
  static auto &msg = engineBig<uint8_t[2 + Engine::KIT_PADS * 8 + HITS_TEXT]>();
  msg[0] = MSG_KIT; msg[1] = ch;
  for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
    const Engine::KitPad k = engine.kitPad(ch, pad);
    memcpy(msg + 2 + pad * 8, &k, 8);
  }
  const size_t len = 2 + Engine::KIT_PADS * 8 + hitsText(ch, (char *)msg + 2 + Engine::KIT_PADS * 8);
  if (client >= 0) toPage(client, msg, len); else sendToOthers(msg, len, except);
}

// The time signature changed (the Beats or Beat parameter): the bar is that long from now on,
// every pattern keeps its number of bars, and every page is told the lengths.
static void followSignature() {
  int beats;
  bool eighths;
  storeSignature(beats, eighths);
  const int old = Song::BAR;
  if (!Song::setBar(beats, eighths)) return;
  const HistoryOff off(history);               // the steps before are in the old bars
  engine.song.rebar(old);
  for (int p = 0; p < Song::PATTERNS; p++) recOut.length(p);
}

// A channel's words, to one page, or (client < 0) to every page.
static void sendWords(int client, int ch) {
  uint8_t msg[5 + WORDS_MAX];
  const String &text = wordsText(ch);
  const uint16_t n = engine.syllables(ch);
  msg[0] = MSG_WORDS; msg[1] = ch; msg[2] = wordsState(ch); msg[3] = n; msg[4] = n >> 8;
  memcpy(msg + 5, text.c_str(), text.length());
  if (client >= 0) toPage(client, msg, 5 + text.length()); else sendToOthers(msg, 5 + text.length(), -1);
}
void webSendWords(int ch) { sendWords(-1, ch); }

static void sendState(uint8_t client) {
  const uint8_t hello[] = {MSG_HELLO, PROTOCOL_VERSION, PARAM_COUNT, CHANNELS};
  toPage(client, hello, sizeof(hello));
  for (int ch = 0; ch < Engine::STRIPS; ch++) sendChannel(client, ch);
  sendPatchList(client);
  sendSongList(client);
  sendPlaylists(client);
  sendSampleList(client);
  for (int p = 0; p < Song::PATTERNS; p++) sendPattern(client, p);
  sendPlaylist(client);
  for (int i = 0; i < Song::AUTOS; i++) if (engine.song.getAuto(i).count) sendAuto(client, i);
  sendMidiMap(client);
  sendK0(client);
  sendExtras(client);
  sendLive(client);
  for (int ch = 0; ch < CHANNELS; ch++) { sendKit(client, ch); sendWords(client, ch); }
}

// A playlist edit: applied whole, then passed on. If the board refuses it (too many clips), every
// page gets the playlist as it really is.
static void onPlaylistEdit(uint8_t client, uint8_t *p, size_t len) {
  static auto &ops = engineBig<Song::ClipOp[(1500 - 2) / 13 + 1]>();
  const int max = sizeof(ops) / sizeof(ops[0]);
  int n = 0;
  bool ok = true;
  for (size_t at = 2; at + 13 <= len; at += 13) {
    ops[n].add = p[at];
    memcpy(&ops[n].c, p + at + 1, sizeof(Clip));
    if (++n == max || at + 26 > len) { ok = engine.song.editList(ops, n) && ok; n = 0; }
  }
  if (ok) { sendToOthers(p, len, client); return; }
  sendNotice(client, "The playlist is full (" + String(Song::MAX_CLIPS) + " clips)", true);
  sendPlaylist(-1);
}

// A pattern edit: applied in parts of up to 128 changes, then passed on to the other pages as it came.
// If the board refuses one (the pattern is full), every page gets the pattern as it really is.
static void onSeqEdit(uint8_t client, uint8_t *p, size_t len) {
  static auto &ops = engineBig<Song::Op[128]>();
  const int pattern = p[1];
  if (pattern >= Song::PATTERNS) return;
  bool ok = true;
  int n = 0;
  for (size_t at = 2; at + 11 <= len; at += 11) {
    ops[n].add = p[at];
    memcpy(&ops[n].n, p + at + 1, sizeof(SeqNote));
    if (++n == 128 || at + 22 > len) { ok = engine.song.edit(pattern, ops, n) && ok; n = 0; }
  }
  if (ok) { sendToOthers(p, len, client); return; }
  sendNotice(client, "Pattern " + String(pattern + 1) + " is full (" + String(Song::MAX_NOTES) + " notes)", true);
  sendPattern(-1, pattern);
}

// Undo, redo and Keep (MSG_HISTORY). The pages get the pieces that changed, whole.
static void onHistory(uint8_t what) {
  if (what == 3) {
    int pattern = 0;
    const int n = recorder.keep(audioHeardSample(esp_timer_get_time()), pattern);
    if (n > 0) sendNotice(-1, "Kept " + String(n) + (n == 1 ? " note" : " notes") + " in pattern " + String(pattern + 1));
    else if (!n) sendNotice(-1, "Nothing to keep: play along first");
    return;
  }
  recorder.settle();
  sendPlayhead();
  const int did = what == 0 ? history.toggle() : what == 1 ? history.undo() : history.redo() ? 2 : 0;
  if (!did) { terminalNote(what == 2 ? "Nothing to do again" : "Nothing to undo"); return; }
  for (int p = 0; p < Song::PATTERNS; p++) if (history.changed >> p & 1) sendPattern(-1, p);
  if (history.changed & History::LIST) sendPlaylist(-1);
  for (int i = 0; i < Song::AUTOS; i++) if (history.changedAutos >> i & 1) sendAuto(-1 - 255, i);
  terminalUndone(did == 1);
}

static void onPatchMessage(uint8_t client, uint8_t *p, size_t len) {
  const int ch = p[1];
  String name;
  for (size_t i = 2; i < len && i < 40; i++) name += (char)p[i];
  if (ch >= CHANNELS || !storeNameOk(name)) {
    sendNotice(client, "Patch names are 1 to 24 letters, digits, spaces, - or _", true);
    return;
  }
  if (p[0] == MSG_PATCH_SAVE) {
    if (storeSavePatch(ch, name)) { sendPatchList(-1); sendNotice(client, "Saved \"" + name + "\""); }
    else sendNotice(client, "Could not save \"" + name + "\"", true);
  } else if (p[0] == MSG_PATCH_LOAD) {
    if (storeLoadPatch(ch, name)) { sendChannel(-1, ch); sendKit(-1, ch); sendNotice(client, "Loaded \"" + name + "\" into channel " + String(ch + 1)); }
    else sendNotice(client, "Could not load \"" + name + "\"", true);
  } else {
    if (storeDeletePatch(name)) { sendPatchList(-1); sendNotice(client, "Deleted \"" + name + "\""); }
    else sendNotice(client, "Could not delete \"" + name + "\"", true);
  }
}

// Every page gets the whole state again, as on connect (after a song is loaded or New).
static void sendStateAll() {
  for (int c = 0; c < CLIENTS; c++) if (pageOpen(c)) sendState(c);
}

// A song has opened: the player starts on a spot of their own, so that jamming along, with other sounds, leaves the song as it
// is. That is the channel JAM (where the song has a jam of its own on it, a channel it leaves free, if any), and in a song with a playlist an
// empty pattern that no clip plays, if there is one.
void webOwnSpot() {
  bool used[CHANNELS] = {}, taken[Song::PATTERNS] = {};
  const Song::List &l = engine.song.list();
  for (int i = 0; i < l.count; i++) if (l.clips[i].kind == CLIP_PATTERN) taken[l.clips[i].index] = true;
  for (int p = 0; p < Song::PATTERNS; p++) {
    const Song::Buf &b = engine.song.get(p);
    for (int i = 0; i < b.count; i++) used[b.notes[i].ch] = true;
    taken[p] |= b.count > 0;
  }
  int ch = Engine::JAM, pattern = 0;
  for (int c = 0; c < CHANNELS && used[ch]; c++) if (!used[c]) ch = c;
  while (pattern < Song::PATTERNS && taken[pattern]) pattern++;
  if (!l.count || pattern == Song::PATTERNS) pattern = -1;
  else engine.seqPattern(pattern);
  terminalOwnSpot(ch, pattern);
  const uint8_t msg[] = {MSG_MIDI_ACTION, MidiMap::ACT_OWN_SPOT, (uint8_t)(l.count > 0), (uint8_t)ch};
  for (int c = 0; c < CLIENTS; c++) if (pageOpen(c)) sendTo(c, msg, sizeof msg);
}

// Stops, and loads a saved song: every page gets it as on connect.
bool webLoadSong(const String &name, int &clips) {
  engine.seqStop();
  engine.allNotesOff();
  SongInfo info;
  if (!storeSongLoad(name, info)) return false;
  clips = info.clips;
  terminalSongOpened(clips > 0);
  sendStateAll();
  webOwnSpot();
  sendSongList(-1);
  sendNotice(-1, "Loaded the song \"" + name + "\": " + String(info.notes) + " notes, " +
             String(info.clips) + " clips, " + String(info.autos) + " automations");
  return true;
}

static void onSongMessage(uint8_t client, uint8_t *p, size_t len) {
  String name;
  for (size_t i = 2; i < len && i < 40; i++) name += (char)p[i];
  if (p[0] != MSG_SONG_NEW && !storeNameOk(name)) {
    sendNotice(client, "Song names are 1 to 24 letters, digits, spaces, - or _", true);
    return;
  }
  if (p[0] == MSG_SONG_SAVE) {
    if (storeSongSave(name)) { sendSongList(-1); sendNotice(client, "Saved the song \"" + name + "\""); }
    else sendNotice(client, "Could not save the song \"" + name + "\"", true);
  } else if (p[0] == MSG_SONG_DELETE) {
    if (storeSongDelete(name)) { playlistsSongGone(name); sendSongList(-1); sendNotice(client, "Deleted the song \"" + name + "\""); }
    else sendNotice(client, "Could not delete the song \"" + name + "\"", true);
  } else if (p[0] == MSG_SONG_LOAD) {
    playlistsEnd();
    int clips;
    if (!webLoadSong(name, clips)) sendNotice(client, "Could not load the song \"" + name + "\"", true);
  } else {
    playlistsEnd();
    engine.seqStop();
    engine.allNotesOff();
    storeSongNew();
    terminalSongOpened(false);
    sendStateAll();
    sendSongList(-1);
    sendNotice(-1, "New song");
  }
}

static void onWs(uint8_t client, WStype_t type, uint8_t *p, size_t len) {
  if (client >= CLIENTS) return;
  if (type == WStype_CONNECTED) { releaseClient(client); sendState(client); return; }
  if (type == WStype_DISCONNECTED) { releaseClient(client); return; }   // no stuck notes
  if (type != WStype_BIN || len < 1) return;
  if (p[0] != MSG_PING && client != TERMINAL) activeClient = client;   // the terminal does no MIDI actions
  const int ch = len >= 2 ? p[1] : 0;
  // Byte 1 is a channel, except in these.
  if (p[0] != MSG_PANIC && p[0] != MSG_SILENT && p[0] != MSG_LISTEN && (p[0] & 0xF0) != 0x20 && ch >= (p[0] == MSG_PARAMS ? Engine::STRIPS : CHANNELS)) return;
  switch (p[0]) {
    case MSG_NOTE_ON:
      if (len >= 4) {
        const int n = p[2] & 127;
        heldBy[client][ch][n >> 3] |= 1 << (n & 7);
        engine.noteOn(ch, n, constrain(p[3], 1, 127));
        recorder.noteOn(ch, n, constrain(p[3], 1, 127), stampOf(p, len, 4));
      }
      break;
    case MSG_NOTE_OFF:
      if (len >= 3) {
        const int n = p[2] & 127;
        heldBy[client][ch][n >> 3] &= ~(1 << (n & 7));
        engine.noteOff(ch, n);
        recorder.noteOff(ch, n, stampOf(p, len, 3));
      }
      break;
    case MSG_PARAMS: {
      if (len < 7) break;
      size_t end = 2;
      for (; end + 5 <= len; end += 5) {
        if (p[end] >= PARAM_COUNT) continue;
        float v;
        memcpy(&v, p + end + 1, 4);
        engine.setParam(ch, p[end], v);
        v = engine.getParam(ch, p[end]);      // pass on the value the engine accepted
        memcpy(p + end + 1, &v, 4);
        // A knob moved (one parameter; several at once is a preset or a reset, not recorded).
        if (len == 7) recorder.param(ch, p[end], v, audioHeardSample(esp_timer_get_time()));
      }
      sendToOthers(p, end, client);
      break;
    }
    case MSG_BEND:
      if (len >= 4) {
        int16_t bend;
        memcpy(&bend, p + 2, 2);
        bentBy[client] |= 1 << ch;
        engine.setBend(ch, constrain(bend, -8192, 8191) / 8192.0f * 2.0f);
      }
      break;
    case MSG_SEQ_EDIT:
      if (len >= 2) onSeqEdit(client, p, len);
      break;
    case MSG_KIT:
      if (len >= 2 + Engine::KIT_PADS * 8 && ch < CHANNELS) {
        for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
          Engine::KitPad k;
          memcpy(&k, p + 2 + pad * 8, 8);
          engine.setKitPad(ch, pad, k);
        }
        hitsSet(ch, (const char *)p + 2 + Engine::KIT_PADS * 8, len - 2 - Engine::KIT_PADS * 8);
        sendKit(-1, ch, client);              // as the engine took it
      }
      break;
    case MSG_WORDS: {
      String text;
      text.reserve(len);
      for (size_t i = 2; i < len; i++) text += (char)p[i];
      wordsSet(ch, text);
      webSendWords(ch);
      break;
    }
    case MSG_SEQ_LENGTH:
      if (len >= 3 && p[1] < Song::PATTERNS && engine.song.setLength(p[1], p[2])) sendToOthers(p, 3, client);
      break;
    case MSG_TRANSPORT:
      if (len >= 3 && p[2] < Song::PATTERNS) {
        if (p[1] != 2 && p[1] != 4) playlistsHold();
        // Play with Record on counts in a bar first (not when it is already playing).
        if ((p[1] == 1 || p[1] == 3) && recorder.armed() && !engine.playing()) engine.seqCountIn(Recorder::COUNT_IN_BARS);
        if (p[1] == 0) engine.seqStop();
        else if (p[1] == 1) engine.seqPlay(p[2], len >= 5 ? p[3] | p[4] << 8 : 0);
        else if (p[1] == 4) { engine.setLoop(p[2], len >= 5 ? p[3] | p[4] << 8 : 0, len >= 7 ? p[5] | p[6] << 8 : 0); sendPlayhead(); }
        else if (p[1] == 3) { uint32_t t = 0; if (len >= 7) memcpy(&t, p + 3, 4); engine.seqPlaySong(t); }
        else engine.seqPattern(p[2]);
      }
      break;
    case MSG_PL_EDIT:
      onPlaylistEdit(client, p, len);
      break;
    case MSG_UNDONE:
      if (len >= 3) terminalNote(p[2] ? "Undone" : "Done again");
      break;
    case MSG_HISTORY:
      if (len >= 3) onHistory(p[2]);
      break;
    case MSG_AUTO:
      onAuto(client, p, len);
      break;
    case MSG_RECORD:
      if (len < 3) break;
      if (p[2] == 2) { recordBy = client; recorder.press(audioHeardSample(esp_timer_get_time())); }
      else if (p[2] == 3) { recordBy = -1; recorder.letGo(audioHeardSample(esp_timer_get_time())); }
      else recorder.arm(p[2] != 0);
      sendPlayhead();
      break;
    case MSG_PING:
      if (len >= 6) {
        uint8_t msg[13] = {MSG_PONG};
        memcpy(msg + 1, p + 2, 4);
        const int64_t now = esp_timer_get_time();
        const uint32_t low = (uint32_t)now;
        memcpy(msg + 5, &low, 4);
        Recorder::Where w;
        const int32_t pos8 = recorder.where(audioHeardSample(now), w) && !w.counting ? (int32_t)(w.pos >> 24) : -1;
        memcpy(msg + 9, &pos8, 4);
        toPage(client, msg, sizeof(msg));
      }
      break;
    case MSG_MIDI_MAP:
      if (len >= 2 && midimapFromWire(p + 2, len - 2)) sendToOthers(p, len, client);
      else { sendMidiMap(client); sendNotice(client, "Those MIDI mappings were refused", true); }
      break;
    case MSG_MIDI_LEARN:
      if (len >= 3) {
        if (p[2]) learnClient = client;
        else if (learnClient == client) learnClient = -1;
      }
      break;
    case MSG_K0:
      if (len < 3 || !k0State().present) break;
      if (p[1] == K0_SAVE) { k0Save(); sendNotice(-1, "Number pad: profile " + String(k0State().v[K0_PROFILE] + 1) + " saved"); }
      else if (p[1] == K0_PANIC) k0Panic();
      else k0Set(p[1], p[2]);
      break;
    case MSG_EXTRAS:   // every page hears of it in followExtras
      if (len >= 4 && p[2] < extraCount()) extraSet(p[2], p[3]);
      break;
    case MSG_LIVEFX:
      if (len >= 3 && client < TERMINAL) onLive(client, p, len);
      break;
    case MSG_PLAYLISTS: {
      String text, say;
      for (size_t i = 2; i < len; i++) text += (char)p[i];
      if (!text.length()) break;
      const bool ok = playlistsEdit(text, say);
      if (say.length()) sendNotice(client, say, !ok);
      break;
    }
    case MSG_VOTE:
      if (len < 3 || p[2] > 2) break;
      if (!storeSongSetVote(p[2] - 1)) { sendNotice(client, "Save the song first, then vote", true); if (client == TERMINAL) terminalNote("Save the song first, then vote"); }
      else sendNotice(client, p[2] == 2 ? "Voted up" : p[2] ? "Vote taken back" : "Voted down");
      sendVote(-1);
      break;
    case MSG_PL_MUTE:
      if (len >= 3) { engine.song.setTrackMute(p[1] | p[2] << 8); sendToOthers(p, 3, client); }
      break;
    case MSG_PANIC:
      engine.seqStop();
      engine.allNotesOff();
      for (int c = 0; c < CHANNELS; c++) engine.setBend(c, 0);
      memset(heldBy, 0, sizeof(heldBy));
      break;
    case MSG_SCOPE:
      scopeClient = client;
      engine.scopeStart();
      break;
    case MSG_SILENT:
      if (len >= 2) {
        const bool was = silentBy != 0;
        setSilent(client, p[1] != 0);
        // Everyone is told when it changes; the page that asked always gets an answer.
        sendNotice(was != (silentBy != 0) ? -1 : client, silentBy ? "Silent: a test is running" : "Sound back on");
      }
      break;
    case MSG_LISTEN:
      if (len >= 2) { if (p[1]) listenBy |= 1 << client; else listenBy &= ~(1 << client); }
      break;
    case MSG_PATCH_SAVE:
    case MSG_PATCH_LOAD:
    case MSG_PATCH_DELETE:
      if (len >= 3) onPatchMessage(client, p, len);
      break;
    case MSG_SONG_SAVE:
    case MSG_SONG_LOAD:
    case MSG_SONG_DELETE:
    case MSG_SONG_NEW:
      if (len >= 2) onSongMessage(client, p, len);
      break;
  }
}

void webTerminalOpen(bool open) {
  if (terminalOpen && !open) releaseClient(TERMINAL);
  terminalOpen = open;
}
void webTerminalMessage(uint8_t *p, size_t len) { onWs(TERMINAL, WStype_BIN, p, len); }

static uint8_t recFlags();
#if BOARD_PANEL
void panelMeter(const Meter &m);   // panel_here.cpp
String panelWallpaperJson();
void panelSetWallpaper(int v);
#endif
static void sendMeter() {
  Meter m;
  if (!audioMeter(m)) return;
#if BOARD_PANEL
  panelMeter(m);
#endif
  if (!(ws.connectedClients() || terminalOpen)) return;
  auto pct = [](float x) { return (uint16_t)constrain(x * 10000.0f, 0.0f, 65535.0f); };
  const uint16_t v[4] = {pct(m.stats.cpu), pct(m.stats.peak), pct(m.stats.perVoice), pct(m.stats.effects)};
  uint8_t msg[19 + CHANNELS] = {MSG_METER};
  memcpy(msg + 1, v, 8);
  msg[9] = m.stats.voices;
  msg[10] = Engine::NUM_VOICES;
  memcpy(msg + 11, &m.dropouts, 4);
  memcpy(msg + 15, m.stats.level, CHANNELS);
  const uint16_t more[2] = {pct(m.stats.inserts), pct(m.stats.second)};
  memcpy(msg + 15 + CHANNELS, more, 4);
  toAll(msg, sizeof(msg));
  sendAutoMoves();

  // The playhead: with every meter while playing; when stopped, once a second, or at once when the
  // transport, the pattern or recording changed (less to send to a page that is slow to read).
  static uint8_t quietCount = 0, lastPattern = 255, lastRec = 0;
  static bool lastPlaying = false, lastSong = false;
  lastStats = m.stats;
  const uint8_t rec = recFlags();
  const bool changed = m.stats.playing != lastPlaying || m.stats.pattern != lastPattern || m.stats.songMode != lastSong || rec != lastRec;
  lastPlaying = m.stats.playing;
  lastSong = m.stats.songMode;
  lastPattern = m.stats.pattern;
  lastRec = rec;
  if (!m.stats.playing && !changed && ++quietCount < 10) return;
  quietCount = 0;
  sendPlayhead();
}

uint8_t webRecFlags() { return recFlags(); }

static uint8_t recFlags() {
  return (recorder.armed() ? 1 : 0) | (lastStats.countIn ? 2 : 0) | (recorder.recording() ? 4 : 0);
}

static void sendPlayhead() {
  const Engine::Stats &s = lastStats;
  uint8_t head[26] = {MSG_PLAYHEAD, s.playing, s.pattern};
  const uint32_t seq[4] = {s.pos8, s.playTicks, s.playSamples, s.seqNotes};
  memcpy(head + 3, seq, 16);
  head[19] = s.songMode;
  head[20] = recFlags();
  int lp, lf, lt;
  if (!engine.loopRegion(lp, lf, lt)) lp = 255, lf = lt = 0;
  head[21] = lp; head[22] = lf & 255; head[23] = lf >> 8; head[24] = lt & 255; head[25] = lt >> 8;
  toAll(head, sizeof(head));
}

static void sendScope() {
  if (scopeClient < 0) return;
  const int16_t *samples = engine.scopeTake();
  if (!samples) return;
  static auto &msg = engineBig<uint8_t[3 + 2 * Engine::SCOPE_LEN]>();
  msg[0] = MSG_SCOPE_DATA;
  const uint16_t rate = AUDIO_SAMPLE_RATE / 10;
  memcpy(msg + 1, &rate, 2);
  memcpy(msg + 3, samples, 2 * Engine::SCOPE_LEN);
  if (pageOpen(scopeClient)) toPage(scopeClient, msg, sizeof(msg));
  scopeClient = -1;
}

// ---------- the browser output ----------
// While the global parameter Browser is on, the pages that asked (MSG_LISTEN) get everything the
// audio task renders, in MSG_AUDIO messages of 512 frames (11.6 ms, 2 KB; 176 KB a second for
// each page). At most 4 are sent in one pass, so a held-up loop catches up without starving the
// rest; if it falls further behind than audio.cpp keeps, the pages hear a gap.
static void sendAudio() {
  static const int FRAMES = 512, HEAD = WEBSOCKETS_MAX_HEADER_SIZE;   // the library writes its header in front
  static auto &msg = engineBig<uint8_t[HEAD + 8 + FRAMES * 4]>();
  static bool on = false;
  static uint32_t at;
  const bool want = listenBy && engine.getParam(0, P_outBrowser) >= 0.5f;
  if (want != on) {
    on = want;
    audioStream(on);
    at = audioStreamNow();
  }
  if (!on) return;
  for (int part = 0; part < 4; part++) {
    uint8_t *m = msg + HEAD;
    const uint16_t rate = AUDIO_SAMPLE_RATE / 10;
    uint32_t first = at;
    if (!audioStreamRead(first, (int16_t *)(m + 8), FRAMES)) { at = first; return; }
    at = first;
    first -= FRAMES;
    m[0] = MSG_AUDIO; m[1] = 0;
    memcpy(m + 2, &rate, 2);
    memcpy(m + 4, &first, 4);
    for (int c = 0; c < CLIENTS; c++)
      if ((listenBy & (1 << c)) && c < WS_CLIENTS && ws.clientIsConnected(c)) ws.sendBIN(c, msg, 8 + FRAMES * 4, true);
  }
}

// ---------- firmware update over Wi-Fi ----------
// POST the compiled .bin to /update as a form upload, user "synth", password OTA_PASSWORD
// (secrets.h). tools/build.py ota does this. Without OTA_PASSWORD the endpoint is off.
#ifdef OTA_PASSWORD
static bool updateAllowed = false;

static void onUpdateChunk() {
  HTTPUpload &up = http.upload();
  if (up.status == UPLOAD_FILE_START) {
    updateAllowed = http.authenticate("synth", OTA_PASSWORD);
    if (!updateAllowed) return;
    audioMute(true);   // writing flash stalls the audio, so play silence instead of stutter
    Serial.println("Firmware update started");
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
  } else if (!updateAllowed) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_END) {
    if (Update.end(true)) Serial.printf("Firmware update done, %u bytes\n", (unsigned)up.totalSize);
    else Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    audioMute(false);
  }
}

static void onUpdateDone() {
  if (!updateAllowed) return http.requestAuthentication();
  const bool ok = !Update.hasError();
  http.sendHeader("Connection", "close");
  http.send(ok ? 200 : 500, "text/plain", ok ? "OK, restarting\n" : "Update failed\n");
  updateAllowed = false;
  if (ok) { delay(300); ESP.restart(); }
  audioMute(false);
}
#endif

// ---------- setup ----------

// The last restarts, newest first, over updates and power cuts: "build:reason", and where the memory lived through it (not a
// power cut) how long it had run and its lowest free internal memory. /crash shows them.
static RTC_NOINIT_ATTR struct { uint32_t magic, up, lowest; } lived;
static String restarts;
static void noteRestart() {
  Preferences p;
  if (!p.begin("restarts", false)) return;
  String now = String(BUILD_ID) + ":" + String((int)esp_reset_reason());
  if (lived.magic == 0x5EC0DE) now += " after " + String((uint32_t)lived.up) + " s, lowest " + String((uint32_t)lived.lowest);
  restarts = now + "|" + p.getString("last", "");
  for (int i = 0, n = 0; i < (int)restarts.length(); i++) if (restarts[i] == '|' && ++n == 8) { restarts = restarts.substring(0, i); break; }
  p.putString("last", restarts);
  p.end();
}
static void noteLiving() {
  static uint32_t last;
  if (millis() - last < 1000) return;
  last = millis();
  lived = {0x5EC0DE, last / 1000, ESP.getMinFreeHeap()};
}

void webStart() {
  noteRestart();
  http.on("/", [] {
    http.sendHeader("Content-Encoding", "gzip");
    http.sendHeader("Cache-Control", "no-cache");
    http.send_P(200, "text/html", (const char *)PAGE_GZ, PAGE_GZ_LEN);
  });
#ifdef OTA_PASSWORD
  http.on("/update", HTTP_POST, onUpdateDone, onUpdateChunk);
#endif
  // Which board this is, which build it runs and from which of the two firmware slots (tools/one_board/full/ota.py), and the selected channel (tools/ask.js).
  http.on("/board", [] {
    http.sendHeader("Cache-Control", "no-cache");
    http.send(200, "application/json", String("{\"name\":\"" BOARD_NAME "\",\"build\":\"" BUILD_ID "\",\"slot\":\"") + esp_ota_get_running_partition()->label +
              "\",\"psram\":" + String(ESP.getFreePsram()) + ",\"up\":" + String(millis() / 1000) + ",\"free\":" + String(ESP.getFreeHeap()) + ",\"lowest\":" + String(ESP.getMinFreeHeap()) +
#if BOARD_PANEL
              ",\"channel\":" + String(terminalChannel() + 1) +
#endif
              ",\"playing\":" + (engine.playing() || !engine.quiet() ? "true" : "false") + "}");
  });
#if BOARD_PANEL
  // The wallpaper on the panel: /visual tells what it costs, /visual?show=0 to 9 sets it (panel_here.h).
  http.on("/visual", [] {
    if (http.hasArg("show")) panelSetWallpaper(constrain(http.arg("show").toInt(), 0, WALLPAPERS - 1));
    http.sendHeader("Cache-Control", "no-cache");
    http.send(200, "application/json", panelWallpaperJson());
  });
#endif
  // Why it last started (esp_reset_reason_t: 1 power, 3 the board itself, 4 a crash, 5 to 7 a watchdog, 9 too little power) and
  // the last crash it kept: which task, where (addresses for addr2line with that build's .elf) and of which build.
  http.on("/crash", [] {
    String s = "{\"reason\":" + String((int)esp_reset_reason()) + ",\"words\":" + String(wordsDiedAt());
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
    static auto &sum = engineBig<esp_core_dump_summary_t>();
    if (esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&sum) == ESP_OK) {
      s += ",\"task\":\"" + String(sum.exc_task) + "\",\"elf\":\"" + String((const char *)sum.app_elf_sha256) + "\",\"cause\":" + String((uint32_t)sum.ex_info.exc_cause) +
           ",\"address\":\"" + String((uint32_t)sum.ex_info.exc_vaddr, HEX) + "\",\"at\":\"" + String((uint32_t)sum.exc_pc, HEX);
      for (uint32_t i = 0; i < sum.exc_bt_info.depth && i < 16; i++) s += " " + String((uint32_t)sum.exc_bt_info.bt[i], HEX);
      s += "\"";
    }
#endif
    http.sendHeader("Cache-Control", "no-cache");
    http.send(200, "application/json", s + ",\"restarts\":\"" + restarts + "\"}");
  });
  http.on("/link", [] { http.sendHeader("Cache-Control", "no-cache"); http.send(200, "text/plain", matrixLinkText() + ensembleLinkText()); });   // matrixlink.h
  http.on("/pins", [] { http.sendHeader("Cache-Control", "no-cache"); http.send(200, "application/json", pinsJson()); });
  // The OLED: /oled?demo=1 plays the smoothness demo, /oled?fps=30 and
  // /oled?khz=400 set its frame rate and bus speed until a restart.
  http.on("/oled", [] {
    if (http.hasArg("demo")) displayOledDemo();
    if (http.hasArg("khz")) displayOledKhz(http.arg("khz").toInt());
    if (http.hasArg("fps")) displayOledFps(http.arg("fps").toInt());
    http.sendHeader("Cache-Control", "no-cache");
    http.send(200, "text/plain", "OLED: " + displayOledStateText() + "\n");
  });
  webFilesStart(http);
  newBuildWeb(http);
  wordsStart(http);
  samplesStart(http);
#if BOARD_PANEL
  cardStart(http);
#endif
  slicesStart(http);
  http.begin();
  ws.begin();
  ws.onEvent(onWs);
  recorder.init(&engine, &recOut);
  history.init(&engine.song);
  // Drop pages that vanished without saying goodbye (phone asleep, Wi-Fi lost), so they
  // do not use up the few connection slots: ping every 5 s, give up after 2 missed replies.
  ws.enableHeartbeat(5000, 3000, 2);
  terminalStart();
}

void webLoop() {
  noteLiving();
  http.handleClient();
  ws.loop();
  history.tick(millis());
  playlistsLoop();
  recorder.poll(audioHeardSample(esp_timer_get_time()));
  sendMeter();
  sendScope();
  sendAudio();
  followSignature();
  k0Loop();
  followExtras();
  followLive();
  static uint32_t k0Seen;
  if (k0Seen != k0Version()) { k0Seen = k0Version(); sendK0(-1); }
  terminalLoop();
  storeLoop();
  wordsLoop();
  hitsLoop();
}
