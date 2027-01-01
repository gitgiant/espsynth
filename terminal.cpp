#include "terminal.h"
#if BOARD_PANEL
#include "panel_here.h"
#include "blepad.h"
#include "fxpad.h"
#include "extras.h"
#include "src/engine/drums.h"
#include "songview.h"
#include "slices.h"
#include "matrixlink.h"
#include "ensemblelink.h"
#include "audio.h"
#include "card.h"
#include "hits.h"
#include "k0.h"
#include "knobs.h"
#include "midimap.h"
#include "newbuild.h"
#include "presets_gen.h"
#include "protocol.h"
#include "samples.h"
#include "store.h"
#include "playlists.h"
#include <vector>
#include "web.h"
#include "src/engine/platform.h"

namespace {

// ---------- frames (eink/src/link/link.h) ----------
// A5 5A, channel, length (uint16, low byte first), payload, CRC-16 (CCITT, over channel, length
// and payload; low byte first).

const int SEND_MAX = 4096;     // the terminal takes no more in a frame
const int RECEIVE_MAX = 4096;  // a part of a file from the SD card (card.h); longer frames are skipped
const uint8_t CH_UI = 0, CH_FILES = 1;

uint16_t crc16(const uint8_t *p, int n, uint16_t crc = 0xFFFF) {
  while (n--) {
    crc ^= (uint16_t)*p++ << 8;
    for (int i = 0; i < 8; i++) crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
  }
  return crc;
}

struct Line {
  Stream *s = nullptr;
  uint8_t buf[RECEIVE_MAX + 5];   // channel, length, payload, CRC
  int state = 0, got = 0, need = 0;

  // True when a frame has arrived: its channel is buf[0], its payload buf + 3, `len` long.
  bool poll(int &len) {
    while (s && s->available()) {
      const uint8_t c = s->read();
      switch (state) {
        case 0: if (c == 0xA5) state = 1; break;
        case 1: state = c == 0x5A ? 2 : c == 0xA5 ? 1 : 0; got = 0; break;
        case 2:
          buf[got++] = c;
          if (got == 3) {
            need = buf[1] | buf[2] << 8;
            if (need > RECEIVE_MAX) state = 0; else { need += 5; state = 3; }
          }
          break;
        case 3:
          buf[got++] = c;
          if (got == need) {
            state = 0;
            if (crc16(buf, need - 2) == (uint16_t)(buf[need - 2] | buf[need - 1] << 8)) { len = need - 5; return true; }
          }
          break;
      }
    }
    return false;
  }

  void send(uint8_t channel, const uint8_t *data, int len) {
    static auto &out = engineBig<uint8_t[SEND_MAX + 7]>();   // whole, so that a frame is one write
    if (!s || len > SEND_MAX) return;
    out[0] = 0xA5; out[1] = 0x5A; out[2] = channel; out[3] = len; out[4] = len >> 8;
    memcpy(out + 5, data, len);
    const uint16_t crc = crc16(out + 2, len + 3);
    out[5 + len] = crc; out[6 + len] = crc >> 8;
    s->write(out, len + 7);
  }
};

Line &line = *new (engineBigAlloc(sizeof(Line))) Line();
bool linked = false;     // the panel has said hello

void say(const String &json) { if (linked) line.send(CH_UI, (const uint8_t *)json.c_str(), json.length()); }

// What a preset sets a parameter to: its default, if the preset does not name it.
float presetValue(const PresetInfo &preset, int id) {
  for (int i = 0; i < preset.count; i++) if (PRESET_VALUES[preset.from + i].id == id) return PRESET_VALUES[preset.from + i].v;
  return PARAM_INFO[id].def;
}

String quoted(const char *s) {
  String q = "\"";
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') q += '\\';
    if (*s == '\n') q += "\\n";
    else if ((uint8_t)*s >= 32) q += *s;
  }
  return q + '"';
}
String quoted(const String &s) { return quoted(s.c_str()); }

// What the terminal says is one flat JSON object of words and whole numbers.
int jsonInt(const char *json, const char *key, int otherwise) {
  const String k = String('"') + key + "\":";
  const char *at = strstr(json, k.c_str());
  return at ? atoi(at + k.length()) : otherwise;
}
bool jsonIs(const char *json, const char *key, const char *word) {
  return strstr(json, (String('"') + key + "\":\"" + word + '"').c_str()) != nullptr;
}

// ---------- a parameter as the terminal sees it: a whole number 0..max and a text ----------

const int CHANNELS = Engine::NUM_CHANNELS;
String channelShort(int ch) { return ch == Engine::JAM ? String("Jam") : "Ch " + String(ch + 1); }
const int8_t CUR = -1;          // "the channel the terminal is on"
const int8_t AT_STRIP = -2;     // "the strip picked in the Mix tab"
int mixStrip();
int mixRow();                   // the strip whose settings show: the Mix tab's, or the terminal's channel
int mixTurning();               // the parameter the knob turns in the Mix tab, or -1
void mixKey(const char *json);
void mixAdd(int i);
void mixOpened(int id);
void fxOpened(int id);
String mixHelp();
void mixLoop();
String numbered(const String &lines);
String soundNames[CHANNELS], soundAwaited[CHANNELS];   // the sound's name for the home screen (soundSeen)
void soundSeen(int ch);
bool kitTurned(int id, int v);
void sendKitPads(const Engine::KitPad *pads, bool keepHits = false);
const uint8_t NO_PARAM = 255;

bool unitIs(const ParamInfo &p, const char *u) { return !strcmp(p.unit, u); }

