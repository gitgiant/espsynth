// The settings of this cut-down eSpeak NG (see README.md), and where its memory comes from. Included first everywhere.
#pragma once
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define USE_ASYNC 0
#define USE_KLATT 0
#define USE_LIBPCAUDIO 0
#define USE_LIBSONIC 0
#define USE_MBROLA 0
#define USE_SPEECHPLAYER 0
#define PACKAGE_VERSION "1.52.0"
#define PATH_ESPEAK_DATA ""
#ifdef __cplusplus
extern "C" {
#endif
// Every block it asks for, big or small, in PSRAM on the board: internal RAM is short. es_done() frees what is left.
void *es_alloc(size_t n);
void *es_realloc(void *p, size_t n);
void es_free(void *p);
// A file of the voice data (tools/voice_data.py), in memory; NULL if there is none.
const char *es_file(const char *name, int *size);
#ifdef __cplusplus
}
#endif
#define malloc es_alloc
#define realloc es_realloc
#define free es_free
#define option_phonemes 0       // no tracing: the compiler leaves it out
