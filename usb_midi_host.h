// USB MIDI host: the board's native "USB" port takes a USB MIDI controller (a keyboard, the
// Keychron K0 Max number pad with its MIDI firmware, ...) plugged straight into it.
// The port must put 5 V out for a controller that has no power of its own.
#pragma once
#include <stdint.h>

// Starts the host. `onMessage` gets each channel message (status and two data bytes) as it
// arrives, on the host's own task. Plugging in and pulling out are handled and logged on serial.
// What is plugged in now, in words ("MIDI device 3434:0b10", "Nothing plugged in", ...).
const char *usbMidiHostState();
void usbMidiHostStart(void (*onMessage)(uint8_t status, uint8_t d1, uint8_t d2));
