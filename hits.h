// The sounds from the SD card that a drum kit's pads play (Engine::setHit): each pad has the name of a WAV file under
// /samples, without that and without ".wav" ("Retro Drums/Roland TR-808/808 Kick 01"), or none. The names belong to the
// song or patch; the sounds are read into PSRAM one after another whenever the names change. A pad whose file is not
// there (no card, the older board) plays what its slot says.
#pragma once
#include <Arduino.h>
#include "src/engine/engine.h"

const int HIT_NAME = 72, HITS_TEXT = Engine::KIT_PADS * HIT_NAME;   // the longest name, with its end; a channel's as text

const char *hitName(int channel, int pad);                       // "": none
void hitSet(int channel, int pad, const char *name, size_t len);
void hitsSet(int channel, const char *text, size_t len);         // all 16, '\n' between them; those left out: none
size_t hitsText(int channel, char *to);                          // the same way round, 0 if there are none. to: HITS_TEXT
void hitsLoop();