int steps(const ParamInfo &p) {
  if (p.curve == PC_ENUM) return (int)p.hi;
  if (unitIs(p, "st") || unitIs(p, "key") || unitIs(p, "n") || unitIs(p, "bpm")) return (int)lroundf(p.hi - p.lo);
  return 200;
}
int toPos(const ParamInfo &p, float v) { return (int)lroundf(p.curve == PC_ENUM ? v : v * steps(p)); }
float fromPos(const ParamInfo &p, int pos) { return p.curve == PC_ENUM ? (float)pos : (float)pos / steps(p); }

String choice(const char *choices, int index) {
  const char *from = choices;
  for (;;) {
    const char *end = strchr(from, '|');
    if (index-- <= 0 || !end) {
      String s;
      s.concat(from, end ? end - from : strlen(from));
      return s;
    }
    from = end + 1;
  }
}

// The value as the web page writes it (valueText in web/app.js).
String text(int id, float v) {
  const ParamInfo &p = PARAM_INFO[id];
  if (p.curve == PC_ENUM) return choice(p.unit, max(0, (int)lroundf(v)));
  const float x = paramReal(id, v);
  const long whole = lroundf(x);
  static const char *const KEYS[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  char b[32];
  if (id == P_glide && v == 0) return "Off";
  if (unitIs(p, "s")) { if (x < 1) snprintf(b, sizeof b, "%ld ms", lroundf(x * 1000)); else snprintf(b, sizeof b, "%.2f s", x); }
  else if (unitIs(p, "Hz")) {
    if (x < 10) snprintf(b, sizeof b, "%.2f Hz", x);
    else if (x < 1000) snprintf(b, sizeof b, "%ld Hz", whole);
    else snprintf(b, sizeof b, "%.1f kHz", x / 1000);
  }
  else if (unitIs(p, "st")) snprintf(b, sizeof b, "%s%ld st", whole > 0 ? "+" : "", whole);
  else if (unitIs(p, "n")) snprintf(b, sizeof b, "%ld", whole);
  else if (unitIs(p, "key")) snprintf(b, sizeof b, "%s%ld", KEYS[((whole % 12) + 12) % 12], whole / 12 - 1);
  else if (unitIs(p, "%")) snprintf(b, sizeof b, "%ld%%", whole);
  else if (unitIs(p, "x")) snprintf(b, sizeof b, "x %.3f", x);
  else if (unitIs(p, "dB")) snprintf(b, sizeof b, "%s%.1f dB", x > 0.05f ? "+" : "", x);
  else if (unitIs(p, ":1")) snprintf(b, sizeof b, x < 10 ? "%.1f:1" : "%.0f:1", x);
  else if (unitIs(p, "pan")) { if (fabsf(x) < 1) return "C"; snprintf(b, sizeof b, "%c%ld", x < 0 ? 'L' : 'R', lroundf(fabsf(x))); }
  else if (unitIs(p, "bpm")) snprintf(b, sizeof b, "%ld bpm", whole);
  else if (unitIs(p, "ms")) snprintf(b, sizeof b, "%.1f ms", x);
  else snprintf(b, sizeof b, *p.unit ? "%.1f %s" : "%.1f", x, p.unit);
  return b;
}
// The same on its own row in a menu: there the three types that play a sample are told as one family.
bool playsSamples(int mode) { return mode == 4 || mode == 5 || mode == 8; }
String rowText(int id, float v) { return (id == P_mode && playsSamples(lroundf(v)) ? (lroundf(v) == 5 ? "" : "Samples: ") : "") + text(id, v); }

// ---------- the menus ----------

const int MAX_NODES = 640;   // 520 in use: a row past the end is left out, so screens.cpp checks that the last is there
struct Ref { uint8_t param; int8_t ch; };   // the parameter a node shows, and of which channel
Ref refs[MAX_NODES];
uint16_t parents[MAX_NODES];
int nextId = 1;
// The menu the terminal has open. Only its values are kept up to date, and sent afresh when it
// is opened: a loaded song changes hundreds, and sending them all holds up the board's main loop.
int openId = 0;
int home, hSong, hChannel, homeChannel, menu, nPlay, nPlays, nPattern, nPatches, nSongs;
int nLists, nListSongs, nListPlay, nListNext, nListBack, nListStop, nListEnd, nListNew, nListDelete;   // the playlists (playlists.h)
int nVote;   // the open song's: down, none, up
int nPresets[PRESET_GROUP_COUNT];           // a list for each group of presets
// Samples: the SD card's /samples as a browser (a list that stays open; picking a folder goes
// into it), the slot a picked file goes into (a list under the browser, so Back returns to it),
// and the slots to save to the card. What a load or save is doing shows in the title bar.
int nCard, nIntoSlot, nSaveCard, nLoopTempo = -1;   // nLoopTempo: "Song at its tempo"
String cardDir = CARD_ROOT, cardShown, cardFile;   // the folder, the one on the panel, the picked file
bool cardHasItems = false;                          // the list shows cardEntries(), not a message
String cardNote;
uint32_t cardNoteAt = 0;
String takeNote;               // a take, or undo: at the left of the foot on the Song tab's screens (tabs.inc)
uint32_t takeNoteAt = 0;
const int EXTRA_NODES = 144;
int nExtra[EXTRA_NODES], extraWas[EXTRA_NODES];   // a node for each of extras.h's settings, and what it shows
int nK0Menu, nK0Chords, nK0Panic, k0Nodes;
int nUpdate, nVersion, nWifi;   // newbuild.h
struct { int id; uint8_t what; } nK0[K0_SETTINGS + 1];

int atId = -1;                              // the node under the menu's cursor ("at")
bool editing = false;                       // a menu's value is being turned ("edit")
void toSynth(std::initializer_list<uint8_t> bytes, const String &name = "");   // a message, as a page would send it
int cur = 0;                                // the channel the terminal is on
bool playing = false, songMode = false;
uint8_t rec = 0, pattern = 0;               // rec: as in MSG_PLAYHEAD
String patches, songs;                      // names, a line each
int presetAt = -1;                          // the preset, then saved patch, that ○ and the knob are at

// The channel a node's value is read from.
int rowOf(const Ref &r) {
  if (PARAM_INFO[r.param].scope == PS_GLOBAL) return 0;
  if (r.ch == AT_STRIP) return mixStrip();
  return r.ch == CUR ? cur : r.ch;
}

int node(int parent, const String &fields) {
  const int id = nextId++;
  if (id < MAX_NODES) { refs[id] = {NO_PARAM, 0}; parents[id] = parent; }
  say("{\"t\":\"n\",\"id\":" + String(id) + (parent ? ",\"p\":" + String(parent) : String()) + fields + "}");
  return id;
}
bool tall = false;      // the screens that were sent are for an upright panel (tabs.inc)
bool shown(int id) { return parents[id] == openId || (tall && parents[id] && parents[parents[id]] == openId); }   // upright, a menu shows some of what is in its menus
int menuNode(int parent, const char *name) { return node(parent, ",\"k\":\"m\",\"n\":" + quoted(name)); }
int textNode(int x, int y, int font, const char *t = "") {
  return node(home, ",\"k\":\"t\",\"px\":" + String(x) + ",\"py\":" + String(y) + ",\"f\":" + String(font) + ",\"x\":" + quoted(t));
}
int valueNode(int parent, const char *name, int max) {
  return node(parent, ",\"k\":\"v\",\"n\":" + quoted(name) + ",\"max\":" + String(max));
}
int otherNode(int parent, char kind, const char *name) {
  return node(parent, ",\"k\":\"" + String(kind) + "\",\"n\":" + quoted(name));
}

void paramNode(int parent, int id, int8_t ch) {
  if (nextId >= MAX_NODES) return;
  const ParamInfo &p = PARAM_INFO[id];
  const Ref r = {(uint8_t)id, ch};
  const float v = engine.getParam(rowOf(r), id);
  const int n = node(parent, ",\"k\":\"v\",\"n\":" + quoted(p.label) + ",\"max\":" + String(steps(p)) +
                     ",\"v\":" + String(toPos(p, v)) + ",\"x\":" + quoted(rowText(id, v)));
  refs[n] = r;
}

// Values and texts for many nodes, a few to a frame.
struct Batch {
  String s;
  int n = 0;
  void add(int id, int value, const String &x, bool noValue = false) {
    s += n ? "," : "{\"t\":\"vs\",\"s\":[";
    s += "[" + String(id) + "," + (noValue ? String("null") : String(value)) + "," + quoted(x) + "]";
    if (++n == 30) flush();
  }
  void line(int id, const String &x) { add(id, 0, x, true); }
  void param(int id) {
    const Ref &r = refs[id];
    const float v = engine.getParam(rowOf(r), r.param);
    add(id, toPos(PARAM_INFO[r.param], v), rowText(r.param, v));
  }
  void flush() {
    if (n) say(s + "]}");
    s = "";
    n = 0;
  }
  ~Batch() { flush(); }
};

String nth(const String &lines, int index) {
  int from = 0;
  while (index-- > 0) {
    from = lines.indexOf('\n', from) + 1;
    if (!from) return "";
  }
  const int end = lines.indexOf('\n', from);
  return end < 0 ? lines.substring(from) : lines.substring(from, end);
}

void sendList(int id, const String &lines, const String &selected) {
  String s = "{\"t\":\"l\",\"id\":" + String(id) + ",\"i\":[";
  int sel = -1, count = 0;
  for (int from = 0; from < (int)lines.length() && s.length() < SEND_MAX - 100;) {
    int end = lines.indexOf('\n', from);
    if (end < 0) end = lines.length();
    if (end > from) {
      const String name = lines.substring(from, end);
      if (selected.length() && name == selected) sel = count;
      s += (count++ ? "," : "") + quoted(name);
    }
    from = end + 1;
  }
  say(s + "],\"sel\":" + String(sel) + "}");
}

void sendPlaylists() {
  const String &chosen = playlistsChosen();
  sendList(nLists, "All songs\n" + playlistsNames(), chosen.length() ? chosen : String("All songs"));
  String all;   // every saved song, with its place in the playlist
  for (int i = 0; ; i++) {
    const String song = nth(songs, i);
    if (!song.length()) break;
    const int place = chosen.length() ? playlistsPlace(song) : i + 1;
    all += (place ? String(place) : String("-")) + "  " + song + "\n";
  }
  sendList(nListSongs, all, "");
}
void playlistEdit(const String &command) {   // as a page would send it
  std::vector<uint8_t> msg = {MSG_PLAYLISTS, 0};
  msg.insert(msg.end(), command.c_str(), command.c_str() + command.length());
  webTerminalMessage(msg.data(), msg.size());
}
void playlistTap(int i) {   // a song into the chosen playlist, at its end, or out of it
  const String song = nth(songs, i), &chosen = playlistsChosen();
  if (!song.length()) return;
  if (!chosen.length()) return terminalNote("All songs has every song. Make a new playlist first");
  String in = "S" + chosen + "\n";
  if (!playlistsPlace(song)) in += playlistsSongs() + song;
  else for (int k = 0; ; k++) { const String s = nth(playlistsSongs(), k); if (!s.length()) break; if (s != song) in += s + "\n"; }
  playlistEdit(in);
}
void playlistNew() {   // the numpad has no letters: the page can rename it
  const String names = "\n" + playlistsNames();
  int n = 1;
  while (names.indexOf(("\nPlaylist " + String(n) + "\n").c_str()) >= 0) n++;
  playlistEdit("NPlaylist " + String(n));
}
void playlistDelete() {
  static String asked;
  static uint32_t at;
  const String chosen = playlistsChosen();
  if (!chosen.length()) return terminalNote("All songs can't be deleted");
  if (asked != chosen || millis() - at > 5000) { asked = chosen; at = millis(); return terminalNote("Press again to delete " + chosen); }
  asked = "";
  playlistEdit("D" + chosen);
}

void sendLists() {
  patches = storeListPatches();
  songs = storeListSongs();
  sendList(nPatches, numbered(patches), "");   // with the number that a double tap of ○ takes: they come after the presets
  sendList(nSongs, songs, storeSongName());
  sendPlaylists();
}

// The title bar: the channel and tempo, or for a while what the SD card is doing.
void sendBar();

// ---------- samples on the SD card ----------

bool cardHasUp() { return cardDir != CARD_ROOT; }

// The browser's items, as many frames as they take: the first replaces the list, the rest add
// to it.
void sendCardList(const char *why = nullptr) {
  // The folder's own name, with ".../" when it is deeper: a whole path runs into the bar's text.
  const String inside = cardDir.substring(strlen(CARD_ROOT) + 1);
  const String title = !cardHasUp() ? String("Card") : inside.indexOf('/') < 0 ? "Card: " + inside : ".../" + inside.substring(inside.lastIndexOf('/') + 1);
  say("{\"t\":\"v\",\"id\":" + String(nCard) + ",\"n\":" + quoted(title) + "}");
  const bool moved = cardShown != cardDir;
  cardShown = cardDir;
  cardHasItems = !why;
  const String head = "{\"t\":\"l\",\"id\":" + String(nCard) + ",\"i\":[";
  String s = head, held;   // held: a whole frame, sent once it is known whether more follow
  int inFrame = 0, frames = 0;
  auto flush = [&] {
    if (held.length()) say(held + ",\"more\":1}");
    held = s + "]" + (frames++ ? String(",\"add\":1") : String(",\"sel\":-1") + (moved ? ",\"cur\":0" : ""));
    s = head;
    inFrame = 0;
  };
  auto item = [&](const String &x) {
    const String q = quoted(x);
    if (inFrame && s.length() + q.length() > SEND_MAX - 100) flush();
    s += (inFrame++ ? "," : "") + q;
  };
  if (why) item(why);
  else {
    if (cardHasUp()) item(".. (up)");
    for (int i = 0; i < cardEntries(); i++) {
      bool folder;
      const char *name = cardEntry(i, &folder);
      item(folder ? String(name) + "/" : String(name));
    }
    if (!cardEntries()) item("(no WAV files here)");
  }
  flush();
  say(held + "}");
}

bool cardToPad() { return engine.getParam(cur, P_mode) == 5; }   // a kit: the first place a file can go is the pad that is picked
int cardPad();                                 // kit.inc
void sendSlotLists() {
  String s;
  for (int i = 0; i < Engine::SAMPLE_SLOTS; i++) {
    const String n = sampleName(i);
    s += String(i + 1) + "   " + (n.length() ? n : String("(empty)")) + "\n";
  }
  sendList(nIntoSlot, (cardToPad() ? "Drum pad " + String(cardPad() + 1) + "\n" : String()) + s, "");
  sendList(nSaveCard, s, "");
}

void note(const String &x) {
  cardNote = x.length() > 50 ? x.substring(0, 47) + "..." : x;
  cardNoteAt = millis();
  sendBar();
}

void cardPicked(int id, int i) {
  if (id == nCard) {
    if (cardHasUp() && i-- == 0) {
      cardDir = cardDir.substring(0, cardDir.lastIndexOf('/'));
      if (!cardList(cardDir)) note("The card is busy");
      return;
    }
    if (!cardHasItems || i < 0 || i >= cardEntries()) return;
    bool folder;
    const String name = cardEntry(i, &folder);
    if (folder) {
      cardDir += "/" + name;
      if (!cardList(cardDir)) note("The card is busy");
      return;
    }
    cardFile = cardDir + "/" + name;
    sendSlotLists();
    say("{\"t\":\"v\",\"id\":" + String(nIntoSlot) + ",\"n\":" + quoted(name + (cardToPad() ? " into" : " into slot")) + "}");
    say("{\"t\":\"go\",\"id\":" + String(nIntoSlot) + "}");
  } else if (id == nIntoSlot) {
    if (i < 0 || !cardFile.length()) return;
    if (cardToPad() && i-- == 0) {
      const size_t root = strlen(CARD_ROOT) + 1, len = cardFile.length() - root - 4;   // without .wav
      if (len >= HIT_NAME) return note("That name is too long");
      Engine::KitPad pads[Engine::KIT_PADS];
      for (int p = 0; p < Engine::KIT_PADS; p++) pads[p] = engine.kitPad(cur, p);
      hitSet(cur, cardPad(), cardFile.c_str() + root, len);
      sendKitPads(pads, true);                 // the pages see it too
      return note("Pad " + String(cardPad() + 1) + " plays " + cardFile.substring(cardFile.lastIndexOf('/') + 1));
    }
    if (cardLoad(cardFile, i)) note("Loading " + cardFile.substring(cardFile.lastIndexOf('/') + 1));
    else note("The card is busy");
  } else if (id == nSaveCard) {
    if (i < 0 || i >= Engine::SAMPLE_SLOTS) return;
    if (!sampleName(i).length()) note("Slot " + String(i + 1) + " is empty");
    else if (cardSave(i)) note("Saving slot " + String(i + 1));
    else note("The card is busy");
    sendSlotLists();   // not a setting: the menu shows no slot beside Save to card
  }
}

// The home page and the other things that are not parameters.
void sendStatus();

// The number pad's settings: the dial's place is a value counted from the lowest one.
void sendK0() {
  const K0State &k = k0State();
  Batch b;
  for (int i = 0; i < k0Nodes; i++)
    if (shown(nK0[i].id)) b.add(nK0[i].id, k.present ? k.v[nK0[i].what] - k0Min(nK0[i].what) : 0, k0Text(nK0[i].what, k.v[nK0[i].what]));
}
void k0Node(int parent, uint8_t what) {
  nK0[k0Nodes++] = {valueNode(parent, k0Label(what), k0Max(what) - k0Min(what)), what};
}

#include "tabs.inc"   // a home screen and four tabs in place of the one menu: sendBar, sendStatus, sendTree

int nodes() { return min(nextId, MAX_NODES); }

// ---------- from the terminal ----------

void toSynth(std::initializer_list<uint8_t> bytes, const String &name) {
  uint8_t msg[48];
  size_t n = 0;
  for (uint8_t b : bytes) msg[n++] = b;
  for (size_t i = 0; i < name.length() && n < sizeof msg; i++) msg[n++] = name[i];
  webTerminalMessage(msg, n);
}

// A preset onto the terminal's channel, as the page's picker does it: every setting a patch holds
// goes to the preset's value, or to its default. One message of many parameters, so the pages
// follow and a recording does not take it for a knob.
template <typename F> void sendSound(int ch, F value) {   // value(id): what each setting of the patch goes to
  uint8_t *msg = (uint8_t *)ps_malloc(2 + 5 * PARAM_COUNT);
  if (!msg) return;
  size_t n = 0;
  msg[n++] = MSG_PARAMS;
  msg[n++] = ch;
  for (int id = 0; id < PARAM_COUNT; id++) {
    if (!storeInPatch(id)) continue;
    const float v = value(id);
    msg[n++] = id;
    memcpy(msg + n, &v, 4);
    n += 4;
  }
  webTerminalMessage(msg, n);
  free(msg);
}
void sendKitPads(const Engine::KitPad *pads, bool keepHits) {   // all 16 of the channel's drum kit, and its sounds from the card or none
  static auto &msg = engineBig<uint8_t[2 + sizeof(Engine::KitPad) * Engine::KIT_PADS + HITS_TEXT]>();
  const size_t n = 2 + sizeof(Engine::KitPad) * Engine::KIT_PADS;
  msg[0] = MSG_KIT; msg[1] = cur;
  memcpy(msg + 2, pads, n - 2);
  webTerminalMessage(msg, n + (keepHits ? hitsText(cur, (char *)msg + n) : 0));
}
void loadPreset(const PresetInfo &preset) {
  if (preset.kit >= 0) sendKitPads((const Engine::KitPad *)PRESET_KITS[preset.kit]);
  sendSound(cur, [&](int id) { return presetValue(preset, id); });
  soundNames[cur] = preset.name;
  sendStatus();
}

void setChannel(int ch) {
  cur = constrain(ch, 0, CHANNELS - 1);
  sendStatus();
  Batch b;
  for (int i = 1; i < nodes(); i++) if (refs[i].param != NO_PARAM && refs[i].ch == CUR && shown(i)) b.param(i);
}

void playStop() {
  if (engine.playing()) toSynth({MSG_TRANSPORT, 0, pattern, 0, 0});
  else if (playlistsHold()) note("Stopped");   // between two songs
  else if (songPlays()) return;
  else if (songMode) toSynth({MSG_TRANSPORT, 3, pattern, 0, 0, 0, 0});
  else toSynth({MSG_TRANSPORT, 1, pattern, 0, 0});
}

void fromTerminal(const char *json) {
  if (jsonIs(json, "t", "hello")) {
    linked = true;
    cardStop();
    webTerminalOpen(true);
    sendTree();
    return;
  }
  if (!linked) return;
  const int id = jsonInt(json, "id", -1);
  if (jsonIs(json, "t", "d")) return id == nMix ? mixKey(json) : id == nSlices ? sliceKey(json) : songKey(json);
  if (jsonIs(json, "t", "at")) {
    atId = id;
  } else if (jsonIs(json, "t", "edit")) {
    editing = jsonInt(json, "on", 0) != 0;
  } else if (jsonIs(json, "t", "open")) {
    mixOpened(id);
    songOpened(id);
    sliceOpened(id);
    fxOpened(id);
    soundOpened(id);
    openId = id;
    atId = -1;
    editing = false;
    Batch b;
    for (int i = 1; i < nodes(); i++) if (refs[i].param != NO_PARAM && shown(i)) b.param(i);
    b.flush();
    if (id == nK0Menu || id == nK0Chords) sendK0();
    if (tall && id == nSongMenu) sendK0();   // it shows some of theirs
    if (id == nCard) cardList(cardDir);   // fresh, unless a load is running
  } else if (jsonIs(json, "t", "v")) {
    const int v = jsonInt(json, "v", 0);
    if (id > 0 && id < nodes() && refs[id].param != NO_PARAM) {
      const Ref r = refs[id];
      const ParamInfo &p = PARAM_INFO[r.param];
      const float value = fromPos(p, constrain(v, 0, steps(p)));
      uint8_t msg[7] = {MSG_PARAMS, (uint8_t)rowOf(r), r.param};
      memcpy(msg + 3, &value, 4);
      webTerminalMessage(msg, sizeof msg);
      songTurned(rowOf(r), r.param);
      Batch b;
      b.line(id, rowText(r.param, engine.getParam(rowOf(r), r.param)));
      b.flush();
      if (r.param == P_tempo || r.param == P_mode) sendStatus();
    } else if (id == homeChannel) {
      setChannel(v);
    } else if (const int x = extraOf(id); x >= 0) {
      extraSet(x, v);
      extraWas[x] = extraGet(x);
      Batch b;
      b.line(id, extraText(x, extraWas[x]));
    } else if (kitTurned(id, v)) {
    } else if (id == nPlays) {
      songMode = v != 0;
      sendStatus();
    } else if (id == nVote) {
      toSynth({MSG_VOTE, 0, (uint8_t)constrain(v, 0, 2)});
    } else if (id == nPattern) {
      pattern = constrain(v, 0, Song::PATTERNS - 1);
      toSynth({MSG_TRANSPORT, 2, pattern, 0, 0});
      sendStatus();
    } else for (int i = 0; i < k0Nodes; i++) {
      if (nK0[i].id != id) continue;
      // The text now, from what was asked; the numpad's own word follows (MSG_K0).
      const uint8_t what = nK0[i].what, value = constrain(v, 0, k0Max(what) - k0Min(what)) + k0Min(what);
      toSynth({MSG_K0, what, value});
      Batch b;
      b.line(id, k0Text(what, value));
    }
  } else if (jsonIs(json, "t", "a")) {
    if (id == nPlay) playStop();
    else if (id == nListPlay) playlistEdit("P");
    else if (id == nListNext || id == nListBack) playlistEdit(id == nListNext ? "F" : "B");
    else if (id == nListStop) playStop();
    else if (id == nListEnd) playlistEdit("E");
    else if (id == nListNew) playlistNew();
    else if (id == nListDelete) playlistDelete();
    else if (id == nAutomate) songAutomate();
    else if (id == nLoopTempo) {
      const int slot = lroundf(engine.getParam(cur, P_smpSlot));
      const Engine::Sample *s = engine.sample(slot);
      if (!s || s->loop.bpm <= 0) return note("No tempo found in this sample");
      const ParamInfo &p = PARAM_INFO[P_tempo];
      terminalNudge(P_tempo, toPos(p, (s->loop.bpm - p.lo) / (p.hi - p.lo)) - toPos(p, engine.getParam(0, P_tempo)));
      note("Tempo " + text(P_tempo, engine.getParam(0, P_tempo)) + ": " + sampleLoopText(slot));
    }
    else if (id == nHelpClose) helpToggle();
    else if (id == nUpdate) newBuildGet();
    else if (id == nK0Panic) toSynth({MSG_K0, K0_PANIC, 0});
  } else if (jsonIs(json, "t", "p")) {
    const int i = jsonInt(json, "i", -1);
    if (id == nAddFx) return mixAdd(i);
    if (id == nLists) return playlistEdit("C" + (i > 0 ? nth(playlistsNames(), i - 1) : String()));
    if (id == nListSongs) return playlistTap(i);
    if (id == nCard || id == nIntoSlot || id == nSaveCard) return cardPicked(id, i);
    for (int g = 0; g < PRESET_GROUP_COUNT; g++) {
      if (id != nPresets[g]) continue;
      for (int k = 0, at = 0; k < PRESET_COUNT; k++)
        if (PRESETS[k].group == g && at++ == i) {
          if (presetGuard(false)) return;
          loadPreset(PRESETS[k]);
          presetAt = k;   // ○ and the knob browse on from here
        }
      return;
    }
    const String name = i < 0 ? String() : nth(id == nPatches ? patches : songs, i);
    if (!name.length()) return;
    if (id == nPatches && presetGuard(false)) return;
    if (id == nPatches) soundAwaited[cur] = name;
    if (id == nPatches) toSynth({MSG_PATCH_LOAD, (uint8_t)cur}, name);
    else if (id == nSongs) toSynth({MSG_SONG_LOAD, 0}, name);
  }
}

void pollLine() {
  int len;
  for (int i = 0; i < 8 && line.poll(len); i++) {
    if (line.buf[0] == CH_FILES && linked) cardFromTerminal(line.buf + 3, len);
    if (line.buf[0] != CH_UI) continue;
    line.buf[3 + len] = 0;   // over the CRC: the payload as a string
    fromTerminal((const char *)line.buf + 3);
  }
}

}  // namespace

