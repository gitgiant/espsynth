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
};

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
  void fft();
};

// x (0..1, linear amplitude) to 0..1 on a dB scale from -48 dB to 0 dB.
float vizDb(float x);
