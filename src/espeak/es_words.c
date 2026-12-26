// In place of eSpeak NG's speech.c and wavegen.c, and with parts of both: see es_words.h.
// Copyright (C) 2005 to 2015 Jonathan Duddington, 2015-2017 Reece H. Dunn (eSpeak NG); changed for espsynth, 2026.
// GPL version 3 or later: see LICENSE.
#include "es_config.h"
#include <ctype.h>
#include <setjmp.h>
#include <wchar.h>

#include "es_espeak_ng.h"
#include "es_encoding.h"
#include "es_words.h"
#include "es_dictionary.h"
#include "es_phoneme.h"
#include "es_readclause.h"
#include "es_setlengths.h"
#include "es_speech.h"
#include "es_ssml.h"
#include "es_synthdata.h"
#include "es_synthesize.h"
#include "es_translate.h"
#include "es_voice.h"
#include "es_wavegen.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#undef malloc
#undef realloc
#undef free

// ---- memory: a list of what is out, so that all of it can be given back at the end ----
typedef struct Block { struct Block *next, *before; size_t size, pad; } Block;
static Block all = { &all, &all, 0, 0 };
static jmp_buf noMemory;                   // out of es_words(): eSpeak NG does not look at every malloc()

static Block *raw(size_t n) {
#ifdef ESP_PLATFORM
  return (Block *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
#else
  return (Block *)malloc(n);
#endif
}
void *es_alloc(size_t n) {
  Block *b = raw(sizeof(Block) + n);
  if (!b) longjmp(noMemory, 1);
  memset(b, 0, sizeof(Block) + n);
  b->size = n;
  b->next = all.next; b->before = &all;
  all.next->before = b; all.next = b;
  return b + 1;
}
static Block *unlist(void *p) {
  Block *b = (Block *)p - 1;
  if (b->next) { b->next->before = b->before; b->before->next = b->next; }
  b->next = b->before = NULL;
  return b;
}
void es_free(void *p) { if (p) free(unlist(p)); }
void *es_realloc(void *p, size_t n) {
  void *q = es_alloc(n);
  if (p) { const size_t had = ((Block *)p - 1)->size; memcpy(q, p, had < n ? had : n); es_free(p); }
  return q;
}

// ---- the voice data: "VOX1", then for each file its name (24 bytes), size, and the bytes, a zero and up to 3 more ----
static const char *files;
static int filesSize;
static const char *find(const char *files, int filesSize, const char *name, int *size) {
  for (int at = 4; at + 28 <= filesSize;) {
    int32_t n;
    memcpy(&n, files + at + 24, 4);
    if (n < 0 || at + 28 + n >= filesSize) break;
    if (!strncmp(files + at, name, 24)) { if (size) *size = n; return files + at + 28; }
    at += 28 + ((n + 4) & ~3);
  }
  return NULL;
}
const char *es_file(const char *name, int *size) { return find(files, filesSize, name, size); }
const uint8_t *es_sounds(const char *data, int size) {   // also while es_words() runs in another task
  return size > 4 && !memcmp(data, "VOX1", 4) ? (const uint8_t *)find(data, size, "phondata", NULL) : NULL;
}

// ---- what the rest of eSpeak NG wants of the files that are not here ----
#define MAX_PITCH_VALUE 101
int samplerate;
char path_home[N_PATH_HOME];
espeak_ng_OUTPUT_HOOKS *output_hooks;
const int param_defaults[N_SPEECH_PARAM] = { 0, espeakRATE_NORMAL, 100, 50, 50, 0, 0, 0, 0, 0, 100, 0, 0, 0, 0 };
const int embedded_default[N_EMBEDDED_VALUES] = { 0, 50, espeakRATE_NORMAL, 100, 50, 0, 0, 0, espeakRATE_NORMAL, 0, 0, 0, 0, 0, 0 };
int embedded_value[N_EMBEDDED_VALUES];
intptr_t (*wcmdq)[4];
int wcmdq_head, wcmdq_tail;
unsigned char *syllable_role;
extern char *namedata;
extern PHONEME_LIST2 *ph_list2;
extern PHONEME_LIST *ph_list3;
extern int saved_parameters[N_SPEECH_PARAM];
static espeak_VOICE currentVoice;
espeak_VOICE *espeak_GetCurrentVoice(void) { return &currentVoice; }
int ParseSsmlReference(char *ref, int *c1, int *c2) { (void)ref; (void)c1; (void)c2; return 0; }
void es_forget_phonemes(void);            // es_dictionary.c
static voice_t *wvoice;

int LookupSoundicon(int c) { (void)c; return -1; }
int LoadSoundFile2(const char *name) { (void)name; return -1; }
int ProcessSsmlTag(wchar_t *xml, char *out, int *outix, int n_out, const char *base, bool *audio, char *id, espeak_VOICE *v, char *variant, bool *ignore,
                   bool *clear, int *sayas, int *sayas_start, SSML_STACK *stack, int *n_stack, int *n_params, int *speech) {
  (void)xml; (void)out; (void)outix; (void)n_out; (void)base; (void)audio; (void)id; (void)v; (void)variant; (void)ignore;
  (void)clear; (void)sayas; (void)sayas_start; (void)stack; (void)n_stack; (void)n_params; (void)speech;
  return 0;
}
int GetAmplitude(void) { return embedded_value[EMBED_A] * 55 / 100; }
void InitBreath(void) {}
void SetEmbedded(int control, int value) { (void)control; (void)value; }
void WavegenSetVoice(voice_t *v) { wvoice = v; }
int WcmdqUsed(void) { const int n = wcmdq_tail - wcmdq_head; return n < 0 ? n + N_WCMDQ : n; }
int WcmdqFree(void) { return N_WCMDQ - 1 - WcmdqUsed(); }
void WcmdqStop(void) { wcmdq_head = wcmdq_tail = 0; }
void WcmdqInc(void) { if (++wcmdq_tail >= N_WCMDQ) wcmdq_tail = 0; }

void es_mark(int type) {
  if (WcmdqFree() <= 5) return;
  wcmdq[wcmdq_tail][0] = WCMD_MARKER;
  wcmdq[wcmdq_tail][1] = type;
  WcmdqInc();
}

// Which sounds make a syllable: a new one starts with a word, with a lone consonant before a vowel, or with the last
// of several, and one that runs into it (the t of "tr").
void es_syllables(PHONEME_LIST *list, int n) {
  memset(syllable_role, 0, N_PHONEME_LIST + 1);
  int last = 0;                                // the vowel before; none: 0, which is a rest
  for (int i = 1; i < n; i++) {
    if (list[i].type != phVOWEL || (list[i].ph->phflags & phNONSYLLABIC)) continue;
    int cut = -1, tail = -1, more = -1;        // the last consonant, and the one before it
    for (int k = last + 1; k <= i; k++) {
      if (!last && cut < 0) cut = k;
      if ((list[k].newword & PHLIST_START_OF_WORD) && last) cut = k;   // the last word that starts
      if (k < i && list[k].type >= phLIQUID && list[k].type <= phNASAL) { more = tail; tail = k; }
    }
    if (cut < 0) cut = tail < 0 ? i : more >= 0 && list[tail].type == phLIQUID && list[more].type != phLIQUID && list[more].type != phNASAL ? more : tail;
    syllable_role[cut] |= 1;
    syllable_role[i] |= 2;
    last = i;
  }
}

// ---- the queue that Generate() fills, written down instead of played ----
static EsWords *to;
static int partRoom, frameRoom, syllableRoom, amplitude, fmtAmplitude, failed;

static void *grown(void *list, int *room, int want, size_t each) {
  if (want <= *room) return list;
  const int now = want + want / 2 + 32;
  list = es_realloc(list, now * each);
  *room = now;
  return list;
}
static uint16_t addFrame(const frame_t *f) {
  EsFrame x;
  memset(&x, 0, sizeof x);
  const voice_t *v = wvoice;
  for (int k = 0; k < 9; k++) {
    const int hz = k < 7 ? f->ffreq[k] : k == 7 ? 7800 : 9000;
    x.freq[k] = (int16_t)((hz * v->freq[k] + v->freqadd[k] * 256) >> 8);
    if (k < 8) x.height[k] = (uint16_t)(f->fheight[k] * v->height[k] >> 1);
    if (k < 6) x.width[k] = (uint8_t)(f->fwidth[k] * v->width[k] > 65280 ? 255 : f->fwidth[k] * v->width[k] >> 8);
    if (k < 3) x.right[k] = (uint8_t)(f->fright[k] * v->width[k] > 65280 ? 255 : f->fright[k] * v->width[k] >> 8);
  }
  for (int i = to->frames - 1; i >= 0 && i >= to->frames - 3; i--) if (!memcmp(&to->frame[i], &x, sizeof x)) return i;
  to->frame = grown(to->frame, &frameRoom, to->frames + 1, sizeof(EsFrame));
  if (to->frames >= 65535) { failed = ES_TOO_LONG; return 0; }
  to->frame[to->frames] = x;
  return to->frames++;
}
static void take(const intptr_t *q) {
  EsPart p;
  memset(&p, 0, sizeof p);
  const int cmd = q[0] & 0xff;
  if (failed) return;
  if (cmd == WCMD_AMPLITUDE) { amplitude = q[3] * GetAmplitude() / 16; return; }
  if (cmd == WCMD_FMT_AMPLITUDE) { fmtAmplitude = q[1] ? q[1] : 100; return; }
  if (cmd == WCMD_VOICE) { es_free((void *)q[2]); return; }
  EsSyllable *s = to->syllables ? &to->syllable[to->syllables - 1] : NULL;
  if (cmd == WCMD_MARKER) {
    if (q[1] == SYLLABLE_START) {
      to->syllable = grown(to->syllable, &syllableRoom, to->syllables + 1, sizeof(EsSyllable));
      s = &to->syllable[to->syllables++];
      s->first = s->vowel = s->end = to->parts;
      s->count = 0;
    }
    else if (s && q[1] == SYLLABLE_VOWEL) s->vowel = s->end = to->parts;
    else if (s && q[1] == SYLLABLE_VOWEL_END) s->end = to->parts;
    return;
  }
  if (!s) return;
  if (cmd == WCMD_SPECT || cmd == WCMD_SPECT2) {
    p.kind = ES_VOICE;
    p.stop = cmd == WCMD_SPECT2;
    p.len = ((q[1] & 0xffff) + 32) & ~63;      // whole steps of 64
    if (!p.len) p.len = 64;
    p.a = addFrame((const frame_t *)q[2]);
    p.b = addFrame((const frame_t *)q[3]);
    p.gain = amplitude * fmtAmplitude * (1.0f / 100.0f);
  } else if (cmd == WCMD_WAVE || cmd == WCMD_WAVE2) {
    const int scale = q[3] & 0xff, amp = q[3] >> 8, mix = cmd == WCMD_WAVE2;
    p.kind = mix ? ES_MIX : ES_NOISE;
    p.wide = scale == 0;
    p.len = q[1] & 0xffff;
    p.max = mix ? (q[1] >> 16) & 0xffff : 0;
    p.at = (const unsigned char *)q[2] - wavefile_data;
    p.gain = (mix ? amplitude * wvoice->consonant_ampv * 15 / 100 : wvoice->consonant_amp * 26 / 100 * GetAmplitude()) * amp * (scale ? scale : 1) * (1.0f / 32768.0f);
  } else if (cmd == WCMD_PAUSE) {
    p.kind = ES_REST;
    p.len = q[1] > 65535 ? 65535 : q[1];
    fmtAmplitude = 100;
    if (!s->count) return;                     // silence before a syllable is the player's business
  } else return;
  if (!p.len) return;
  if (to->parts >= 65535) { failed = ES_TOO_LONG; return; }
  to->part = grown(to->part, &partRoom, to->parts + 1, sizeof(EsPart));
  to->part[to->parts++] = p;
  s->count++;
}
static void drain(void) {
  while (WcmdqUsed()) {
    take(wcmdq[wcmdq_head]);
    if (++wcmdq_head >= N_WCMDQ) wcmdq_head = 0;
  }
}

static int start(void) {
  extern char *source;
  phoneme_list = es_alloc((N_PHONEME_LIST + 1) * sizeof(PHONEME_LIST));
  ph_list2 = es_alloc(N_PHONEME_LIST * sizeof(PHONEME_LIST2));
  ph_list3 = es_alloc(N_PHONEME_LIST * sizeof(PHONEME_LIST));
  frame_pool = es_alloc(N_WCMDQ * sizeof(frame_t));
  wcmdq = es_alloc(N_WCMDQ * sizeof *wcmdq);
  syllable_role = es_alloc(N_PHONEME_LIST + 1);
  phoneme_tab = es_alloc(N_PHONEME_TAB * sizeof *phoneme_tab);
  embedded_list = es_alloc(N_EMBEDDED_LIST * sizeof *embedded_list);
  source = es_alloc(N_TR_SOURCE + 40);
  voice = es_alloc(sizeof *voice);
  translator = NULL;
  p_decoder = NULL;
  n_phoneme_list = 0;
  WcmdqStop();
  if (LoadPhData(&samplerate, NULL) != ENS_OK || samplerate != 22050) return ES_NO_DATA;
  memcpy(embedded_value, embedded_default, sizeof embedded_value);
  SynthesizeInit();
  InitNamedata();
  VoiceReset(0);
  for (int i = 0; i < N_SPEECH_PARAM; i++) param_stack[0].parameter[i] = saved_parameters[i] = param_defaults[i];
  if (!LoadVoice("en-us", 1) || !translator) return ES_NO_DATA;
  SetParameter(espeakRATE, 150, 0);
  SetParameter(espeakVOLUME, 100, 0);
  WavegenSetVoice(voice);
  p_decoder = create_text_decoder();
  return ES_OK;
}

static void phrase(const char *text) {
  InitText(0);
  if (text_decoder_decode_string_multibyte(p_decoder, text, translator->encoding, espeakCHARS_UTF8) != ENS_OK) return;
  SpeakNextClause(0);
  while (!failed) {
    drain();
    if (Generate(phoneme_list, &n_phoneme_list, 1) == 0 && !WcmdqUsed() && SpeakNextClause(1) == 0) break;
  }
  drain();
}

static void lines(const char *text) {
  failed = start();
  char *line = es_alloc(strlen(text) + 1);
  while (*text && !failed) {
    int n = 0, letters = 0;
    for (; *text && *text != '\n'; text++) { line[n++] = *text; letters |= isalnum((unsigned char)*text); }
    if (*text) text++;
    line[n] = 0;
    if (letters) phrase(line);
  }
}

int es_words(const char *data, int size, const char *text, EsWords *out) {
  memset(out, 0, sizeof *out);
  if (!es_sounds(data, size)) return ES_NO_DATA;
  files = data;
  filesSize = size;
  to = out;
  partRoom = frameRoom = syllableRoom = failed = 0;
  amplitude = 32;
  fmtAmplitude = 100;
  if (setjmp(noMemory)) failed = ES_NO_MEMORY;
  else lines(text);
  if (!failed) for (int i = 0; i < 256; i++) out->tone[i] = i * 4 < N_TONE_ADJUST ? voice->tone_adjust[i * 4] : 128;
  // The syllables without the silence at their ends.
  for (int i = 0; i < out->syllables; i++) {
    EsSyllable *s = &out->syllable[i];
    while (s->count && s->first + s->count > s->end && out->part[s->first + s->count - 1].kind == ES_REST) s->count--;
  }
  // The lists are taken off the list of what is out; the rest goes.
  if (!failed) { if (out->syllable) unlist(out->syllable); if (out->part) unlist(out->part); if (out->frame) unlist(out->frame); }
  else memset(out, 0, sizeof *out);
  while (all.next != &all) es_free(all.next + 1);
  translator = NULL;
  p_decoder = NULL;
  namedata = NULL;
  es_forget_phonemes();
  return failed;
}