// ---------- from the synth ----------

void terminalFromSynth(const uint8_t *m, size_t len) {
  if (!linked || len < 1) return;
  switch (m[0]) {
    case MSG_STATE: {   // a channel's settings (a patch or a song was loaded)
      if (len < 2) break;
      soundSeen(m[1]);
      Batch b;
      for (int i = 1; i < nodes(); i++)
        if (refs[i].param != NO_PARAM && shown(i) && rowOf(refs[i]) == m[1] && (PARAM_INFO[refs[i].param].scope != PS_GLOBAL || m[1] == 0)) b.param(i);
      b.flush();
      if (m[1] == cur) sendStatus();
      break;
    }
    case MSG_PARAMS: {  // changed on a page or by a MIDI controller
      bool status = false;
      if (len == 7 && !engine.playing()) songTurned(m[1], m[2]);   // while it plays, an automation may have moved it
      if (len > 200) { status = true; soundSeen(m[1]); }   // a preset picked on a page
      Batch b;
      for (size_t o = 2; o + 5 <= len; o += 5) {
        if (m[o] >= PARAM_COUNT) continue;
        const bool global = PARAM_INFO[m[o]].scope == PS_GLOBAL;
        for (int i = 1; i < nodes(); i++)
          if (refs[i].param == m[o] && shown(i) && (global || rowOf(refs[i]) == m[1])) b.param(i);
        status |= m[o] == P_tempo || (m[o] == P_mode && m[1] == cur);
      }
      b.flush();
      if (status) sendStatus();
      break;
    }
    case MSG_K0:
      sendK0();
      break;
    case MSG_SAMPLE_LIST:
      sendSlotLists();
      break;
    case MSG_PATCH_LIST:
      sendLists();
      break;
    case MSG_PLAYLISTS:
      sendPlaylists();
      break;
    case MSG_SONG_LIST:
      sendLists();
      { static bool begun; if (!begun && (songMode = engine.song.list().count > 0)) webOwnSpot(); begun = true; }   // the song that was open at power-off
      sendStatus();
      break;
    case MSG_VOTE:
      sendStatus();
      break;
    case MSG_PLAYHEAD: {
      if (len < 21) break;
      const bool wasPlaying = playing, wasSong = songMode;
      const uint8_t wasRec = rec, wasPattern = pattern;
      playing = m[1];
      rec = m[20];
      uint32_t pos8;
      memcpy(&pos8, m + 3, 4);
      ed.play = pos8 >> 8;
      ed.playsSong = m[19];
      if (playing) songMode = m[19];   // stopped, the choice made on the terminal stands
      if (!m[19]) pattern = m[2];
      if (wasPlaying != playing || wasSong != songMode || wasRec != rec || wasPattern != pattern) sendStatus();
      break;
    }
  }
}

