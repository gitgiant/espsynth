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
// The 2.42" SSD1309 OLED (128 x 64, I2C, 4 pins). VCC to 3V3, GND to GND.
const int PIN_OLED_SDA = 8, PIN_OLED_SCL = 6;

// Knobs: red, blue (wiper), yellow. Red goes to 3V3 and yellow to GND on shared wires (-1 here);
// a GPIO number there instead makes the firmware power that leg, for a plug sat straight on the
// header. The wiper must be on GPIO 1-10 (the analog inputs that work with Wi-Fi on).
struct KnobPins { int high, wiper, low; };
const KnobPins KNOB_PINS[] = {
  {-1, 2, -1},    // knob 1
  {-1, 3, -1},    // knob 2
  {-1, 5, -1},    // knob 3
  {-1, 10, -1},   // knob 4
  {-1, 7, -1},    // knob 5
};
const int KNOB_COUNT = sizeof(KNOB_PINS) / sizeof(KNOB_PINS[0]);

// The e-ink terminal's cable (terminal.h): TX to its RX, RX to its TX, and ground.
const int PIN_TERM_TX = 38, PIN_TERM_RX = 9;

// Number displays: five TM1637 4-digit modules, one above each knob. VCC to 3V3 (not 5V), GND to
// GND. They share one clock wire; each has its own data wire (display 1 first).
const int PIN_SEG_CLK = 42;
const int PIN_SEG_DIO[] = {11, 18, 47, 1, 4};
const int SEG_COUNT = sizeof(PIN_SEG_DIO) / sizeof(PIN_SEG_DIO[0]);

// The pin table as JSON for the Pins tab: every header pin, what is on it and its state now.
String pinsJson();
