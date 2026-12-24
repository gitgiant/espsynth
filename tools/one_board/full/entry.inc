// A number typed on the numpad, after a double tap of a tab's key (blepad.cpp): ○ the preset, △ the channel, □ the
// tempo, ✕ the volume. A page of its own shows what is being set, the digits, what they mean and the keys. build.sh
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
static int entryLow() { return entry.what == 3 ? 0 : entry.what == 2 ? (int)PARAM_INFO[P_tempo].lo : 1; }
static int entryHigh() { return entry.what == 0 ? presetCount() : entry.what == 1 ? CHANNELS : entry.what == 2 ? (int)PARAM_INFO[P_tempo].hi : 100; }

static void entryShow() {
  static const char *const NAMES[] = {"Preset number", "Channel number", "Tempo, bpm", "Volume, %"};
  const int number = entry.digits.toInt();
  const bool fits = entry.digits.length() && number >= entryLow() && number <= entryHigh();
  String now = entry.what == 0 ? (browse.at < 0 ? String("none picked yet") : String(browse.at + 1) + " " + presetName(browse.at + 1))
             : entry.what == 1 ? String(cur + 1) : terminalText(entry.what == 2 ? P_tempo : P_volume);
  Batch b;
  b.line(eName, NAMES[entry.what]);
  b.line(eDigits, entry.digits + "_");
  b.line(eRange, String(entryLow()) + " to " + String(entryHigh()) + "     now: " + now);
  b.line(eMeans, entry.wrong.length() ? entry.wrong : entry.what == 0 && fits ? presetName(number) : String());
  b.flush();
}

int terminalOpen() { return openId; }
int terminalPresetAt() { return browse.at; }
bool entryOn() { return entry.what >= 0; }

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
  const int what = entry.what;
  entryClose();
  if (what == 0) { browse.at = number - 2; terminalPreset(1); }   // from the one before it; -1 is none
  else if (what == 1) { terminalSetChannel(number - 1); terminalNote("Channel " + String(number)); }
  else {
    const int param = what == 2 ? P_tempo : P_volume;
    const ParamInfo &p = PARAM_INFO[param];
    terminalNudge(param, toPos(p, (number - p.lo) / (p.hi - p.lo)) - toPos(p, engine.getParam(0, param)));
    terminalNote(String(what == 2 ? "Tempo " : "Volume ") + terminalText(param));
  }
}
void entryLoop() { if (entryOn() && millis() - entry.at > ENTRY_MS) entryClose(); }
