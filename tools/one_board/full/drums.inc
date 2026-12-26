// The Drum synth's own menu under Voice (src/engine/drums.cpp): which drum, then what was changed of it on top of the
// kit. The drum struck last is the one shown, so that a key both plays a drum and picks it. Part of terminal.cpp.
enum { DR_WHICH, DR_KIT, DR_TUNE, DR_DECAY, DR_TONE, DR_SNAP, DR_LEVEL, DR_ROWS };
int nDrums, nDrum[DR_ROWS], drumWas[DR_ROWS], drumAt;
uint32_t drumNotes;
const int DRUM_STEP = 5;                       // % a step
bool playsDrums() { return lroundf(engine.getParam(cur, P_mode)) == 10; }   // the Drum synth mode
int drumMost(int row) { return row == DR_WHICH ? Engine::DRUMS - 1 : row == DR_KIT ? steps(PARAM_INFO[P_drumKit]) + 1 : row == DR_TUNE ? 48 : 200 / DRUM_STEP; }
int drumGet(int row) {
  const Engine::DrumPad d = engine.drum(cur, drumAt);
  switch (row) {
    case DR_WHICH: return drumAt;
    case DR_KIT: return d.kit;
    case DR_TUNE: return d.tune + 24;
    case DR_DECAY: return (d.decay + 100) / DRUM_STEP;
    case DR_TONE: return (d.tone + 100) / DRUM_STEP;
    case DR_SNAP: return (d.snap + 100) / DRUM_STEP;
    default: return d.level / DRUM_STEP;
  }
}
String drumText(int row, int v) {
  if (row == DR_WHICH) return DRUM_NAMES[v];
  if (row == DR_KIT) return v ? text(P_drumKit, v - 1) : String("The channel's");
  if (row == DR_LEVEL) return String(v * DRUM_STEP) + "%";
  const int x = row == DR_TUNE ? v - 24 : v * DRUM_STEP - 100;
  return String(x > 0 ? "+" : "") + String(x) + (row == DR_TUNE ? " st" : "%");
}
int drumRow(int id) { for (int r = 0; r < DR_ROWS; r++) if (nDrum[r] == id) return r; return -1; }
void drumShow() {                              // what differs from what the panel has
  Batch b;
  for (int r = 0; r < DR_ROWS; r++) if (const int v = drumGet(r); v != drumWas[r]) b.add(nDrum[r], drumWas[r] = v, drumText(r, v));
  b.flush();
}
void drumSet(int row, int v) {
  v = constrain(v, 0, drumMost(row));
  if (row == DR_WHICH) drumAt = v;
  else {
    Engine::DrumPad d = engine.drum(cur, drumAt);
    const int x = v * DRUM_STEP - 100;
    if (row == DR_KIT) d.kit = v;
    else if (row == DR_TUNE) d.tune = v - 24;
    else if (row == DR_DECAY) d.decay = x;
    else if (row == DR_TONE) d.tone = x;
    else if (row == DR_SNAP) d.snap = x;
    else d.level = v * DRUM_STEP;
    engine.setDrum(cur, drumAt, d);
    webSendDrums(cur);
  }
  drumWas[row] = -1;                           // its text, too
  drumShow();
}
void drumLoop() {
  const bool mine = playsDrums();
  const uint32_t n = engine.noteCount();
  if (mine && openId == nDrums && n != drumNotes) if (const Engine::NoteEvent e = engine.note(n - 1); e.ch == cur && !engine.playing()) drumAt = e.key % Engine::DRUMS;
  drumNotes = n;
  if (openId == nDrums) drumShow();
}
void sendDrumMenu(int voice) {
  static const char *const NAMES[DR_ROWS] = {"Drum", "From kit", "Tune", "Decay", "Tone", "Snap", "Level"};
  nDrums = menuNode(voice, "Each drum");
  for (int r = 0; r < DR_ROWS; r++) {
    drumWas[r] = drumGet(r);
    nDrum[r] = node(nDrums, ",\"k\":\"v\",\"n\":" + quoted(NAMES[r]) + ",\"max\":" + String(drumMost(r)) + ",\"v\":" + String(drumWas[r]) + ",\"x\":" + quoted(drumText(r, drumWas[r])));
  }
}
