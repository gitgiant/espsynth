// The one-board test's pins, in place of the synth's pins.h (audio.cpp takes them from here).
// Only the CrowPanel's 2x10 header: 3, 8, 9 stay free for knobs, 19 and 20 for the USB host.
#pragma once
const int PIN_DAC_BCK = 15, PIN_DAC_LCK = 16, PIN_DAC_DIN = 17;   // as on the synth
const int PIN_DAC_XSMT = 18;                                      // soft mute (12 on the synth: here the panel's clock)
const int PIN_AMP_BCLK = -1, PIN_AMP_LRC = -1, PIN_AMP_DIN = -1;  // no speaker: the second I2S runs, on no pins
// Left over on the header: 14, 21, 38.
