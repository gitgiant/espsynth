// Live FX on the panel (fxpad.h): the key set for it opens it. The screen is the numpad, with the effect on each key; at the
// left the one that the knob works. blepad.cpp has the keys. tabs.inc includes this.
int nLiveFx;
String fxFoot();

void fxShow(bool anyway = false) {
  if (openId != nLiveFx) return;
  static auto &looks = engineBig<FxLook[2]>();
  static int now;
  FxLook l;
  memset(&l, 0, sizeof l);
  const FxState s = fxState();
  l.active = s.active; l.kept = s.kept; l.combos = s.combos; l.comboDown = s.comboDown; l.focus = s.focus; l.dj = s.dj; l.djRes = s.djRes;
  for (int k = 0; k < 3; k++) l.keys |= mKeyCombo(k) << k;
  if (s.focus >= 0) {
    strlcpy(l.name, LiveFx::INFO[s.focus].name, sizeof l.name);
    strlcpy(l.is, fxText(s.focus, s.character[s.focus]).c_str(), sizeof l.is);
    l.amount = s.amount[s.focus];
  }
  strlcpy(l.foot[0], fxFoot().c_str(), sizeof l.foot[0]);
  strlcpy(l.foot[1], (cardNote.length() ? cardNote : playText()).c_str(), sizeof l.foot[1]);
  if (!anyway && !memcmp(&l, &looks[now], sizeof l)) return;
  now = 1 - now;
  looks[now] = l;
  panelFx(&looks[now]);
}
void fxOpened(int id) { if (id == nLiveFx) { openId = id; fxShow(true); } }
String fxFoot() {
  const int q = fxSettingGet(FXS_QUANTIZE);
  return "FX  |  " + fxTargetText(fxState().target) + "  |  " + (q ? "on " : "") + fxSettingText(FXS_QUANTIZE, q);
}
void sendFx() {
  nLiveFx = node(0, ",\"k\":\"p\",\"n\":\"Live FX\"");
  say("{\"t\":\"pic\",\"id\":" + String(nLiveFx) + ",\"n\":1,\"y\":0,\"h\":" + String(tall ? 792 : 272) + "}");
  say("{\"t\":\"page\",\"id\":" + String(nLiveFx) + ",\"full\":1,\"dial\":-1,\"ok\":-1}");
}
