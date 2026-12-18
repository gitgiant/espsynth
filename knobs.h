#pragma once
// Knobs (potentiometers) wired to the board. Each one arrives as a MIDI controller on MIDI
// channel 16 (CC 20 for the first knob, 21 for the next...), so MIDI learn maps it like any other.
void knobsStart();
void knobsLoop();   // call from loop(); reads each knob about 100 times a second
