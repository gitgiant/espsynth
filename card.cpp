// The e-ink terminal's SD card as the Sampler's library (see card.h). The requests and replies
// are described in eink/src/files/files.h.
#include "card.h"
#include <algorithm>
#include "esp_heap_caps.h"
#include "audio.h"
#include "samples.h"
#include "src/engine/wav.h"

namespace {

const size_t CHUNK = 3800;                 // file data in a frame (the terminal takes 4096 at most)
const uint32_t REPLY_MS = 4000, TRIES = 3;
const int MAX_ENTRIES = 200;
const char *const TEMP = "/samples/.saving";

enum Status : uint8_t { OK = 0, NO_CARD = 1, NOT_FOUND = 2, EXISTS = 3, IO = 4, BAD = 5 };
enum Step { IDLE, LISTING, LOADING, SAVE_FOLDER, SAVING, SAVE_NAME };

Step step = IDLE;
// The request waiting for its reply, kept whole to send again if no reply comes.
uint8_t req[4096];
size_t reqLen = 0;
uint8_t tag = 0;
uint32_t sentAt = 0, tries = 0;

String dir, path;                    // the job's folder (a list) or file
std::vector<CardEntry> entries;
int slot = -1;
uint8_t *file = nullptr;             // a load: the file as it arrives
uint32_t size = 0, at = 0, noted = 0;
const Engine::Sample *saving = nullptr;   // a save: the sound, and its WAV header
uint8_t head[44];
String name;
int suffix = 0;

uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

struct Req {
  size_t n = 2;
  explicit Req(char op) { req[0] = op; req[1] = ++tag; }
  Req &u8(uint8_t v) { req[n++] = v; return *this; }
  Req &u16(uint16_t v) { return u8(v).u8(v >> 8); }
  Req &u32(uint32_t v) { return u16(v).u16(v >> 16); }
  Req &str(const String &s) {
    const size_t len = min((size_t)s.length(), (size_t)255);
    req[n++] = len;
    memcpy(req + n, s.c_str(), len);
    n += len;
    return *this;
  }
  Req &bytes(const uint8_t *p, size_t len) { memcpy(req + n, p, len); n += len; return *this; }
  void send() {
    reqLen = n;
    sentAt = millis();
    tries = 1;
    terminalCardSend(req, reqLen);
  }
};

const char *statusText(uint8_t s) {
  switch (s) {
    case NO_CARD: return "No SD card in the terminal";
    case NOT_FOUND: return "Not on the card";
    case EXISTS: return "Already on the card";
    case IO: return "The card could not be read or written";
    default: return "The terminal did not understand";
  }
}

String baseName(const String &p) { return p.substring(p.lastIndexOf('/') + 1); }

bool isWav(const String &n) {
  String low = n;
  low.toLowerCase();
  return low.endsWith(".wav");
}

// A file name as a slot name: 1 to 24 letters, digits, spaces, - and _ (storeNameOk).
String slotName(const String &fileName) {
  String n = fileName;
  if (isWav(n)) n.remove(n.length() - 4);
  String out;
  for (size_t i = 0; i < n.length() && out.length() < 24; i++) {
    const char c = n[i];
    out += isalnum((uint8_t)c) || c == ' ' || c == '-' || c == '_' ? c : '_';
  }
  out.trim();
  return out.length() ? out : String("Sample");
}

void finish(const String &note) {
  if (file) heap_caps_free(file);
  file = nullptr;
  saving = nullptr;
  const Step was = step;
  step = IDLE;
  reqLen = 0;
  if (was == LISTING) {
    terminalCardListed(dir, entries, note.length() ? note.c_str() : nullptr);
    entries.clear();
  } else if (note.length()) terminalCardNote(note);
}

void list(uint16_t from) { Req('L').u16(from).str(dir).send(); }
void read() { Req('R').u32(at).u16(CHUNK).str(path).send(); }

// The next part of the WAV file being saved: its header, then the sound's bytes.
void write() {
  Req r('W');
  r.u32(at).u8(at == 0 ? 1 : 0).str(TEMP);
  const uint32_t total = 44 + 2 * saving->len;
  for (uint32_t end = min(total, at + (uint32_t)CHUNK), i = at; i < end;) {
    if (i < 44) { const uint32_t n = min(end, (uint32_t)44) - i; r.bytes(head + i, n); i += n; }
    else { const uint32_t n = end - i; r.bytes((const uint8_t *)saving->data + (i - 44), n); i += n; }
  }
  r.send();
}

String savedPath() { return String(CARD_ROOT) + "/" + name + (suffix ? " " + String(suffix + 1) : String()) + ".wav"; }
void rename() { Req('N').str(TEMP).str(savedPath()).send(); }

void progress(const char *what) {
  const uint32_t total = step == LOADING ? size : 44 + 2 * saving->len;
  if (millis() - noted < 1500 || !total) return;
  noted = millis();
  terminalCardNote(String(what) + " " + String((uint64_t)at * 100 / total) + "%");
}

}  // namespace

bool cardBusy() { return step != IDLE; }

