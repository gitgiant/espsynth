// The matrix synth shows what the e-ink synth plays (docs/MATRIX.md). Over Wi-Fi, UDP: the matrix synth calls out on
// the network every 2 seconds, and while it does the e-ink synth sends it a frame 40 times a second
// (src/display/vizlink.h). The e-ink synth has the sending end
// (the host), the older board the receiving one (the listener). The parameter linkOn switches either off.
#pragma once
#include <Arduino.h>
#include "src/display/viz.h"

void matrixLinkStart();         // after Wi-Fi was started
String matrixLinkState();       // for the settings: this board's role, and whether the other synth is there
String matrixLinkText();        // for /link: that, and a line of figures
// The receiving end, for display.cpp. want: whether frames are asked for, of which source (-1: the mix), with the Steps
// grid or not. read: false when none came for 2 seconds.
void matrixLinkWant(bool on, int source, bool grid);
bool matrixLinkRead(VizData &d, float &tempo);
