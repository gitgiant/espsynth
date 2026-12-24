// What the displays know about the sound, worked out once a frame and shared by every display.
// Plain C++ (no Arduino), so it also builds on a PC.
#pragma once
#include <stdint.h>

struct VizData {
  static const int BANDS = 32, SCOPE = 256;
  float level;              // the whole mix: its loudest sample this frame, 0..1 on a dB scale (-48 dB .. 0)
  float band[BANDS];        // the spectrum, 50 Hz .. 16 kHz in log-spaced bands, same scale
  int16_t scope[SCOPE];     // the newest samples, mono, oldest first
  bool sound;               // anything above the noise floor this frame
  // Filled by the display task, not the Analyzer: the notes that started since the last frame
  // (of the display's source: every channel, or the one shown), oldest first, and the sequencer.
  static const int NOTES = 8;
  struct Note { uint8_t ch, key, vel; } notes[NOTES];
  int noteN;
  bool playing;             // the sequencer runs
  float beat;               // beats since play started, with the fraction (0 when stopped)
  uint8_t chLevel[8];       // each channel's loudest moment after its fader since the last frame, 0..255 (square-root scale)
  // The sequencer's notes where it plays (Steps): a row a channel (channel 1 at the top), or with
  // one channel as the source a row a key (high at the top); a column a step. 0 nothing, 1 a note
  // held on from an earlier step (or a muted one), 2..255 a note starting there, louder brighter.
  static const int GRID_W = 32, GRID_H = 8;
  uint8_t grid[GRID_H][GRID_W];
  int playStep;             // the column playing now; -1 when stopped
};

// A Fourier transform in place; n is a power of two.
void vizFft(float *re, float *im, int n);

class Analyzer {
public:
  static const int FFT_N = 1024;   // the samples it wants each frame
  Analyzer();
  // samples: the newest FFT_N samples, mono, oldest first.
  void update(VizData &d, const int16_t *samples, float sampleRate);

private:
  float window[FFT_N];
  float re[FFT_N], im[FFT_N];
  int bandLo[VizData::BANDS], bandHi[VizData::BANDS];
  float lastRate = 0;
};

// x (0..1, linear amplitude) to 0..1 on a dB scale from -48 dB to 0 dB.
float vizDb(float x);
