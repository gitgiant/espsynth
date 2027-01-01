// The panel's screens when the numpad works it: a home screen and four tabs of four, opened by the numpad's top row
// (○ △ □ ✕), with M1-M4 for the rows (blepad.cpp). △ Mix is not a menu but mixer.inc. build.sh puts this into its copy of terminal.cpp in place of
// sendBar(), sendStatus() and sendTree(). Keys are called what the user's key caps say: ○ △ □ ✕ are Esc, Del, Tab
// and Backspace, M5 is Fn. [x] is drawn as a key cap (eink/src/ui/ui.h, "keys" and "tabs").

// Lines that follow the numpad, looked at a few times a second (tabsLoop) and sent when they have changed.
int hHint[4], hSound, hLow, hFoot, hChord, hNotes, hKey[12], nEntry, eName, eDigits, eRange, eMeans, nScale, nBattery, nVoice, nPatternMenu, nLink, nEnsemble, nSlices, nButton[M_KEYS];
String buttonWas[M_KEYS];
struct Watched { int *id; String (*text)(); String was; };
String hint0(), hint1(), hint2(), hint3();
bool chordHome() { return panelKeys() && blepadHelp() == HELP_CHORDS; }   // the home screen shows the chords in place of the song and the hints
template <int I> String keyText() {   // the chords on 1-9, and in Morph on Num / *
  static const char *const ABOVE[] = {"Num", "/", "*"};
  if (I > 8) return chordHome() && morphGet() ? "[" + String(ABOVE[I - 9]) + "] " + blepadChord(I) : String();
  return chordHome() ? "[" + String(I + 1) + "] " + blepadChord(I) : String();
}
String chordText() { const String c = blepadChord(-1); return !chordHome() ? String() : c.length() ? c : String(morphGet() ? "Morph" : "Chords"); }
String chordNotes() {
  return chordHome() ? blepadNotes() : String();
}
String scaleText() { return String(k0Text(K0_ROOT, k0State().v[K0_ROOT])) + ", " + k0Text(K0_SCALE, k0State().v[K0_SCALE]); }
String automateText();
String homeFoot();
int nAutomate;   // songs.inc
String batteryText() { const int b = blepadBattery(); return b < 0 ? String("not known") : String(b) + " %"; }
String batteryLow() { const int b = blepadBattery(); return b < 0 || b > 20 ? String() : "Numpad " + String(b) + " %"; }   // home shows it only then
String voiceText() { return text(P_mode, engine.getParam(cur, P_mode)); }
Watched watched[] = {{&hHint[0], hint0}, {&hHint[1], hint1}, {&hHint[2], hint2}, {&hHint[3], hint3}, {&nScale, scaleText}, {&nBattery, batteryText}, {&nLink, matrixLinkState}, {&nEnsemble, ensembleLinkState}, {&nVersion, newBuildVersion}, {&nWifi, newBuildWifi}, {&nVoice, voiceText}, {&hChord, chordText}, {&nAutomate, automateText}, {&hFoot, homeFoot}, {&hNotes, chordNotes},
  {&hKey[0], keyText<0>}, {&hKey[1], keyText<1>}, {&hKey[2], keyText<2>}, {&hKey[3], keyText<3>}, {&hKey[4], keyText<4>}, {&hKey[5], keyText<5>}, {&hKey[6], keyText<6>}, {&hKey[7], keyText<7>}, {&hKey[8], keyText<8>}, {&hKey[9], keyText<9>}, {&hKey[10], keyText<10>}, {&hKey[11], keyText<11>}};
String barWas;

int pictureWas;
int nSound, nShape;   // these two have a picture of the sound there
bool wallpaperOn() { return panelWallpaper() > 0; }   // it takes the place of the hints, but for how to get the numpad going
void sendPicture() {   // the home screen's: none, the wallpaper, or upright the chords
  const int now = tall && chordHome() ? 2 : wallpaperOn() ? 1 : 0;
  if (now == pictureWas) return;
  pictureWas = now;
  say("{\"t\":\"pic\",\"id\":" + String(home) + ",\"n\":" + String(now == 2) + ",\"y\":0,\"h\":" + String(!now ? 0 : tall ? 792 : 272) + "}");
}

