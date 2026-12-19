// Every GPIO the firmware uses, in one place. The drivers read their pins from here, and the
// page's Pins tab is drawn from the same table.
#pragma once

// The MAX7219 4-in-1 dot matrix (32 x 8). VCC to 3V3, not 5V: at 5 V the chips do not read the
// ESP's 3.3 V clock cleanly (only the chip nearest DIN showed the right picture), GND to GND.
const int PIN_MATRIX_DIN = 13, PIN_MATRIX_CS = 14, PIN_MATRIX_CLK = 21;
