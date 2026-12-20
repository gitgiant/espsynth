// The e-ink terminal's host: the synth's end of the link to a generic menu terminal (the eink
// repo, a submodule at eink/; the messages are in eink/src/ui/ui.h, the frames in
// eink/src/link/link.h). It describes the synth's menus to the terminal, and is one more page
// to web.cpp: what the user changes goes in as a page's message, what changes comes back here.
// Reached over the wire (PIN_TERM_TX, PIN_TERM_RX) or, for development, TCP port 82.
#pragma once
#include <Arduino.h>

void terminalStart();
void terminalLoop();
void terminalFromSynth(const uint8_t *msg, size_t len);   // a message every page gets (protocol.h)
String terminalStateText();                               // for the Pins tab
