// Away from home: a second Wi-Fi network (a phone's hotspot; the page's Setup, "Away from home", sets it) and, on the e-ink
// board, new songs and the newest firmware, fetched by the synth itself from this repo's builds branch (tools/publish.py). Anyone can
// read that, so those builds have no passwords in them: the synth keeps its own in flash, from the last build with a
// secrets.h that ran on it, which is one loaded by cable or over the home Wi-Fi. For loop() only.
#pragma once
#include <Arduino.h>
#include "board.h"

const String &homeNetwork();      // their names, "" for none
const String &homePassword();
const String &secondNetwork();
const String &secondPassword();
const String &updatePassword();   // for /update; "": off
class WebServer;
void newBuildWeb(WebServer &http);   // /away
#if BOARD_PANEL
void newBuildGet();               // look for new songs, then for a newer build and load that: the synth restarts
String newBuildVersion();         // for the menu: the build it runs, or how far the next one is
String newBuildWifi();            // the network it is on, and its address there
#endif
void newBuildLoop();
