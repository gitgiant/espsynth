// Away from home: a second Wi-Fi network (a phone's hotspot) and, on the e-ink board, the newest firmware fetched by the
// synth itself from a private GitHub repo, where build.sh puts every build (tools/publish.py). Both are set in the
// page's Setup, "Away from home", and kept in flash. For loop() only.
#pragma once
#include <Arduino.h>
#include "board.h"

const String &secondNetwork();    // its name, "" for none
const String &secondPassword();
class WebServer;
void newBuildWeb(WebServer &http);   // /away
#if BOARD_PANEL
void newBuildGet();               // look for a newer build and load it: the synth restarts
String newBuildVersion();         // for the menu: the build it runs, or how far the next one is
String newBuildWifi();            // the network it is on, and its address there
#endif
void newBuildLoop();
