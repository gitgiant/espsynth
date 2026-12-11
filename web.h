// The web page (port 80), its WebSocket (port 81) and firmware updates over Wi-Fi.
#pragma once
#include <stdint.h>
#include "src/engine/rec.h"

extern Recorder recorder;   // recording (web.cpp passes what it changes on to the pages)
int64_t webNow();           // esp_timer microseconds

void webStart();
void webLoop();
// Tell open pages that a parameter changed. `exceptClient` is the page that made the change.
void webSendParam(int channel, int id, float value, int exceptClient = -1);

// Called by web_files.cpp (songs and patches as files over HTTP).
class WebServer;
void webFilesStart(WebServer &http);
void webSendLists();                            // the patch and song lists, to every page
void webSendSampleList();                       // the sample slots and imported tables, to every page

// MIDI mappings (midimap.h).
bool webLearning();                             // a page is waiting to hear a control (MSG_MIDI_LEARN)
// A control was heard: to the page learning (`learning`), or to every page so that the mapped
// controls blink (at most every 80 ms for each control).
void webMidiHeard(uint8_t src, uint8_t num, int midiCh, uint8_t value, bool learning);
// An action (midimap.h ACT_*) for the page last used; with no page open the board plays, stops
// and records by itself.
void webMidiAction(uint8_t action, uint8_t ch, uint8_t value);
