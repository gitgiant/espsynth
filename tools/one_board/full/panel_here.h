// The e-ink terminal on the same chip as its host: the link is two buffers in memory, no cable.
#pragma once
#include <Arduino.h>
Stream &panelHereStart();   // starts the terminal's task; returns the host's end of the link