void terminalStart() {
  line.s = &panelHereStart();
  line.send(CH_UI, (const uint8_t *)"{\"t\":\"reset\"}", 13);   // the panel asks for the menus
}

void terminalLoop() {
  pollLine();
  blepadLoop();
  if (linked) songHeard();
  tabsLoop();
  if (takeNote.length() && millis() - takeNoteAt > 6000) { takeNote = ""; if (linked) sendBar(); }
  cardLoop();
  if (cardNote.length() && !cardBusy() && millis() - cardNoteAt > 6000) {
    cardNote = "";
    if (linked) sendBar();
  }
}

// ---------- the SD card (card.h) ----------

void terminalCardSend(const uint8_t *msg, size_t len) { if (linked) line.send(CH_FILES, msg, len); }

void terminalCardListed(const String &dir, const char *why) {
  if (dir != cardDir) return;   // the user has gone elsewhere since
  if (why && dir != CARD_ROOT) {   // the folder has gone, or the card: from the top again
    cardDir = CARD_ROOT;
    if (!strcmp(why, "Not on the card")) { cardList(cardDir); return; }
  }
  sendCardList(why && !strcmp(why, "Not on the card") ? "No /samples folder on the card" : why);
}

void terminalCardNote(const String &text) { note(text); }

// ---------- for blepad.cpp and the web ----------