String asSet(const char *lines);   // help.inc: what the keys are set to
const char *hintTall() {   // one text, each line a control
  if (wallpaperOn() && blepadHelp() != HELP_NO_NUMPAD) return "";
  switch (blepadHelp()) {
    case HELP_NO_NUMPAD: return "Switch the numpad on, with its side switch on BT.\nNot paired yet? Hold [M5] and [○] for 4 seconds.\nPaired, but no sound? Press [M5] and [-] together.";
    case HELP_SLICES: return "[1-9] and around them: slices\n[Num] the next 16\n{M}\n[○] [✕] together: help";
    case HELP_DRUMS: return "[1-9] and around them: the drums\n{M}\n[○] [△] [□] [✕] tabs\n[○] [✕] together: help";
    case HELP_CHORDS: return "[1-9] chords of the scale\n[.] held: single notes\n[Knob] mod wheel\n{M}\n[○] [△] [□] [✕] tabs\n[○] [✕] together: help";
    default: return "[1-9] notes of the scale\n[0] the note below\n[.] held: chords\n[Knob] mod wheel\n{M}\n[○] [△] [□] [✕] tabs\n[○] [✕] together: help";
  }
}
const char *hintLine(int line) {
  static const char *const NONE[] = {"Switch the numpad on, with its side switch on BT.", "It has not been paired yet? Hold [M5] and [○] for 4 seconds.",
                                     "Paired, but no sound? Press [M5] and [-] together.", ""};
  static const char *const SILENT = "Keys do nothing? Press [M5] and [-] together: the numpad starts in its other mode.";
  static const char *const CONTROLS = "[FX] live effects     [PLAY] play / stop, hold: record     [Knob] mod wheel";
  static const char *const TABS = "[○] [△] [□] [✕] tabs. Held, turn [Knob]: preset, channel, pattern, volume";
  static const char *const CHORDS[] = {"", "", "while held:  [Enter] major / minor   [+] partner scale   [Num] dom 7th   [/] sus   [*] 7th to 13th",
                                       "chord held:  [Knob] rotates, pressed: color     [0] bass  [-] lead: [Knob] moves it"};
  static const char *const SLICES[] = {CONTROLS, "[1-9] and the keys around them play the slices     [Num] the next 16", "Sound, Voice, Slices: how the sample is cut     [○] [✕] together: help", TABS};
  static const char *const PADS[] = {CONTROLS, "[1] kick  [3] snare  [4] clap  [7] hat  [.] open hat     the keys around them: the other pads", "Sound, Voice: what each pad plays, the one struck last     [○] [✕] together: help", TABS};
  static const char *const NOTES[] = {CONTROLS, "[1-9] notes of the scale     [0] the note below, [Knob] moves it", "hold [.] chords     Setup, Buttons: what each key does     [○] [✕] together: help", TABS};
  static const char *const MORPH = "while held:  [Enter] major / minor   [+] partner scale     [1] to [6] stay, the rest morph";
  if (tall) return line ? "" : hintTall();
  if (wallpaperOn() && !(chordHome() && line < 2) && blepadHelp() != HELP_NO_NUMPAD) return "";
  switch (blepadHelp()) {
    case HELP_NO_NUMPAD: return NONE[line];
    case HELP_CHORDS: return line < 2 && !chordHome() ? line ? "[1-9] chords of the scale     Setup, Display, Show keys: which ones" : CONTROLS : line == 2 && morphGet() ? morphKeysGet() ? "while held:  [Enter] major / minor   [+] partner scale     all chords morph" : MORPH : CHORDS[line];
    case HELP_SLICES: return SLICES[line];
    case HELP_DRUMS: return PADS[line];
    case HELP_SILENT: return line == 2 ? SILENT : NOTES[line];
    default: return NOTES[line];
  }
}
String hint0() { return asSet(hintLine(0)); }
String hint1() { return hintLine(1); }
String hint2() { return hintLine(2); }
String hint3() { return hintLine(3); }

String fxTwice() { const int k = mKeyFor(MK_FX); return k < 0 ? String("Live FX") : mKeyName(k) + " twice"; }
String footHelp();
String footRight();
String playText() { return !playing ? (rec & 1 ? "Record armed" : "Stopped") : rec & 4 ? "Recording" : rec & 2 ? "Counting in" : "Playing"; }

// Key, scale and chord type. The notes only where the home screen does not have them larger; not in the menus alone, as
// they would pop in there.
// First of all why nothing is heard, when the channel the numpad plays is muted or another one is on solo.
String barText() {
  bool solo = false;
  for (int i = 0; i < CHANNELS; i++) solo |= engine.getParam(i, P_solo) >= 0.5f;
  if (engine.getParam(cur, P_mute) >= 0.5f) return channelName(cur) + " is muted";
  if (solo && engine.getParam(cur, P_solo) < 0.5f) return channelShort(cur) + " is off: solo";
  const String notes = blepadHelp() != HELP_CHORDS ? blepadNotes() : openId == home && !chordHome() ? blepadChord(-1) : String();
  return blepadText() + (notes.length() ? " | " + notes : notes);
}

String playMark() { return !playing ? (rec & 1 ? "●" : "■") : rec & 6 ? "●" : "▶"; }
bool within(int id, int root) { for (; id > 0 && id < MAX_NODES; id = parents[id]) if (id == root) return true; return false; }
String headText();   // upright: what stands at the right of the title
String footNow() { return footHelp() + barText() + (tall ? headText() : String()); }

// At home the same in one line of text, without a bar: then what plays, or for a while a note.
String homeFoot() {
  if (tall) return cardNote.length() ? cardNote : blepadHelp() == HELP_SILENT ? String("No sound? M5 and - together") : fxLeft() ? fxTwice() + ": effects off" : playing || rec & 1 ? barText() + "  " + playMark() : barText();
  const String now = cardNote.length() ? cardNote : fxLeft() ? "Effects still on: " + fxTwice() + " ends them" : playing || rec & 1 ? playText() : String();
  if (wallpaperOn() && !now.length() && blepadHelp() == HELP_SILENT) return barText() + "      No sound? Press M5 and - together";
  return barText() + (now.length() ? "      " + now : now);
}

