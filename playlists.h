// Saved songs one after another, once a playlist was started (Song setup > Playlists): when a song ends in Song mode, the next
// one is loaded and played. A song opened by hand ends the playlist, and goes round as ever. The parameter
// songNext says which: in order, a random one (each once before any comes again), or the same again.
// "All songs" (no name) is every saved song by name; the other playlists are kept in /playlists.txt. A song with
// changes that are not saved repeats, so that nothing is lost. For loop() only.
#pragma once
#include <Arduino.h>

void playlistsStart();                                      // after storeStart()
void playlistsLoop();
bool playlistsHold();                                       // the user plays or stops: no next song now. True: one was due
void playlistsEnd();                                        // a song was opened by hand
bool playlistsRunning();                                    // one was started: M1 and M2 are previous and next (mkeys.h)
void playlistsPlay();                                       // the chosen playlist, from its first song (Shuffle: from any)
bool playlistsEdit(const String &command, String &say);     // MSG_PLAYLISTS from a page; say: what to tell the user
String playlistsText();                                     // MSG_PLAYLISTS to a page
void playlistsSongGone(const String &song);                 // it was deleted

String playlistsNames();                                    // a line each, without "All songs"
const String &playlistsChosen();                            // "": all songs
String playlistsSongs();                                    // of the chosen one, in order, a line each
int playlistsPlace(const String &song);                     // in the chosen one, from 1; 0: not in it

void webOwnSpot();                                          // web.cpp: the player goes to a channel and a pattern that the open song leaves free
bool webLoadSong(const String &name, int &clips);           // web.cpp: stops, loads it, tells every page
void webPlaylistsChanged();