int terminalChannel() { return cur; }
void terminalSetChannel(int ch) { if (ch != cur) setChannel(ch); }

void terminalKey(const char *key) { say(String("{\"t\":\"key\",\"k\":\"") + key + "\"}"); }

static bool inMenu() { return linked && openId != home; }
int terminalCursorParam() {
  if (mixTurning() >= 0) return mixTurning();
  if (!inMenu() || atId <= 0 || atId >= nodes() || !shown(atId)) return -1;
  return refs[atId].param == NO_PARAM ? -1 : refs[atId].param;
}

void terminalNote(const String &text) { note(text); }

// ---------- a wired knob for the setting on the screen (M2 held, and the knob turned) ----------
static bool assigning;
static uint32_t assignUntil;    // 0: until the key is let go
static int assignFrom[32];      // where each knob stood; -1 not turned yet, -2 it has its setting
void terminalAssign(bool on, bool held) {
  assigning = on;
  assignUntil = held ? 0 : millis() + 10000;
  for (int &from : assignFrom) from = -1;
  // At home nothing is said until a knob is turned: M2 is also held for the numpad's knob there.
  if (const int param = terminalCursorParam(); on && midimapLearnable(param)) note("Turn a wired knob: " + String(PARAM_INFO[param].label));
}
bool terminalKnob(int i, int value) {
  if (assigning && assignUntil && (int32_t)(millis() - assignUntil) >= 0) assigning = false;
  if (!assigning || i < 0 || i >= 32 || assignFrom[i] == -2) return false;
  if (assignFrom[i] == -1) assignFrom[i] = value;
  if (abs(value - assignFrom[i]) < 3) return true;   // a turn, not noise
  const int param = terminalCursorParam();
  if (!midimapLearnable(param)) { note("Open a Sound or Mix setting for the knob"); return true; }
  // The played channel's settings follow the channel; a strip's in Mix stay on that strip.
  const int8_t ch = mixTurning() >= 0 ? AT_STRIP : refs[atId].ch;
  const bool global = PARAM_INFO[param].scope == PS_GLOBAL;
  const int row = ch == AT_STRIP ? mixStrip() : ch;
  if (!global && row >= CHANNELS) { note("Only a channel's settings can have a knob"); return true; }
  if (!midimapAssign(KNOB_FIRST_CC + i, KNOB_MIDI_CH, param, global || ch == CUR ? MidiMap::PLAYED : row)) { note("No room: 128 are mapped"); return true; }
  assignFrom[i] = -2;
  if (assignUntil) assigning = false;
  note("Knob " + String(i + 1) + " is now " + (global || ch == CUR ? String() : channelShort(row) + " ") + PARAM_INFO[param].label);
  return false;
}

