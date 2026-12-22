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
String displayOledStateText();   // the OLED
void displayOledDemo();          // half a minute of moving pictures on it, to judge how smooth it is
void displayOledKhz(int khz);    // its bus speed (100..800), until the next start
void displayOledFps(int fps);    // its most pictures a second (10..60), until the next start
String displaySegStateText();   // and the number displays
