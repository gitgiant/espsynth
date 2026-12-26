// A number typed on the numpad, after a double tap of a tab's key (blepad.cpp): ○ the preset, △ the channel, □ the
// pattern, ✕ the tempo. A page of its own shows what is being set, the digits, what they mean and the keys. build.sh
// puts this at the end of its copy of terminal.cpp; sendTree() (tabs.inc) makes the page.
static struct { int what = -1, back; String digits, wrong; uint32_t at; } entry;
static const uint32_t ENTRY_MS = 20000;   // left alone for so long, it closes: the keys play again

static int presetCount() { int n = PRESET_COUNT; while (nth(patches, n - PRESET_COUNT).length()) n++; return n; }
static String presetName(int number) {
  const int at = number - 1;
  return at < 0 ? String() : at < PRESET_COUNT ? String(PRESETS[at].name) : nth(patches, at - PRESET_COUNT);
}
// The saved sounds with their numbers, for their list.
namespace {
String numbered(const String &lines) {
  String out;
  for (int i = 0; nth(lines, i).length(); i++) out += String(PRESET_COUNT + i + 1) + " " + nth(lines, i) + "\n";
  return out;
}
}
static int entryLow() { return entry.what == 3 ? (int)PARAM_INFO[P_tempo].lo : 1; }
static int entryHigh() { return entry.what == 0 ? presetCount() : entry.what == 1 ? CHANNELS : entry.what == 2 ? Song::PATTERNS : (int)PARAM_INFO[P_tempo].hi; }

static void entryShow() {
  static const char *const NAMES[] = {"Preset number", "Channel number", "Pattern number", "Tempo, bpm"};
  const int number = entry.digits.toInt();
  const bool fits = entry.digits.length() && number >= entryLow() && number <= entryHigh();
  String now = entry.what == 0 ? soundName(cur)
             : entry.what == 1 ? String(cur + 1) : entry.what == 2 ? String(pattern + 1) : terminalText(P_tempo, 0);
  Batch b;
  b.line(eName, NAMES[entry.what]);
  b.line(eDigits, entry.digits + "_");
  b.line(eRange, String(entryLow()) + " to " + String(entryHigh()) + "     now: " + now);
  b.line(eMeans, entry.wrong.length() ? entry.wrong : entry.what == 0 && fits ? presetName(number) : String());
  b.flush();
}

int terminalPattern() { return pattern; }
void terminalSetPattern(int to) {
  pattern = constrain(to, 0, Song::PATTERNS - 1);
  toSynth({MSG_TRANSPORT, 2, pattern, 0, 0});
  sendStatus();
  terminalNote("Pattern " + String(pattern + 1));
}
int terminalOpen() { return openId; }
String terminalSoundName() { return soundName(cur); }
int terminalPresetAt() { return presetAt; }
bool entryOn() { return entry.what >= 0; }

// Setup > Buttons > Preset warning: a preset goes to the channel, so it would replace a sound of the song that plays.
// The first one only says so; again within GUARD_MS, it is meant, and that channel is free until another song is opened.
static const uint32_t GUARD_MS = 10000, TURN_MS = 600;
static bool guardOn;
static uint8_t guardFree;                 // the channels, a bit each
static int guardCh = -1;
static uint32_t guardAt;
int presetGuardGet() { return guardOn; }
void presetGuardSet(int on) { guardOn = on; presetGuardReset(); }
void presetGuardReset() { guardFree = 0; guardCh = -1; }
static String guardText() { return "Song uses Ch " + String(cur + 1) + ": again to change"; }
static bool playsOn(int p) {
  const auto &b = engine.song.get(p);
  for (int i = 0; i < b.count; i++) if (b.notes[i].ch == cur) return true;
  return false;
}
static bool songUses() {
  if (!songMode) return playsOn(pattern);
  const Song::List &l = engine.song.list();
  uint32_t seen = 0;
  for (int i = 0; i < l.count; i++) {
    const Clip &c = l.clips[i];
    if (c.kind != CLIP_PATTERN || seen >> c.index & 1) continue;
    seen |= 1u << c.index;
    if (playsOn(c.index)) return true;
  }
  return false;
}
bool presetGuard(bool knob) {
  if (!guardOn || !playing || guardFree >> cur & 1 || !songUses()) return false;
  const uint32_t now = millis(), since = now - guardAt;
  if (guardCh == cur && since < GUARD_MS) {
    if (knob && since < TURN_MS) return true;   // still the turn that was warned about
    guardFree |= 1 << cur;
    return false;
  }
  guardCh = cur;
  guardAt = now;
  note(guardText());
  return true;
}

// back: the node that was open before the double tap, to go back to.
void entryOpen(int what, int back) {
  entry.what = what;
  if (what == 0) patches = storeListPatches();
  entry.back = back == nEntry ? home : back;
  entry.digits = entry.wrong = "";
  entry.at = millis();
  entryShow();
  say("{\"t\":\"go\",\"id\":" + String(nEntry) + "}");
}
void entryClose() {
  if (!entryOn()) return;
  entry.what = -1;
  say("{\"t\":\"go\",\"id\":" + String(entry.back) + "}");
}

void entryDigit(int digit) {
  if (!entryOn()) return;
  entry.at = millis();
  entry.wrong = "";
  if (entry.digits == "0") entry.digits = "";
  if (entry.digits.length() < 3) entry.digits += String(digit);
  entryShow();
}
void entryDelete() {   // the last digit; with none left, the whole thing
  if (!entryOn()) return;
  if (!entry.digits.length()) { entryClose(); return; }
  entry.at = millis();
  entry.wrong = "";
  entry.digits.remove(entry.digits.length() - 1);
  entryShow();
}
void entrySet() {
  if (!entryOn()) return;
  if (!entry.digits.length()) { entryClose(); return; }
  const int number = entry.digits.toInt();
  if (number < entryLow() || number > entryHigh()) {
    entry.wrong = "It goes from " + String(entryLow()) + " to " + String(entryHigh());
    entry.digits = "";
    entry.at = millis();
    entryShow();
    return;
  }
  if (entry.what == 0 && presetGuard(false)) { entry.wrong = guardText(); entry.at = millis(); entryShow(); return; }
  const int what = entry.what;
  entryClose();
  if (what == 0) { presetAt = number - 2; terminalPreset(1); }   // from the one before it; -1 is none
  else if (what == 1) { terminalSetChannel(number - 1); terminalNote("Channel " + String(number)); }
  else if (what == 2) terminalSetPattern(number - 1);
  else {
    const ParamInfo &p = PARAM_INFO[P_tempo];
    terminalNudge(P_tempo, toPos(p, (number - p.lo) / (p.hi - p.lo)) - toPos(p, engine.getParam(0, P_tempo)));
    terminalNote("Tempo " + terminalText(P_tempo, 0));
  }
}
void entryLoop() { if (entryOn() && millis() - entry.at > ENTRY_MS) entryClose(); }
