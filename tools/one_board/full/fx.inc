// Live FX on the panel (fxpad.h): the key set for it opens it. The screen is the numpad, with the effect on each key; at the
// left the one that the knob works. Unless "Show keys" is on, it is the wallpaper with a line of text, if there is one.
// blepad.cpp has the keys. tabs.inc includes this.
int nLiveFx, nFxFoot, fxPictureWas;
String fxFoot(), fxLine();

void fxShow(bool anyway = false) {
  static String footWas;   // it and the picture are ready before the screen opens
  const bool keys = panelKeys() || !wallpaperOn();
  if (keys != fxPictureWas) {
    fxPictureWas = keys;
    footWas = "";
    say("{\"t\":\"pic\",\"id\":" + String(nLiveFx) + ",\"n\":" + String(keys) + ",\"y\":0,\"h\":" + String(tall ? 792 : 272) + "}");
    if (keys) { Batch b; b.line(nFxFoot, ""); }
    anyway = true;
  }
  if (!keys) {
    const String foot = fxLine();
    if (foot != footWas) { Batch b; b.line(nFxFoot, footWas = foot); }
    return;
  }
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
String fxLine() {   // over the wallpaper: the effect that the knob works, and what it is at
  const FxState s = fxState();
  const String is = s.focus < 0 ? "Live FX" : String(LiveFx::INFO[s.focus].name) + " " + fxText(s.focus, s.character[s.focus]);
  if (tall) return cardNote.length() ? cardNote : is + "  " + playMark();
  return (s.focus < 0 ? fxFoot() : is) + "      " + (cardNote.length() ? cardNote : playText());
}
void sendFx() {
  nLiveFx = node(0, ",\"k\":\"p\",\"n\":\"Live FX\"");
  nFxFoot = node(nLiveFx, ",\"k\":\"t\",\"px\":" + String(tall ? 8 : 14) + ",\"py\":" + String(tall ? 779 : 260) + ",\"f\":1");
  say("{\"t\":\"page\",\"id\":" + String(nLiveFx) + ",\"full\":1,\"dial\":-1,\"ok\":-1}");
}
