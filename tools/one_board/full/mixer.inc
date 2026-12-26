// The Mix tab: the channels, the two FX channels and the master as a list with their levels, and beside it the chain
// of effects and the sends of the one that is picked. A "desk" of the panel's (eink/src/ui/ui.h): the panel draws it
// and says which keys were pressed, all the rest is here. The knob picks the channel; pressed, it goes into the
// effects; M1-M4 do what stands beside them. tabs.inc includes this.

const int FX_SLOTS = P_fx6 - P_fx1 + 1, STRIPS = Engine::STRIPS, MASTER = Engine::MASTER;
struct FxType { const char *about; uint8_t shows; };   // a line for the list, the setting that a slot shows
// In the order of FX_... (src/engine/params.h) and of the slots' choices, whose names are the parameters' groups too.
const FxType FX[FX_TYPES] = {{"", 0}, {"warm to dirty", P_drvAmt}, {"low, mid, high", P_eqLow}, {"evens out, or ducks under a kick", P_cpThresh},
  {"wider, softer", P_choMix}, {"repeats", P_echoSend}, {"a room around it", P_reverbSend}, {"takes off highs or lows", P_fltCut},
  {"slow swirl", P_phsRate}, {"jet sweep", P_flgRate}, {"old computer", P_crsBits}, {"loud, but never over", P_limCeil}, {"volume or left-right wobble", P_trmRate}};
void setChannel(int ch);
int nMix, nAddFx, nFx[FX_TYPES];
enum { IN_ROWS, IN_EFFECTS, MOVING };
struct {
  int at = 0, seenCur = 0;        // the row; the panel's channel when it was last looked at
  int where = IN_ROWS, slot = 0;
  int turning = -1;               // the parameter that the knob turns, -1: none
  uint8_t offered[FX_TYPES];      // what the list to add from holds
  String was;
} mixer;
int mixTurning() { return mixer.turning; }
String fxName(int type) { return choice(PARAM_INFO[P_fx1].unit, type); }
bool mixBus() { return mixer.at >= CHANNELS && mixer.at < MASTER; }
int mixStrip() { return mixer.at; }

// Is one of the Mix tab's screens open? Its settings are then the picked strip's, not always the panel's channel's.
bool mixOpen() {
  if (openId == nMix || openId == nAddFx) return true;
  for (int t = 1; t < FX_TYPES; t++) if (openId == nFx[t]) return true;
  return false;
}
int mixRow() { return mixOpen() ? mixStrip() : cur; }

struct Chain { uint8_t fx[FX_SLOTS] = {}; int n = 0; };
Chain chainOf(int strip) {
  Chain c;
  for (int i = 0; i < FX_SLOTS; i++) {
    const int t = (int)engine.getParam(strip, P_fx1 + i);
    bool twice = t <= 0 || t >= FX_TYPES;
    for (int k = 0; k < c.n; k++) twice |= c.fx[k] == t;
    if (!twice) c.fx[c.n++] = t;
  }
  return c;
}
// Several settings of a strip in one message, so that they change together and a recording does not take them for knobs.
struct Settings {
  uint8_t msg[2 + 5 * 12] = {MSG_PARAMS};
  size_t n = 2;
  Settings(int strip) { msg[1] = strip; }
  void set(int param, float v) { msg[n] = param; memcpy(msg + n + 1, &v, 4); n += 5; }
  void send() { webTerminalMessage(msg, n); }
};
void chainWrite(Settings &s, const Chain &c) { for (int i = 0; i < FX_SLOTS; i++) s.set(P_fx1 + i, i < c.n ? c.fx[i] : 0); }

int mixSends() { return mixer.at < CHANNELS ? Engine::BUSES : 0; }
// The cursor's stops in the effects: the chain, "add" while there is room, the sends.
int mixStops(const Chain &c) { return c.n + (c.n < FX_SLOTS) + mixSends(); }
bool onAdd(const Chain &c) { return c.n < FX_SLOTS && mixer.slot == c.n; }
int onSend(const Chain &c) { const int k = mixer.slot - c.n - (c.n < FX_SLOTS); return k >= 0 && k < mixSends() ? k : -1; }

String fxShows(int strip, int type) {
  auto value = [&](int p) { return text(p, engine.getParam(strip, p)); };
  if (type == FX_EQ) {
    auto db = [&](int p) { const int v = lroundf(paramReal(p, engine.getParam(strip, p))); return (v > 0 ? "+" : "") + String(v); };
    return db(P_eqLow) + " / " + db(P_eqMid) + " / " + db(P_eqHigh);
  }
  if (type == FX_COMP && engine.getParam(strip, P_cpKey) >= 0.5f) return "under " + value(P_cpKey);
  if (type == FX_TREMOLO && engine.getParam(strip, P_trmSync) >= 0.5f) return value(P_trmSync);
  return value(FX[type].shows);
}
String stripName(int strip);
String stripShort(int strip) { return strip == Engine::JAM ? String("Jam") : strip < CHANNELS ? String(strip + 1) : stripName(strip); }   // for the name in a tab
String stripName(int strip) { return strip < CHANNELS ? stripShort(strip) + "  " + soundName(strip) : strip == MASTER ? String("Master") : "FX " + String(strip - CHANNELS + 1); }

