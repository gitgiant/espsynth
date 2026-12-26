// See words.h.
#include "words.h"
#include <WebServer.h>
#include <atomic>
#include <vector>
#include "audio.h"
#include "samples.h"
#include "store.h"
#include "src/engine/platform.h"
#include "src/espeak/es_words.h"

static const char *const VOICE_FILE = "/voice.bin", *const NO_WORDS = "la";
static const size_t VOICE_MAX = 1024 * 1024;
static const size_t ROOM = 448 * 1024;           // free in one piece before the voice is read, or words are worked out (they take 270 KB for a moment)
static const uint32_t STACK = 32 * 1024, LOOK_EVERY = 20000;

static String texts[Engine::NUM_CHANNELS];
static WordsState states[Engine::NUM_CHANNELS];
static bool stale[Engine::NUM_CHANNELS];
static std::vector<uint8_t> voice;               // stays where it is while words use it
static uint32_t lookedAt;

// The one job under way: a channel's text, and what it comes to.
static struct { int ch = -1, why; String text; EsWords words; std::atomic<bool> done{false}; } job;

// What it is at, in memory that outlives a crash. A synth that crashed at it leaves the words alone after the restart (a new
// text tries again): a song saved with the Voice mode must not crash it over and over.
enum Step : uint32_t { IDLE = 0x50A6ED00, READING, WORKING, HANDING };
static RTC_NOINIT_ATTR uint32_t step;
static int diedAt;                               // 1 to 3: the step it crashed at

int wordsDiedAt() { return diedAt; }

const String &wordsText(int ch) { return texts[ch]; }
WordsState wordsState(int ch) { return states[ch]; }

void wordsSet(int ch, const String &text) {
  String clean;
  for (int i = 0; i < (int)text.length() && (int)clean.length() < WORDS_MAX; i++) {
    const uint8_t c = text[i];
    if (c == 0xE2 && (uint8_t)text[i + 1] == 0x80) {   // the curly apostrophe, and dashes
      const uint8_t d = text[i += 2];
      if (d == 0x98 || d == 0x99) clean += '\''; else if (d == 0x93 || d == 0x94) clean += ' ';
    }
    else if (c == '\n' || (c >= ' ' && c < 127)) clean += (char)c;
  }
  clean.trim();
  if (clean == texts[ch]) return;
  texts[ch] = clean;
  stale[ch] = true;
  engine.touch();                                // so that it is saved
  diedAt = 0;
}

static void put(int ch, WordsState s) {
  if (states[ch] == s && s != WORDS_OK) return;
  states[ch] = s;
  webSendWords(ch);
}

static void work() {
  job.why = es_words((const char *)voice.data(), voice.size(), job.text.c_str(), &job.words);
  job.done.store(true, std::memory_order_release);
}

#ifdef ESP_PLATFORM
static TaskHandle_t task;
// Made for the first words, then kept: a task on the other core is not safely deleted while it may still be leaving its
// stack. The stack is in PSRAM, so it must not touch the flash's files: the voice data was read before.
static bool begin() {
  if (!task && xTaskCreatePinnedToCoreWithCaps([](void *) { for (;;) { ulTaskNotifyTake(pdTRUE, portMAX_DELAY); work(); } }, "words", STACK, nullptr, 1, &task, 0, MALLOC_CAP_SPIRAM) != pdPASS) return false;
  xTaskNotifyGive(task);
  return true;
}
#else
static bool begin() { work(); return true; }
#endif

// Checked first: a list that finds no memory would stop the synth.
static bool room() {
#ifdef ESP_PLATFORM
  static uint32_t at;
  static bool ok;
  if (!ok && at && millis() - at < 2000) return false;   // looking takes a moment
  at = millis() | 1;
  return ok = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) >= ROOM;
#else
  return true;
#endif
}

static bool haveVoice() {
  if (!voice.empty()) return true;
  if (lookedAt && millis() - lookedAt < LOOK_EVERY) return false;
  lookedAt = millis() | 1;
  std::vector<uint8_t> data;
  step = READING;
  const bool ok = storeBigRead(VOICE_FILE, data, VOICE_MAX) && es_sounds((const char *)data.data(), data.size());
  step = IDLE;
  if (!ok) return false;
  voice.swap(data);
  Serial.printf("Singing voice: %u KB\n", (unsigned)(voice.size() / 1024));
  return true;
}

void wordsLoop() {
  if (job.ch >= 0) {
    if (!job.done.load(std::memory_order_acquire)) return;
    const int ch = job.ch;
    job.ch = -1;
    step = HANDING;
    if (!job.why) engine.setWords(ch, &job.words, es_sounds((const char *)voice.data(), voice.size()));
    es_free(job.words.syllable); es_free(job.words.part); es_free(job.words.frame);
    step = IDLE;
    if (!stale[ch]) put(ch, job.why ? WORDS_FAILED : WORDS_OK);
    return;
  }
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {
    const bool sings = lroundf(engine.getParam(ch, P_mode)) == 9;   // Voice
    if (!sings) {                                // nobody hears them: the memory goes back
      if (engine.syllables(ch)) { engine.setWords(ch, nullptr, nullptr); stale[ch] = true; }
      if (states[ch] != WORDS_OK) put(ch, WORDS_OK);
      continue;
    }
    if (!stale[ch] && engine.syllables(ch)) continue;
    if (!stale[ch] && states[ch] == WORDS_FAILED) continue;
    if (diedAt || !room()) { put(ch, WORDS_FAILED); continue; }
    if (!haveVoice()) { put(ch, WORDS_NO_VOICE); continue; }
    job.text = texts[ch].length() ? texts[ch] : String(NO_WORDS);
    job.done.store(false, std::memory_order_relaxed);
    step = WORKING;
    if (!begin()) { step = IDLE; return; }
    job.ch = ch;
    stale[ch] = false;
    put(ch, WORDS_WORKING);
    return;
  }
}

void wordsStart(WebServer &http) {
  const esp_reset_reason_t why = esp_reset_reason();   // 4 to 7: a crash or a watchdog
  if (why >= ESP_RST_PANIC && why <= ESP_RST_WDT && step > IDLE && step <= HANDING) diedAt = step - IDLE;
  step = IDLE;
  http.on("/voice", HTTP_POST, [&http] {
    size_t len = 0;
    uint8_t *data = samplesTakeUpload(len);
    const char *why = !data ? "No file, or too big for the synth's memory"
                    : !es_sounds((const char *)data, len) ? "Not the voice data (tools/voice/voice.bin)"
                    : !storeBigWrite(VOICE_FILE, data, len) ? "No room for it, in flash or on the card" : nullptr;
    if (data) heap_caps_free(data);
    lookedAt = 0;
    // One that is in use stays until the synth starts again.
    http.send(why ? 400 : 200, "text/plain", why ? why : "OK");
  }, samplesUploadChunk);
}
