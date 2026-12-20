#include "midimap.h"
#include "audio.h"
#include "store.h"
#include "web.h"

using namespace MidiMap;

static const char *MAP_FILE = "/midimap.txt", *MAP_TMP = "/midimap.tmp";
static const char *ACTION_NAMES[ACT_COUNT] = {"play", "record", "presetPrev", "presetNext", "chanNext", "chanPrev", "chanPick"};
static const char *CURVE_NAMES[3] = {"lin", "log", "exp"};
static const int CHANNELS = Engine::NUM_CHANNELS;

// In PSRAM: internal RAM is kept for Wi-Fi (the board takes in messages more slowly with less of it).
static Map *maps, *spare;           // the table, and room to check a new one in
static uint8_t *ccWas;              // an action's CC: its last value (fires when it rises past 64)
static int count = 0;
static uint32_t changeCount = 0;
static void allocate() {
  if (maps) return;
  maps = (Map *)heap_caps_calloc(MAX, sizeof(Map), MALLOC_CAP_SPIRAM);
  spare = (Map *)heap_caps_calloc(MAX, sizeof(Map), MALLOC_CAP_SPIRAM);
  ccWas = (uint8_t *)heap_caps_calloc(MAX, 1, MALLOC_CAP_SPIRAM);
}

// Not worth a knob: they belong to the board, not to playing (as on the page).
static bool learnable(int id) { return id >= 0 && id < PARAM_COUNT && id != P_cpuLimit && id != P_outSpeaker && id != P_outPhones && id != P_outBrowser; }

static bool valid(const Map &m) {
  if (m.src > SRC_NOTE || m.num > 127 || (m.midiCh > 15 && m.midiCh != ANY) || m.curve > CURVE_EXP) return false;
  if (m.ch >= CHANNELS && m.ch != PLAYED) return false;
  if (m.kind == KIND_PARAM) return learnable(m.target) && isfinite(m.from) && isfinite(m.to);
  return m.kind == KIND_ACTION && m.target < ACT_COUNT;
}

static void changed() { changeCount++; memset(ccWas, 0, MAX); }

static void setDefaults() {
  count = 0;
  for (int i = 0; i < PARAM_COUNT && count < MAX; i++) {
    const ParamInfo &p = PARAM_INFO[i];
    if (p.cc < 0) continue;
    maps[count++] = {SRC_CC, (uint8_t)p.cc, ANY, KIND_PARAM, (uint8_t)i, PLAYED, CURVE_LIN, 0, p.curve == PC_ENUM ? p.hi : 1};
  }
}

// ---------- the file: a line per mapping ----------
//   cc 74 any cutoff played 0 1 lin       (source, number, MIDI channel 1-16 or any, parameter name or
//   note 36 10 @play played 0 1 lin        @action, synth channel 1-8 or played, from, to, curve)
// A file with no mappings in it means none (not the defaults).
static String lineOf(const Map &m) {
  String s = m.src == SRC_CC ? "cc " : "note ";
  s += String(m.num) + " " + (m.midiCh == ANY ? String("any") : String(m.midiCh + 1)) + " ";
  s += m.kind == KIND_PARAM ? String(PARAM_INFO[m.target].name) : String("@") + ACTION_NAMES[m.target];
  s += " " + (m.ch == PLAYED ? String("played") : String(m.ch + 1));
  s += " " + String(m.from, 4) + " " + String(m.to, 4) + " " + CURVE_NAMES[m.curve] + "\n";
  return s;
}

static bool parseLine(const String &line, Map &m) {
  char src[8], midiCh[8], target[32], ch[8], curve[8];
  int num;
  if (sscanf(line.c_str(), "%7s %d %7s %31s %7s %f %f %7s", src, &num, midiCh, target, ch, &m.from, &m.to, curve) != 8) return false;
  m.src = !strcmp(src, "note") ? SRC_NOTE : !strcmp(src, "cc") ? SRC_CC : 255;
  m.num = constrain(num, 0, 255);
  m.midiCh = !strcmp(midiCh, "any") ? ANY : (uint8_t)(atoi(midiCh) - 1);
  m.ch = !strcmp(ch, "played") ? PLAYED : (uint8_t)(atoi(ch) - 1);
  m.curve = 255;
  for (int i = 0; i < 3; i++) if (!strcmp(curve, CURVE_NAMES[i])) m.curve = i;
  if (target[0] == '@') {
    m.kind = KIND_ACTION; m.target = 255;
    for (int i = 0; i < ACT_COUNT; i++) if (!strcmp(target + 1, ACTION_NAMES[i])) m.target = i;
  } else {
    const int id = paramByName(target);
    m.kind = KIND_PARAM; m.target = id < 0 ? 255 : id;
  }
  return valid(m);
}

void midimapLoad() {
  allocate();
  if (!maps || !spare || !ccWas) { maps = nullptr; Serial.println("MIDI mappings: no memory"); return; }
  String text;
  if (!storeReadText(MAP_FILE, text)) { setDefaults(); return; }
  count = 0;
  int at = 0;
  while (at < (int)text.length() && count < MAX) {
    int end = text.indexOf('\n', at);
    if (end < 0) end = text.length();
    Map m;
    if (parseLine(text.substring(at, end), m)) maps[count++] = m;
    at = end + 1;
  }
  Serial.printf("MIDI mappings loaded: %d\n", count);
}

uint32_t midimapChanges() { return changeCount; }

bool midimapSave() {
  String text = "# MIDI mappings (see midimap.h)\n";
  for (int i = 0; i < count; i++) text += lineOf(maps[i]);
  return storeWriteText(MAP_FILE, MAP_TMP, text);
}

