// The e-ink board's menus: the synth's end of the link to the panel (the eink repo, a submodule at eink/;
// the messages are in eink/src/ui/ui.h, the frames in eink/src/link/link.h), which runs on this same chip
// (panel_here.cpp). It describes the synth's menus to the panel, and is one more page to web.cpp: what the
// user changes goes in as a page's message, what changes comes back here. The older board has none.
#pragma once
#include <Arduino.h>
#include "board.h"

#if BOARD_PANEL
void terminalStart();
void terminalLoop();
void terminalFromSynth(const uint8_t *msg, size_t len);   // a message every page gets (protocol.h)

// The numpad (blepad.cpp) works the panel and the synth through these.
int terminalChannel();                    // the channel the panel is on
void terminalSetChannel(int ch);
void terminalKey(const char *key);        // as one of the panel's keys: up, down, ok, back, menu
int terminalCursorParam();                // the parameter under the menu's cursor, or -1
String channelName(int ch);               // "Channel 1"; the player's own is "Jam"
void terminalNote(const String &text);    // a few seconds in the title bar
void terminalNudge(int param, int clicks);// the channel's value, by steps as the panel's dial counts them
void terminalAssign(bool on, bool held);  // a wired knob turned now gets the setting on the screen: while held, or else for 10 s
bool terminalKnob(int i, int value);      // wired knob i was turned: true if it is waited for, and moves nothing yet
int terminalSteps(int param);             // how many steps that is from one end to the other
bool terminalEditing();                   // a menu's value is being turned (the dial changes it)
void terminalPlayStop();
void terminalRecord();
void terminalRecordHeld(bool down);   // the same as a key that can be held: Recorder::press()
void terminalHistory(uint8_t what);      // MSG_HISTORY's: 0 undo or do again, 1 back, 2 forward, 3 keep what was played
void terminalSkip(int by);               // a playlist's next song (1) or the one before (-1)
void terminalVote(int vote);             // for the open song: 1 up, -1 down; the same again takes it back
void terminalTake(int number);           // a take has its first note
void terminalUndone(bool undone);        // or done again: said on the panel
bool terminalSongModeOn();
void terminalOwnSpot(int ch, int pattern);   // where the player starts in a song that has opened (web.cpp); pattern -1: stays
void terminalSongOpened(bool song);       // play now plays its timeline, or the pattern where that is empty
bool terminalRecordOn();
void terminalPreset(int by);              // the next (1) or previous (-1) preset, then saved patches
#else
inline void terminalStart() {}
inline void terminalLoop() {}
inline void terminalFromSynth(const uint8_t *, size_t) {}
inline void terminalNote(const String &) {}
inline bool terminalKnob(int, int) { return false; }
inline void terminalSongOpened(bool) {}
inline void terminalOwnSpot(int, int) {}
inline void terminalTake(int) {}
inline void terminalUndone(bool) {}
#endif
