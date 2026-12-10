// The built-in wavetables of the Wavetable mode: 16 tables of 8 frames each. A frame is one
// cycle of a wave; the Position knob moves through a table's frames, blending neighbours.
// They are worked out at start-up from lists of harmonics (wavetables.cpp), not stored.
//
// Every frame is kept in 9 versions ("levels") with 1, 2, 4 ... 256 harmonics, so that a note
// never has harmonics above half the sample rate. A version with few harmonics is also kept
// short (16 samples per harmonic, at most 1024): high notes then touch little memory, which
// matters because the tables live in PSRAM, where only what is in the cache is fast.
#pragma once
#include <stdint.h>

// After the 16 built-in tables come 4 imported ones (from WAV files; empty until then).
const int WT_BUILT_IN = 16, WT_USER = 4, WT_TABLES = WT_BUILT_IN + WT_USER, WT_FRAMES = 8, WT_LEVELS = 9;
// The choices of the wtTable parameter in param_list.h must be these, in this order:
// Basic, Saw sweep, Pulse width, Resonant, Vowels, Organ, Bell, Hollow, Octaves, Sync, Fold,
// Phase, Comb, Digital, Crush, Overtone, then User 1 to User 4.

static inline int wtLevelBits(int level) { return level + 4 > 10 ? 10 : level + 4; }   // log2 of a level's length
// Where each level starts inside a frame (every level has one extra sample: a repeat of its first).
const int WT_LEVEL_AT[WT_LEVELS] = {0, 17, 50, 115, 244, 501, 1014, 2039, 3064};
const int WT_FRAME_LEN = 4089;
const int WT_SAMPLES = WT_TABLES * WT_FRAMES * WT_FRAME_LEN;   // 654,240 samples, about 1.3 MB

// Fills `tables` (WT_SAMPLES numbers) and `gains` (one per frame: stored number -> a wave of
// about the loudness of a full-scale saw). `sine` is one cycle of a sine in 1024 samples of
// size `sineAmp`. `work` is scratch space for 2,562 floats. Takes a second or two on the board.
void wavetableBuild(int16_t *tables, float *gains, const int16_t *sine, float sineAmp, float *work);
// One imported table (WT_FRAMES frames at `table`, their gains at `gains`) from `count` single cycles
// of `len` samples (2..4096) one after another: 8 evenly spaced cycles become the 8 frames (fewer
// cycles are used more than once). `work` as above.
void wavetableImport(int16_t *table, float *gains, const int16_t *cycles, int count, int len, const int16_t *sine, float sineAmp, float *work);
