// Words into syllables that can be sung: the front of eSpeak NG (spelling, sounds, how long and how each sound
// goes into the next) with its last step, making the wave, left to src/engine/sing.cpp, which does it at any pitch.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { ES_VOICE, ES_NOISE, ES_MIX, ES_REST };
typedef struct {                // the mouth at one moment: nine resonances
  int16_t freq[9];              // Hz
  uint16_t height[8];
  uint8_t width[6], right[3];   // to the left and right, in 4 Hz
} EsFrame;
// A stretch of sound, `len` samples at 22050 Hz. Voice: from frame a to frame b, `gain` loud. Noise: recorded, from `at` in the
// voice data. Mix: the same, along with the voice from here on. Rest: nothing.
typedef struct {
  uint8_t kind, wide;           // wide: the recording is 16-bit
  uint8_t stop;                 // voice: a mix ends here
  uint16_t len, a, b;
  uint16_t max;                 // mix: samples in the recording, which goes round
  uint32_t at;
  float gain;
} EsPart;
typedef struct {
  uint16_t first, count, vowel; // parts; the part the vowel (the beat) starts with
  uint16_t end;                 // the part after the vowel
} EsSyllable;
typedef struct {
  int syllables, parts, frames;
  EsSyllable *syllable;
  EsPart *part;
  EsFrame *frame;
  uint8_t tone[256];            // how loud harmonics are, by their pitch in 32 Hz (128: as they are)
} EsWords;
enum { ES_OK, ES_NO_DATA, ES_NO_MEMORY, ES_TOO_LONG };
// `text`: plain ASCII, a phrase a line. `data`: the voice data, which `out` goes on pointing into. Not from two threads.
// Needs about 20 KB of stack. The three lists of `out` are the caller's to free (es_free).
int es_words(const char *data, int size, const char *text, EsWords *out);
const uint8_t *es_sounds(const char *data, int size);   // the recordings `at` counts from
void es_free(void *p);
#ifdef __cplusplus
}
#endif
