// The words that the channels in Voice mode sing (src/engine/sing.cpp): each channel's text, a phrase a line, made into
// syllables by eSpeak NG (src/espeak) in a task of its own whenever it changes. A channel without words sings "la".
//
// eSpeak NG needs its voice data, 370 KB (tools/voice/voice.bin): kept in flash or on the SD card as /voice.bin, and read
// into PSRAM when a channel first needs it. Over HTTP: POST /voice with the file (a form upload), as tools/voice/put.py does.
#pragma once
#include <Arduino.h>

class WebServer;
const int WORDS_MAX = 1200;                      // characters a channel
enum WordsState : uint8_t { WORDS_OK, WORDS_WORKING, WORDS_NO_VOICE, WORDS_FAILED };

void wordsSet(int channel, const String &text);  // UTF-8; what the voice cannot read is left out
const String &wordsText(int channel);
WordsState wordsState(int channel);
int wordsDiedAt();                               // the last run crashed while it 1 read the voice, 2 worked words out, 3 handed them over; 0: no
void wordsStart(WebServer &http);
void wordsLoop();
void webSendWords(int channel);                  // in web.cpp: its words and how they stand, to every page
