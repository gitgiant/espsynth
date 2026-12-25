#include "terminal.h"
#include "board.h"
#if BOARD_PANEL
#include "panel_here.h"
#endif
#if BOARD_NUMPAD
#include "blepad.h"
#include "fxpad.h"
#include "extras.h"
#include "songview.h"
#include "slices.h"
#include "matrixlink.h"
#include "ensemblelink.h"
#endif
#include <WiFi.h>
#include <driver/gpio.h>
#include "audio.h"
#include "card.h"
#include "control.h"
#include "favs.h"
#include "k0.h"
#include "pins.h"
#include "presets_gen.h"
#include "protocol.h"
#include "samples.h"
#include "store.h"
#include "web.h"
#include "src/engine/platform.h"

namespace {

// ---------- frames (eink/src/link/link.h) ----------
// A5 5A, channel, length (uint16, low byte first), payload, CRC-16 (CCITT, over channel, length
// and payload; low byte first).

const int SEND_MAX = 4096;     // the terminal takes no more in a frame
const int RECEIVE_MAX = 4096;  // a part of a file from the SD card (card.h); longer frames are skipped
const uint8_t CH_UI = 0, CH_FILES = 1;
const uint32_t WIRE_BAUD = 921600;
const uint16_t DEV_PORT = 82;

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
  uint32_t bad = 0, frames = 0;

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
            if (need > RECEIVE_MAX) { bad++; state = 0; } else { need += 5; state = 3; }
          }
          break;
        case 3:
          buf[got++] = c;
          if (got == need) {
            state = 0;
            if (crc16(buf, need - 2) == (uint16_t)(buf[need - 2] | buf[need - 1] << 8)) { frames++; len = need - 5; return true; }
            bad++;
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

Line &cable = *new (engineBigAlloc(sizeof(Line))) Line(), &dev = *new (engineBigAlloc(sizeof(Line))) Line();         // the cable; the development link over Wi-Fi
WiFiServer devServer(DEV_PORT);
WiFiClient devClient;
Line *out = nullptr;     // where the terminal is: the link its hello came over

void say(const String &json) { if (out) out->send(CH_UI, (const uint8_t *)json.c_str(), json.length()); }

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
const int8_t CUR = -1;          // "the channel the terminal is on"
#if BOARD_NUMPAD   // the numpad's screens (tabs.inc, mixer.inc, entry.inc), as far as this file asks for them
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
#endif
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
String rowText(int id, float v) { return (id == P_mode && playsSamples(lroundf(v)) ? "Samples: " : "") + text(id, v); }

// ---------- the menus ----------

const int MAX_NODES = 512;
struct Ref { uint8_t param; int8_t ch; };   // the parameter a node shows, and of which channel
Ref refs[MAX_NODES];
uint16_t parents[MAX_NODES];
int nextId = 1;
// The menu the terminal has open. Only its values are kept up to date, and sent afresh when it
// is opened: a loaded song changes hundreds, and sending them all holds up the board's main loop.
int openId = 0;
int home, hSong, hChannel, hPlay, hTempo, homeChannel, menu, nChannel, nPlay, nRecord, nPlays, nPattern, nPatches, nSongs;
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
// The number pad on the USB port (k0.h): its menu, and Chords inside it. A node for each setting
// shown (the layout is in both menus).
#if BOARD_NUMPAD
const int EXTRA_NODES = 144;
int nExtra[EXTRA_NODES], extraWas[EXTRA_NODES];   // a node for each of extras.h's settings, and what it shows
#endif
#if BOARD_PANEL
int nFlip;   // without the numpad's screens
#endif
int nK0Menu, nK0Chords, nK0Save, nK0Panic, k0Nodes;
struct { int id; uint8_t what; } nK0[K0_SETTINGS + 1];

// Favourites (favs.h): a grid of nine cells laid out as the number pad's pads, the top row first.
// Each cell is the parameter in that place on the terminal's channel (refs), so values come and go
// as any parameter's do.
int nFavs, nFav[FAVS];
uint32_t favsShown = 0;                     // what the cells were last set for (favsKey)
int atId = -1;                              // the node under the menu's cursor ("at")
bool editing = false;                       // a menu's value is being turned ("edit")
int placeOf(int cell) { return (2 - cell / 3) * 3 + cell % 3; }   // cell 0 is pad 7
int cellOf(int place) { return (2 - place / 3) * 3 + place % 3; }

void toSynth(std::initializer_list<uint8_t> bytes, const String &name = "");   // a message, as a page would send it
int cur = 0;                                // the channel the terminal is on
bool playing = false, songMode = false;
uint8_t rec = 0, pattern = 0;               // rec: as in MSG_PLAYHEAD
String patches, songs;                      // names, a line each
// Preset - / + in Control mode: the sound from before the browsing, for Esc to put back.
struct Browse {
  bool on = false;
  int at = -1, ch = 0;
  float *values = nullptr;   // PARAM_COUNT, the patch's own (storeInPatch)
  uint8_t kit[2 + Engine::KIT_PADS * 5];
  String favs;
} browse;
String browseName;                          // what the browsing loaded, for the grid's title

// The channel a node's value is read from.
int rowOf(const Ref &r) {
  if (PARAM_INFO[r.param].scope == PS_GLOBAL) return 0;
#if BOARD_NUMPAD
  if (r.ch == AT_STRIP) return mixStrip();
#endif
  return r.ch == CUR ? cur : r.ch;
}
#if !BOARD_NUMPAD
int mixRow() { return cur; }
int mixTurning() { return -1; }
#endif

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

// A menu for each group of the parameters `wanted` picks, in the table's order.
template <typename F> void groupMenus(int parent, int8_t ch, F wanted) {
  for (int i = 0; i < PARAM_COUNT; i++) {
    if (!wanted(PARAM_INFO[i])) continue;
    bool seen = false;
    for (int j = 0; j < i && !seen; j++) seen = wanted(PARAM_INFO[j]) && !strcmp(PARAM_INFO[j].group, PARAM_INFO[i].group);
    if (seen) continue;
    const int g = menuNode(parent, PARAM_INFO[i].group);
    for (int j = i; j < PARAM_COUNT; j++)
      if (wanted(PARAM_INFO[j]) && !strcmp(PARAM_INFO[j].group, PARAM_INFO[i].group)) paramNode(g, j, ch);
  }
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

void sendLists() {
  patches = storeListPatches();
  songs = storeListSongs();
#if BOARD_NUMPAD
  sendList(nPatches, numbered(patches), "");   // with the number that a double tap of ○ takes: they come after the presets
#else
  sendList(nPatches, patches, "");
#endif
  sendList(nSongs, songs, storeSongName());
}

// The title bar: the channel and tempo, or for a while what the SD card is doing.
#if BOARD_NUMPAD
void sendBar();
#else
void sendBar() {
  const String x = cardNote.length() ? cardNote : "Ch " + String(cur + 1) + "   " + text(P_tempo, engine.getParam(0, P_tempo));
  say("{\"t\":\"bar\",\"x\":" + quoted(x) + "}");
}
#endif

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

void sendSlotLists() {
  String s;
  for (int i = 0; i < Engine::SAMPLE_SLOTS; i++) {
    const String n = sampleName(i);
    s += String(i + 1) + "   " + (n.length() ? n : String("(empty)")) + "\n";
  }
  sendList(nIntoSlot, s, "");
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
    say("{\"t\":\"v\",\"id\":" + String(nIntoSlot) + ",\"n\":" + quoted(name + " into slot") + "}");
    say("{\"t\":\"go\",\"id\":" + String(nIntoSlot) + "}");
  } else if (id == nIntoSlot) {
    if (i < 0 || !cardFile.length()) return;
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
#if BOARD_NUMPAD
void sendStatus();
#else
void sendStatus() {
  const String tempo = text(P_tempo, engine.getParam(0, P_tempo));
  String state = !playing ? "Stopped" : rec & 4 ? "Recording" : rec & 2 ? "Counting in" : "Playing";
  if ((rec & 1) && !playing) state += ", Record is on";
  const String where = songMode ? String("the song") : "pattern " + String(pattern + 1);
  {
    Batch b;
    b.line(hSong, storeSongName().length() ? storeSongName() + (storeSongChanged() ? " *" : "") : String("Unsaved song"));
    b.line(hChannel, "Channel " + String(cur + 1) + ": " + text(P_mode, engine.getParam(cur, P_mode)));
    b.line(hPlay, state + "  (" + where + ")");
    b.line(hTempo, tempo);
    b.add(nChannel, cur, String(cur + 1));
    b.add(homeChannel, cur, "");
    b.add(nPlays, songMode, songMode ? "The song" : "The pattern");
    b.add(nPattern, pattern, String(pattern + 1));
  }
  // The grid's title: the channel's sound and whether it plays (the tempo is in the bar).
  say("{\"t\":\"v\",\"id\":" + String(nFavs) + ",\"n\":" +
      quoted(text(P_mode, engine.getParam(cur, P_mode)) + (browseName.length() ? ": " + browseName : String()) + "   " + state) + "}");
  sendBar();
}
#endif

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

// ---------- favourites ----------

String favName(int param) {
  const ParamInfo &p = PARAM_INFO[param];
  for (int i = 0; i < PARAM_COUNT; i++)   // a label others share ("Attack") says its group
    if (i != param && !strcmp(PARAM_INFO[i].label, p.label)) return String(p.group) + ": " + p.label;
  return p.label;
}

uint32_t favsKey() { return favChanges() * 131 + cur * 17 + (uint32_t)engine.getParam(cur, P_mode) + 1; }

// The cells for the terminal's channel: each one's parameter, name, range, value and text.
void sendFavCells() {
  favsShown = favsKey();
  for (int cell = 0; cell < FAVS && nFav[cell] < MAX_NODES; cell++) {
    const int param = favParam(cur, placeOf(cell)), id = nFav[cell];
    if (param < 0) continue;
    refs[id] = {(uint8_t)param, CUR};
    const ParamInfo &p = PARAM_INFO[param];
    const float v = engine.getParam(rowOf(refs[id]), param);
    say("{\"t\":\"v\",\"id\":" + String(id) + ",\"n\":" + quoted(String(cell < 3 ? 7 + cell : cell < 6 ? cell + 1 : cell - 5) + "  " + favName(param)) +
        ",\"max\":" + String(steps(p)) + ",\"v\":" + String(toPos(p, v)) + ",\"x\":" + quoted(text(param, v)) + "}");
  }
}

#if BOARD_NUMPAD
#include "tabs.inc"   // a home screen and four tabs in place of the one menu: sendBar, sendStatus, sendTree
#else
void sendTree() {
  nextId = 1;
  say("{\"t\":\"reset\"}");
  home = node(0, ",\"k\":\"p\",\"n\":\"Home\"");
  hSong = textNode(16, 50, 3);
  hChannel = textNode(16, 104, 2);
  hPlay = textNode(16, 150, 1);
  hTempo = textNode(560, 104, 2);
  textNode(16, 256, 0, "Dial: channel      Press: play / stop      Menu: all settings");
  menu = node(0, ",\"k\":\"m\",\"n\":\"Menu\"");
  nChannel = valueNode(menu, "Channel", CHANNELS - 1);
  nFavs = node(menu, ",\"k\":\"g\",\"n\":\"Favourites\",\"cols\":3");
  for (int cell = 0; cell < FAVS; cell++) nFav[cell] = valueNode(nFavs, "", 1);
  favsShown = 0;
  const int transport = menuNode(menu, "Transport");
  nPlay = otherNode(transport, 'a', "Play / Stop");
  nRecord = otherNode(transport, 'a', "Record");
  nPlays = valueNode(transport, "Plays", 1);
  nPattern = valueNode(transport, "Pattern", Song::PATTERNS - 1);
  paramNode(transport, P_tempo, 0);
  paramNode(transport, P_swing, 0);
  paramNode(transport, P_recGrid, 0);
  paramNode(transport, P_sigBeats, 0);
  paramNode(transport, P_sigUnit, 0);
  const int presets = menuNode(menu, "Presets");
  for (int g = 0; g < PRESET_GROUP_COUNT; g++) nPresets[g] = otherNode(presets, 'l', PRESET_GROUPS[g]);
  const int samples = menuNode(menu, "Samples");
  nCard = node(samples, ",\"k\":\"l\",\"n\":\"Card\",\"stay\":1");
  nIntoSlot = otherNode(nCard, 'l', "Into slot");
  nSaveCard = otherNode(samples, 'l', "Save to card");
  nPatches = otherNode(menu, 'l', "Load patch");
  nSongs = otherNode(menu, 'l', "Load song");
  groupMenus(menuNode(menu, "Sound"), CUR, [](const ParamInfo &p) { return p.scope == PS_PATCH; });
  groupMenus(menuNode(menu, "Channel effects"), CUR, [](const ParamInfo &p) { return p.scope == PS_MIXER && strcmp(p.group, "Mixer"); });
  const int mixer = menuNode(menu, "Mixer");
  for (int ch = 0; ch < CHANNELS; ch++) {
    const int strip = menuNode(mixer, ("Channel " + String(ch + 1)).c_str());
    for (int i = 0; i < PARAM_COUNT; i++)
      if (PARAM_INFO[i].scope == PS_MIXER && !strcmp(PARAM_INFO[i].group, "Mixer")) paramNode(strip, i, ch);
  }
  // The displays' settings (ids starting "dsp") get their own menu, as on the page's Display tab.
  const int display = menuNode(menu, "Display");
#if BOARD_PANEL
  nFlip = node(display, String(",\"k\":\"v\",\"n\":\"Flip screen\",\"max\":1,") + (panelFlipped() ? "\"v\":1,\"x\":\"On\"" : "\"v\":0,\"x\":\"Off\""));
#endif
  groupMenus(display, 0, [](const ParamInfo &p) { return p.scope == PS_GLOBAL && !strncmp(p.name, "dsp", 3); });
  nK0Menu = menuNode(menu, "Number pad");
  k0Nodes = 0;
  for (uint8_t what : {K0_PROFILE, K0_LAYOUT, K0_SCALE, K0_ROOT, K0_OCTAVE, K0_CHANNEL, K0_MODE, K0_LATCH}) k0Node(nK0Menu, what);
  // The chord settings wait for the Chord layout, so the layout is the first thing in their menu.
  nK0Chords = menuNode(nK0Menu, "Chords");
  for (uint8_t what : {K0_LAYOUT, K0_CHORD, K0_QUALITY, K0_SEVENTH, K0_NINTH, K0_ELEVENTH, K0_THIRTEENTH, K0_SUB, K0_BASS}) k0Node(nK0Chords, what);
  nK0Panic = otherNode(nK0Menu, 'a', "All notes off");
  nK0Save = otherNode(nK0Menu, 'a', "Save profile");
  groupMenus(menuNode(menu, "Global"), 0, [](const ParamInfo &p) { return p.scope == PS_GLOBAL && strcmp(p.group, "Transport") && strncmp(p.name, "dsp", 3); });
  // On the home page the dial turns the channel, its press plays and stops.
  homeChannel = node(home, ",\"k\":\"v\",\"max\":" + String(CHANNELS - 1));
  say("{\"t\":\"page\",\"id\":" + String(home) + ",\"dial\":" + String(homeChannel) + ",\"ok\":" + String(nPlay) + "}");
  openId = home;
  for (int g = 0; g < PRESET_GROUP_COUNT; g++) {
    String names;
    for (int i = 0; i < PRESET_COUNT; i++) if (PRESETS[i].group == g) names += String(PRESETS[i].name) + "\n";
    sendList(nPresets[g], names, "");
  }
  sendLists();
  sendSlotLists();
  cardShown = "";
  sendCardList("Reading the card...");
  sendStatus();
  sendFavCells();
  say("{\"t\":\"ready\",\"home\":" + String(home) + ",\"menu\":" + String(menu) + "}");
  if (controlActive()) { say("{\"t\":\"go\",\"id\":" + String(nFavs) + "}"); openId = nFavs; }
}
#endif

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
void loadPreset(const PresetInfo &preset) {
  sendSound(cur, [&](int id) { return presetValue(preset, id); });
#if BOARD_NUMPAD
  soundNames[cur] = preset.name;
#endif
  favClear(cur);   // a preset brings no favourites: the engine's
  sendStatus();
}

void setChannel(int ch) {
  cur = constrain(ch, 0, CHANNELS - 1);
  sendStatus();
  sendFavCells();
  Batch b;
  for (int i = 1; i < nodes(); i++) if (refs[i].param != NO_PARAM && refs[i].ch == CUR && shown(i)) b.param(i);
}

void playStop() {
  if (engine.playing()) toSynth({MSG_TRANSPORT, 0, pattern, 0, 0});
#if BOARD_NUMPAD
  else if (songPlays()) return;
#endif
  else if (songMode) toSynth({MSG_TRANSPORT, 3, pattern, 0, 0, 0, 0});
  else toSynth({MSG_TRANSPORT, 1, pattern, 0, 0});
}

void fromTerminal(Line &from, const char *json) {
  if (jsonIs(json, "t", "hello")) {
    out = &from;
    cardStop();
    webTerminalOpen(true);
    sendTree();
    return;
  }
  // A terminal that is showing menus from before (this board restarted, or the link moved):
  // make it ask again.
  if (out != &from) { from.send(CH_UI, (const uint8_t *)"{\"t\":\"reset\"}", 13); return; }
  const int id = jsonInt(json, "id", -1);
#if BOARD_NUMPAD
  if (jsonIs(json, "t", "d")) return id == nMix ? mixKey(json) : id == nSlices ? sliceKey(json) : songKey(json);
#endif
  if (jsonIs(json, "t", "at")) {
    atId = id;
  } else if (jsonIs(json, "t", "edit")) {
    editing = jsonInt(json, "on", 0) != 0;
  } else if (jsonIs(json, "t", "open")) {
    if (id == home && controlActive()) {   // in Control mode the grid stands in for the home page
      say("{\"t\":\"go\",\"id\":" + String(nFavs) + "}");
      return;
    }
#if BOARD_NUMPAD
    mixOpened(id);
    songOpened(id);
    sliceOpened(id);
    fxOpened(id);
    soundOpened(id);
#endif
    openId = id;
    atId = -1;
    editing = false;
    Batch b;
    for (int i = 1; i < nodes(); i++) if (refs[i].param != NO_PARAM && shown(i)) b.param(i);
    b.flush();
    if (id == nK0Menu || id == nK0Chords) sendK0();
#if BOARD_NUMPAD
    if (tall && id == nSongMenu) sendK0();   // it shows some of theirs
#endif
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
#if BOARD_NUMPAD
      songTurned(rowOf(r), r.param);
#endif
      Batch b;
      b.line(id, rowText(r.param, engine.getParam(rowOf(r), r.param)));
      b.flush();
      if (r.param == P_tempo || r.param == P_mode) sendStatus();
    } else if (id == nChannel || id == homeChannel) {
      setChannel(v);
      controlChannelPicked(cur);
    } else if (id == nFavs) {
      controlFavPicked(placeOf(constrain(v, 0, FAVS - 1)));
#if BOARD_PANEL
    } else if (id == nFlip) {
      panelFlip(v != 0);
      Batch b;
      b.line(id, v ? "On" : "Off");
#endif
#if BOARD_NUMPAD
    } else if (const int x = extraOf(id); x >= 0) {
      extraSet(x, v);
      extraWas[x] = extraGet(x);
      Batch b;
      b.line(id, extraText(x, extraWas[x]));
#endif
    } else if (id == nPlays) {
      songMode = v != 0;
      sendStatus();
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
    else if (id == nRecord) toSynth({MSG_RECORD, 0, (uint8_t)(rec & 1 ? 0 : 1)});
    else if (id == nK0Save) toSynth({MSG_K0, K0_SAVE, 0});
#if BOARD_NUMPAD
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
#endif
    else if (id == nK0Panic) toSynth({MSG_K0, K0_PANIC, 0});
  } else if (jsonIs(json, "t", "p")) {
    const int i = jsonInt(json, "i", -1);
#if BOARD_NUMPAD
    if (id == nAddFx) return mixAdd(i);
#endif
    if (id == nCard || id == nIntoSlot || id == nSaveCard) return cardPicked(id, i);
    for (int g = 0; g < PRESET_GROUP_COUNT; g++) {
      if (id != nPresets[g]) continue;
      for (int k = 0, at = 0; k < PRESET_COUNT; k++)
        if (PRESETS[k].group == g && at++ == i) {
          loadPreset(PRESETS[k]);
#if BOARD_NUMPAD
          browse.at = k;   // ○ and the knob browse on from here
#endif
        }
      return;
    }
    const String name = i < 0 ? String() : nth(id == nPatches ? patches : songs, i);
    if (!name.length()) return;
#if BOARD_NUMPAD
    if (id == nPatches) soundAwaited[cur] = name;
#endif
    if (id == nPatches) toSynth({MSG_PATCH_LOAD, (uint8_t)cur}, name);
    else if (id == nSongs) toSynth({MSG_SONG_LOAD, 0}, name);
  }
}

void pollLine(Line &w) {
  int len;
  for (int i = 0; i < 8 && w.poll(len); i++) {
    if (w.buf[0] == CH_FILES && &w == out) cardFromTerminal(w.buf + 3, len);
    if (w.buf[0] != CH_UI) continue;
    w.buf[3 + len] = 0;   // over the CRC: the payload as a string
    fromTerminal(w, (const char *)w.buf + 3);
  }
}

}  // namespace

// ---------- from the synth ----------

void terminalFromSynth(const uint8_t *m, size_t len) {
  if (!out || len < 1) return;
  switch (m[0]) {
    case MSG_STATE: {   // a channel's settings (a patch or a song was loaded)
      if (len < 2) break;
#if BOARD_NUMPAD
      soundSeen(m[1]);
#endif
      Batch b;
      for (int i = 1; i < nodes(); i++)
        if (refs[i].param != NO_PARAM && shown(i) && rowOf(refs[i]) == m[1] && (PARAM_INFO[refs[i].param].scope != PS_GLOBAL || m[1] == 0)) b.param(i);
      b.flush();
      if (m[1] == cur) sendStatus();
      break;
    }
    case MSG_PARAMS: {  // changed on a page or by a MIDI controller
      bool status = false;
#if BOARD_NUMPAD
      if (len == 7 && !engine.playing()) songTurned(m[1], m[2]);   // while it plays, an automation may have moved it
      if (len > 200) { status = true; soundSeen(m[1]); }   // a preset picked on a page
#endif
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
    case MSG_SONG_LIST:
      sendLists();
      sendStatus();
      break;
    case MSG_PLAYHEAD: {
      if (len < 21) break;
      const bool wasPlaying = playing, wasSong = songMode;
      const uint8_t wasRec = rec, wasPattern = pattern;
      playing = m[1];
      rec = m[20];
#if BOARD_NUMPAD
      uint32_t pos8;
      memcpy(&pos8, m + 3, 4);
      ed.play = pos8 >> 8;
      ed.playsSong = m[19];
#endif
      if (playing) songMode = m[19];   // stopped, the choice made on the terminal stands
      if (!m[19]) pattern = m[2];
      if (wasPlaying != playing || wasSong != songMode || wasRec != rec || wasPattern != pattern) sendStatus();
      break;
    }
  }
}

void terminalStart() {
#if BOARD_PANEL
  cable.s = &panelHereStart();
#else
  Serial1.setRxBufferSize(8192);   // a part of a file from the SD card is 3.8 KB
  Serial1.begin(WIRE_BAUD, SERIAL_8N1, PIN_TERM_RX, PIN_TERM_TX);
  gpio_pullup_en((gpio_num_t)PIN_TERM_RX);   // quiet with no cable in
  cable.s = &Serial1;
#endif
  cable.send(CH_UI, (const uint8_t *)"{\"t\":\"reset\"}", 13);   // a terminal already there asks for the menus again
  devServer.begin();
  devServer.setNoDelay(true);
}

void terminalLoop() {
  if (!devClient.connected()) {
    if (dev.s) {   // the development link went away
      devClient.stop();
      dev.s = nullptr;
      dev.state = 0;
      if (out == &dev) { out = nullptr; cardStop(); webTerminalOpen(false); }
    }
    WiFiClient c = devServer.accept();
    if (c) {
      devClient = c;
      devClient.setNoDelay(true);
      dev.s = &devClient;
    }
  }
  pollLine(cable);
  pollLine(dev);
  if (out && favsShown != favsKey()) sendFavCells();
#if BOARD_NUMPAD
  blepadLoop();
  if (out) songHeard();
  tabsLoop();
  if (takeNote.length() && millis() - takeNoteAt > 6000) { takeNote = ""; if (out) sendBar(); }
#endif
  cardLoop();
  if (cardNote.length() && !cardBusy() && millis() - cardNoteAt > 6000) {
    cardNote = "";
    if (out) sendBar();
  }
}

// ---------- the SD card (card.h) ----------

void terminalCardSend(const uint8_t *msg, size_t len) { if (out) out->send(CH_FILES, msg, len); }

void terminalCardListed(const String &dir, const char *why) {
  if (dir != cardDir) return;   // the user has gone elsewhere since
  if (why && dir != CARD_ROOT) {   // the folder has gone, or the card: from the top again
    cardDir = CARD_ROOT;
    if (!strcmp(why, "Not on the card")) { cardList(cardDir); return; }
  }
  sendCardList(why && !strcmp(why, "Not on the card") ? "No /samples folder on the card" : why);
}

void terminalCardNote(const String &text) { note(text); }

String terminalStateText() {
  const String counts = " (" + String(cable.frames + dev.frames) + " messages, " + String(cable.bad + dev.bad) + " damaged)";
  if (out == &cable) return "Linked over the cable" + counts;
  if (out == &dev) return "Linked over Wi-Fi, for development" + counts;
  return "Not heard from" + counts;
}

// ---------- Control mode (control.h) ----------

int terminalChannel() { return cur; }
void terminalSetChannel(int ch) { if (ch != cur) setChannel(ch); }

void terminalShowFavs(bool on) {
  const int to = on ? nFavs : home;
  openId = to;
  say("{\"t\":\"go\",\"id\":" + String(to) + "}");
}

void terminalSelectFav(int place) {
  if (place >= 0 && place < FAVS) say("{\"t\":\"v\",\"id\":" + String(nFavs) + ",\"v\":" + String(cellOf(place)) + "}");
}

void terminalMenu() { openId = menu; say("{\"t\":\"go\",\"id\":" + String(menu) + "}"); }
bool terminalInMenu() { return out && openId != home && openId != nFavs; }
void terminalKey(const char *key) { say(String("{\"t\":\"key\",\"k\":\"") + key + "\"}"); }

int terminalCursorParam() {
  if (mixTurning() >= 0) return mixTurning();
  if (!terminalInMenu() || atId <= 0 || atId >= nodes() || !shown(atId)) return -1;
  return refs[atId].param == NO_PARAM ? -1 : refs[atId].param;
}

void terminalNote(const String &text) { note(text); }

float terminalFraction(int param) {
  if (param < 0 || param >= PARAM_COUNT) return 0;
  const ParamInfo &p = PARAM_INFO[param];
  const int row = p.scope == PS_GLOBAL ? 0 : mixRow();
  return steps(p) ? (float)toPos(p, engine.getParam(row, param)) / steps(p) : 0;
}

bool terminalEditing() { return mixTurning() >= 0 || (terminalInMenu() && editing); }
int terminalSteps(int param) { return param >= 0 && param < PARAM_COUNT ? steps(PARAM_INFO[param]) : 0; }

void terminalReset(int param) {
  if (param < 0 || param >= PARAM_COUNT) return;
  const ParamInfo &p = PARAM_INFO[param];
  terminalNudge(param, toPos(p, p.def) - toPos(p, engine.getParam(p.scope == PS_GLOBAL ? 0 : mixRow(), param)));
}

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
#if BOARD_NUMPAD
  songTurned(row, param);
#endif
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
#if BOARD_NUMPAD
  takeNote = text + "   " + key;
  takeNoteAt = millis();
  cardNote = "";                 // what was said before is out of date
  if (songOpen()) { sendStatus(); return; }
#endif
  note(text);
}
void terminalTake(int number) {
  const int grid = (int)engine.getParam(0, P_recGrid);
  sayTake("Take " + String(number) + (grid ? ", on " + text(P_recGrid, grid) : String()), "□ + ✕ undo");
}
void terminalUndone(bool undone) { sayTake(undone ? "Undone" : "Done again", undone ? "□ + ✕ again: back" : "□ + ✕ undo"); }
void terminalSongMode() { songMode = !songMode; sendStatus(); note(songMode ? "Play: the song" : "Play: the pattern"); }
bool terminalSongModeOn() { return songMode; }
bool terminalRecordOn() { return webRecFlags() & 1; }

void terminalPreset(int by) {
  if (!browse.on) {
    if (!browse.values) browse.values = (float *)ps_malloc(PARAM_COUNT * sizeof(float));
    if (!browse.values) return;
    browse.ch = cur;
    for (int id = 0; id < PARAM_COUNT; id++) browse.values[id] = engine.getParam(cur, id);
    browse.kit[0] = MSG_KIT;
    browse.kit[1] = cur;
    for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
      const Engine::KitPad k = engine.kitPad(cur, pad);
      const uint8_t b[5] = {k.slot, (uint8_t)k.tune, k.level, k.decay, k.choke};
      memcpy(browse.kit + 2 + pad * 5, b, 5);
    }
    browse.favs = favLine(cur);
    patches = storeListPatches();
    browse.on = true;
  }
  int saved = 0;
  for (int i = 0; nth(patches, i).length(); i++) saved++;
  const int total = PRESET_COUNT + saved;
  browse.at = browse.at < 0 ? (by > 0 ? 0 : total - 1) : (browse.at + by + total) % total;
  if (browse.at < PRESET_COUNT) {
    loadPreset(PRESETS[browse.at]);
    browseName = PRESETS[browse.at].name;
  } else {
    browseName = nth(patches, browse.at - PRESET_COUNT);
#if BOARD_NUMPAD
    soundAwaited[cur] = browseName;
#endif
    toSynth({MSG_PATCH_LOAD, (uint8_t)cur}, browseName);
  }
  note(String(browse.at + 1) + "/" + String(total) + "  " + browseName + (BOARD_NUMPAD ? "" : "   (Esc: back)"));
  sendStatus();
}

bool terminalPresetUndo() {
  if (!browse.on) return false;
  browse.on = false;
  browse.at = -1;
  browseName = "";
  sendSound(browse.ch, [](int id) { return browse.values[id]; });
  webTerminalMessage(browse.kit, sizeof browse.kit);
  favClear(browse.ch);
  favFromLine(browse.ch, browse.favs);
  note("The sound from before is back");
  sendStatus();
  return true;
}

bool terminalBrowsing() { return browse.on; }

void terminalBrowseEnd() {
  if (!browse.on) return;
  browse.on = false;
  browse.at = -1;
  browseName = "";
  sendStatus();
}

#if BOARD_NUMPAD   // for blepad.cpp and entry.inc: what the numpad does in place of the panel's own dial and buttons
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