// The foot of every other screen: what the numpad plays, then the channel, or for a while a note (the SD card, the octave).
void sendBar() {
  const String help = footHelp();
  barWas = footNow();
  if (tall) {
    const bool noted = cardNote.length();   // a note has the bar for itself
    say("{\"t\":\"bar\",\"l\":" + quoted(noted ? cardNote : help.length() ? help : barText()) + ",\"x\":" + quoted((noted ? "" : channelShort(cur) + " ") + playMark()) + ",\"h\":" + quoted(headText()) + "}");
  } else
  say("{\"t\":\"bar\",\"l\":" + quoted(help.length() ? help : barText()) + ",\"x\":" + quoted(cardNote.length() ? cardNote : help.length() ? footRight() : channelShort(cur) + "   " + playText()) + "}");
  static String was;
  static int node;
  const String foot = homeFoot();
  if (hFoot && (foot != was || hFoot != node)) { Batch b; b.line(node = hFoot, was = foot); }
}

// The sound's name for each channel: what the panel loaded, or the preset that has the same settings. A turned setting
// leaves the name, as on the page. soundAwaited: a saved sound asked for, whose settings are on their way.
void soundSeen(int ch) {
  if (ch < 0 || ch >= CHANNELS) return;
  soundNames[ch] = soundAwaited[ch];
  soundAwaited[ch] = "";
  for (int k = 0; k < PRESET_COUNT && !soundNames[ch].length(); k++) {
    bool same = true;
    for (int id = 0; id < PARAM_COUNT && same; id++) {
      if (!storeInPatch(id)) continue;
      same = fabsf(engine.getParam(ch, id) - presetValue(PRESETS[k], id)) < 1e-4f;
    }
    for (int pad = 0; pad < Engine::KIT_PADS && same && PRESETS[k].kit >= 0; pad++) {
      const Engine::KitPad now = engine.kitPad(ch, pad);
      same = !memcmp(&now, PRESET_KITS[PRESETS[k].kit][pad], sizeof now);
    }
    if (same) soundNames[ch] = PRESETS[k].name;
  }
}
String soundName(int ch) { return soundNames[ch].length() ? soundNames[ch] : text(P_mode, engine.getParam(ch, P_mode)) + " sound"; }

#include "mixer.inc"
#include "songs.inc"
#include "slicer.inc"
#include "kit.inc"
#include "fx.inc"
#include "help.inc"
// The foot where a tab has its own: its left, "" where the numpad's scale and chord stand; and its right.
String footHelp() { return openId == nHelp ? String("Help    ○ + ✕ again: close") : songOpen() ? (takeNote.length() ? takeNote : songHelp()) : openId == nSlices ? sliceHelp() : mixHelp(); }
String headText() {
  if (openId == nMix) return "CPU " + String(mixLoad.cpu) + "%  Drop " + String(mixLoad.dropouts);
  if (songOpen()) return songHead();
  if (openId == nSlices) return sliceFoot();
  return within(openId, nSound) || mixOpen() ? soundName(mixOpen() && mixStrip() < CHANNELS ? mixStrip() : cur) : String();
}
String footRight() { return openId == nSlices ? sliceFoot() : openId == nMix ? mixLoadText() : openId == nLine ? playText() : songOpen() ? (openId == nNotes ? channelShort(cur) + "   " : String()) + playText() : playText(); }

void sendStatus() {
  const String tempo = text(P_tempo, engine.getParam(0, P_tempo)), number = String(pattern + 1);
  {
    Batch b;
    const bool song = !chordHome();   // the chords take their place
    const String name = storeSongName().length() ? storeSongName() + (storeSongChanged() ? " *" : "") + (storeSongVote() ? storeSongVote() > 0 ? "  +1" : "  -1" : "") : String("Unsaved song");   // *: changed since it was saved; its vote
    const String sound = (cur == Engine::JAM ? "Jam: " : "") + soundName(cur);
    b.line(hSong, song ? sound : String());
    b.line(hChannel, song ? name : String());
    b.line(hLow, song ? batteryLow() : String());
    b.line(hSound, song || tall ? String() : sound + "     " + name + (batteryLow().length() ? "     " : "") + batteryLow());
    b.add(homeChannel, cur, "");
    b.add(nPlays, songMode, songMode ? "The song" : "The pattern");
    b.add(nVote, storeSongVote() + 1, storeSongVote() ? storeSongVote() > 0 ? "Up" : "Down" : "None");
    b.add(nPattern, pattern, number);
    b.line(nPatternMenu, (songMode ? String("the song") : number) + ",  " + tempo);
  }
  sendBar();
}

