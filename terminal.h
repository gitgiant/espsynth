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

// Control mode (control.h) works the panel and the synth through these, as the terminal's page.
// Without a terminal linked the panel calls do nothing and the rest still works.
int terminalChannel();                    // the channel the terminal (and Control mode) is on
void terminalSetChannel(int ch);
void terminalShowFavs(bool on);           // the Favourites grid, or (false) the home page
void terminalSelectFav(int place);        // the grid's selected cell (favs.h places)
void terminalMenu();                      // the menu tree
bool terminalInMenu();                    // a menu or list is open (not home, not the grid)
void terminalKey(const char *key);        // as one of the panel's keys: up, down, ok, back, menu
int terminalCursorParam();                // the parameter under the menu's cursor, or -1
void terminalNote(const String &text);    // a few seconds in the title bar
float terminalFraction(int param);        // where the channel's value is along its range, 0..1
void terminalNudge(int param, int clicks);// the channel's value, by steps as the panel's dial counts them
int terminalSteps(int param);             // how many steps that is from one end to the other
void terminalReset(int param);            // the channel's value back to its default
bool terminalEditing();                   // a menu's value is being turned (the dial changes it)
void terminalPlayStop();
void terminalRecord();
void terminalRecordHeld(bool down);   // the same as a key that can be held: Recorder::press()
void terminalHistory(uint8_t what);      // MSG_HISTORY's: 0 undo or do again, 1 back, 2 forward, 3 keep what was played
void terminalTake(int number);           // a take has its first note
void terminalUndone(bool undone);        // or done again: said on the panel
void terminalSongMode();                  // what Play plays: the pattern or the song
bool terminalSongModeOn();
bool terminalRecordOn();
void terminalPreset(int by);              // the next (1) or previous (-1) preset, then saved patches
bool terminalPresetUndo();                // the sound from before the browsing back; false if none
void terminalBrowseEnd();                 // keep what was browsed to
bool terminalBrowsing();
