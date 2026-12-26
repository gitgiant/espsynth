// ○ and ✕ pressed together, on any screen: a page with what every key and the knob do there; again, or the knob
// pressed, goes back. tabs.inc includes this, after songs.inc. A line each, seven to a column; [x] is a key cap.
int nHelp, nHelpClose, nHelpLine[14], helpBack;

// "{M}": a line for each of M1-M4 that does something; "[PLAY]", "[FX]": the key that is set for it.
String asSet(const char *lines) {
  String all, keys = lines;
  for (int k = 0; k < 4; k++) if (const String line = mKeyLine(k, tall ? 99 : 42, true); line.length()) all += (all.length() ? "\n" : "") + line;
  keys.replace("{M}", all);
  static const struct { const char *is; uint8_t what; } SET[] = {{"[PLAY]", MK_PLAY}, {"[FX]", MK_FX}};
  for (const auto &t : SET) { const int k = mKeyFor(t.what); keys.replace(t.is, k < 0 ? String("(no key)") : "[" + mKeyName(k) + "]"); }
  return keys;
}
const char *helpLines() {
  static const char *const NOTES =
      "[1-9] the notes of the scale\n[0] the note below, + [Knob]: moves it\n[.] hold: chords instead of notes\n[Knob] mod wheel, press: back to 0\n[+] + [Knob] brighter, darker; pressed: key\n{M}\n"
      "[□] + [✕] undo     [□] + [PLAY] keep last notes\n[○] [△] [□] + [Knob] preset, channel, pattern\n"
      "[✕] + [Knob] volume, pressed: tempo\n[○] [△] [□] [✕] open Sound, Mix, Song, Setup\nthe same tapped twice: type its number";
  static const char *const CHORDS =
      "[1-9] the chords, hold for the keys below\n[Knob] rotates it, pressed: its color\n[Enter] major / minor     [/] sus\n[Num] dominant 7th\n[*] 7th, + [Knob]: 9th, 11th, 13th\n[+] partner scale, + [Knob]: brighter\n"
      "[0] bass, + [Knob]: walks, pressed: slides\n[-] lead, + [Knob]: walks, pressed: jumps\n{M}\n"
      "[□] + [✕] undo     [□] + [PLAY] keep last notes\n[○] [△] [□] [✕] tabs, + [Knob]: quick change";
  static const char *const MORPH =
      "[1-6] chords that stay\n[7] [8] [9] a step up, a fifth down,\na third down from the last chord\n[Num] [/] [*] a step down, a fifth up,\na third up, richer\n[Knob] rotates it, pressed: its color\n[Enter] major / minor     [+] partner scale\n"
      "[0] bass, + [Knob]: walks, pressed: slides\n[-] lead, + [Knob]: walks, pressed: jumps\n{M}";
  static const char *const SONG =
      "[Knob] moves the frame along the song\n[Knob] press: frame of 1, 2, 4 or 8 bars\n[Knob] pressed and turned: other tracks\n[Knob] held down: back\n[Num] [/] [*] [-] the four tracks\ntap: block in or out     + [Knob]: which pattern\nheld, [Knob] pressed: open it\n"
      "[PLAY] play from the frame, stop\n[1-9] play as always\n[□] again: tempo, scale, chords, load song,\nplaylists, Automate: a line for the last setting\nthat you turned\n[□] + [✕] undo     [□] + [PLAY] keep last notes";
  static const char *const PATTERN =
      "[Knob] moves the cursor\n[Knob] press: steps of 1/4 to 1/32\n[Knob] pressed and turned: note up, down\n[Knob] held down: back to the song\n[1-9] put their note or chord at the cursor\n[Num] deletes the notes at the cursor\n[/] [*] shorter, longer\n"
      "[-] how many bars, or hold + [Knob]\n[PLAY] play this pattern, stop\n[△] + [Knob] another channel's notes\n[□] + [✕] undo     [□] + [PLAY] keep last notes";
  static const char *const AUTOMATION =
      "[Knob] moves the cursor\n[Knob] press: steps of 1/4 to 1/32\n[Knob] pressed and turned: value up, down\n[Knob] held down: back to the song\n[Num] puts a point in or takes it out\n[Num] + [Knob] bends the line, pressed: its shape\n[/] [*] lower, higher\n"
      "[-] how many bars, or hold + [Knob]\n[PLAY] play the song from the frame, stop\n[□] + [✕] undo";
  static const char *const MIXER =
      "[Knob] picks the channel, or an effect\n[Knob] press: into its effects, or done\n[Knob] held down: back\n[Num] [/] [*] [-] the four boxes\n[1-9] play as always\n[○] [△] [□] [✕] other tabs; again: back\n[△] + [Knob] channel\n"
      "{M}\n[✕] + [Knob] volume, pressed: tempo\n[□] + [✕] undo     [□] + [PLAY] keep last notes";
  static const char *const SLICES =
      "[1-9] slices 1 to 9\n[0] [.] [Enter] [+] slices 10 to 13\nAt home [-] [*] [/] 14 to 16, [Num] the next 16\n[Knob] detail: how faint a hit is cut\n[Knob] held down: back\n[PLAY] play / stop\n[△] + [Knob] channel     [□] + [✕] undo\n"
      "[Num] cut: off, hits, 1/4, 1/8, 1/16\n[/] more detail\n[*] repeat a slice while its key is held\n[-] make notes: the slices as a pattern\n[Num] [/] + [Knob]: the same, both ways";
  static const char *const MENU =
      "[Knob] scrolls, or changes a value\n[Knob] press: choose, or done\n[Knob] held down: back\n[1-9] play as always, to hear a change\n[○] [△] [□] [✕] other tabs; again: back\n[○] [△] [□] + [Knob] preset, channel, pattern\n[✕] + [Knob] volume, pressed: tempo\n"
      "{M}\n[□] + [✕] undo     [□] + [PLAY] keep last notes";
  static const char *const EFFECTS =
      "Hold a key: its effect, on the beat\n[Enter] keeps what is held; again: off\n[Knob] speed, cutoff or size of the last one\n[Knob] pressed and turned: how much of it\n[M1] [M2] with effects held: save them\n[M1] [M2] later: play them all\n[FX] ends every effect, and home\n"
      "With no effect on:\n[Knob] DJ filter: left dark, right thin\n[Knob] press: filter off\n[Knob] pressed and turned: resonance\n[△] + [Knob] the whole mix, or one channel\n[PLAY] play / stop, hold: record\n[✕] Setup, Live FX: when they start, lengths";
  if (helpBack == nLiveFx) return EFFECTS;
  if (helpBack == home) return blepadHelp() == HELP_CHORDS ? morphGet() && !morphKeysGet() ? MORPH : CHORDS : NOTES;
  return helpBack == nSongTab ? SONG : helpBack == nNotes ? PATTERN : helpBack == nLine ? AUTOMATION : helpBack == nMix ? MIXER : helpBack == nSlices ? SLICES : MENU;
}
void helpToggle() {
  if (openId == nHelp) { say("{\"t\":\"go\",\"id\":" + String(helpBack) + "}"); return; }
  if (openId == nEntry) return;   // it says itself what the keys do
  helpBack = openId;
  const String lines = asSet(helpLines());
  {
    Batch b;
    if (tall) b.line(nHelpLine[0], lines);   // one text, broken into lines there
    else for (int i = 0; i < 14; i++) b.line(nHelpLine[i], nth(lines, i));
  }
  say("{\"t\":\"go\",\"id\":" + String(nHelp) + "}");
}
void sendHelp() {
  nHelp = node(0, ",\"k\":\"p\",\"n\":\"Help\"");
  for (int i = 0; i < 14; i++) nHelpLine[i] = node(nHelp, ",\"k\":\"t\",\"keys\":1,\"px\":" + String(tall ? 8 : i < 7 ? 12 : 404) + ",\"py\":" + String((tall ? 94 : 57) + 28 * (i % 7)));
  nHelpClose = node(nHelp, ",\"k\":\"a\"");
  say("{\"t\":\"page\",\"id\":" + String(nHelp) + ",\"dial\":-1,\"ok\":" + String(nHelpClose) + "}");
}
