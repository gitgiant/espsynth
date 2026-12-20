// The displays: LED matrices and the like that show the sound. The task, the list of outputs and
// their settings live here; the drawing is in src/display/ (VizData, effects, drivers).
//
// Adding a display: a driver in src/display/, a class like display.cpp's MatrixOutput that
// draws to it, an entry in OUTPUTS, its pins in pins.h, and its settings as "dsp" parameters
// in param_list.h (one group per display: the page builds its Display tab from them).
// Each output analyses the sound it shows itself (VizData), so displays can show different
// sources; the engine taps one channel at a time, so all of them share that one channel.
#pragma once
#include <Arduino.h>

void displayStart();
String displayStateText();   // for the Pins tab: what the LED matrix is doing
String displaySegStateText();   // and the number displays
