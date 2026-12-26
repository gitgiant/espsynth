// Voice, for a drum kit: one pad at a time. Pad picks it (or strike it on the numpad: 1-9 0 . Enter + - * / are the 16),
// the rows under it are that pad's. The pads are not parameters: they go to the synth as MSG_KIT, all 16 at once.
// tabs.inc includes this, after slicer.inc.

enum { KR_SOUND, KR_TUNE, KR_LEVEL, KR_DECAY, KR_TONE, KR_SNAP, KR_DRIVE, KR_CHOKE, KIT_ROWS };
struct KitRow { const char *name; uint8_t most; };
const KitRow KIT_ROW[KIT_ROWS] = {{"Plays", DRUM_KINDS + Engine::SAMPLE_SLOTS}, {"Tune", 48}, {"Level", 20}, {"Decay", 127}, {"Tone", 20}, {"Snap", 20}, {"Drive", 20}, {"Choke", 4}};
struct { int pad = 0, nPad = 0, row[KIT_ROWS] = {}, struck = -1, ch = -1, padWas = -1; Engine::KitPad was; char hit[HIT_NAME] = {}; } kitUi;

// What a pad plays: a drum of its own, a slot's sample, or a sound from the card (hits.h), whatever its slot says.
int cardPad() { return kitUi.pad; }
bool kitOwn(const Engine::KitPad &k) { return k.slot >= Engine::SYNTH_PAD && k.slot != 255; }
String kitSound(const Engine::KitPad &k) { return kitOwn(k) ? String(DRUMS[k.slot - Engine::SYNTH_PAD].name) : k.slot == 255 ? String("Nothing") : sampleName(k.slot).length() ? sampleName(k.slot) : "Sample " + String(k.slot + 1); }
const char *kitHit(int pad) { const char *n = hitName(cur, pad), *slash = strrchr(n, '/'); return slash ? slash + 1 : n; }
String kitPadText(int pad) { return String(pad + 1) + " " + (*kitHit(pad) ? String(kitHit(pad)) : kitSound(engine.kitPad(cur, pad))); }
int kitPos(const Engine::KitPad &k, int row) {
  switch (row) {
    case KR_SOUND: return kitOwn(k) ? k.slot - Engine::SYNTH_PAD + 1 : k.slot == 255 ? 0 : k.slot + 1 + DRUM_KINDS;
    case KR_TUNE: return k.tune + 24;
    case KR_LEVEL: return k.level / 5;
    case KR_DECAY: return k.decay;
    case KR_TONE: return k.tone / 5;
    case KR_SNAP: return k.snap / 5;
    case KR_DRIVE: return k.drive / 5;
    default: return k.choke;
  }
}
String kitText(const Engine::KitPad &k, int row) {
  const bool hit = *kitHit(kitUi.pad), own = kitOwn(k) && !hit;
  switch (row) {
    case KR_SOUND: return hit ? String(kitHit(kitUi.pad)) : kitSound(k);
    case KR_TUNE: return (k.tune > 0 ? "+" : "") + String(k.tune) + " st";
    case KR_LEVEL: return String(k.level) + " %";
    case KR_DECAY: {
      if (!k.decay) return own ? "Usual" : "Whole";
      const float s = Engine::kitSeconds(k.decay);
      return s < 1 ? String((int)lroundf(s * 1000)) + " ms" : String(s, 1) + " s";
    }
    case KR_TONE: return own ? String(k.tone) + " %" : String("-");
    case KR_SNAP: return own ? String(k.snap) + " %" : String("-");
    case KR_DRIVE: return own ? String(k.drive) + " %" : String("-");
    default: return k.choke ? "Group " + String(k.choke) : String("Off");
  }
}
void kitPut(Engine::KitPad &k, int row, int v) {
  v = constrain(v, 0, KIT_ROW[row].most);
  switch (row) {
    case KR_SOUND: k.slot = !v ? 255 : v <= DRUM_KINDS ? Engine::SYNTH_PAD + v - 1 : v - 1 - DRUM_KINDS; break;
    case KR_TUNE: k.tune = v - 24; break;
    case KR_LEVEL: k.level = v * 5; break;
    case KR_DECAY: k.decay = v; break;
    case KR_TONE: k.tone = v * 5; break;
    case KR_SNAP: k.snap = v * 5; break;
    case KR_DRIVE: k.drive = v * 5; break;
    default: k.choke = v; break;
  }
}
// What tone and snap are called goes with the drum.
void kitNames(const Engine::KitPad &k) {
  for (int r : {KR_TONE, KR_SNAP}) {
    const char *name = !kitOwn(k) || *kitHit(kitUi.pad) ? KIT_ROW[r].name : r == KR_TONE ? DRUMS[k.slot - Engine::SYNTH_PAD].tone : DRUMS[k.slot - Engine::SYNTH_PAD].snap;
    say("{\"t\":\"v\",\"id\":" + String(kitUi.row[r]) + ",\"n\":" + quoted(name) + "}");
  }
}
void kitShow() {
  const Engine::KitPad k = engine.kitPad(cur, kitUi.pad);
  if (kitUi.ch == cur && kitUi.padWas == kitUi.pad && k == kitUi.was && !strcmp(kitUi.hit, hitName(cur, kitUi.pad))) return;
  const bool names = kitUi.padWas < 0 || k.slot != kitUi.was.slot || strcmp(kitUi.hit, hitName(cur, kitUi.pad));
  strlcpy(kitUi.hit, hitName(cur, kitUi.pad), HIT_NAME);
  kitUi.ch = cur; kitUi.padWas = kitUi.pad; kitUi.was = k;
  if (names) kitNames(k);
  Batch b;
  b.add(kitUi.nPad, kitUi.pad, kitPadText(kitUi.pad));
  for (int r = 0; r < KIT_ROWS; r++) b.add(kitUi.row[r], kitPos(k, r), kitText(k, r));
  b.flush();
}
bool kitTurned(int id, int v) {                // false: not a row of these
  if (id <= 0) return false;
  if (id == kitUi.nPad) { kitUi.pad = constrain(v, 0, Engine::KIT_PADS - 1); kitShow(); return true; }
  for (int r = 0; r < KIT_ROWS; r++) {
    if (kitUi.row[r] != id) continue;
    Engine::KitPad pads[Engine::KIT_PADS];
    for (int i = 0; i < Engine::KIT_PADS; i++) pads[i] = engine.kitPad(cur, i);
    kitPut(pads[kitUi.pad], r, v);
    if (r == KR_SOUND) hitSet(cur, kitUi.pad, "", 0);
    sendKitPads(pads, true);
    kitShow();
    return true;
  }
  return false;
}
void kitLoop() {
  if (sliceValue(P_mode) != 5) return;
  if (const int last = blepadSliceLast(); last != kitUi.struck) { kitUi.struck = last; if (last >= 0) kitUi.pad = last; }
  kitShow();
}
void sendKitRows(int parent) {
  const Engine::KitPad k = engine.kitPad(cur, kitUi.pad);
  auto row = [&](const char *name, int most, int v, const String &x) {
    return node(parent, ",\"k\":\"v\",\"n\":" + quoted(name) + ",\"max\":" + String(most) + ",\"v\":" + String(v) + ",\"x\":" + quoted(x));
  };
  kitUi.nPad = row("Pad", Engine::KIT_PADS - 1, kitUi.pad, kitPadText(kitUi.pad));
  for (int r = 0; r < KIT_ROWS; r++) kitUi.row[r] = row(KIT_ROW[r].name, KIT_ROW[r].most, kitPos(k, r), kitText(k, r));
  kitUi.padWas = -1;                           // the names come with the first kitShow
}