// Upright, the chord screen is a picture of the pad.
void chordShow() {
  static ChordLook was;
  static bool shows;
  if (!tall || openId != home || !chordHome()) { shows = false; return; }
  ChordLook l;
  memset(&l, 0, sizeof l);
  auto put = [](auto &to, const String &s) { strlcpy(to, s.c_str(), sizeof to); };
  put(l.name, chordText()); put(l.notes, blepadNotes()); put(l.sound, soundName(cur)); put(l.foot, cardNote.length() ? cardNote : barText()); put(l.mark, playMark());
  for (int i = 0; i < 12; i++) put(l.key[i], blepadChord(i));
  l.struck = blepadChord(-1).length() ? blepadChordKey() : -1;
  if (shows && !memcmp(&l, &was, sizeof l)) return;
  shows = true;
  panelChords(was = l);
}
// And Sound and Filter have their wave, filter and envelope on top.
void soundShow(bool anyway = false) {
  static SoundLook was;
  if (!tall || (openId != nSound && openId != nShape)) return;
  SoundLook l;
  memset(&l, 0, sizeof l);
  static const uint8_t WHICH[] = {P_mode, P_o1Wave, P_o2Wave, P_o3Wave, P_o1Level, P_o2Level, P_o3Level, P_o1Oct, P_o2Oct, P_o3Oct, P_f1Ratio, P_f2Ratio, P_f2Level, P_filterType, P_cutoff, P_resonance, P_attack, P_decay, P_sustain, P_release};
  static_assert(sizeof WHICH == SoundLook::VALUES, "songview.h names them");
  for (int i = 0; i < SoundLook::VALUES; i++) l.v[i] = engine.getParam(cur, WHICH[i]);
  l.filter = openId == nShape;
  if (!anyway && !memcmp(&l, &was, sizeof l)) return;
  panelSound(was = l);
}
void soundOpened(int id) { if (id == nSound || id == nShape) { openId = id; soundShow(true); } }

void showMode();
void sendTree();
void tabsLoop() {
  static uint32_t at;
  if (!linked || millis() - at < 300) return;
  at = millis();
  if (tall != panelTall()) { sendTree(); return; }
  static bool chordsWere;
  static bool changed;
  if (storeSongChanged() != changed) { changed = !changed; sendStatus(); }
  static String low;
  if (batteryLow() != low) { low = batteryLow(); sendStatus(); }
  if (chordHome() != chordsWere) { chordsWere = !chordsWere; sendStatus(); }
  Batch b;
  for (Watched &w : watched) {
    const String t = w.text();
    if (t == w.was) continue;
    b.line(*w.id, w.was = t);
  }
  for (int k = 0; k < M_KEYS; k++) if (const String t = mKeyLine(k, tall ? 24 : 46, false); t != buttonWas[k]) b.line(nButton[k], buttonWas[k] = t);
  for (int i = 0; i < extraCount(); i++) if (const int v = extraGet(i); v != extraWas[i]) b.add(nExtra[i], extraWas[i] = v, extraText(i, v));   // set on the page, or the partner of another scale
  b.flush();
  sendPicture();
  chordShow();
  soundShow();
  showMode();
  mixLoop();
  songShow();
  sliceLoop();
  kitLoop();
  fxShow();
  if (footNow() != barWas) sendBar();
}

// Two rows of one name ("Type", "Follow") are told apart by what is put before it.
void namedParam(int parent, int id, const char *name, int8_t ch = 0) {
  paramNode(parent, id, ch);
  say("{\"t\":\"v\",\"id\":" + String(nextId - 1) + ",\"n\":" + quoted(name) + "}");
}
int menuAbout(int parent, const char *name, const char *about) { return tall ? menuNode(parent, name) : node(parent, ",\"k\":\"m\",\"n\":" + quoted(name) + ",\"x\":" + quoted(about)); }
void explain(int parent, const char *name, const char *lines) {
  sendList(node(parent, ",\"k\":\"l\",\"stay\":1,\"keys\":1,\"n\":" + quoted(name)), lines, "");
}

void group(int parent, const char *name) { for (int i = 0; i < PARAM_COUNT; i++) if (PARAM_INFO[i].scope == PS_PATCH && !strcmp(PARAM_INFO[i].group, name)) paramNode(parent, i, CUR); }
// called: what the menu is called, if not as the group. A menu's name stands in its tab, which has room for about 12 letters.
int groupMenu(int parent, const char *name, const char *called = nullptr) { const int m = menuNode(parent, called ? called : name); group(m, name); return m; }

// The sound itself, in three menus beside the presets, what is turned most at the top of each. screens.cpp checks that
// no parameter of a patch is left out. Voice lists only what the sound's type (P_mode) uses, as the page does
// (MODE_BOXES and UNUSED in app.js): each row of it and of the oscillators has the types it is for, a bit each.
enum { FOR_ANALOG = 1, FOR_FM = 2, FOR_PLUCK = 4, FOR_WAVETABLE = 8, FOR_SAMPLER = 16, FOR_KIT = 32, FOR_FORMANT = 64, FOR_MODAL = 128, FOR_GRAINS = 256, FOR_VOICE = 512,
       FOR_OSCS = FOR_ANALOG | FOR_WAVETABLE | FOR_FORMANT, FOR_ALL = 1023 };
