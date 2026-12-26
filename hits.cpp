// See hits.h.
#include "hits.h"
#include "audio.h"
#include "board.h"
#include "src/engine/platform.h"
#include "src/engine/wav.h"
#if BOARD_PANEL
#include "card.h"
#include "samples.h"
#endif

typedef char Names[Engine::NUM_CHANNELS][Engine::KIT_PADS][HIT_NAME];
static auto &names = engineBig<Names>();
static uint32_t changed = 0;                     // a bit for each channel whose names may not be what is loaded

const char *hitName(int ch, int pad) { return ch >= 0 && ch < Engine::NUM_CHANNELS && pad >= 0 && pad < Engine::KIT_PADS ? names[ch][pad] : ""; }

void hitSet(int ch, int pad, const char *name, size_t len) {
  if (ch < 0 || ch >= Engine::NUM_CHANNELS || pad < 0 || pad >= Engine::KIT_PADS) return;
  if (len >= HIT_NAME || memchr(name, '\n', len)) len = 0;
  char clean[HIT_NAME] = {};
  memcpy(clean, name, len);
  if (strstr(clean, "..")) clean[0] = 0;
  char *now = names[ch][pad];
  if (!strcmp(now, clean)) return;
  memcpy(now, clean, HIT_NAME);
  changed |= 1u << ch;
  engine.touch();                                // so that it is saved
}

void hitsSet(int ch, const char *text, size_t len) {
  const char *end = text + len;
  for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
    const char *stop = text < end ? (const char *)memchr(text, '\n', end - text) : nullptr;
    if (!stop) stop = end;
    hitSet(ch, pad, text, stop - text);
    text = stop < end ? stop + 1 : end;
  }
}

size_t hitsText(int ch, char *to) {
  size_t n = 0, last = 0;
  for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
    const size_t len = strlen(names[ch][pad]);
    if (pad) to[n++] = '\n';
    memcpy(to + n, names[ch][pad], len);
    n += len;
    if (len) last = n;
  }
  return last;
}

#if BOARD_PANEL
static const size_t ROOM = 640 * 1024;           // for all of them
static const size_t MOST = 128 * 1024;           // read of a file: 1.4 s at 44.1 kHz in mono, a little more than setHit keeps
static auto &loaded = engineBig<Names>();        // what each pad's sound was made from, also when that failed
static uint32_t bytes[Engine::NUM_CHANNELS][Engine::KIT_PADS];
static int atCh = -1, atPad = 0, failures = 0;   // the one being read
static uint32_t waitTill = 0;

static size_t used() { size_t n = 0; for (auto &c : bytes) for (uint32_t b : c) n += b; return n; }

static void drop(int ch, int pad) {
  if (bytes[ch][pad]) engine.setHit(ch, pad, nullptr, 0, 0);
  bytes[ch][pad] = 0;
  loaded[ch][pad][0] = 0;
}

// A file has come (or as much of it as was asked for), or not: `file` is then nullptr.
static void onFile(uint8_t *file, size_t len) {
  const int ch = atCh, pad = atPad;
  atCh = -1;
  if (!file && ++failures < 3) {                 // the card may still be starting: once more
    loaded[ch][pad][0] = 0;
    waitTill = millis() + 1500;
    return;
  }
  failures = 0;
  uint32_t rate = 0, frames = 0;
  int16_t *sound = file ? samplesDecode(file, len, rate, frames) : nullptr;
  if (!sound) { Serial.printf("Drum \"%s\" could not be loaded\n", loaded[ch][pad]); return; }
  engine.setHit(ch, pad, sound, frames, (float)rate);   // the pad may want another by now: hitsLoop sees that
  bytes[ch][pad] = 2 * frames;
}

void hitsLoop() {
  if (!changed || atCh >= 0 || cardBusy() || (int32_t)(millis() - waitTill) < 0) return;
  // First what is no longer wanted, for the room; then a file at a time.
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++)
    for (int pad = 0; pad < Engine::KIT_PADS; pad++)
      if (loaded[ch][pad][0] && strcmp(names[ch][pad], loaded[ch][pad])) drop(ch, pad);
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {
    if (!(changed >> ch & 1)) continue;
    for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
      if (!strcmp(names[ch][pad], loaded[ch][pad])) continue;
      if (used() + MOST > ROOM || samplesFileRoom() < MOST) { Serial.printf("No room for the drum \"%s\"\n", names[ch][pad]); break; }
      if (!cardRead(String(CARD_ROOT) + "/" + names[ch][pad] + ".wav", MOST, onFile)) return;
      memcpy(loaded[ch][pad], names[ch][pad], HIT_NAME);
      atCh = ch; atPad = pad;
      return;
    }
    changed &= ~(1u << ch);
  }
}
#else
void hitsLoop() {}
#endif
