// What the number keys of the numpad play when it sends plain key presses (Bluetooth): single notes, or the
// numpad's own chord mode, by its firmware's engine (engine.c, copied in by build.sh). No Arduino in here:
// padplay_test.cpp runs it on a computer. Not for two tasks at once: blepad.cpp holds a lock.
#pragma once
#include <stdint.h>

void padBegin();
// The keys that are down now (USB key codes, 0 = none). channel: 0-7. home: the home screen is open, so Esc and
// Enter shape chords instead of working the menu.
void padKeys(const uint8_t *now, uint8_t channel, bool home, uint32_t ms);
void padTick(uint32_t ms);        // often: + held switches between notes and chords
void padRelease();                // the numpad has gone: everything off
bool padChords();
void padText(char *to, int size); // for the panel: the mode, the root, what shapes the chord, the last notes
void padSend(uint8_t a, uint8_t b, uint8_t c);   // provided by blepad.cpp (or the test): a MIDI message