// ---------- the wire ----------
//   src, num, MIDI channel (255 any), kind, target, synth channel (255 played), curve, 0, float32 from, to
size_t midimapToWire(uint8_t *out, size_t room) {
  size_t n = 0;
  for (int i = 0; i < count && n + WIRE <= room; i++, n += WIRE) {
    const Map &m = maps[i];
    const uint8_t head[8] = {m.src, m.num, m.midiCh, m.kind, m.target, m.ch, m.curve, 0};
    memcpy(out + n, head, 8);
    memcpy(out + n + 8, &m.from, 4);
    memcpy(out + n + 12, &m.to, 4);
  }
  return n;
}

bool midimapFromWire(const uint8_t *p, size_t len) {
  if (len % WIRE || len / WIRE > MAX || !maps) return false;
  Map *next = spare;
  const int n = len / WIRE;
  for (int i = 0; i < n; i++, p += WIRE) {
    Map &m = next[i];
    m = {p[0], p[1], p[2], p[3], p[4], p[5], p[6], 0, 0};
    memcpy(&m.from, p + 8, 4);
    memcpy(&m.to, p + 12, 4);
    if (!valid(m)) return false;
  }
  spare = maps; maps = next;
  count = n;
  changed();
  return true;
}

// ---------- playing ----------
static float shape(uint8_t curve, float x) {
  if (curve == CURVE_LOG) return 1 - (1 - x) * (1 - x);   // quick at first
  if (curve == CURVE_EXP) return x * x;                   // slow at first
  return x;
}

static void setParam(int ch, int id, float v, int64_t heard) {
  engine.setParam(ch, id, v);
  v = engine.getParam(ch, id);
  webSendParam(ch, id, v);   // move the knob on every open page
  recorder.param(ch, id, v, heard);
}

// A note-on: the next value of a toggle.
static float toggled(const Map &m, float now) {
  if (PARAM_INFO[m.target].curve == PC_ENUM) {
    const int a = lroundf(m.from), b = lroundf(m.to), dir = b >= a ? 1 : -1;
    const int next = lroundf(now) + dir;
    return (dir > 0 ? next > b || next < a : next < b || next > a) ? a : next;
  }
  return fabsf(now - m.to) < fabsf(now - m.from) ? m.from : m.to;
}

static void apply(int i, bool note, int midiCh, uint8_t value, int64_t heard) {
  const Map &m = maps[i];
  int ch = m.ch == PLAYED ? midiCh : m.ch;
  if (m.kind == KIND_ACTION) {
    const bool pick = m.target == ACT_CHAN_PICK && !note;
    if (!note && !pick) {                     // a CC button: when it rises past 64
      const bool fire = ccWas[i] < 64 && value >= 64;
      ccWas[i] = value;
      if (!fire) return;
    }
    if (m.ch == PLAYED && midiCh >= CHANNELS) ch = PLAYED;   // the page uses its selected channel
    webMidiAction(m.target == ACT_CHAN_PICK && note ? ACT_CHAN_NEXT : m.target, ch, value);
    return;
  }
  const ParamInfo &p = PARAM_INFO[m.target];
  if (p.scope == PS_GLOBAL) ch = 0;
  else if (ch >= CHANNELS) return;            // played on MIDI channel 9-16: no synth channel
  float v;
  if (note) v = toggled(m, engine.getParam(ch, m.target));
  else {
    v = m.from + (m.to - m.from) * shape(m.curve, value / 127.0f);
    if (p.curve == PC_ENUM) v = roundf(v);
  }
  setParam(ch, m.target, v, heard);
}

bool midimapHandle(uint8_t type, int midiCh, uint8_t d1, uint8_t d2, int64_t heard) {
  const bool cc = type == 0xB0, noteOn = type == 0x90 && d2 > 0, noteOff = type == 0x80 || (type == 0x90 && d2 == 0);
  if (!cc && !noteOn && !noteOff) return false;
  // A page learning takes the next control moved (the release of a key still goes through).
  if (!noteOff && webLearning()) { webMidiHeard(cc ? SRC_CC : SRC_NOTE, d1, midiCh, d2, true); return true; }
  const uint8_t src = cc ? SRC_CC : SRC_NOTE;
  bool took = false;
  for (int i = 0; i < count; i++) {
    const Map &m = maps[i];
    if (m.src != src || m.num != d1 || (m.midiCh != ANY && m.midiCh != midiCh)) continue;
    took = true;
    if (!noteOff) apply(i, noteOn, midiCh, d2, heard);
  }
  if (took && !noteOff) webMidiHeard(src, d1, midiCh, d2, false);
  return took;
}

// Other tasks ask (the display); a table being replaced at that moment gives an old or a new
// answer, never a bad one: both tables stay allocated and every entry in them was checked.
bool midimapParamOf(uint8_t cc, int midiCh, int &ch, int &id) {
  const Map *table = maps;
  const int n = count;
  for (int i = 0; table && i < n; i++) {
    const Map &m = table[i];
    if (m.src != SRC_CC || m.kind != KIND_PARAM || m.num != cc || (m.midiCh != ANY && m.midiCh != midiCh)) continue;
    if (m.target >= PARAM_COUNT) continue;
    int c = m.ch == PLAYED ? midiCh : m.ch;
    if (PARAM_INFO[m.target].scope == PS_GLOBAL) c = 0;
    else if (c >= CHANNELS) continue;   // as in apply(): no synth channel, so it moves nothing
    ch = c;
    id = m.target;
    return true;
  }
  return false;
}
