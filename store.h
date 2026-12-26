// Saving to the board's flash (LittleFS): patches, and the current settings of the whole
// synth so that they survive a restart.
//
//   /patches/<name>.txt   one channel's patch and its insert effects and sends: a line
//                         "name=value" per parameter (not level, pan, mute or solo)
//   /state.txt            every parameter of every channel that is not at its default,
//                         written by itself a few seconds after the last change, once
//                         nothing is sounding
//   /song.bin             the sequencer's patterns (binary, see store.cpp), saved the same way,
//                         and only while the transport is stopped
//   /rescue.sav           on the SD card: the open song, within 10 s of a change that /song.bin still waits for
//   /songs/<name>.sng     (here, or on the e-ink board's SD card) a named song: the patterns, playlist and automations as in /song.bin,
//                         then every setting (tempo, each channel's patch and mixer)
//   /midimap.txt          the MIDI mappings (midimap.cpp), saved like /state.txt
//
// Parameters are stored by name, so files keep working when parameters are added or reordered.
#pragma once
#include <Arduino.h>
#include <functional>
#include <vector>

void storeStart();                              // mount the file system and load /state.txt
void storeLoop();                               // saves the settings when they have changed
void storeHold(bool on);                        // on: the settings are another synth's for now (ensemblelink.h) and are not saved
bool storeNameOk(const String &name);           // 1-24 of: letters, digits, space, - and _
bool storeSavePatch(int channel, const String &name);
bool storeLoadPatch(int channel, const String &name);
bool storeInPatch(int param);                     // a patch (a file or a preset) sets it
void storeSignature(int &beats, bool &eighths);   // the time signature the parameters ask for
bool storeDeletePatch(const String &name);
String storeListPatches();                      // names separated by '\n', sorted
String storeListSongs();                         // the same, for songs

struct SongInfo { int notes = 0, clips = 0, autos = 0, vote = 0; bool settings = false; size_t size = 0; };   // size: without the vote, which comes last
bool storeSongSave(const String &name);         // the current song and settings, as /songs/<name>.sng
bool storeSongLoad(const String &name, SongInfo &info);   // replaces the song and every setting
bool storeSongDelete(const String &name);
void storeSongNew();                            // empties the patterns, playlist and automations (sounds stay)
const String &storeSongName();                  // the song last saved or loaded, "" after New
bool storeSongChanged();                        // it is not as it was then (looked at about once a second; not while it plays, but for its notes)
int storeSongVote();                             // the open song's vote: 1 up, -1 down, 0 none
bool storeSongSetVote(int vote);                 // false: the song has no name yet. By itself in the saved song's file, whatever else of the open song is not saved: once it is silent, or before another is opened
// For downloads and uploads: a saved song's file (or with "" the current song, built now), and a file
// from the PC, checked and saved under a name. Patches the same way (text files).
bool storeSongFile(const String &name, std::vector<uint8_t> &data);
bool storeSongPut(const String &name, const uint8_t *data, size_t len);
bool storePatchText(const String &name, String &text);
bool storePatchPut(const String &name, const String &text);
// A small text file (at most 16 KB), read whole, and written whole (through tmpPath, the sound faded).
bool storeReadText(const String &path, String &text);
bool storeBigRead(const String &path, std::vector<uint8_t> &data, size_t max);   // from flash, or else the SD card
bool storeBigWrite(const char *path, const uint8_t *data, size_t len);           // to flash if it leaves room there, or else the card
typedef std::function<bool(const uint8_t *data, size_t len, size_t size)> StorePart;   // size: the whole file's. false: stop
bool storeBigSend(const String &path, const StorePart &part);                     // read in parts, from flash, or else the card
bool storeCardWrite(const char *path, const uint8_t *data, size_t len);          // to the card, or else flash: for what the synth can do without
String storeFiles();                             // "USED TOTAL CARD", then "SIZE PATH" for each file in flash
const char *storeSongToCard(const String &name);   // out of flash; nullptr, or why not
bool storeWriteText(const char *path, const char *tmpPath, const String &text);