bool terminalEditing() { return mixTurning() >= 0 || (inMenu() && editing); }
int terminalSteps(int param) { return param >= 0 && param < PARAM_COUNT ? steps(PARAM_INFO[param]) : 0; }

void terminalNudge(int param, int clicks) {
  if (param < 0 || param >= PARAM_COUNT || !clicks) return;
  const ParamInfo &p = PARAM_INFO[param];
  const int row = p.scope == PS_GLOBAL ? 0 : mixRow();
  const int was = toPos(p, engine.getParam(row, param)), pos = constrain(was + clicks, 0, steps(p));
  if (pos == was) return;
  const float value = fromPos(p, pos);
  uint8_t msg[7] = {MSG_PARAMS, (uint8_t)row, (uint8_t)param};
  memcpy(msg + 3, &value, 4);
  webTerminalMessage(msg, sizeof msg);   // the pages follow; the terminal is the sender, so:
  songTurned(row, param);
  Batch b;
  for (int i = 1; i < nodes(); i++) if (refs[i].param == param && shown(i) && rowOf(refs[i]) == row) b.param(i);
  b.flush();
  if (param == P_tempo || param == P_mode) sendStatus();
}

void terminalPlayStop() { playStop(); }
void terminalRecord() { toSynth({MSG_RECORD, 0, (uint8_t)(webRecFlags() & 1 ? 0 : 1)}); }
void terminalRecordHeld(bool down) { toSynth({MSG_RECORD, 0, (uint8_t)(down ? 2 : 3)}); }
void terminalHistory(uint8_t what) { toSynth({MSG_HISTORY, 0, what}); }
// On the Song tab's screens with the keys that go with it, elsewhere as a note.
static void sayTake(const String &text, const char *key) {
  takeNote = text + "   " + key;
  takeNoteAt = millis();
  cardNote = "";                 // what was said before is out of date
  if (songOpen()) { sendStatus(); return; }
  note(text);
}
void terminalTake(int number) {
  const int grid = (int)engine.getParam(0, P_recGrid);
  sayTake("Take " + String(number) + (grid ? ", on " + text(P_recGrid, grid) : String()), "□ + ✕ undo");
}
void terminalUndone(bool undone) { sayTake(undone ? "Undone" : "Done again", undone ? "□ + ✕ again: back" : "□ + ✕ undo"); }
void terminalSkip(int by) { playlistEdit(by > 0 ? "F" : "B"); }
void terminalVote(int vote) { toSynth({MSG_VOTE, 0, (uint8_t)(1 + (storeSongVote() == vote ? 0 : vote))}); }
bool terminalSongModeOn() { return songMode; }
String channelName(int ch) { return ch == Engine::JAM ? String("Jam") : "Channel " + String(ch + 1); }
void terminalSongOpened(bool song) {
  songMode = song;
  presetGuardReset();
  if (!song && cur == Engine::JAM) setChannel(0);   // a new song is made on its own channels
  sendStatus();
}
void terminalOwnSpot(int ch, int to) {
  if (to >= 0) pattern = to;
  setChannel(ch);
}
bool terminalRecordOn() { return webRecFlags() & 1; }