String mixText() {
  const int strip = mixStrip();
  const Chain c = chainOf(strip);
  const bool master = mixer.at == MASTER, in = mixer.where != IN_ROWS;
  auto on = [&](int p) { return engine.getParam(strip, p) >= 0.5f; };
  auto key = [](const String &name, const String &x, bool inverted) { return "[" + quoted(name) + "," + quoted(x) + (inverted ? ",1]" : ",0]"); };
  const String none = "[\"\",\"\",0]";
  auto turned = [&](const char *name, int p) { return key(name, text(p, engine.getParam(PARAM_INFO[p].scope == PS_GLOBAL ? 0 : strip, p)), mixer.turning == p); };
  String s;
  s.reserve(2048);   // built anew three times a second while the tab is open
  s = "{\"t\":\"d\",\"id\":" + String(nMix) + ",\"k\":[";
  if (!in) {
    if (master) s += turned("Level", P_volume) + "," + none + "," + none + "," + none;
    else s += turned("Level", P_level) + "," + turned("Pan", P_pan) + "," + key("Mute", on(P_mute) ? "on" : "off", on(P_mute)) + "," +
              (mixBus() ? none : key("Solo", on(P_solo) ? "on" : "off", on(P_solo)));
  } else if (onAdd(c)) s += key("Add", "", false) + "," + none + "," + none + "," + none;
  else if (onSend(c) >= 0) s += turned("Amount", P_send1 + onSend(c)) + "," + none + "," + none + "," + none;
  else {
    const bool runs = on(FX_ON[c.fx[mixer.slot]]);
    s += key("Settings", "", false) + "," + key("On / off", runs ? "on" : "off", false) + "," + key("Move", mixer.where == MOVING ? (tall ? "turn" : "turn the knob") : "", mixer.where == MOVING) + "," + key("Remove", "", false);
  }
  s += "],\"r\":[";
  for (int i = 0; i <= MASTER; i++) {
    const int p = i == MASTER ? P_volume : P_level;
    const float v = engine.getParam(i == MASTER ? 0 : i, p);
    const bool muted = i < MASTER && engine.getParam(i, P_mute) >= 0.5f, solo = i < CHANNELS && engine.getParam(i, P_solo) >= 0.5f;
    String name = i < CHANNELS ? soundName(i) : stripName(i);
    if (i >= CHANNELS) { const Chain b = chainOf(i); for (int k = 0; k < b.n; k++) name += (k ? ", " : ": ") + fxName(b.fx[k]); }
    s += (i ? ",[" : "[") + quoted(i == Engine::JAM ? String("J") : i < CHANNELS ? String(i + 1) : String()) + "," + quoted(name) + "," + String((muted || solo) && !tall ? -1 : (int)lroundf(v * 1000)) + "," +
         quoted(muted && !tall ? String("muted") : (solo && !tall ? "solo   " : "") + text(p, v));
    if (tall && i < CHANNELS) s += "," + String((int)lroundf(200 * engine.getParam(i, P_pan)) - 100) + "," + String((int)muted) + "," + String((int)solo);
    s += "]";
  }
  s += "],\"at\":" + String(mixer.at) + ",\"deep\":" + String(in || mixer.turning >= 0);
  s += ",\"h\":" + quoted(stripName(strip)) + ",\"n\":" + String(FX_SLOTS) + ",\"s\":[";
  for (int i = 0; i < c.n; i++) s += (i ? ",[" : "[") + String((int)on(FX_ON[c.fx[i]])) + "," + quoted(fxName(c.fx[i])) + "," + quoted(fxShows(strip, c.fx[i])) + "]";
  if (c.n < FX_SLOTS) s += String(c.n ? "," : "") + "[-1,\"+ add effect\"]";
  s += "],\"x\":[";
  for (int b = 0; b < mixSends(); b++) {
    const float v = engine.getParam(strip, P_send1 + b);
    s += (b ? ",[" : "[") + quoted("to FX " + String(b + 1)) + "," + String((int)lroundf(v * 1000)) + "," + quoted(text(P_send1 + b, v)) + "]";
  }
  // A send comes after all the slots, also the empty ones.
  const int shown = !in ? -1 : onSend(c) >= 0 ? FX_SLOTS + onSend(c) : mixer.slot;
  return s + "],\"slot\":" + String(shown) + ",\"move\":" + String(mixer.where == MOVING) + "}";
}

