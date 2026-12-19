// MIDI in: a USB MIDI controller plugged into the native USB port (the board is the USB host,
// see usb_midi_host.h) and raw MIDI bytes on the COM port at 115200 baud (see midi_bridge.py).
#pragma once

void midiStart();
void midiLoop();
