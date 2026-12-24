// The e-ink terminal on the same chip as its host: the link is two buffers in memory, no cable.
#pragma once
#include <Arduino.h>
Stream &panelHereStart();   // starts the terminal's task; returns the host's end of the link
bool panelFlipped();         // the picture is turned by 180 degrees, for a panel mounted the other way up
void panelFlip(bool on);     // kept over a restart
void panelLoad(int &cpu, uint32_t &dropouts);   // the audio core's load in % over about a second; buffers that came late since the start
bool panelDark();            // white on black
void panelSetDark(bool on);  // kept over a restart
bool panelTrails();          // old pictures shine through: full refreshes are rare
void panelSetTrails(bool on);   // kept over a restart; off wipes the screen
