// MIDI in: the native USB port (the board shows up as "ESP32 Synth") and raw MIDI bytes
// on the COM port at 115200 baud (see midi_bridge.py).
#pragma once

void midiStart();
void midiLoop();
