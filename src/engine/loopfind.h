// Is a sound a loop, and at what tempo? What its file or its name says is believed first; else its
// length and where its hits fall decide. Plain C++, used by Engine::setSample and by tools/loop_find.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct LoopInfo {
  float bpm = 0;                     // 0: not a loop, or no tempo found
  float beats = 0;                   // the loop's length from the start of the sound; what follows it is a tail
};
// `said`: the tempo that the name or the file gives, or 0.
LoopInfo loopFind(const int16_t *data, uint32_t len, float rate, float said);
// The tempo that a sound's name ("Dusty Break 92bpm.wav", "GE_DL 122 01.wav"), its folders ("House Beats 128 BPM/Beat 07.wav")
// or the file itself (`inFile`, from wavTempo) gives, as far as each can be believed for a sound this long; 0 if none.
float tempoSaid(const char *path, float inFile, float seconds);
