// Every GPIO the firmware uses, in one place. The drivers take their pins from here, and the
// page's Pins tab is drawn from the same table (pins.cpp serves it at /pins).
// The board follows the ESP32-S3-DevKitC-1 layout.
#pragma once
#include <Arduino.h>

// Line out: PCM5102A DAC. VIN to 3V3 (not 5V), GND, SCK to GND; FLT, DEMP, FMT pads soldered low.
const int PIN_DAC_BCK = 15, PIN_DAC_LCK = 16, PIN_DAC_DIN = 17;
const int PIN_DAC_XSMT = 12;   // soft mute, low = muted: keep this wire
// Speaker: MAX98357A amp (not wired yet). Power 3V3, GND.
const int PIN_AMP_BCLK = 41, PIN_AMP_LRC = 40, PIN_AMP_DIN = 39;
// The MAX7219 4-in-1 dot matrix (32 x 8). VCC to 3V3, not 5V: at 5 V the chips do not read the
// ESP's 3.3 V clock cleanly (only the chip nearest DIN showed the right picture). GND to GND.
const int PIN_MATRIX_DIN = 13, PIN_MATRIX_CS = 14, PIN_MATRIX_CLK = 21;

// Knobs: red, blue (wiper), yellow, as the plug sits on the header. -1: a jumper wire to 3V3 / GND.
// The wiper must be on GPIO 1-10 (the analog inputs that work with Wi-Fi on).
struct KnobPins { int high, wiper, low; };
const KnobPins KNOB_PINS[] = {
  {1, 2, 42},     // knob 1
  {8, 3, 46},     // knob 2 (GPIO 18 is left empty: the plug's tabs need room beside the DAC on 15-17)
  {4, 5, 6},      // knob 3
  {9, 10, 11},    // knob 4 (not fitted)
  {-1, 7, -1},    // knob 5 (not fitted): on jumper wires, red -> 3V3, blue -> GPIO 7, yellow -> GND
};
const int KNOB_COUNT = sizeof(KNOB_PINS) / sizeof(KNOB_PINS[0]);

// The pin table as JSON for the Pins tab: every header pin, what is on it and its state now.
String pinsJson();
