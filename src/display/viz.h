// What the displays know about the sound, worked out once a frame and shared by every display.
// Plain C++ (no Arduino), so it also builds on a PC.
#pragma once
#include <stdint.h>

struct VizData {
  static const int CHANNELS = 8, BANDS = 32, SCOPE = 256;
  float level;              // the whole mix: its loudest sample this frame, 0..1 on a dB scale (-48 dB .. 0)
  float chan[CHANNELS];     // each channel's loudest moment after its fader, same scale
  float band[BANDS];        // the spectrum, 50 Hz .. 16 kHz in log-spaced bands, same scale
  int16_t scope[SCOPE];     // the newest samples, mono, oldest first
  bool sound;               // anything above the noise floor this frame
};

class Analyzer {
public:
  static const int FFT_N = 1024;   // the samples it wants each frame
  Analyzer();
  // samples: the newest FFT_N samples, mono, oldest first. chanPeaks: each channel's peak, 0..1.
  void update(VizData &d, const int16_t *samples, const float *chanPeaks, float sampleRate);

private:
  float window[FFT_N];
  float re[FFT_N], im[FFT_N];
  int bandLo[VizData::BANDS], bandHi[VizData::BANDS];
  float lastRate = 0;
  void fft();
};

// x (0..1, linear amplitude) to 0..1 on a dB scale from -48 dB to 0 dB.
float vizDb(float x);
