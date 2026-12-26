// The e-ink terminal's SD card as the Sampler's library. The terminal only serves files
// (eink/src/files/files.h, link channel 1); this end decides what they are: WAV files under
// /samples (and its folders), browsed from the terminal's menus (terminal.cpp), loaded into one
// of the 16 slots (which stay in the synth's flash, as an upload from a page does), and a slot's
// sound saved back to /samples as a WAV file.
//
// One job at a time, a part of a file at a time from the main loop, so the synth never waits for
// the terminal. A file is read whole into PSRAM before it is decoded, so it must fit there.
#pragma once
#include <Arduino.h>
class WebServer;

const char *const CARD_ROOT = "/samples";
const int CARD_MAX_ENTRIES = 4000;               // in a folder; the rest are not shown

void cardFromTerminal(const uint8_t *msg, size_t len);   // a frame on channel 1
void cardLoop();
void cardStart(WebServer &http);                 // the card over HTTP, see card.cpp
void cardStop();                                          // the terminal went away: drop the job
bool cardBusy();
// Each starts a job; false if one is running. What comes of it is told to terminal.cpp below.
bool cardList(const String &dir);                // the folders and WAV files in dir, sorted
// The last listing told to terminalCardListed (kept in PSRAM, whatever its length).
int cardEntries();
const char *cardEntry(int i, bool *folder);
bool cardLoad(const String &path, int slot);     // a WAV file into slot 0-15
bool cardRead(const String &path, size_t most, void (*got)(uint8_t *file, size_t len));   // the first `most` bytes of a file, which `got` frees; nullptr: could not. false: busy
bool cardSave(int slot);                         // slot 0-15 to /samples/<its name>.wav

// In terminal.cpp:
void terminalCardSend(const uint8_t *msg, size_t len);                // to the terminal, channel 1
void terminalCardListed(const String &dir, const char *why);        // see cardEntries
void terminalCardNote(const String &text);                            // how a load or save goes
