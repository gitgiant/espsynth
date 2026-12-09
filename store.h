// Saving to the board's flash (LittleFS): patches, and the current settings of the whole
// synth so that they survive a restart.
//
//   /patches/<name>.txt   one channel's patch: a line "name=value" per patch parameter
//   /state.txt            every parameter of every channel that is not at its default,
//                         written by itself a few seconds after the last change, once
//                         nothing is sounding
//   /song.bin             the sequencer's patterns (binary, see store.cpp), saved the same way,
//                         and only while the transport is stopped
//
// Parameters are stored by name, so files keep working when parameters are added or reordered.
#pragma once
#include <Arduino.h>

void storeStart();                              // mount the file system and load /state.txt
void storeLoop();                               // saves the settings when they have changed
bool storeNameOk(const String &name);           // 1-24 of: letters, digits, space, - and _
bool storeSavePatch(int channel, const String &name);
bool storeLoadPatch(int channel, const String &name);
bool storeDeletePatch(const String &name);
String storeListPatches();                      // names separated by '\n', sorted