// The left of the foot on the Mix tab, in place of what the numpad plays; "" elsewhere.
String mixHelp() {
  if (openId != nMix) return "";
  if (tall) return mixer.turning >= 0 ? "Then press: done" : mixer.where == MOVING ? "Turn to move it" : mixer.where == IN_EFFECTS ? "Turn: pick" : "Turn: channel";
  if (mixer.turning >= 0) return "Turn, then press: done";
  if (mixer.where == MOVING) return "Turn to move it, press: done";
  if (mixer.where == IN_EFFECTS) return "Turn: pick.  Hold: back";
  return "Turn: channel.  Press: its effects";
}

// The right of the foot on the Mix tab: how busy the synth is. A figure that is always on the move would have the
// panel redraw all the time, so it is read anew when the tab is drawn anyway, else only for a big change or a dropout.
struct { int cpu = 0; uint32_t dropouts = 0, at = 0; } mixLoad;
bool mixLoadNew(bool drawn) {
  int cpu;
  uint32_t dropouts;
  panelLoad(cpu, dropouts);
  const bool far = abs(cpu - mixLoad.cpu) >= 10 && millis() - mixLoad.at > 4000;
  if (dropouts == mixLoad.dropouts && !far && !(drawn && cpu != mixLoad.cpu)) return false;
  mixLoad = {cpu, dropouts, millis()};
  return true;
}
String mixLoadText() { return "CPU " + String(mixLoad.cpu) + "%   Dropouts " + String(mixLoad.dropouts) + "   " + playText(); }

void mixShow(bool anyway = false) {
  if (openId != nMix && !anyway) return;
  const String now = mixText();
  const bool drawn = now != mixer.was || footNow() != barWas;
  if (now != mixer.was) say(mixer.was = now);
  if (mixLoadNew(drawn) || footNow() != barWas) sendBar();
}
void mixTurn(int param) {   // the knob turns this from now on (terminalEditing, terminalCursorParam), or no more
  mixer.turning = mixer.turning == param ? -1 : param;
}
void mixGo(int id) {
  if (id != nAddFx) say("{\"t\":\"v\",\"id\":" + String(id) + ",\"n\":" + quoted(stripShort(mixStrip()) + ": " + fxName(chainOf(mixStrip()).fx[mixer.slot])) + "}");
  say("{\"t\":\"go\",\"id\":" + String(id) + "}");
}
void mixOffer() {   // the effects that are not in the chain yet
  const Chain c = chainOf(mixStrip());
  String lines;
  int n = 0;
  for (int t = 1; t < FX_TYPES; t++) {
    bool has = false;
    for (int i = 0; i < c.n; i++) has |= c.fx[i] == t;
    if (has) continue;
    mixer.offered[n++] = t;
    lines += fxName(t) + ":  " + FX[t].about + "\n";
  }
  sendList(nAddFx, lines, "");
  say("{\"t\":\"l\",\"id\":" + String(nAddFx) + ",\"i\":[],\"add\":1,\"cur\":0}");   // from the top
  say("{\"t\":\"v\",\"id\":" + String(nAddFx) + ",\"n\":" + quoted(stripShort(mixStrip()) + ": Add") + "}");
  mixGo(nAddFx);
}
void mixAdd(int i) {
  Chain c = chainOf(mixStrip());
  if (i < 0 || i >= FX_TYPES || c.n >= FX_SLOTS) return;
  const int t = mixer.offered[i];
  mixer.slot = c.n;
  c.fx[c.n++] = t;
  Settings s(mixStrip());
  chainWrite(s, c);
  s.set(FX_ON[t], 1);
  if (mixBus() && (t == FX_ECHO || t == FX_REVERB)) s.set(FX[t].shows, 1);   // how much of it there is, the sends say
  s.send();
}
void mixToggle(int param) { Settings s(mixStrip()); s.set(param, engine.getParam(mixStrip(), param) < 0.5f); s.send(); }

