// A sliced sound's cuts for a screen, and its slices laid out as notes. Both boards; from loop() only.
#pragma once
#include <Arduino.h>
class WebServer;
// Writes the slices of a channel's sound as notes, each where it is in the sound, over and over to the pattern's end.
// Into `pattern`, or if the channel has notes there already, into the first empty one: `pattern` says which it was.
// Returns what to tell the user; `ok`: whether there are notes now.
String slicesToNotes(int ch, int &pattern, bool &ok);
void slicesStart(WebServer &http);   // GET /slices?ch=N, POST /slices.notes?ch=N&pattern=N (from 1)
