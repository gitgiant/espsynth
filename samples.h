// The Sampler's sounds on the board: 16 slots, each a WAV file uploaded from a page, turned into
// 16-bit mono at its own sample rate, kept in flash as /samples/<slot 1-16>.smp and played from
// PSRAM. Over HTTP (port 80):
//   POST /sample?slot=N&name=X&file=Y   a WAV file (a form upload) into slot N (1-16); its own name, Y,
//                                 may give a loop's tempo ("... 92bpm"); answers 200 "OK" or
//                                 400 with the reason. The sound is faded out while flash is written.
//   POST /sample.clear?slot=N     empties the slot
//   GET  /sample.wav?slot=N       the slot's sound, as a 16-bit mono WAV file
//   GET  /sample.peaks?slot=N     512 pairs of int8 (lowest, highest): the sound's outline, for the page
// A slot can also be loaded from, and saved to, the e-ink terminal's SD card (card.h).
// Every page gets MSG_SAMPLE_LIST when a slot changes.
//
// Also the imported wavetables (the Wavetable mode's User 1 to User 4), kept as /tables/<1-4>.wtb:
//   POST /table?n=N&name=X        a WAV file into User N: one cycle (up to 4096 samples), or cycles of
//                                 2048 samples one after another (as Serum's tables), of which 8 evenly
//                                 spaced ones become the table's frames
//   POST /table.clear?n=N         empties it
// Every page gets MSG_TABLE_LIST when one changes.
#pragma once
#include <stddef.h>
#include <stdint.h>

class WebServer;
void samplesLoad();                              // after storeStart: every saved sound into PSRAM
void samplesStart(WebServer &http);
size_t samplesList(uint8_t *msg, size_t cap);    // MSG_SAMPLE_LIST (see protocol.h); returns its length
size_t tablesList(uint8_t *msg, size_t cap);     // MSG_TABLE_LIST

// For the e-ink terminal's SD card (card.h):
void samplesUploadChunk();                       // the chunk handler of a form upload, and the file it got:
uint8_t *samplesTakeUpload(size_t &len);         // now the caller's (heap_caps_free); nullptr if none, or too big
int16_t *samplesDecode(uint8_t *file, size_t len, uint32_t &rate, uint32_t &frames);   // a WAV file in PSRAM as 16-bit mono (takes `file`), or nullptr
size_t samplesFileRoom();                        // the biggest WAV file there is memory for now
String sampleName(int slot);                     // "" for an empty slot (0-15)
// A WAV file in PSRAM (heap_caps_malloc) into a slot (0-15) and flash, as an upload; every page is
// told. Takes the buffer whatever happens. Returns nullptr, or the reason it was not taken.
// `file`: the file's own name, which may give a loop's tempo.
const char *samplesPutWav(int slot, const String &name, const String &file, uint8_t *wav, size_t len);
String sampleLoopText(int slot);                 // "loop, 16 beats at 168 bpm", "" if it is not one
