// The panel's screens when the numpad works it: a home screen and four tabs of four, opened by the numpad's top row
// (○ △ □ ✕), with M1-M4 for the rows (blepad.cpp). build.sh puts this into its copy of terminal.cpp in place of
// sendBar(), sendStatus() and sendTree(). Keys are called what the user's key caps say: ○ △ □ ✕ are Esc, Del, Tab
// and Backspace, M5 is Fn. [x] is drawn as a key cap (eink/src/ui/ui.h, "keys" and "tabs").

// Lines that follow the numpad, looked at a few times a second (tabsLoop) and sent when they have changed.
int hHint[4], hSound, hWhere, hChord, hNotes, hKey[9], nEntry, eName, eDigits, eRange, eMeans, nScale, nBattery, nVoice, nPatternMenu, nTiming;
struct Watched { int *id; String (*text)(); String was; };
String hint0(), hint1(), hint2(), hint3();
bool chordHome() { return blepadHelp() == HELP_CHORDS; }   // the home screen shows the chords in place of the song and the hints
template <int I> String keyText() {   // 1-7 and what 8 and 9 do
  static const char *const MORE[] = {"spice", "spread"};
  return chordHome() ? "[" + String(I + 1) + "] " + (I < 7 ? blepadChord(I) : String(MORE[I - 7])) : String();
}
String chordText() { const String c = blepadChord(-1); return !chordHome() ? String() : c.length() ? c : String("Chords"); }
String chordNotes() {   // the notes, from the foot's text
  const String t = blepadText(); const int at = t.indexOf("| ");
  return chordHome() && at >= 0 ? t.substring(at + 2) : String();
}
String scaleText() { return String(k0Text(K0_ROOT, k0State().v[K0_ROOT])) + ", " + k0Text(K0_SCALE, k0State().v[K0_SCALE]); }
String batteryText() { const int b = blepadBattery(); return b < 0 ? String("not known") : String(b) + " %"; }
String voiceText() { return text(P_mode, engine.getParam(cur, P_mode)); }
Watched watched[] = {{&hHint[0], hint0}, {&hHint[1], hint1}, {&hHint[2], hint2}, {&hHint[3], hint3}, {&nScale, scaleText}, {&nBattery, batteryText}, {&nVoice, voiceText}, {&hChord, chordText}, {&hNotes, chordNotes},
  {&hKey[0], keyText<0>}, {&hKey[1], keyText<1>}, {&hKey[2], keyText<2>}, {&hKey[3], keyText<3>}, {&hKey[4], keyText<4>}, {&hKey[5], keyText<5>}, {&hKey[6], keyText<6>}, {&hKey[7], keyText<7>}, {&hKey[8], keyText<8>}};
String barWas;

const char *hintLine(int line) {
  static const char *const NONE[] = {"Switch the numpad on, with its side switch on BT.", "It has not been paired yet? Hold [M5] and [○] for 4 seconds.",
                                     "Paired, but no sound? Press [M5] and [-] together.", ""};
  static const char *const SILENT = "Keys do nothing? Press [M5] and [-] together: the numpad starts in its other mode.";
  static const char *const CONTROLS = "[M1] [M2] octave down / up     [M3] [M4] channel down / up     [Knob] mod wheel";
  static const char *const TABS = "[○] [△] [□] [✕] tabs. Held, turn [Knob]: preset, channel, pattern, volume     [M5] or [.] play / stop";
static const char *const CHORDS[] = {"", "", "while held:  [Num] major / minor   [/] sus   [*] 7th   [-] 9th   [0] sub bass     hold [+] single notes",
                                       "with a chord held:  [Knob] rotates, pressed: darker / brighter     [Enter] and [Knob]: chord type"};
  static const char *const NOTES[] = {CONTROLS, "[1-9] notes of the scale     [0] the note below", "hold [+] chords", TABS};
  switch (blepadHelp()) {
    case HELP_NO_NUMPAD: return NONE[line];
    case HELP_CHORDS: return CHORDS[line];
    case HELP_SILENT: return line == 2 ? SILENT : NOTES[line];
    default: return NOTES[line];
  }
}
String hint0() { return hintLine(0); }
String hint1() { return hintLine(1); }
String hint2() { return hintLine(2); }
String hint3() { return hintLine(3); }

String playText() { return !playing ? (rec & 1 ? "Record armed" : "Stopped") : rec & 4 ? "Recording" : rec & 2 ? "Counting in" : "Playing"; }

