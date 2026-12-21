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
#include <vector>

struct CardEntry {
  String name;
  bool folder;
  uint32_t size;
};

const char *const CARD_ROOT = "/samples";

void cardFromTerminal(const uint8_t *msg, size_t len);   // a frame on channel 1
void cardLoop();
void cardStop();                                          // the terminal went away: drop the job
bool cardBusy();
// Each starts a job; false if one is running. What comes of it is told to terminal.cpp below.
bool cardList(const String &dir);                // the folders and WAV files in dir, sorted
bool cardLoad(const String &path, int slot);     // a WAV file into slot 0-15
bool cardSave(int slot);                         // slot 0-15 to /samples/<its name>.wav

// In terminal.cpp:
void terminalCardSend(const uint8_t *msg, size_t len);                // to the terminal, channel 1
void terminalCardListed(const String &dir, const std::vector<CardEntry> &entries, const char *why);
void terminalCardNote(const String &text);                            // how a load or save goes
