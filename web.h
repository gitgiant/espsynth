// The web page (port 80), its WebSocket (port 81) and firmware updates over Wi-Fi.
#pragma once
#include <stdint.h>
#include "src/engine/rec.h"

#include "src/engine/history.h"
extern History history;     // the song's undo
extern Recorder recorder;   // recording (web.cpp passes what it changes on to the pages)

void webStart();
void webLoop();
// Tell open pages that a parameter changed. `exceptClient` is the page that made the change.
void webSendParam(int channel, int id, float value, int exceptClient = -1);

// Called by web_files.cpp (songs and patches as files over HTTP).
class WebServer;
void webFilesStart(WebServer &http);
void webSendLists();                            // the patch and song lists, to every page
void webSendSampleList();                       // the sample slots and imported tables, to every page

// The e-ink terminal (terminal.cpp) is one more page, reached without a WebSocket.
void webTerminalOpen(bool open);                // open: it gets what every page gets (terminalFromSynth)
void webTerminalMessage(uint8_t *p, size_t len);   // a message from it, as a page would send (protocol.h)
// The sequencer as of the last meter (about 10 a second), for Control mode (control.h).
bool webPlaying();
uint8_t webRecFlags();   // as in MSG_PLAYHEAD: 1 Record on, 2 counting in, 4 recording
int32_t webBeat();       // the beat playing, counted from the start of the pattern or song; -1 stopped

// Play (from the start: the pattern or the song, whichever played last) or stop, as a page would;
// for the MIDI clock (midi.cpp). No count-in.
void webTransport(bool play);

// MIDI mappings (midimap.h).
bool webLearning();                             // a page is waiting to hear a control (MSG_MIDI_LEARN)
// A control was heard: to the page learning (`learning`), or to every page so that the mapped
// controls blink (at most every 80 ms for each control).
void webMidiHeard(uint8_t src, uint8_t num, int midiCh, uint8_t value, bool learning);
// An action (midimap.h ACT_*) for the page last used; with no page open the board plays, stops
// and records by itself.
void webMidiAction(uint8_t action, uint8_t ch, uint8_t value);
