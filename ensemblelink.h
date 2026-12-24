// Ensemble mode over Wi-Fi (src/engine/ensemble.h): the e-ink synth is the host, any other board a guest that plays
// some of its channels. The parameter ensOn switches it, on each; ensCh says which channels go.
#pragma once
#include <Arduino.h>

void ensembleLinkLoop();        // from loop(), after Wi-Fi was started: starts it once it is wanted
String ensembleLinkState();     // for the settings
String ensembleLinkText();      // for /link: that, and a line of figures
