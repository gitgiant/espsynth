// Voice > Slices: a sample cut into slices, and what each key of the numpad plays of it. songview.h draws it. M1-M4: how
// it is cut, how faint a hit counts, whether a slice repeats, and the slices as notes; held, the knob turns them.
// The knob alone turns the detail. tabs.inc includes this, after songs.inc.

struct { SliceLook *looks = nullptr; int now = 0; uint32_t peaksOf = 0; bool any = false; } slicer;

int sliceValue(int param) { return lroundf(engine.getParam(cur, param)); }
bool sliceRepeats() { const int v = sliceValue(P_smpLoop); return v == 1 || v == 2; }
void sliceSet(int param, float v) {
  uint8_t msg[7] = {MSG_PARAMS, (uint8_t)cur, (uint8_t)param};
  memcpy(msg + 3, &v, 4);
  webTerminalMessage(msg, sizeof msg);
}
void sliceTurn(int row, int by) {   // M1-M4 held and the knob, or one step for a tap
  if (row == 0) sliceSet(P_smpSlice, (sliceValue(P_smpSlice) + by + 5) % 5);
  else if (row == 1) {
    if (sliceValue(P_smpSlice) != SLICE_HITS) { note("Detail is for cuts at the hits"); return; }
    sliceSet(P_smpDetail, constrain(roundf(engine.getParam(cur, P_smpDetail) * 20 + by) / 20, 0.0f, 1.0f));
  } else if (row == 2) sliceSet(P_smpLoop, sliceRepeats() ? 3 : 1);   // else Auto: once
}
void slicePick(int row) {
  if (row == 1 && engine.getParam(cur, P_smpDetail) > 0.99f) sliceSet(P_smpDetail, 0);
  else if (row == 1) sliceTurn(1, 4);
  else if (row < 3) sliceTurn(row, 1);
  else {
    int to = pattern;
    bool ok;
    note(slicesToNotes(cur, to, ok));
    if (ok && to != pattern) { pattern = to; toSynth({MSG_TRANSPORT, 2, pattern, 0, 0}); sendStatus(); }
  }
}
String sliceHelp() {
  if (openId != nSlices) return "";
  static auto &at = engineBig<uint32_t[SLICES_MAX + 1]>();   // (not in internal RAM)
  const int n = engine.slices(cur, at), last = blepadSliceLast();
  if (!n) return sliceValue(P_mode) != 4 ? "Not a Sampler sound" : "Not sliced: press M1";
  return last >= 0 ? "Slice " + String(last + 1) + " of " + String(n) : String(n) + " slices";
}
String sliceFoot() {
  const String bpm = engine.sliceTempo(cur) > 0 ? "   " + String((int)lroundf(engine.sliceTempo(cur))) + " bpm" : String();
  return sampleName(sliceValue(P_smpSlot)) + bpm;
}
void sliceShow(bool anyway = false) {
  if (openId != nSlices && !anyway) return;
  if (!slicer.looks && !(slicer.looks = (SliceLook *)ps_malloc(2 * sizeof(SliceLook)))) return;
  if (!slicer.any) { memset(slicer.looks, 0, 2 * sizeof(SliceLook)); slicer.any = true; }
  const SliceLook &was = slicer.looks[slicer.now];
  SliceLook &l = slicer.looks[1 - slicer.now];
  const int slot = sliceValue(P_smpSlot);
  const Engine::Sample *s = engine.sample(slot);
  memset(&l, 0, offsetof(SliceLook, peak));
  l.count = engine.slices(cur, l.at);
  l.page = blepadSlicePage();
  l.lit = blepadSliceLast();
  l.len = s ? s->len : 0;
  static const char *const CUTS[] = {"Off", "Hits", "1/4", "1/8", "1/16"}, *const DOES[] = {"Cut", "Detail", "Repeat", "Make notes"};
  for (int i = 0; i < 4; i++) strcpy(l.does[i], DOES[i]);
  strcpy(l.is[0], CUTS[constrain(sliceValue(P_smpSlice), 0, 4)]);
  if (sliceValue(P_smpSlice) == SLICE_HITS) snprintf(l.is[1], sizeof l.is[1], "%d%%", (int)lroundf(100 * engine.getParam(cur, P_smpDetail)));
  else strcpy(l.is[1], "-");
  strcpy(l.is[2], sliceRepeats() ? "On" : "Off");
  const uint32_t of = s ? (uint32_t)(uintptr_t)s->data ^ s->len * 31 : 0;
  if (of == slicer.peaksOf) memcpy(l.peak, was.peak, sizeof l.peak);
  else {
    memset(l.peak, 0, sizeof l.peak);
    int top = 1;
    static int16_t *most;
    if (!most) most = (int16_t *)ps_malloc(SliceLook::COLUMNS * sizeof(int16_t));
    if (!most) return;
    for (int i = 0; s && i < SliceLook::COLUMNS; i++) {
      const uint32_t a = (uint64_t)i * s->len / SliceLook::COLUMNS, b = max((uint32_t)((uint64_t)(i + 1) * s->len / SliceLook::COLUMNS), a + 1), step = max((b - a) / 64, (uint32_t)1);
      int m = 0;
      for (uint32_t k = a; k < b && k < s->len; k += step) m = max(m, abs((int)s->data[k]));
      most[i] = min(m, 32767);
      top = max(top, m);
    }
    for (int i = 0; s && i < SliceLook::COLUMNS; i++) l.peak[i] = most[i] * 127 / top;
  }
  if (!anyway && of == slicer.peaksOf && !memcmp(&l, &was, offsetof(SliceLook, peak))) return;
  slicer.peaksOf = of;
  slicer.now = 1 - slicer.now;
  panelSlices(&l);
}
void sliceKey(const char *json) {
  if (jsonIs(json, "k", "pick")) slicePick(jsonInt(json, "i", 0) & 3);
  else if (jsonIs(json, "k", "up")) sliceTurn(1, -1);
  else if (jsonIs(json, "k", "down")) sliceTurn(1, 1);
  sliceShow();
  sendBar();
}
void sliceOpened(int id) { if (id == nSlices) { openId = id; sliceShow(true); } }
void sliceLoop() {   // the numpad follows the sound, whatever is open
  static auto &at = engineBig<uint32_t[SLICES_MAX + 1]>();   // (not in internal RAM)
  const bool kit = sliceValue(P_mode) == 5;       // a drum kit's pads lie on the numpad as slices do
  const int n = kit ? Engine::KIT_PADS : engine.slices(cur, at), p = kit ? P_kitKey : P_smpRoot;
  const ParamInfo &r = PARAM_INFO[p];
  blepadSlices((int)lroundf(r.lo + (r.hi - r.lo) * engine.getParam(cur, p)), n, kit);
  sliceShow();
}
void sendSlicer(int parent) {
  nSlices = node(parent, ",\"k\":\"d\",\"n\":\"Slices\"");
  say("{\"t\":\"pic\",\"id\":" + String(nSlices) + ",\"n\":1," + (tall ? "\"y\":72,\"h\":681}" : "\"y\":34,\"h\":204}"));
}
