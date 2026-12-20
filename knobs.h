#pragma once
// Knobs (potentiometers) wired to the board. Each one arrives as a MIDI controller on MIDI
// channel 16 (CC 20 for the first knob, 21 for the next...), so MIDI learn maps it like any other.
const int KNOB_MIDI_CH = 15, KNOB_FIRST_CC = 20;   // MIDI channel 16: reaches the mappings only
void knobsStart();
bool knobPresent(int i);   // knob i (from 0) was found plugged in
int knobValue(int i);    // where knob i stands, 0..127 (what it last sent), or -1 if it is not there
void knobsLoop();   // call from loop(); reads each knob about 100 times a second
