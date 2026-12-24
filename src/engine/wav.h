// Reading WAV files for the Sampler: 8, 16, 24 or 32-bit whole numbers, or 32-bit floats,
// mono or with any number of channels, at any sample rate. Plain C++, so the PC render uses
// the same code as the board.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct WavInfo {
  uint32_t rate = 0, frames = 0;     // sample rate; frames (one sample of every channel)
  uint16_t channels = 0, bits = 0;   // bits per sample
  bool isFloat = false;
  size_t dataAt = 0;                 // where the samples start in the file
};

// Reads the header from the first `len` bytes of a file of `fileLen` bytes (the samples need not
// be there yet, only their start). On a problem returns false and points `why` at the reason.
bool wavParse(const uint8_t *head, size_t len, size_t fileLen, WavInfo &w, const char **why);
// Turns `frames` frames of samples (as in the file) into 16-bit mono: the channels are averaged.
void wavDecode(const uint8_t *data, uint32_t frames, const WavInfo &w, int16_t *out);
// The tempo that a loop's file gives (its "acid" chunk, anywhere in the file), or 0.
float wavTempo(const uint8_t *file, size_t len);
// A 44-byte header for a 16-bit mono file of `frames` samples.
void wavHeader(uint8_t *h, uint32_t rate, uint32_t frames);