struct ModeRow { uint16_t menu, id, types; };
ModeRow *modeRows;
int modeRowCount, modeShown;
const int MODE_ROWS = 120;
void rowsFor(int menu, int from, uint16_t types) {   // for the menu's nodes since `from`
  for (int id = from; id < nextId && id < MAX_NODES; id++)
    if (parents[id] == menu && modeRowCount < MODE_ROWS) modeRows[modeRowCount++] = {(uint16_t)menu, (uint16_t)id, types};
}
void showMode() {
  const int mode = lroundf(engine.getParam(cur, P_mode));
  if (mode == modeShown || !modeRows) return;
  modeShown = mode;
  int open = openId;
  for (int i = 0; i < modeRowCount; i++) {
    const ModeRow &r = modeRows[i];
    if (r.id == openId && !(r.types >> mode & 1)) open = nVoice;   // a part that this sound does not have
    bool first = true;
    for (int j = 0; j < i; j++) first &= modeRows[j].menu != r.menu;
    if (!first) continue;
    String ids;
    for (int j = i; j < modeRowCount; j++) if (modeRows[j].menu == r.menu && modeRows[j].types >> mode & 1) ids += (ids.length() ? "," : "") + String(modeRows[j].id);
    say("{\"t\":\"rows\",\"id\":" + String(r.menu) + ",\"ids\":[" + ids + "]}");
  }
  if (open != openId) say("{\"t\":\"go\",\"id\":" + String(open) + "}");
}

void soundMenus(int sound) {
  if (!modeRows) modeRows = (ModeRow *)ps_malloc(MODE_ROWS * sizeof(ModeRow));
  modeRowCount = 0;
  modeShown = -1;
  const int voice = nVoice = menuNode(sound, "Voice");
  int from = nextId;
  auto then = [&](uint16_t types) { rowsFor(voice, from, types); from = nextId; };
  paramNode(voice, P_mode, CUR);
  then(FOR_ALL);
  nCard = node(voice, ",\"k\":\"l\",\"n\":\"Card\",\"stay\":1");
  nIntoSlot = otherNode(nCard, 'l', "Into slot");
  then(FOR_SAMPLER | FOR_KIT | FOR_GRAINS);
  paramNode(voice, P_voVowel, CUR); then(FOR_FORMANT);
  paramNode(voice, P_voShift, CUR); then(FOR_FORMANT | FOR_VOICE);
  group(voice, "Modal"); then(FOR_MODAL);
  group(voice, "Wavetable"); then(FOR_WAVETABLE);
  static const int OSC[3][3] = {{P_o1Wave, P_o1Width, P_o1Bend}, {P_o2Wave, P_o2Width, P_o2Sync}, {P_o3Wave, P_o3Width, -1}};   // not for a wavetable
  for (int i = 0; i < 3; i++) {
    const int osc = menuNode(voice, ("Osc " + String(i + 1)).c_str());
    for (int p = 0; p < PARAM_COUNT; p++) {
      if (PARAM_INFO[p].scope != PS_PATCH || strcmp(PARAM_INFO[p].group, ("Oscillator " + String(i + 1)).c_str())) continue;
      const int row = nextId;
      paramNode(osc, p, CUR);
      rowsFor(osc, row, p == OSC[i][0] || p == OSC[i][1] || p == OSC[i][2] ? FOR_ALL & ~FOR_WAVETABLE : FOR_ALL);
    }
  }
  for (const char *g : {"Mix", "Unison"}) groupMenu(voice, g);
  then(FOR_OSCS);
  group(voice, "FM");
  for (int i = 1; i <= 4; i++) groupMenu(voice, ("Operator " + String(i)).c_str(), ("Op " + String(i)).c_str());
  then(FOR_FM);
  group(voice, "Pluck"); then(FOR_PLUCK);
  paramNode(voice, P_smpSlot, CUR);
  then(FOR_SAMPLER | FOR_GRAINS);
  sendSlicer(voice);
  then(FOR_SAMPLER);
  paramNode(voice, P_smpRoot, CUR);
  then(FOR_SAMPLER | FOR_GRAINS);
  for (int p : {P_smpLoop, P_smpFit, P_smpBeats}) paramNode(voice, p, CUR);
  nLoopTempo = otherNode(voice, 'a', "Song at its tempo");
  for (int p : {P_smpFade, P_smpStart, P_smpEnd, P_smpLoopAt, P_smpPlay}) paramNode(voice, p, CUR);
  then(FOR_SAMPLER);
  group(voice, "Granular"); then(FOR_GRAINS);
  sendKitRows(voice);
  group(voice, "Drum kit"); then(FOR_KIT);
  for (int p : {P_o1Oct, P_o1Semi, P_o1Fine}) paramNode(voice, p, CUR);   // these tune a string and a sample
  then(FOR_PLUCK | FOR_SAMPLER | FOR_MODAL | FOR_GRAINS | FOR_VOICE);
  paramNode(voice, P_play, CUR);
  paramNode(voice, P_glide, CUR);
  then(FOR_ALL & ~FOR_KIT);
  nSaveCard = otherNode(voice, 'l', "Save to card");
  then(FOR_SAMPLER | FOR_KIT | FOR_GRAINS);

  const int shape = nShape = menuAbout(sound, "Filter", "cutoff, attack, release");
  for (int p : {P_cutoff, P_resonance, P_attack, P_release, P_decay, P_sustain, P_filterType, P_keyTrack}) paramNode(shape, p, CUR);
  for (int p = 0; p < PARAM_COUNT; p++) {   // its own envelope, told from the sound's
    if (PARAM_INFO[p].scope != PS_PATCH || strcmp(PARAM_INFO[p].group, "Filter envelope")) continue;
    const char *label = PARAM_INFO[p].label;
    namedParam(shape, p, ("Filter env " + String((char)tolower(*label)) + (label + 1)).c_str(), CUR);
  }

  const int movement = menuAbout(sound, "Movement", "LFOs, mod envelopes, matrix");
  for (const char *g : {"LFO 1", "LFO 2"}) groupMenu(movement, g);
  groupMenu(movement, "Mod envelope 1", "Mod env 1");
  groupMenu(movement, "Mod envelope 2", "Mod env 2");
  groupMenu(movement, "Mod matrix", "Matrix");
}