// The foot of every screen: what the numpad plays, then the channel, or for a while a note (the SD card, the octave).
void sendBar() {
  barWas = blepadText();
  say("{\"t\":\"bar\",\"l\":" + quoted(barWas) + ",\"x\":" + quoted(cardNote.length() ? cardNote : "Ch " + String(cur + 1) + "   " + playText()) + "}");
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
      float v = PARAM_INFO[id].def;
      for (int i = 0; i < PRESETS[k].count; i++) if (PRESET_VALUES[PRESETS[k].from + i].id == id) v = PRESET_VALUES[PRESETS[k].from + i].v;
      same = fabsf(engine.getParam(ch, id) - v) < 1e-4f;
    }
    if (same) soundNames[ch] = PRESETS[k].name;
  }
}
String soundName() { return soundNames[cur].length() ? soundNames[cur] : text(P_mode, engine.getParam(cur, P_mode)) + " sound"; }

void sendStatus() {
  const String tempo = text(P_tempo, engine.getParam(0, P_tempo)), number = String(pattern + 1);
  {
    Batch b;
    const bool song = !chordHome();   // the chords take their place
    const String name = storeSongName().length() ? storeSongName() : String("Unsaved song");
    const String channel = "Channel " + String(cur + 1), plays = songMode ? String("Whole song") : "Pattern " + number;
    b.line(hSong, song ? soundName() : String());
    b.line(hChannel, song ? name : String());
    b.line(hWhere, song ? channel : String());
    b.line(hPlay, song ? plays : String());
    b.line(hSound, song ? String() : soundName() + "     " + name + "     " + channel + "     " + plays);
    b.line(hTempo, !song ? String() : tempo);
    b.add(homeChannel, cur, "");
    b.add(nPlays, songMode, songMode ? "The song" : "The pattern");
    b.add(nPattern, pattern, number);
    b.line(nPatternMenu, number + (songMode ? ", plays the song" : ", plays the pattern"));
    b.line(nTiming, tempo);
  }
  sendBar();
}

void tabsLoop() {
  static uint32_t at;
  if (!out || millis() - at < 300) return;
  at = millis();
  static bool chordsWere;
  if (chordHome() != chordsWere) { chordsWere = !chordsWere; sendStatus(); }
  Batch b;
  for (Watched &w : watched) {
    const String t = w.text();
    if (t == w.was) continue;
    b.line(*w.id, w.was = t);
  }
  b.flush();
  if (blepadText() != barWas) sendBar();
}

// Two rows of one name ("Type", "Follow") are told apart by what is put before it.
void namedParam(int parent, int id, const char *name) {
  paramNode(parent, id, 0);
  say("{\"t\":\"v\",\"id\":" + String(nextId - 1) + ",\"n\":" + quoted(name) + "}");
}
int menuAbout(int parent, const char *name, const char *about) { return node(parent, ",\"k\":\"m\",\"n\":" + quoted(name) + ",\"x\":" + quoted(about)); }
void explain(int parent, const char *name, const char *lines) {
  sendList(node(parent, ",\"k\":\"l\",\"stay\":1,\"keys\":1,\"n\":" + quoted(name)), lines, "");
}

void group(int parent, const char *name) { for (int i = 0; i < PARAM_COUNT; i++) if (PARAM_INFO[i].scope == PS_PATCH && !strcmp(PARAM_INFO[i].group, name)) paramNode(parent, i, CUR); }
int groupMenu(int parent, const char *name) { const int m = menuNode(parent, name); group(m, name); return m; }

// The sound itself, in three menus beside the presets, what is turned most at the top of each. screens.cpp checks that
// no parameter of a patch is left out.
void soundMenus(int sound) {
  const int voice = nVoice = menuNode(sound, "Voice");
  paramNode(voice, P_mode, CUR);
  const int osc = menuAbout(voice, "Oscillators", "1, 2, 3, mix, unison");
  for (const char *g : {"Oscillator 1", "Oscillator 2", "Oscillator 3", "Mix", "Unison"}) groupMenu(osc, g);
  paramNode(voice, P_play, CUR);
  paramNode(voice, P_glide, CUR);
  const int fm = menuNode(voice, "FM");
  group(fm, "FM");
  for (const char *g : {"Operator 1", "Operator 2", "Operator 3", "Operator 4"}) groupMenu(fm, g);
  groupMenu(voice, "Pluck");
  groupMenu(voice, "Wavetable");
  const int sampler = groupMenu(voice, "Sampler"), samples = menuNode(sampler, "Load and save samples");
  nCard = node(samples, ",\"k\":\"l\",\"n\":\"Card\",\"stay\":1");
  nIntoSlot = otherNode(nCard, 'l', "Into slot");
  nSaveCard = otherNode(samples, 'l', "Save to card");
  groupMenu(voice, "Drum kit");

  const int shape = menuAbout(sound, "Filter and envelope", "cutoff, attack, release");
  for (int p : {P_cutoff, P_resonance, P_attack, P_release, P_decay, P_sustain, P_filterType, P_keyTrack}) paramNode(shape, p, CUR);
  groupMenu(shape, "Filter envelope");

  const int movement = menuAbout(sound, "Movement", "LFOs, mod envelopes, matrix");
  for (const char *g : {"LFO 1", "LFO 2", "Mod envelope 1", "Mod envelope 2", "Mod matrix"}) groupMenu(movement, g);
}