void mixPick(int i) {   // M1-M4
  const Chain c = chainOf(mixStrip());
  if (mixer.where == IN_ROWS) {
    if (mixer.at == MASTER) { if (i == 0) mixTurn(P_volume); }
    else if (i == 0) mixTurn(P_level);
    else if (i == 1) mixTurn(P_pan);
    else if (i == 2) mixToggle(P_mute);
    else if (!mixBus()) mixToggle(P_solo);
    return;
  }
  if (onAdd(c)) { if (i == 0) mixOffer(); return; }
  if (onSend(c) >= 0) { if (i == 0) mixTurn(P_send1 + onSend(c)); return; }
  const int t = c.fx[mixer.slot];
  if (i == 2) { mixer.where = mixer.where == MOVING ? IN_EFFECTS : MOVING; return; }
  mixer.where = IN_EFFECTS;
  if (i == 0) mixGo(nFx[t]);
  else if (i == 1) mixToggle(FX_ON[t]);
  else {
    Chain left;
    for (int k = 0; k < c.n; k++) if (k != mixer.slot) left.fx[left.n++] = c.fx[k];
    Settings s(mixStrip());
    chainWrite(s, left);
    s.set(FX_ON[t], 0);
    s.send();
  }
}

void mixStep(int by) {   // the knob, clockwise 1
  if (mixer.turning >= 0) { terminalNudge(mixer.turning, by); return; }
  if (mixer.where == IN_ROWS) {
    mixer.at = constrain(mixer.at + by, 0, MASTER);
    if (mixer.at < CHANNELS && mixer.at != cur) setChannel(mixer.at);
    mixer.seenCur = cur;
    mixer.slot = 0;
    return;
  }
  Chain c = chainOf(mixStrip());
  if (mixer.where == IN_EFFECTS) { mixer.slot = constrain(mixer.slot + by, 0, mixStops(c) - 1); return; }
  const int to = mixer.slot + by;
  if (to < 0 || to >= c.n) return;
  std::swap(c.fx[mixer.slot], c.fx[to]);
  mixer.slot = to;
  Settings s(mixStrip());
  chainWrite(s, c);
  s.send();
}

// Keeps the cursor on the chain, which a page or a loaded song may have made shorter.
void mixClamp() {
  const Chain c = chainOf(mixStrip());
  mixer.slot = min(mixer.slot, mixStops(c) - 1);
  if (mixer.where == MOVING && mixer.slot >= c.n) mixer.where = IN_EFFECTS;
}

void mixKey(const char *json) {
  mixClamp();
  if (jsonIs(json, "k", "pick")) mixPick(jsonInt(json, "i", -1));
  else if (jsonIs(json, "k", "up")) mixStep(mixer.turning >= 0 ? 1 : -1);   // blepad.cpp: clockwise is up for a value, down in a list
  else if (jsonIs(json, "k", "down")) mixStep(mixer.turning >= 0 ? -1 : 1);
  else if (mixer.turning >= 0) mixer.turning = -1;                          // pressed, or back
  else if (mixer.where == MOVING) mixer.where = IN_EFFECTS;
  else if (jsonIs(json, "k", "back")) mixer.where = IN_ROWS;
  else if (jsonIs(json, "k", "ok")) {
    if (mixer.where == IN_EFFECTS) mixPick(0);
    else { mixer.where = IN_EFFECTS; mixer.slot = 0; }
  }
  mixShow();
}

// A screen was opened. From one of its own the tab is as it was left, else it starts at the channel.
void mixOpened(int id) {
  if (id == nMix && !mixOpen()) { mixer.at = cur; mixer.where = IN_ROWS; mixer.slot = 0; }
  if (id != nMix || openId != nMix) mixer.turning = -1;
  if (id == nMix) { openId = id; mixShow(true); }
}

// What changed elsewhere: a page, a loaded song, the channel by △ and the knob.
void mixLoop() {
  if (!mixOpen()) return;
  if (cur != mixer.seenCur) {
    mixer.seenCur = cur;
    if (mixer.at != cur) {
      mixer.at = cur;
      if (openId != nMix) { mixer.where = IN_ROWS; say("{\"t\":\"go\",\"id\":" + String(nMix) + "}"); }   // that effect may not be on this one
    }
  }
  mixClamp();
  mixShow();
}

void sendMix() {   // for sendTree()
  nMix = node(0, ",\"k\":\"d\",\"n\":\"△ Mix\"");
  nAddFx = otherNode(nMix, 'l', "Add an effect");
  nFx[0] = -1;
  for (int t = 1; t < FX_TYPES; t++) {
    const String name = fxName(t);
    nFx[t] = menuNode(nMix, name.c_str());
    for (int i = 0; i < PARAM_COUNT; i++) {
      if (PARAM_INFO[i].scope == PS_PATCH || (name != PARAM_INFO[i].group && name + " effect" != PARAM_INFO[i].group) || i == FX_ON[t]) continue;
      const bool room = PARAM_INFO[i].scope == PS_GLOBAL;
      paramNode(nFx[t], i, room ? 0 : AT_STRIP);
      if (room) say("{\"t\":\"v\",\"id\":" + String(nextId - 1) + ",\"n\":" + quoted("Room " + String(PARAM_INFO[i].label) + ", for all") + "}");
    }
  }
  mixer.was = "";
}