String shortGroup(int g) { const String name = PRESET_GROUPS[g]; const int at = name.indexOf(" & "); return at < 0 ? name : name.substring(0, at); }
int extraNode(int parent, int i, const char *name = nullptr) {   // a setting of extras.h
  extraWas[i] = extraGet(i);
  return nExtra[i] = node(parent, ",\"k\":\"v\",\"n\":" + quoted(name ? String(name) : extraName(i)) + ",\"max\":" + String(extraMost(i)) + ",\"v\":" + String(extraWas[i]) + ",\"x\":" + quoted(extraText(i, extraWas[i])));
}
int extraOf(int id) {
  for (int i = 0; i < extraCount(); i++) if (nExtra[i] == id) return i;
  return -1;
}
void sendTree() {
  nextId = 1;
  tall = panelTall();
  say("{\"t\":\"reset\"}");
  home = node(0, ",\"k\":\"p\",\"n\":\"Home\"");
  hSong = textNode(tall ? 10 : 14, 42, 2);
  hChannel = textNode(tall ? 10 : 14, tall ? 72 : 78, 1);
  hFoot = textNode(tall ? 8 : 14, tall ? 779 : 260, 1);
  hLow = textNode(tall ? 10 : 616, tall ? 102 : 32, 1);
  hSound = node(home, ",\"k\":\"t\",\"keys\":1,\"px\":14,\"py\":132");
  for (int i = 0; i < 4; i++) hHint[i] = node(home, ",\"k\":\"t\",\"keys\":1,\"px\":" + String(tall ? 10 : 14) + ",\"py\":" + String((tall ? 170 : 122) + 28 * i));
  hChord = tall ? 0 : textNode(14, 56, 3);
  hNotes = tall ? 0 : textNode(16, 98, 1);
  for (int i = 0; i < 12; i++) hKey[i] = tall ? 0 : node(home, ",\"k\":\"t\",\"keys\":1,\"px\":" + String(400 + 130 * (i % 3)) + ",\"py\":" + String(120 - 32 * (i / 3)));
  // The panel's own dial, which the case hides, still turns the channel at home; its press plays and stops.
  homeChannel = node(home, ",\"k\":\"v\",\"max\":" + String(CHANNELS - 1));
  nPlay = node(home, ",\"k\":\"a\"");
  say("{\"t\":\"page\",\"id\":" + String(home) + ",\"full\":1,\"dial\":" + String(homeChannel) + ",\"ok\":" + String(nPlay) + "}");
  nEntry = node(0, ",\"k\":\"p\",\"n\":\"Number\"");   // entry.inc
  auto line = [](int x, int y, int font) { return node(nEntry, ",\"k\":\"t\",\"px\":" + String(x) + ",\"py\":" + String(y) + ",\"f\":" + String(font)); };
  eName = tall ? line(10, 120, 2) : line(14, 84, 2);
  eDigits = tall ? line(10, 210, 3) : line(400, 88, 3);
  eRange = tall ? line(10, 270, 1) : line(14, 122, 1);
  eMeans = tall ? line(10, 320, 2) : line(14, 168, 2);
  node(nEntry, ",\"k\":\"t\",\"keys\":1,\"px\":" + String(tall ? 10 : 14) + ",\"py\":" + String(tall ? 400 : 220) + ",\"x\":" + quoted(tall ? "[0-9] type\n[Enter] set it\n[✕] delete a digit\n[○] cancel" : "[0-9] type     [Enter] set it     [✕] delete a digit     [○] cancel"));

  const int sound = nSound = menu = menuNode(0, "○ Sound");
  const int presets = menuAbout(sound, "Presets", "built in, my patches");
  nPatches = otherNode(presets, 'l', "My patches");
  for (int g = 0; g < PRESET_GROUP_COUNT; g++) nPresets[g] = otherNode(presets, 'l', shortGroup(g).c_str());
  soundMenus(sound);

  sendMix();   // mixer.inc
  sendSong();  // songs.inc
  sendFx();    // fx.inc
  sendHelp();  // help.inc
  const int song = nSongMenu;
  nPatternMenu = menuNode(song, "Pattern");
  nPattern = valueNode(nPatternMenu, "Pattern", Song::PATTERNS - 1);
  nPlays = valueNode(nPatternMenu, "Plays", 1);
  // The tempo and the beat, with the pattern: half of them are on the knob too.
  for (int p : {P_tempo, P_swing, P_recGrid, P_sigBeats, P_sigUnit}) paramNode(nPatternMenu, p, 0);
  nK0Menu = nScale = menuNode(song, "Scale");
  k0Nodes = 0;
  for (uint8_t what : {K0_ROOT, K0_SCALE}) k0Node(nK0Menu, what);
  for (int i : {EXTRA_PARTNER, EXTRA_KEY_CHANGE}) extraNode(nK0Menu, i);
  k0Node(nK0Menu, K0_OCTAVE);
  nK0Chords = menuAbout(song, "Chords", "type, morph, smooth, bass");
  k0Node(nK0Chords, K0_CHORD);
  for (int i : {EXTRA_MORPH, EXTRA_MORPH_KEYS, EXTRA_SMOOTH, EXTRA_SLIDE}) extraNode(nK0Chords, i);
  for (uint8_t what : {K0_QUALITY, K0_SEVENTH, K0_NINTH, K0_ELEVENTH, K0_THIRTEENTH, K0_SUB, K0_BASS}) k0Node(nK0Chords, what);
  nSongs = otherNode(song, 'l', "Load song");
  const int playlists = menuAbout(song, "Playlists", "saved songs one after another");
  nListPlay = otherNode(playlists, 'a', "Play from its start");
  nListNext = otherNode(playlists, 'a', "Next song");
  nListBack = otherNode(playlists, 'a', "Previous song");
  nListStop = otherNode(playlists, 'a', "Play / stop");
  nListEnd = otherNode(playlists, 'a', "Playlist mode off");
  nLists = otherNode(playlists, 'l', "Playlist");
  paramNode(playlists, P_songNext, 0);
  nListSongs = node(playlists, ",\"k\":\"l\",\"n\":\"Songs in it\",\"stay\":1");
  nListNew = otherNode(playlists, 'a', "New playlist");
  nListDelete = otherNode(playlists, 'a', "Delete playlist");
  nAutomate = node(song, ",\"k\":\"a\",\"n\":\"Automate\"");
  nVote = valueNode(song, "Vote", 2);

  const int setup = menuNode(0, "✕ Setup");
  const int display = menuAbout(setup, "Display", "key lights, wallpaper, dark mode");
  const int keyLights = menuAbout(display, "Key lights", "notes, chords, modifiers");
  extraNode(keyLights, EXTRA_LIGHTS_ON);
  for (int i = EXTRA_LIGHTS; i < extraCount(); i++) extraNode(keyLights, i);
  for (int i : {EXTRA_WALLPAPER, EXTRA_KEYS, EXTRA_TIMING, EXTRA_DARK, EXTRA_FLIP, EXTRA_TALL}) extraNode(display, i);
  const int fx = menuAbout(setup, "Live FX", "on the beat, filter, build-up");
  for (int i = EXTRA_FX; i < EXTRA_MKEYS; i++) extraNode(fx, i);
  const int buttons = menuAbout(setup, "Buttons", "what each key does");
  extraNode(buttons, EXTRA_GUARD);
  for (int k = 0; k < M_KEYS; k++) {
    const int key = nButton[k] = menuNode(buttons, mKeyName(k).c_str());
    for (int g = 0; g < M_GESTURES; g++) extraNode(key, EXTRA_MKEYS + M_GESTURES * k + g, mHow(g));
  }
  const int numpad = menuAbout(setup, "Numpad", "battery, what the buttons do");
  nBattery = node(numpad, ",\"k\":\"t\",\"n\":\"Battery\"");
  explain(numpad, "Keys", "[1-9]|Notes of the scale.  Chords: 8 and 9 are 1 and 2, higher\n[1-9]|Morph: some go with the last chord, and [Num] [/] [*] too\n[0]|The note below, or a sub bass with chords\n[0] and [Knob]|Hold and turn: the bass walks the scale.  Pressed: slides\n[-]|With a chord held: a lead note above it.  [Knob] walks it\n[-] and [Knob]|Pressed and turned: the lead jumps along the chord\n[0] and [-]|Both: [Knob] walks the last one, pressed the other\n[+]|While held: the partner scale.  Song, Scale sets it\n[+] and [Knob]|Hold and turn: right to brighter scales, left to darker\n[+] and [Knob]|Pressed and turned: another key, by Song, Scale, Key change\n[.]|Hold: notes or chords\n"
          "[Enter]|While held: major becomes minor, minor major\n[Num]|While held: a dominant 7th\n[/]|While held: sus4\n[*]|While held: add the 7th.  [Knob]: 9th, 11th, 13th, octaves\n"
          "[□] and [✕]|Undo.  Again: do it again.  With [Knob]: further back, forward\n[Knob]|With a chord held: rotates it, its notes lower or higher\n[Knob]|Pressed and turned: right 7th, 9th, 13th; left sus, minor, dim\n"
          "[○] [△] [□] [✕]|Open a tab.  Again: back, then home\n[○] and [Knob]|Hold and turn: presets, then my patches\n[△] and [Knob]|Hold and turn: channels\n[□] and [Knob]|Hold and turn: patterns.  Click: vote song up, twice: down\n[✕] and [Knob]|Hold and turn: volume.  Pressed and turned: tempo\n[○] [△] [□] [✕]|Tap twice quickly: type the number, then [Enter]\n[Num] [/] [*] [-]|In Mix, Song, notes, slices: the four boxes\n[Knob]|In a tab: scroll, or change a value.  Press: choose\n[Knob]|In a tab, held down: back\n"
          "[M1] to [M4]|What Setup, Buttons says; so do all keys but [1-9]\n[□] and [M4]|Keeps what you just played, if record was off\n[M2] held|On a setting: turn a wired knob, and it is that knob's\n[Knob]|At home: mod wheel.  Press: back to 0\n"
          "[○] and [✕]|Together, on any screen: what the keys do there\n[M5] and [-]|Number pad mode: needed after switching it on\n[M5] and [○]|Hold for 4 seconds to pair it\n[M5] and [0]|Its lights on / off\n");
  nK0Panic = otherNode(numpad, 'a', "All notes off");
  const int link = menuAbout(setup, "Synth link", "the matrix synth shows what plays");
  paramNode(link, P_linkOn, 0);
  nLink = node(link, ",\"k\":\"t\",\"n\":\"Now\"");
  namedParam(link, P_ensOn, "Ensemble");
  nEnsemble = node(link, ",\"k\":\"t\",\"n\":\"Ensemble now\"");
  const int second = menuAbout(link, "Second synth", "the channels it plays in ensemble");
  for (int ch = 0; ch < 8; ch++) namedParam(second, P_ensCh, ("Channel " + String(ch + 1)).c_str(), ch);
  explain(link, "How to connect", "[1]|Both synths on the same Wi-Fi\n[2]|Link on, on both.  They find each other\n[3]|This synth is the host, the matrix synth the listener\n[4]|Away from home: the matrix synth joins this one's own Wi-Fi\n");
  explain(link, "What ensemble is", "[1]|Two synths play this song: some channels here, some there\n[2]|Ensemble on, on both, and the same Wi-Fi\n[3]|Pick the second synth's channels.  It takes their sounds from here\n[4]|Drum kits and samples stay on this synth\n");
  const int system = menuAbout(setup, "System", "update, Wi-Fi, outputs, MIDI clock");
  nWifi = node(system, ",\"k\":\"t\",\"n\":\"Wi-Fi\"");
  nVersion = node(system, ",\"k\":\"t\",\"n\":\"Version\"");
  nUpdate = otherNode(system, 'a', "Update");
  for (int p : {P_outSpeaker, P_outPhones, P_outBrowser}) paramNode(system, p, 0);
  namedParam(system, P_clockIn, "Follow MIDI clock");
  namedParam(system, P_clockOut, "Send MIDI clock");
  paramNode(system, P_cpuLimit, 0);

  say("{\"t\":\"tabs\",\"ids\":[" + String(sound) + "," + String(nMix) + "," + String(nSongTab) + "," + String(setup) + "],\"keys\":[\"Num\",\"/\",\"*\",\"-\"],\"menus\":0}");
  if (tall) for (int id : {nSound, nShape}) say("{\"t\":\"pic\",\"id\":" + String(id) + ",\"n\":1,\"y\":72,\"h\":72}");
  openId = home;
  for (int g = 0; g < PRESET_GROUP_COUNT; g++) {
    String names;
    for (int i = 0; i < PRESET_COUNT; i++) if (PRESETS[i].group == g) names += String(i + 1) + " " + PRESETS[i].name + "\n";
    sendList(nPresets[g], names, "");
  }
  sendLists();
  sendSlotLists();
  cardShown = "";
  sendCardList("Reading the card...");
  for (String &w : buttonWas) w = "\n";
  for (Watched &w : watched) w.was = "\n";   // all of them again
  for (int ch = 0; ch < CHANNELS; ch++) if (!soundNames[ch].length()) soundSeen(ch);
  pictureWas = 0;
  fxPictureWas = -1;
  sendPicture();
  showMode();
  sendStatus();
  say("{\"t\":\"ready\",\"home\":" + String(home) + ",\"menu\":" + String(menu) + "}");
}