void sendTree() {
  nextId = 1;
  say("{\"t\":\"reset\"}");
  home = node(0, ",\"k\":\"p\",\"n\":\"Home\"");
  hSong = textNode(14, 78, 2);
  hChannel = textNode(14, 116, 1);
  hWhere = textNode(660, 66, 1);
  hPlay = textNode(660, 91, 1);
  hTempo = textNode(660, 116, 1);
  hSound = node(home, ",\"k\":\"t\",\"keys\":1,\"px\":14,\"py\":166");
  for (int i = 0; i < 4; i++) hHint[i] = node(home, ",\"k\":\"t\",\"keys\":1,\"px\":14,\"py\":" + String(150 + 26 * i));
  hChord = textNode(14, 92, 3);
  hNotes = textNode(16, 134, 1);
  for (int i = 0; i < 9; i++) hKey[i] = node(home, ",\"k\":\"t\",\"keys\":1,\"px\":" + String(400 + 130 * (i % 3)) + ",\"py\":" + String(134 - 38 * (i / 3)));
  // The panel's own dial, which the case hides, still turns the channel at home; its press plays and stops.
  homeChannel = node(home, ",\"k\":\"v\",\"max\":" + String(CHANNELS - 1));
  nPlay = node(home, ",\"k\":\"a\"");
  say("{\"t\":\"page\",\"id\":" + String(home) + ",\"dial\":" + String(homeChannel) + ",\"ok\":" + String(nPlay) + "}");
  nEntry = node(0, ",\"k\":\"p\",\"n\":\"Number\"");   // entry.inc
  auto line = [](int x, int y, int font) { return node(nEntry, ",\"k\":\"t\",\"px\":" + String(x) + ",\"py\":" + String(y) + ",\"f\":" + String(font)); };
  eName = line(14, 84, 2);
  eDigits = line(400, 88, 3);
  eRange = line(14, 122, 1);
  eMeans = line(14, 168, 2);
  node(nEntry, ",\"k\":\"t\",\"keys\":1,\"px\":14,\"py\":220,\"x\":" + quoted("[0-9] type     [Enter] set it     [✕] delete a digit     [○] cancel"));
  nChannel = nRecord = nK0Save = -1;

  const int sound = menu = menuNode(0, "○ Sound");
nFavs = -1;   // no Favourites here
  for (int &f : nFav) f = MAX_NODES;
  const int presets = menuAbout(sound, "Presets", "built in, my patches");
  nPatches = otherNode(presets, 'l', "My patches");
  for (int g = 0; g < PRESET_GROUP_COUNT; g++) nPresets[g] = otherNode(presets, 'l', PRESET_GROUPS[g]);
  soundMenus(sound);

  const int mix = menuNode(0, "△ Mix");
  paramNode(mix, P_volume, 0);
  const int channels = menuAbout(mix, "Channels", "level, pan, mute, solo, sends");
  for (int ch = 0; ch < CHANNELS; ch++) {
    const int strip = menuNode(channels, ("Channel " + String(ch + 1)).c_str());
    for (int i = 0; i < PARAM_COUNT; i++)
      if (PARAM_INFO[i].scope == PS_MIXER && !strcmp(PARAM_INFO[i].group, "Mixer")) paramNode(strip, i, ch);
  }
  groupMenus(menuAbout(mix, "Channel effects", "drive, EQ, compressor, chorus"), CUR, [](const ParamInfo &p) { return p.scope == PS_MIXER && strcmp(p.group, "Mixer"); });
  groupMenus(menuNode(mix, "Echo and reverb"), 0, [](const ParamInfo &p) { return p.scope == PS_GLOBAL && (!strcmp(p.group, "Echo") || !strcmp(p.group, "Reverb")); });

  const int song = menuNode(0, "□ Song");
  nPatternMenu = menuNode(song, "Pattern");
  nPattern = valueNode(nPatternMenu, "Pattern", Song::PATTERNS - 1);
  nPlays = valueNode(nPatternMenu, "Plays", 1);
  nTiming = menuNode(song, "Timing");
  for (int p : {P_tempo, P_swing, P_sigBeats, P_sigUnit}) paramNode(nTiming, p, 0);
  nK0Menu = nScale = menuNode(song, "Scale and chords");
  k0Nodes = 0;
  for (uint8_t what : {K0_ROOT, K0_SCALE}) k0Node(nK0Menu, what);   // the octave is on M1 and M2 at home
  nDown = node(nK0Menu, ",\"k\":\"v\",\"n\":\"Going down\",\"max\":" + String(downMax()) + ",\"v\":" + String(downGet()) + ",\"x\":" + quoted(downText(downGet())));
  nK0Chords = menuAbout(nK0Menu, "Chord shape", "type, smooth, 7th, bass");
  k0Node(nK0Chords, K0_CHORD);
  nSmooth = node(nK0Chords, String(",\"k\":\"v\",\"n\":\"Smooth chords\",\"max\":1,") + (smoothGet() ? "\"v\":1,\"x\":\"On\"" : "\"v\":0,\"x\":\"Off\""));
  for (uint8_t what : {K0_QUALITY, K0_SEVENTH, K0_NINTH, K0_ELEVENTH, K0_THIRTEENTH, K0_SUB, K0_BASS}) k0Node(nK0Chords, what);
  nSongs = otherNode(song, 'l', "Load song");

  const int setup = menuNode(0, "✕ Setup");
  nFlip = node(menuAbout(setup, "Screen", "flip"), String(",\"k\":\"v\",\"n\":\"Flip screen\",\"max\":1,") + (panelFlipped() ? "\"v\":1,\"x\":\"On\"" : "\"v\":0,\"x\":\"Off\""));
  const int outputs = menuNode(setup, "Speaker and headphones");
  for (int p : {P_outSpeaker, P_outPhones, P_outBrowser}) paramNode(outputs, p, 0);
  const int numpad = menuAbout(setup, "Numpad", "battery, what the buttons do");
  nBattery = node(numpad, ",\"k\":\"t\",\"n\":\"Battery\"");
  explain(numpad, "Buttons: playing", "[1-9]|Notes of the scale.  Chords: on 1 to 7\n[8]|Chords, while held: spice, a 7th and more on top\n[9]|Chords, while held: spread, doubled an octave up\n[0]|The note below, or a sub bass with chords\n[+]|Hold: notes or chords\n"
          "[Num]|While held: major becomes minor, minor major\n[/]|While held: sus4\n[*]|While held: add the 7th\n[-]|While held: add the 9th\n"
          "[M5] or [.]|Play / stop.  Hold: arm record\n[Knob]|With a chord held: rotates it, its notes lower or higher\n[Knob]|Pressed and turned: right 7th, 9th, 13th; left sus, minor, dim\n[Enter]|Hold and turn the knob: chord type\n");
  explain(numpad, "Buttons: the screen", "[○] [△] [□] [✕]|Open a tab.  Again: back, then home\n[○] and [Knob]|Hold and turn: presets, then my patches\n[△] and [Knob]|Hold and turn: channels\n[□] and [Knob]|Hold and turn: patterns\n[✕] and [Knob]|Hold and turn: volume.  Pressed and turned: tempo\n[○] [△] [□] [✕]|Tap twice quickly: type the number, then [Enter]\n[M1] to [M4]|In a tab: choose that row\n[Knob]|In a tab: scroll, or change a value.  Press: choose\n[Knob]|In a tab, held down: back\n"
          "[M1] [M2]|At home: octave down / up\n[M3] [M4]|At home: channel down / up\n[Knob]|At home: mod wheel.  Press: back to 0\n");
  explain(numpad, "Buttons: the numpad itself", "[M5] and [-]|Number pad mode: needed after switching it on\n[M5] and [○]|Hold for 4 seconds to pair it\n[M5] and [0]|Its lights on / off\n");
  nK0Panic = otherNode(numpad, 'a', "All notes off");
  const int system = menuAbout(setup, "System", "MIDI clock, CPU limit");
  namedParam(system, P_clockIn, "Follow MIDI clock");
  namedParam(system, P_clockOut, "Send MIDI clock");
  paramNode(system, P_cpuLimit, 0);

  say("{\"t\":\"tabs\",\"ids\":[" + String(sound) + "," + String(mix) + "," + String(song) + "," + String(setup) + "],\"keys\":[\"M1\",\"M2\",\"M3\",\"M4\"]}");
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
  for (Watched &w : watched) w.was = "\n";   // all of them again
  for (int ch = 0; ch < CHANNELS; ch++) if (!soundNames[ch].length()) soundSeen(ch);
  sendStatus();
  sendFavCells();
  say("{\"t\":\"ready\",\"home\":" + String(home) + ",\"menu\":" + String(menu) + "}");
}
