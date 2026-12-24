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
// The tempo in a name such as "Dusty Break 92bpm", "DnB_174_Am" or "loop 120"; 0 if there is none.
float tempoFromName(const char *name);
// The same for a file with its folders ("House Beats 128 BPM/Beat 07.wav"): its own name first, then the nearest folder's.
float tempoFromPath(const char *path);
