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

// ---- slices ----
// Where a sound can be cut into slices. The hits are found once, when it goes into a slot; how many of them
// count, or a cut on every beat instead, is the channel's to say.
struct SoundHit { uint32_t at; uint8_t strength; };              // the sample just before it; 1 (a faint tick) to 255
const int HITS_MAX = 256, SLICES_MAX = 64;
int hitsFind(const int16_t *data, uint32_t len, float rate, SoundHit *hits);   // in order; returns how many (up to HITS_MAX)
enum { SLICE_OFF, SLICE_HITS, SLICE_4, SLICE_8, SLICE_16 };
// The cuts for `how`: at[0] = 0 to at[n] = the end; returns n (0: not sliced). detail 0..1: how faint a hit still
// counts. Without a tempo, 1/4, 1/8 and 1/16 are 4, 8 and 16 equal parts. at: SLICES_MAX + 1.
int slicesFind(const SoundHit *hits, int count, uint32_t len, float rate, const LoopInfo &loop, int how, float detail, uint32_t *at);