bool cardList(const String &folder) {
  if (step != IDLE) return false;
  step = LISTING;
  dir = folder;
  entries.clear();
  list(0);
  return true;
}

bool cardLoad(const String &p, int s) {
  if (step != IDLE || s < 0 || s >= Engine::SAMPLE_SLOTS) return false;
  step = LOADING;
  path = p;
  slot = s;
  size = at = 0;
  noted = millis();
  read();
  return true;
}

bool cardSave(int s) {
  if (step != IDLE || s < 0 || s >= Engine::SAMPLE_SLOTS || !(saving = engine.sample(s))) return false;
  step = SAVE_FOLDER;
  slot = s;
  name = slotName(sampleName(s));
  suffix = 0;
  at = 0;
  noted = millis();
  wavHeader(head, (uint32_t)saving->rate, saving->len);
  Req('M').str(CARD_ROOT).send();
  return true;
}

void cardStop() {
  if (step == IDLE) return;
  step = IDLE;   // nobody to tell
  if (file) heap_caps_free(file);
  file = nullptr;
  saving = nullptr;
  entries.clear();
}

void cardFromTerminal(const uint8_t *m, size_t len) {
  if (step == IDLE || !reqLen || len < 3 || m[0] != (req[0] | 0x80) || m[1] != req[1]) return;   // not the one waited for
  const uint8_t status = m[2];
  m += 3; len -= 3;
  reqLen = 0;
  switch (step) {
    case LISTING: {
      if (status) return finish(statusText(status));
      if (len < 3) return finish(statusText(BAD));
      const uint16_t from = m[0] | m[1] << 8;
      const bool more = m[2];
      int count = from;
      for (size_t i = 3; i + 6 <= len; count++) {
        const bool folder = m[i] & 1;
        const uint32_t sz = le32(m + i + 1);
        const size_t n = m[i + 5];
        if (i + 6 + n > len) break;
        String e;
        e.concat((const char *)m + i + 6, n);
        i += 6 + n;
        if (e[0] == '.' || (!folder && !isWav(e)) || (int)entries.size() >= MAX_ENTRIES) continue;
        entries.push_back({e, folder, sz});
      }
      if (more && count > from && (int)entries.size() < MAX_ENTRIES) return list(count);
      std::sort(entries.begin(), entries.end(), [](const CardEntry &a, const CardEntry &b) {
        if (a.folder != b.folder) return a.folder;
        return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
      });
      return finish("");
    }
    case LOADING: {
      if (status) return finish(String(statusText(status)) + ": " + baseName(path));
      if (len < 8 || le32(m + 4) != at) return finish(statusText(BAD));
      if (!file) {
        size = le32(m);
        if (size < 44) return finish("Not a WAV file: " + baseName(path));
        if (size > samplesFileRoom())
          return finish("Too big for the synth's memory: " + baseName(path) + " (" + String(size >> 10) + " KB)");
        if (!(file = (uint8_t *)heap_caps_malloc(size, MALLOC_CAP_SPIRAM))) return finish("Not enough memory for " + baseName(path));
      }
      const size_t n = min((size_t)(len - 8), (size_t)(size - at));
      if (!n) return finish("The file ended early: " + baseName(path));
      memcpy(file + at, m + 8, n);
      at += n;
      if (at < size) { progress("Loading"); return read(); }
      const String fileName = baseName(path), into = slotName(fileName);
      uint8_t *whole = file;
      file = nullptr;
      const char *why = samplesPutWav(slot, into, whole, size);   // takes `whole`
      return finish(why ? String(why) + ": " + fileName : "Slot " + String(slot + 1) + " is now " + into);
    }
    case SAVE_FOLDER:
      if (status) return finish(statusText(status));
      step = SAVING;
      return write();
    case SAVING:
      if (status) { finish(statusText(status)); return; }
      if (engine.sample(slot) != saving) {   // replaced while it was being saved
        finish("Slot " + String(slot + 1) + " changed while it was being saved");
        Req('D').str(TEMP).send();   // nobody waits for the reply
        reqLen = 0;
        return;
      }
      at = min(at + (uint32_t)CHUNK, 44 + 2 * saving->len);
      if (at < 44 + 2 * saving->len) { progress("Saving"); return write(); }
      step = SAVE_NAME;
      return rename();
    case SAVE_NAME:
      if (status == EXISTS && ++suffix < 99) return rename();
      if (status) {
        finish(statusText(status));
        Req('D').str(TEMP).send();
        reqLen = 0;
        return;
      }
      return finish("Saved as " + savedPath().substring(strlen(CARD_ROOT) + 1));
    default:
      break;
  }
}

void cardLoop() {
  if (step == IDLE || !reqLen || millis() - sentAt < REPLY_MS) return;
  if (tries >= TRIES) {
    const Step was = step;
    finish("The terminal did not answer");
    if (was == SAVING || was == SAVE_NAME) { Req('D').str(TEMP).send(); reqLen = 0; }
    return;
  }
  tries++;
  sentAt = millis();
  terminalCardSend(req, reqLen);   // the same request again (a damaged frame is dropped)
}
