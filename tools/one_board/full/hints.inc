// What the numpad's keys do, on the panel: under the home screen, at the foot of every menu, and all of it in
// Menu, Buttons. build.sh puts this into its copy of terminal.cpp. The keys are called what the user's key caps
// say: ○ △ □ ✕ are Esc, Del, Tab and Backspace, M5 is Fn. [x] is drawn as a key cap (eink/src/ui/ui.h, "keys").

int hHint[3];
String hintWas[3];

String hintLine(int line) {
  switch (blepadHelp()) {
    case HELP_NO_NUMPAD: {
      static const char *const T[] = {"Switch the numpad on, with its side switch on BT.", "It has not been paired yet? Hold [M5] and [○] for 4 seconds.",
                                      "Paired, but no sound? Press [M5] and [-] together."};
      return T[line];
    }
    case HELP_CHORDS: {
      static const char *const T[] = {"[1-9] chords     [○] major   [△] minor   [✕] dim   [Enter] sus     hold one, or tap to keep it",
                                      "Add: [Num] 7th   [/] 9th   [*] 11th   [-] 13th   [0] sub bass     [.] bass note only",
                                      "[□] menu     hold [+] single notes     [M1] play / stop   [M2] record   [M3] [M4] channel"};
      return T[line];
    }
    case HELP_SILENT: if (line == 0) return "Keys do nothing? Press [M5] and [-] together: the numpad starts in its other mode.";   // and on
    default: {
      static const char *const T[] = {"[1-9] notes   [0] one lower     tap [+] next root     [Knob] mod wheel, press for 0",
                                      "[M1] play / stop   [M2] record   [M3] [M4] channel down / up", "[□] menu     hold [+] chords"};
      return T[line];
    }
  }
}

void hintHome() {
  for (int i = 0; i < 3; i++) {
    hintWas[i] = hintLine(i);
    hHint[i] = node(home, ",\"k\":\"t\",\"keys\":1,\"px\":16,\"py\":" + String(212 + 26 * i) + ",\"x\":" + quoted(hintWas[i]));
  }
}

void hintLoop() {
  Batch b;
  for (int i = 0; i < 3; i++) {
    const String t = hintLine(i);
    if (t == hintWas[i]) continue;
    hintWas[i] = t;
    b.line(hHint[i], t);
  }
}

void hintFoot(const char *kind, const char *t) { say("{\"t\":\"hint\",\"k\":\"" + String(kind) + "\",\"x\":" + quoted(t) + "}"); }

void hintMenus() {
  hintFoot("m", "[Knob] scroll     [Enter] or knob press: choose     [○] back     [□] back to playing");
  hintFoot("l", "[Knob] scroll     [Enter] or knob press: choose     [○] back     [□] back to playing");
  hintFoot("e", "[Knob] change it     [Enter] or knob press: done     [□] back to playing");
  hintFoot("g", "[Knob] change it     [Enter] or knob press: next one     [○] back     [□] menu");
  const int buttons = menuNode(menu, "Buttons");
  static const struct { const char *name, *lines; } PAGES[] = {
    {"Playing", "[1-9]|Notes of the scale, or chords\n[0]|The note below, or a sub bass with chords\n[+]|Hold: notes or chords.  Tap: next root\n"
                "[Knob]|Mod wheel.  Press: back to 0\n[M1]|Play / stop\n[M2]|Record on / off\n[M3]|Channel down\n[M4]|Channel up\n[□]|Open the menu\n"},
    {"Shaping chords", "Hold a key for as long as you want it, or tap it to keep it on\n[○]|Major\n[△]|Minor\n[✕]|Diminished\n[Enter]|Sus4.  Again: sus2\n"
                       "[Num]|Add the 7th\n[/]|Add the 9th\n[*]|Add the 11th\n[-]|Add the 13th\n[0]|Sub bass\n[.]|Bass note only\n"},
    {"In the menus", "[Knob]|Scroll, or change a value\n[Enter]|Choose.  A knob press does the same\n[○]|Back\n[□]|Back to playing\n"
                     "[1-9]|Still play notes or chords\n[M1] to [M4]|Work as they do when playing\n"},
    {"The numpad itself", "[M5] and [-]|Number pad mode: needed after switching it on\n[M5] and [○]|Hold for 4 seconds to pair it\n[M5] and [0]|Its lights on / off\n"}};
  for (const auto &p : PAGES) sendList(node(buttons, ",\"k\":\"l\",\"stay\":1,\"keys\":1,\"n\":" + quoted(p.name)), p.lines, "");
}
