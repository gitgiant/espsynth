// The settings that only the e-ink board has: how the numpad's chords and scales behave, its key lights, and the
// panel's looks. One list, which the panel's menus (tabs.inc) and the web page (MSG_EXTRAS) both work from. They are
// kept over a restart by whoever has them (k0_ble.cpp, panel_here.cpp). Empty on the other board. For loop() only.
#pragma once
#include <Arduino.h>

enum : uint8_t { EXTRA_PARTNER, EXTRA_KEY_CHANGE, EXTRA_SMOOTH, EXTRA_MORPH, EXTRA_MORPH_KEYS, EXTRA_SLIDE, EXTRA_WALLPAPER, EXTRA_KEYS, EXTRA_TIMING, EXTRA_DARK, EXTRA_FLIP, EXTRA_TALL, EXTRA_LIGHTS_ON, EXTRA_GUARD,
                 EXTRA_FX /* Live FX: one for each FxSetting (fxpad.h) */,
                 EXTRA_MKEYS = EXTRA_FX + 5 /* what the keys do (mkeys.h): 15 of them, seven gestures each */,
                 EXTRA_LIGHTS = EXTRA_MKEYS + 105 /* and one for each row of lights */ };
int extraCount();
const char *extraGroup(int i);   // where the page puts it: Scale, Chords, Screen, Buttons or Key lights
String extraName(int i);
int extraMost(int i);            // its values are 0..this
int extraGet(int i);
void extraSet(int i, int v);
String extraText(int i, int v);
String extraNames();             // for the page: a line each, "group\tname\tchoice|choice..."; "=5": the choices of five rows before
const int EXTRA_MESSAGE = 320;
size_t extraState(uint8_t *to);  // MSG_EXTRAS after its first byte, under EXTRA_MESSAGE: the battery, the count, the values, the chords' names
