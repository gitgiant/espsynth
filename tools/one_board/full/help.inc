// ○ and ✕ pressed together, on any screen: a page with what every key and the knob do there; again, or the knob
// pressed, goes back. tabs.inc includes this, after songs.inc. A line each, seven to a column; [x] is a key cap.
int nHelp, nHelpClose, nHelpLine[14], helpBack;

const char *helpLines() {
  static const char *const NOTES =
      "[1-9] the notes of the scale\n[0] the note below, + [Knob]: moves it\n[.] hold: chords instead of notes\n[Knob] mod wheel, press: back to 0\n[M1] [M2] octave   [M3] channel   [M4] live effects\n[M1] + [Knob] chord type, pressed: scale\n[+] + [Knob] brighter, darker; pressed: key\n"
      "[M5] play / stop, hold: record\n[□] + [✕] undo     [□] + [M5] keep last notes\n[○] + [Knob] preset     [△] + [Knob] channel\n[□] + [Knob] pattern\n[✕] + [Knob] volume, pressed: tempo\n[○] [△] [□] [✕] open Sound, Mix, Song, Setup\nthe same tapped twice: type its number";
  static const char *const CHORDS =
      "[1-9] the chords, hold for the keys below\n[Knob] rotates it, pressed: its color\n[Enter] major / minor     [/] sus\n[Num] dominant 7th\n[*] 7th, + [Knob]: 9th, 11th, 13th\n[+] partner scale, + [Knob]: brighter\n[+] + [Knob] pressed: another key\n"
      "[0] bass, + [Knob]: walks, pressed: slides\n[-] lead, + [Knob]: walks, pressed: jumps\n[M1] + [Knob] chord type, pressed: scale\n[M1] [M2] octave  [M3] channel  [M4] live effects\n[M5] play / stop, hold: record\n[□] + [✕] undo     [□] + [M5] keep last notes\n[○] [△] [□] [✕] tabs, + [Knob]: quick change";
  static const char *const SONG =
      "[Knob] moves the frame along the song\n[Knob] press: frame of 1, 2, 4 or 8 bars\n[Knob] pressed and turned: other tracks\n[Knob] held down: back\n[M1] to [M4] tap: block in or out\n[M1] to [M4] + [Knob]: which pattern\n[M1] to [M4] held, [Knob] pressed: open it\n"
      "[M5] play from the frame, stop\n[M5] hold: record; play meanwhile: just that\n[1-9] play as always\n[□] again: tempo, scale, chords, load song,\nand Automate: a line for the last setting\nthat you turned\n[□] + [✕] undo     [□] + [M5] keep last notes";
  static const char *const PATTERN =
      "[Knob] moves the cursor\n[Knob] press: steps of 1/4 to 1/32\n[Knob] pressed and turned: note up, down\n[Knob] held down: back to the song\n[1-9] put their note or chord at the cursor\n[M1] deletes the notes at the cursor\n[M2] [M3] shorter, longer\n"
      "[M4] how many bars, or hold + [Knob]\n[M5] play this pattern, stop\n[M5] hold: record; play meanwhile: just that\n[△] + [Knob] another channel's notes\n[□] + [✕] undo     [□] + [M5] keep last notes";
  static const char *const AUTOMATION =
      "[Knob] moves the cursor\n[Knob] press: steps of 1/4 to 1/32\n[Knob] pressed and turned: value up, down\n[Knob] held down: back to the song\n[M1] puts a point in or takes it out\n[M1] + [Knob] bends the line, pressed: its shape\n[M2] [M3] lower, higher\n[M4] how many bars, or hold + [Knob]\n[M5] play the song from the frame, stop\n[□] + [✕] undo";
  static const char *const MIXER =
      "[Knob] picks the channel, or an effect\n[Knob] press: into its effects, or done\n[Knob] held down: back\n[M1] to [M4] what stands beside them\n[1-9] play as always\n[M5] play / stop, hold: record\n"
      "\n[○] [△] [□] [✕] other tabs; again: back\n[△] + [Knob] channel\n[✕] + [Knob] volume, pressed: tempo\n[□] + [✕] undo     [□] + [M5] keep last notes";
  static const char *const SLICES =
      "[1-9] slices 1 to 9\n[0] [.] [Enter] slices 10 to 12\n[+] [-] [*] [/] slices 13 to 16\n[Num] the next 16, if there are more\n[Knob] detail: how faint a hit is cut\n[Knob] held down: back\n[M5] play / stop, hold: record\n"
      "[M1] cut: off, hits, 1/4, 1/8, 1/16\n[M2] more detail\n[M3] repeat a slice while its key is held\n[M4] make notes: the slices as a pattern\n[M1] [M2] + [Knob]: the same, both ways\n[△] + [Knob] channel     [□] + [✕] undo";
  static const char *const MENU =
      "[M1] to [M4] choose that row\n[Knob] scrolls, or changes a value\n[Knob] press: choose, or done\n[Knob] held down: back\n[1-9] play as always, to hear a change\n[M5] play / stop, hold: record\n"
      "\n[○] [△] [□] [✕] other tabs; again: back\n[○] + [Knob] preset     [△] + [Knob] channel\n[□] + [Knob] pattern\n[✕] + [Knob] volume, pressed: tempo\n[M1] + [Knob] chord type, pressed: scale\n[□] + [✕] undo     [□] + [M5] keep last notes";
  static const char *const EFFECTS =
      "Hold a key: its effect, on the beat\n[Enter] keeps what is held; again: off\n[Knob] speed, cutoff or size of the last one\n[Knob] pressed and turned: how much of it\n[M1] [M2] [M3] with effects held: save them\n[M1] [M2] [M3] later: play them all\n[M4] ends every effect, and home\n"
      "With no effect on:\n[Knob] DJ filter: left dark, right thin\n[Knob] press: filter off\n[Knob] pressed and turned: resonance\n[△] + [Knob] the whole mix, or one channel\n[M5] play / stop, hold: record\n[✕] Setup, Live FX: when they start, lengths";
  if (helpBack == nLiveFx) return EFFECTS;
  if (helpBack == home) return chordHome() ? CHORDS : NOTES;
  return helpBack == nSongTab ? SONG : helpBack == nNotes ? PATTERN : helpBack == nLine ? AUTOMATION : helpBack == nMix ? MIXER : helpBack == nSlices ? SLICES : MENU;
}
void helpToggle() {
  if (openId == nHelp) { say("{\"t\":\"go\",\"id\":" + String(helpBack) + "}"); return; }
  if (openId == nEntry) return;   // it says itself what the keys do
  helpBack = openId;
  const String lines = helpLines();
  {
    Batch b;
    if (tall) b.line(nHelpLine[0], lines);   // one text, broken into lines there
    else for (int i = 0; i < 14; i++) b.line(nHelpLine[i], nth(lines, i));
  }
  say("{\"t\":\"go\",\"id\":" + String(nHelp) + "}");
}
void sendHelp() {
  nHelp = node(0, ",\"k\":\"p\",\"n\":\"Help\"");
  for (int i = 0; i < 14; i++) nHelpLine[i] = node(nHelp, ",\"k\":\"t\",\"keys\":1,\"px\":" + String(tall ? 5 : i < 7 ? 12 : 404) + ",\"py\":" + String((tall ? 94 : 57) + 28 * (i % 7)));
  nHelpClose = node(nHelp, ",\"k\":\"a\"");
  say("{\"t\":\"page\",\"id\":" + String(nHelp) + ",\"dial\":-1,\"ok\":" + String(nHelpClose) + "}");
}