void terminalPreset(int by) {
  if (presetGuard(true)) return;
  int saved = 0;
  while (nth(patches, saved).length()) saved++;
  const int total = PRESET_COUNT + saved;
  presetAt = presetAt < 0 ? (by > 0 ? 0 : total - 1) : (presetAt + by + total) % total;
  String name;
  if (presetAt < PRESET_COUNT) {
    loadPreset(PRESETS[presetAt]);
    name = PRESETS[presetAt].name;
  } else {
    name = soundAwaited[cur] = nth(patches, presetAt - PRESET_COUNT);
    toSynth({MSG_PATCH_LOAD, (uint8_t)cur}, name);
  }
  note(String(presetAt + 1) + "/" + String(total) + "  " + name);
  sendStatus();
}

bool terminalHome() { return openId == home; }
void terminalFx(bool open) { say("{\"t\":\"go\",\"id\":" + String(open ? nLiveFx : home) + "}"); }
bool terminalFxOpen() { return nLiveFx && openId == nLiveFx; }
void terminalTab(int i) {
  if (i == 2 && openId == nSongTab) return songGo(nSongMenu);   // □ again: the tab's settings, then home
  if (i == 2 && openId == nSongMenu) return songGo(home);
  say("{\"t\":\"tab\",\"i\":" + String(i) + "}");
}
bool terminalSongKeys();
bool terminalWork() { return terminalSongKeys() || openId == nMix; }
bool terminalSongKeys() { return songOpen() || openId == nSlices; }
void terminalSongRow(int row, int by) {
  if (openId == nSlices) { if (row < 3) sliceTurn(row, by); sliceShow(); sendBar(); return; }
  if (openId == nSongTab) songChange(ed.top + row, by);
  else if (row == 3) songSetBars(songBars() + by);
  else if (row == 0 && openId == nLine) lineBend(by, false);
  songShow();
}
void terminalSongOpen(int row) {
  if (openId == nSlices) return;
  if (openId == nSongTab) songEnter(ed.top + row);
  else if (row == 0 && openId == nLine) { lineBend(0, true); songShow(); }
}
void terminalSongDeep(int by) {
  if (openId == nSlices) return;
  if (openId == nSongTab) ed.top = constrain(ed.top + by, 0, Song::TRACKS - 4);
  else if (openId == nNotes) notesMove(by);
  else pointEdit(false, 0.02f * by);
  songShow();
}
void terminalHelp() { helpToggle(); }
bool terminalHelpOver() { const bool on = openId == nHelp; if (on) helpToggle(); return on; }
void terminalPick(int i) { say("{\"t\":\"pick\",\"i\":" + String(i) + "}"); }
String terminalText(int param, int strip) { return text(param, engine.getParam(strip, param)); }
int terminalStrip() { return mixRow(); }
bool terminalHas(int param) {   // for sim/screens.cpp: is it anywhere in the menus?
  for (int i = 1; i < nextId && i < MAX_NODES; i++) if (refs[i].param == param) return true;
  return false;
}
#include "entry.inc"
#endif
