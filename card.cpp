// The e-ink terminal's SD card as the Sampler's library (see card.h). The requests and replies
// are described in eink/src/files/files.h.
#include "board.h"
#if BOARD_PANEL
#include "card.h"
#include <WebServer.h>
#include <algorithm>
#include "esp_heap_caps.h"
#include "audio.h"
#include "samples.h"
#include "src/engine/wav.h"
#include "src/engine/platform.h"

namespace {

const size_t CHUNK = 3800;                 // file data in a frame (the terminal takes 4096 at most)
const uint32_t REPLY_MS = 4000, TRIES = 3;
const char *const TEMP = "/samples/.saving";

enum Status : uint8_t { OK = 0, NO_CARD = 1, NOT_FOUND = 2, EXISTS = 3, IO = 4, BAD = 5 };
enum Step { IDLE, LISTING, LOADING, SAVE_FOLDER, SAVING, SAVE_NAME, ROOM };

Step step = IDLE;
// The request waiting for its reply, kept whole to send again if no reply comes.
auto &req = engineBig<uint8_t[4096]>();
size_t reqLen = 0;
uint8_t tag = 0;
uint32_t sentAt = 0, tries = 0;

// A folder's entries: their names one after another in one buffer, all in PSRAM, so that a
// folder of thousands costs the internal memory nothing.
struct Listing {
  char *names = nullptr;
  uint32_t *at = nullptr;            // where each name starts
  uint8_t *folder = nullptr;
  uint16_t *order = nullptr;         // sorted: folders first, then by name
  size_t used = 0, cap = 0;
  int count = 0, room = 0;

  template <typename T> static bool grow(T *&p, size_t n) {
    T *q = (T *)heap_caps_realloc(p, n * sizeof(T), MALLOC_CAP_SPIRAM);
    if (q) p = q;
    return q != nullptr;
  }
  bool add(const char *name, size_t len, bool isFolder) {
    if (count >= CARD_MAX_ENTRIES) return false;
    if (count == room) {
      const int r = room ? room * 2 : 256;
      if (!grow(at, r) || !grow(folder, r) || !grow(order, r)) return false;
      room = r;
    }
    if (used + len + 1 > cap) {
      const size_t c = max(cap * 2, used + len + 1 + 8192);
      if (!grow(names, c)) return false;
      cap = c;
    }
    at[count] = used;
    folder[count] = isFolder;
    order[count] = count;
    memcpy(names + used, name, len);
    names[used + len] = 0;
    used += len + 1;
    count++;
    return true;
  }
  void sort() {
    std::sort(order, order + count, [this](uint16_t a, uint16_t b) {
      if (folder[a] != folder[b]) return folder[a] > folder[b];
      return strcasecmp(names + at[a], names + at[b]) < 0;
    });
  }
  void clear() { used = 0; count = 0; }
};
Listing building, shown;

// For the web (cardStart): the job's answer is kept until it is fetched, and the terminal's menu is told nothing.
struct Web { bool job = false, done = false; String what, why; Listing list; uint8_t *file = nullptr; uint32_t size = 0, total = 0, used = 0; };
auto &web = *new Web;

void (*taker)(uint8_t *, size_t) = nullptr;   // cardRead's
size_t takeMost = 0;

String dir, path;                    // the job's folder (a list) or file
int slot = -1;
uint8_t *file = nullptr;             // a load: the file as it arrives. A save: the file from the web, if it is not a slot's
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
  if (auto got = taker) { taker = nullptr; got(nullptr, 0); return; }
  if (web.job) {
    web.job = false;
    web.done = true;
    web.why = note;
    if (was == LISTING) { if (!note.length()) { building.sort(); std::swap(building, web.list); } building.clear(); }
    return;
  }
  if (was == LISTING) {
    if (note.length()) building.clear();
    else building.sort();
    std::swap(building, shown);
    building.clear();
    terminalCardListed(dir, note.length() ? note.c_str() : nullptr);
  } else if (note.length()) terminalCardNote(note);
}

String slotChanged() { return "Slot " + String(slot + 1) + " changed while it was being saved"; }

uint32_t saveBytes() { return file ? size : 44 + 2 * saving->len; }
bool sourceGone() { return !file && engine.sample(slot) != saving; }

void list(uint16_t from) { Req('L').u16(from).str(dir).send(); }
void read() { Req('R').u32(at).u16(CHUNK).str(path).send(); }

