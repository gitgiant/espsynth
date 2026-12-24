// Live FX played with keys and a knob (the sound: src/engine/livefx.h). The e-ink board's number pad (blepad.cpp) and
// every page's Live FX window work this one state, so what one holds the other shows. An effect's key plays it while it
// is down. Keep: what is held stays on; again, with nothing held: off. Three combos: pressed with effects held it keeps
// them, with their settings; held later it plays them. Any task.
#pragma once
#include <Arduino.h>
#include "src/engine/livefx.h"

enum FxHand : uint8_t { FX_PAD, FX_PAGE, FX_HANDS };   // who holds the keys
const int FX_COMBOS = 3;
struct FxState {
  bool mode, open;                     // the number pad is in FX mode; a page has its window open
  uint16_t active, kept;               // the effects that are held, kept or in a combo that is held; those kept
  uint8_t combos, comboDown;           // which are not empty; which are held
  int8_t target;                       // LiveFx::MIX or a channel
  int8_t focus;                        // the effect that the knob works, or -1: the DJ filter
  int8_t dj;                           // -100..100
  uint8_t djRes;
  uint8_t character[LiveFx::COUNT], amount[LiveFx::COUNT];
};
void fxMode(bool on);                  // the pad's. Off: every effect ends, and the DJ filter goes back to the middle
void fxOpen(bool on);                  // a page's window
void fxKey(FxHand hand, int fx, bool down);
void fxKeep();
bool fxCombo(FxHand hand, int i, bool down);   // true: it has just been saved
void fxRelease(FxHand hand);           // all its keys are up (it has gone)
void fxClear();                         // nothing kept on, and the DJ filter in the middle
void fxTurn(int by, bool pressed);     // the knob: the effect's character, pressed how much of it
void fxKnobPress();                    // tapped, with no effect on: the DJ filter back to the middle
void fxTarget(int by);                 // the whole mix, then channels 1 to 8
void fxPut(int what, int fx, int value);       // from a page: 0 character, 1 amount, 2 DJ filter, 3 its resonance, 4 target (0 the mix)
FxState fxState();
uint16_t fxComboMask(int i);           // the effects of a saved combo
uint16_t fxNotByPad();                 // on, but not by the number pad's keys: kept, or held on a page
String fxText(int fx, int character);  // "1/16", "2 bars", "Dark 60 %"
String fxDjText(int at);
String fxTargetText(int target);
String fxNames();                      // for the page: a line for each effect, "name\tchoice|choice..."

// The settings, for Setup > Live FX and the page (extras.cpp).
enum FxSetting : uint8_t { FXS_QUANTIZE, FXS_GLIDE, FXS_BUILD, FXS_TAPE, FXS_FRESH, FX_SETTINGS };
const char *fxSettingName(int s);
int fxSettingMost(int s);
int fxSettingGet(int s);
void fxSettingSet(int s, int v);
String fxSettingText(int s, int v);

void fxpadStart();                     // before the audio
void fxpadLoop();                      // from loop(): keeps the settings over a restart (NVS)
