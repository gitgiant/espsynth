// The full synth on the CrowPanel: pins, in place of the synth's pins.h. Only its 2x10 header is
// free (3, 8, 9, 14-21, 38); 1, 2, 4-7, 10-13, 39, 40, 42 and 45-48 are its keys, panel and SD card.
#pragma once
#include <Arduino.h>
const int PIN_DAC_BCK = 15, PIN_DAC_LCK = 16, PIN_DAC_DIN = 17, PIN_DAC_XSMT = 18;
const int PIN_AMP_BCLK = -1, PIN_AMP_LRC = -1, PIN_AMP_DIN = -1;   // none of these here
const int PIN_MATRIX_DIN = -1, PIN_MATRIX_CS = -1, PIN_MATRIX_CLK = -1;
const int PIN_OLED_SDA = -1, PIN_OLED_SCL = -1, PIN_TERM_TX = -1, PIN_TERM_RX = -1;
struct KnobPins { int high, wiper, low; };
const KnobPins KNOB_PINS[] = {{-1, 3, -1}, {-1, 8, -1}, {-1, 9, -1}};
const int KNOB_COUNT = sizeof(KNOB_PINS) / sizeof(KNOB_PINS[0]);
const int PIN_SEG_CLK = -1;
const int PIN_SEG_DIO[] = {-1};
const int SEG_COUNT = 1;
String pinsJson();