// The next part of the WAV file being saved: of the web's file, or the slot's header, then its sound's bytes.
void write() {
  Req r('W');
  r.u32(at).u8(at == 0 ? 1 : 0).str(TEMP);
  const uint32_t total = saveBytes();
  if (file) { r.bytes(file + at, min((uint32_t)CHUNK, total - at)).send(); return; }
  for (uint32_t end = min(total, at + (uint32_t)CHUNK), i = at; i < end;) {
    if (i < 44) { const uint32_t n = min(end, (uint32_t)44) - i; r.bytes(head + i, n); i += n; }
    else { const uint32_t n = end - i; r.bytes((const uint8_t *)saving->data + (i - 44), n); i += n; }
  }
  r.send();
}

String savedPath() { return String(CARD_ROOT) + "/" + name + (suffix ? " " + String(suffix + 1) : String()) + ".wav"; }
void rename() { Req('N').str(TEMP).str(file ? path : savedPath()).send(); }

void progress(const char *what) {
  const uint32_t total = step == LOADING ? size : saveBytes();
  if (taker || web.job || millis() - noted < 1500 || !total) return;
  noted = millis();
  terminalCardNote(String(what) + " " + String((uint64_t)at * 100 / total) + "%");
}

}  // namespace

bool cardBusy() { return step != IDLE; }

