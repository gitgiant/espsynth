// Favourites: nine settings a channel keeps at hand, one under each of the number pad's pads 1-9
// in Control mode (control.h), on the e-ink panel's grid and on the page's Favourites row. A place
// left empty shows a default chosen by the channel's engine (Voice: Mode), so a channel always has
// nine. They belong to the channel's patch: patch files, songs and the settings file keep them.
#pragma once
#include <Arduino.h>

const int FAVS = 9;   // place i is pad i + 1: 0-2 the bottom row, 6-8 the top

int favParam(int ch, int place);          // the parameter shown there: the one set, or the default
bool favSet(int ch, int place, int param);// param -1 empties the place; false if nothing changed
void favClear(int ch);                    // every place back to the defaults
uint32_t favChanges();                    // counts changes, for saving

// The patch text's line, "fav=cutoff,,attack,...": parameter names, empty where none is set. ""
// when none is set. favFromLine takes what comes after "=".
String favLine(int ch);
void favFromLine(int ch, const String &names);

// MSG_FAVS (board -> page): channel, the nine parameters shown, then nine flags (1: set by the
// user, 0: the engine's default).
const size_t FAV_MESSAGE = 2 + 2 * FAVS;
size_t favMessage(int ch, uint8_t *to);
