// Control mode: the number pad (k0.h) in host mode works the synth and the e-ink panel instead of
// playing notes, so neither a laptop nor the web page is needed. Fn + knob press on the numpad
// switches between Play and Control (the numpad keeps the mode; this follows it).
//
// The keys (PLAN.md, "Control mode"):
//   Esc back (and undoes a preset browse)  Del preset -   Tab the menu / the grid   Backspace preset +
//   M1 channel -   Num play / stop   / Record   * pattern or song   - tempo -
//   M2 channel +   pads 7 8 9                                       + tempo +
//   M3 mute        pads 4 5 6
//   M4 solo        pads 1 2 3                                       Enter OK (in the menu)
//   Fn             0 held: fine steps          . the value back to its default
// The pads pick a favourite (favs.h), which the knob turns. In the menu the knob moves and turns
// as the panel's dial does, and holding a pad for a second puts the parameter under the cursor
// in that pad's place. The lights show what each key does and how things stand.
#pragma once
#include <Arduino.h>

void controlLoop();                        // from webLoop, after k0Loop
bool controlActive();
void controlKey(uint8_t key, bool down);   // from k0.cpp: the numpad's slot numbers (k0.h)
void controlKnob(bool clockwise);
void controlFavPicked(int place);          // the panel's own press moved the grid's selection
void controlChannelPicked(int ch);         // the panel's channel was changed there