bool cardList(const String &folder) {
  if (step != IDLE) return false;
  step = LISTING;
  dir = folder;
  building.clear();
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

bool cardRead(const String &p, size_t most, void (*got)(uint8_t *, size_t)) {
  if (!cardLoad(p, 0)) return false;
  taker = got;
  takeMost = most;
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
  if (auto got = taker) { taker = nullptr; got(nullptr, 0); }
  web.job = false;
  if (file) heap_caps_free(file);
  file = nullptr;
  saving = nullptr;
  building.clear();
}

int cardEntries() { return shown.count; }
const char *cardEntry(int i, bool *folder) {
  if (i < 0 || i >= shown.count) return "";
  const int k = shown.order[i];
  if (folder) *folder = shown.folder[k];
  return shown.names + shown.at[k];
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
      bool full = false;
      for (size_t i = 3; i + 6 <= len; count++) {
        const bool folder = m[i] & 1;
        const size_t n = m[i + 5];
        if (i + 6 + n > len) break;
        const char *e = (const char *)m + i + 6;
        i += 6 + n;
        if (!n || e[0] == '.') continue;
        if (!folder && !(n >= 4 && !strncasecmp(e + n - 4, ".wav", 4))) continue;
        full = full || !building.add(e, n, folder);
      }
      if (more && count > from && !full) return list(count);
      return finish("");
    }
    case LOADING: {
      if (status) return finish(String(statusText(status)) + ": " + baseName(path));
      if (len < 8 || le32(m + 4) != at) return finish(statusText(BAD));
      if (!file) {
        size = le32(m);
        if (taker) size = min(size, (uint32_t)takeMost);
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
      if (auto got = taker) { taker = nullptr; step = IDLE; return got(whole, size); }
      if (web.job) { web.file = whole; web.size = size; return finish(""); }
      const char *why = samplesPutWav(slot, into, path, whole, size);   // takes `whole`
      return finish(why ? String(why) + ": " + fileName : "Slot " + String(slot + 1) + " is now " + into + (sampleLoopText(slot).length() ? ": " + sampleLoopText(slot) : String()));
    }
    case SAVE_FOLDER:
      if (status) return finish(statusText(status));
      if (sourceGone()) return finish(slotChanged());
      step = SAVING;
      return write();
    case SAVING:
      if (status) { finish(statusText(status)); return; }
      if (sourceGone()) {   // replaced while it was being saved
        finish(slotChanged());
        Req('D').str(TEMP).send();   // nobody waits for the reply
        reqLen = 0;
        return;
      }
      at = min(at + (uint32_t)CHUNK, saveBytes());
      if (at < saveBytes()) { progress("Saving"); return write(); }
      step = SAVE_NAME;
      return rename();
    case SAVE_NAME:
      if (status == NOT_FOUND && file && tries > 1) return finish("");   // renamed the first time, its reply lost
      if (status == EXISTS && !file && ++suffix < 99) return rename();
      if (status) {
        finish(statusText(status));
        Req('D').str(TEMP).send();
        reqLen = 0;
        return;
      }
      if (file) return finish("");
      return finish("Saved as " + savedPath().substring(strlen(CARD_ROOT) + 1));
    case ROOM:
      if (status || len < 8) return finish(statusText(status ? status : BAD));
      web.total = le32(m);
      web.used = le32(m + 4);
      return finish("");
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

// The card over HTTP. Reading it takes several rounds of the main loop, so an answer 202 means: ask the same again.
//   GET  /card?dir=/samples/X        the folder's entries, one a line; a folder's name ends in /
//   GET  /card.wav?path=/samples/X/Y.wav   a file as it is
//   GET  /card.room                  the card's size and what is used, in KB: "TOTAL USED"
//   POST /card.put?path=/samples/X/Y.wav   a file (a form upload) onto the card, its folder made if need be; one
//                                    already there is never replaced. Answers 202; then GET the same address: 200 once written
//   POST /card.load?path=...&slot=N  a file into slot N (1-16), as from the terminal's menu; its title bar says how it goes
void cardStart(WebServer &http) {
  static WebServer &h = http;
  auto freeFile = [] { if (web.file) heap_caps_free(web.file); web.file = nullptr; };
  static auto ready = [freeFile](const String &what, char job) {   // true: the answer to `what` is there. Else it is asked for, or has failed
    if (job != 'I' && (what.indexOf("..") >= 0 || !what.startsWith(CARD_ROOT))) { h.send(400, "text/plain", "Only what is under /samples"); return false; }
    if (web.done && web.what == what) {
      web.done = false;
      if (!web.why.length()) return true;
      h.send(404, "text/plain", web.why);
      return false;
    }
    if (step == IDLE) {
      freeFile();
      web.done = false;
      web.job = true;
      web.what = what;
      if (job == 'L') cardList(what);
      else if (job == 'R') cardLoad(what, 0);
      else { step = ROOM; Req('I').send(); }
    }
    h.send(202, "text/plain", "Reading");
    return false;
  };
  http.on("/card", HTTP_GET, [] {
    if (!ready(h.arg("dir"), 'L')) return;
    h.setContentLength(CONTENT_LENGTH_UNKNOWN);
    h.send(200, "text/plain; charset=utf-8", "");
    String part;
    for (int i = 0; i < web.list.count; i++) {
      const int k = web.list.order[i];
      part += web.list.names + web.list.at[k];
      part += web.list.folder[k] ? "/\n" : "\n";
      if (part.length() > 2000) { h.sendContent(part); part = ""; }
    }
    if (part.length()) h.sendContent(part);
    h.sendContent("");
  });
  http.on("/card.wav", HTTP_GET, [freeFile] {
    if (!ready(h.arg("path"), 'R')) return;
    h.setContentLength(web.size);
    h.send(200, "audio/wav", "");
    for (size_t at = 0; at < web.size; at += 4096) h.sendContent((const char *)web.file + at, min((size_t)4096, (size_t)(web.size - at)));
    freeFile();
  });
  http.on("/card.room", HTTP_GET, [] {
    if (ready("room", 'I')) h.send(200, "text/plain", String(web.total) + " " + String(web.used));
  });
  http.on("/card.put", HTTP_POST, [freeFile] {
    size_t len = 0;
    uint8_t *data = samplesTakeUpload(len);
    const String to = h.arg("path");
    const char *why = !data ? "No file, or too big for the synth's memory"
                    : to.indexOf("..") >= 0 || !to.startsWith((String(CARD_ROOT) + "/").c_str()) || to.length() > 200 || !isWav(to) ? "path=/samples/... .wav" : nullptr;
    if (why || step != IDLE) {
      if (data) heap_caps_free(data);
      return why ? h.send(400, "text/plain", why) : h.send(503, "text/plain", "The card is busy");
    }
    freeFile();
    web.done = false;
    web.job = true;
    web.what = "put " + to;
    path = to;
    file = data;
    size = len;
    at = 0;
    step = SAVE_FOLDER;
    Req('M').str(to.substring(0, to.lastIndexOf('/'))).send();
    h.send(202, "text/plain", "Writing");
  }, samplesUploadChunk);
  http.on("/card.put", HTTP_GET, [] {
    if (web.what != "put " + h.arg("path") || (!web.job && !web.done)) return h.send(404, "text/plain", "Not under way");
    if (web.job) return h.send(202, "text/plain", "Writing");
    h.send(web.why.length() ? 409 : 200, "text/plain", web.why.length() ? web.why : String("OK"));
  });
  http.on("/card.load", HTTP_POST, [] {
    const String path = h.arg("path");
    const int slot = h.arg("slot").toInt() - 1;
    if (path.indexOf("..") >= 0 || !path.startsWith(CARD_ROOT) || slot < 0 || slot >= Engine::SAMPLE_SLOTS) return h.send(400, "text/plain", "path=/samples/... and slot=1 to 16");
    if (!cardLoad(path, slot)) return h.send(503, "text/plain", "The card is busy");
    h.send(200, "text/plain", "OK");
  });
}
#endif
