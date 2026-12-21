#include "favs.h"
#include "audio.h"
#include "protocol.h"

namespace {

const uint8_t NONE = 255;
uint8_t set[Engine::NUM_CHANNELS][FAVS];
bool ready = false;
uint32_t changes = 0;

void start() {
  if (ready) return;
  memset(set, NONE, sizeof set);
  ready = true;
}

// The defaults, pads 1 to 9: the top row is what makes the engine's sound, the middle the
// thickness and the sends, the bottom the amp envelope.
const uint8_t BOTTOM[3] = {P_attack, P_decay, P_release};
uint8_t defaultParam(int ch, int place) {
  if (place < 3) return BOTTOM[place];
  const int mode = (int)engine.getParam(ch, P_mode);   // Analog, FM, Pluck, Wavetable, Sampler, Drum kit
  if (place < 6) {
    const uint8_t middle[3] = {(uint8_t)(mode == 0 || mode == 3 ? P_uniDetune : P_drvAmt), P_echoSend, P_reverbSend};
    return middle[place - 3];
  }
  static const uint8_t TOP[6][3] = {
      {P_cutoff, P_resonance, P_filterEnv},     // Analog
      {P_fmFeedback, P_f2Level, P_f2Ratio},     // FM
      {P_plDecay, P_plDamp, P_plTone},          // Pluck
      {P_wtPos, P_cutoff, P_resonance},         // Wavetable
      {P_smpStart, P_cutoff, P_resonance},      // Sampler
      {P_cutoff, P_resonance, P_drvTone},       // Drum kit
  };
  return TOP[constrain(mode, 0, 5)][place - 6];
}

bool okChannel(int ch) { return ch >= 0 && ch < Engine::NUM_CHANNELS; }

}  // namespace

int favParam(int ch, int place) {
  start();
  if (!okChannel(ch) || place < 0 || place >= FAVS) return -1;
  return set[ch][place] != NONE ? set[ch][place] : defaultParam(ch, place);
}

bool favSet(int ch, int place, int param) {
  start();
  if (!okChannel(ch) || place < 0 || place >= FAVS || param >= PARAM_COUNT) return false;
  const uint8_t v = param < 0 ? NONE : param;
  if (set[ch][place] == v) return false;
  set[ch][place] = v;
  changes++;
  return true;
}

void favClear(int ch) {
  start();
  if (!okChannel(ch)) return;
  for (int i = 0; i < FAVS; i++)
    if (set[ch][i] != NONE) { set[ch][i] = NONE; changes++; }
}

uint32_t favChanges() { return changes; }

String favLine(int ch) {
  start();
  if (!okChannel(ch)) return "";
  String s;
  bool any = false;
  for (int i = 0; i < FAVS; i++) {
    if (i) s += ',';
    if (set[ch][i] != NONE) { s += PARAM_INFO[set[ch][i]].name; any = true; }
  }
  return any ? s : String();
}

void favFromLine(int ch, const String &names) {
  start();
  if (!okChannel(ch)) return;
  int from = 0;
  for (int i = 0; i < FAVS; i++) {
    int end = names.indexOf(',', from);
    if (end < 0) end = names.length();
    const String name = from <= (int)names.length() ? names.substring(from, end) : String();
    favSet(ch, i, name.length() ? paramByName(name.c_str()) : -1);
    from = end + 1;
  }
}

size_t favMessage(int ch, uint8_t *to) {
  start();
  to[0] = MSG_FAVS;
  to[1] = ch;
  for (int i = 0; i < FAVS; i++) {
    to[2 + i] = favParam(ch, i);
    to[2 + FAVS + i] = okChannel(ch) && set[ch][i] != NONE;
  }
  return FAV_MESSAGE;
}
