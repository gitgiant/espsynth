// The Sampler's sounds on the board (see samples.h).
// A saved sound: "SYNSMP1\n", the name (28 bytes, zero-padded), uint16 the tempo its file or name gave
// (0.01 bpm, 0: none; bytes that used to be the name's, always 0), 2 bytes 0, uint32 sample rate, uint32 length
// in samples, then the samples (16-bit mono, little-endian).
// A saved table: "SYNTAB1\n", the name (32 bytes), the 8 frames' gains (float), then the frames as the
// engine keeps them (Engine::tableData), so that nothing is worked out again at start-up.
#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include "esp_heap_caps.h"
#include "samples.h"
#include "audio.h"
#include "store.h"
#include "web.h"
#include "protocol.h"
#include "src/engine/wav.h"
#include "src/engine/platform.h"

static const int SLOTS = Engine::SAMPLE_SLOTS;
static const size_t HDR = 48, NAME_LEN = 32, TEMPO_AT = 36;
static const size_t PSRAM_KEEP = 512 * 1024;     // left free for everything else
static String names[SLOTS], tableNames[WT_USER];
static const size_t TABLE_BYTES = WT_FRAMES * WT_FRAME_LEN * sizeof(int16_t), GAIN_BYTES = WT_FRAMES * sizeof(float);
static WebServer *http;

static String path(int slot) { return "/samples/" + String(slot + 1) + ".smp"; }
static String tablePath(int user) { return "/tables/" + String(user + 1) + ".wtb"; }

static size_t psramRoom() {
  const size_t big = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  return big > PSRAM_KEEP ? big - PSRAM_KEEP : 0;
}
static size_t flashRoom() {
  const size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
  return total > used + 64 * 1024 ? total - used - 64 * 1024 : 0;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t x) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(x >> (8 * i)); }

void samplesLoad() {
  LittleFS.mkdir("/samples");
  audioQuietBegin();                             // reading flash makes the audio late: nothing plays yet anyway
  for (int s = 0; s < SLOTS; s++) {
    File f = LittleFS.open(path(s), "r");
    if (!f) continue;
    uint8_t h[HDR];
    const bool headOk = f.read(h, HDR) == HDR && !memcmp(h, "SYNSMP1\n", 8);
    const uint32_t rate = le32(h + 40), len = le32(h + 44);
    int16_t *data = headOk && len >= 2 && f.size() >= HDR + 2 * len ? (int16_t *)heap_caps_malloc(2 * len, MALLOC_CAP_SPIRAM) : nullptr;
    if (data && f.read((uint8_t *)data, 2 * len) == 2 * len) {
      h[TEMPO_AT - 1] = 0;
      names[s] = String((const char *)h + 8);
      engine.setSample(s, data, len, (float)rate, (h[TEMPO_AT] | h[TEMPO_AT + 1] << 8) * 0.01f);
      Serial.printf("Sample %d \"%s\": %u samples at %u Hz\n", s + 1, names[s].c_str(), (unsigned)len, (unsigned)rate);
    } else {
      if (data) heap_caps_free(data);
      Serial.printf("Sample %d could not be loaded\n", s + 1);
    }
    f.close();
  }
  LittleFS.mkdir("/tables");
  for (int t = 0; t < WT_USER; t++) {
    File f = LittleFS.open(tablePath(t), "r");
    if (!f) continue;
    uint8_t h[HDR];
    if (f.size() == HDR + GAIN_BYTES + TABLE_BYTES && f.read(h, HDR) == HDR && !memcmp(h, "SYNTAB1\n", 8) &&
        f.read((uint8_t *)engine.tableGains(t), GAIN_BYTES) == GAIN_BYTES && f.read((uint8_t *)engine.tableData(t), TABLE_BYTES) == TABLE_BYTES) {
      h[8 + NAME_LEN - 1] = 0;
      tableNames[t] = String((const char *)h + 8);
      Serial.printf("Wavetable User %d \"%s\"\n", t + 1, tableNames[t].c_str());
    } else {
      engine.clearTable(t);
      Serial.printf("Wavetable User %d could not be loaded\n", t + 1);
    }
    f.close();
  }
  audioQuietEnd();
}

size_t tablesList(uint8_t *msg, size_t cap) {
  size_t n = 0;
  msg[n++] = MSG_TABLE_LIST;
  for (int t = 0; t < WT_USER; t++) {
    if (!tableNames[t].length() || n + 2 + tableNames[t].length() > cap) continue;
    msg[n++] = (uint8_t)t;
    msg[n++] = (uint8_t)tableNames[t].length();
    memcpy(msg + n, tableNames[t].c_str(), tableNames[t].length()); n += tableNames[t].length();
  }
  return n;
}

size_t samplesList(uint8_t *msg, size_t cap) {
  size_t n = 0;
  msg[n++] = MSG_SAMPLE_LIST;
  size_t room = min(psramRoom(), flashRoom()) / 2;           // in samples
  put32(msg + n, (uint32_t)room); n += 4;
  for (int s = 0; s < SLOTS; s++) {
    const Engine::Sample *x = engine.sample(s);
    if (!x || n + 13 + names[s].length() > cap) continue;
    msg[n++] = (uint8_t)s;
    put32(msg + n, x->len); n += 4;
    put32(msg + n, (uint32_t)x->rate); n += 4;
    const uint32_t bpm = (uint32_t)lroundf(x->loop.bpm * 100);
    msg[n++] = (uint8_t)bpm; msg[n++] = (uint8_t)(bpm >> 8);
    msg[n++] = (uint8_t)min(255.0f, x->loop.beats);
    msg[n++] = (uint8_t)names[s].length();
    memcpy(msg + n, names[s].c_str(), names[s].length()); n += names[s].length();
  }
  return n;
}

// ---------- upload ----------

static uint8_t *up = nullptr;                    // the file as it arrives, in PSRAM
static size_t upLen = 0, upCap = 0;
static bool upTooBig = false;

static void upFree() { if (up) heap_caps_free(up); up = nullptr; upLen = upCap = 0; }

static void onChunk() {
  HTTPUpload &u = http->upload();
  if (u.status == UPLOAD_FILE_START) {
    // The whole request's length is a little more than the file's: room for it all at once.
    upFree();
    const size_t want = http->clientContentLength();
    upTooBig = want == 0 || want > psramRoom();
    if (!upTooBig && !(up = (uint8_t *)heap_caps_malloc(want, MALLOC_CAP_SPIRAM))) upTooBig = true;
    upCap = upTooBig ? 0 : want;
  } else if (u.status == UPLOAD_FILE_WRITE && !upTooBig) {
    if (upLen + u.currentSize > upCap) { upFree(); upTooBig = true; return; }
    memcpy(up + upLen, u.buf, u.currentSize);
    upLen += u.currentSize;
  } else if (u.status == UPLOAD_FILE_ABORTED) { upFree(); upTooBig = true; }
}

static void answer(bool ok, const String &why) {
  upFree();
  http->send(ok ? 200 : 400, "text/plain", ok ? String("OK") : why);
  if (ok) webSendSampleList();
}

static int slotArg() {
  const int s = http->arg("slot").toInt() - 1;
  return s >= 0 && s < SLOTS ? s : -1;
}

// Writes a header and up to two blocks of data to flash (to a second file first, so that a power
// cut leaves the old one), with the sound faded out.
static bool writeParts(const String &to, const uint8_t *h, const uint8_t *d1, size_t n1, const uint8_t *d2 = nullptr, size_t n2 = 0) {
  const uint32_t t0 = millis();
  audioQuietBegin();
  File f = LittleFS.open("/samples/new.tmp", "w", true);
  bool ok = f && f.write(h, HDR) == HDR;
  for (const auto &part : {std::make_pair(d1, n1), std::make_pair(d2, n2)})
    for (size_t at = 0; ok && at < part.second; at += 32768) {
      const size_t n = min((size_t)32768, part.second - at);
      ok = f.write(part.first + at, n) == n;
    }
  if (f) f.close();
  if (ok) ok = LittleFS.rename("/samples/new.tmp", to);
  else LittleFS.remove("/samples/new.tmp");
  const uint32_t late = audioQuietEnd();
  Serial.printf("%s: %u bytes %s in %u ms, %u late audio buffers (hidden by the fade)\n", to.c_str(),
                (unsigned)(HDR + n1 + n2), ok ? "written" : "NOT written", (unsigned)(millis() - t0), (unsigned)late);
  return ok;
}

static void header(uint8_t *h, const char *magic, const String &name) {
  memset(h, 0, HDR);
  memcpy(h, magic, 8);
  memcpy(h + 8, name.c_str(), min((size_t)name.length(), NAME_LEN - 1));
}

static bool save(int slot, const String &name, const int16_t *data, uint32_t len, uint32_t rate, float said) {
  uint8_t h[HDR];
  header(h, "SYNSMP1\n", name);
  const uint32_t bpm = (uint32_t)lroundf(said * 100);
  h[TEMPO_AT] = (uint8_t)bpm; h[TEMPO_AT + 1] = (uint8_t)(bpm >> 8);
  put32(h + 40, rate); put32(h + 44, len);
  return writeParts(path(slot), h, (const uint8_t *)data, 2 * (size_t)len);
}

// A WAV file in PSRAM, turned into 16-bit mono in place (or `out` is a new buffer for 8-bit mono,
// which would grow). Afterwards `out` belongs to the caller; `file` is nullptr if `out` is made
// from it, and is still the caller's otherwise. Returns the reason on a problem.
static const char *decodeWav(uint8_t *&file, size_t len, WavInfo &w, int16_t *&out) {
  const char *why = "";
  if (!file || !wavParse(file, min(len, (size_t)65536), len, w, &why)) return why;
  if (w.channels * (w.bits / 8) >= 2) out = (int16_t *)file;
  else if (!(out = (int16_t *)heap_caps_malloc(2 * (size_t)w.frames, MALLOC_CAP_SPIRAM))) return "Not enough memory for this sound";
  wavDecode(file + w.dataAt, w.frames, w, out);
  if (out == (int16_t *)file) {
    int16_t *small = (int16_t *)heap_caps_realloc(file, 2 * (size_t)w.frames, MALLOC_CAP_SPIRAM);
    if (small) out = small;
    file = nullptr;
  }
  return nullptr;
}

// The uploaded file, decoded as decodeWav does.
static const char *decodeUpload(WavInfo &w, int16_t *&out) {
  if (upTooBig) return "The file is too big: there is not enough memory for it";
  const char *why = decodeWav(up, upLen, w, out);
  if (!up) upLen = upCap = 0;                    // now the caller's: not freed with the upload
  return why;
}

static void onTable() {
  const int t = http->arg("n").toInt() - 1;
  const String name = http->arg("name");
  if (t < 0 || t >= WT_USER) return answer(false, "Imported tables are User 1 to User 4");
  if (!storeNameOk(name)) return answer(false, "Table names are 1 to 24 letters, digits, spaces, - or _");
  WavInfo w;
  int16_t *x = nullptr;
  if (const char *why = decodeUpload(w, x)) return answer(false, why);
  const int len = w.frames % 2048 == 0 ? 2048 : (int)w.frames;
  if (len > 4096) {
    heap_caps_free(x);
    return answer(false, "A wavetable file is one cycle (up to 4096 samples) or cycles of 2048 samples one after another");
  }
  const int count = min((int)(w.frames / len), 256);
  engine.importTable(t, x, count, len);
  heap_caps_free(x);
  uint8_t h[HDR];
  header(h, "SYNTAB1\n", name);
  if (!writeParts(tablePath(t), h, (const uint8_t *)engine.tableGains(t), GAIN_BYTES, (const uint8_t *)engine.tableData(t), TABLE_BYTES))
    return answer(false, "Could not write the table to flash (it plays until the synth restarts)");
  tableNames[t] = name;
  Serial.printf("Wavetable User %d \"%s\": %d cycles of %d samples\n", t + 1, name.c_str(), count, len);
  answer(true, "");
}

// A decoded sound (`out`, taken whatever happens) into a slot and flash. Returns the reason on a problem.
static const char *putSample(int slot, const String &name, const WavInfo &w, int16_t *out, float said) {
  if ((size_t)w.frames * 2 > flashRoom()) {
    heap_caps_free(out);
    return "There is not enough room left in flash for this sound";
  }
  if (!save(slot, name, out, w.frames, w.rate, said)) {
    heap_caps_free(out);
    return "Could not write the sound to flash";
  }
  names[slot] = name;
  engine.setSample(slot, out, w.frames, (float)w.rate, said);
  Serial.printf("Sample %d \"%s\": %u samples at %u Hz (%u channels, %u bits%s)\n", slot + 1, name.c_str(), (unsigned)w.frames,
                (unsigned)w.rate, w.channels, w.bits, w.isFloat ? ", float" : "");
  return nullptr;
}

static void onUpload() {
  const int slot = slotArg();
  const String name = http->arg("name");
  if (slot < 0) return answer(false, "Sample slots are 1 to 16");
  if (!storeNameOk(name)) return answer(false, "Sample names are 1 to 24 letters, digits, spaces, - or _");
  WavInfo w;
  int16_t *out = nullptr;
  const float inFile = up ? wavTempo(up, upLen) : 0;
  if (const char *why = decodeUpload(w, out)) return answer(false, why);
  const float said = tempoSaid(http->arg("file").c_str(), inFile, w.frames / (float)w.rate);
  if (const char *why = putSample(slot, name, w, out, said)) return answer(false, why);
  answer(true, "");
}

void samplesUploadChunk() { onChunk(); }
uint8_t *samplesTakeUpload(size_t &len) {
  uint8_t *f = upTooBig ? nullptr : up;
  len = upLen;
  up = nullptr;
  upLen = upCap = 0;
  return f;
}
int16_t *samplesDecode(uint8_t *file, size_t len, uint32_t &rate, uint32_t &frames) {
  WavInfo w;
  int16_t *out = nullptr;
  const char *why = decodeWav(file, len, w, out);
  if (file) heap_caps_free(file);
  rate = w.rate; frames = w.frames;
  return why ? nullptr : out;
}
size_t samplesFileRoom() { return psramRoom(); }
String sampleName(int slot) { return slot >= 0 && slot < SLOTS && engine.sample(slot) ? names[slot] : String(); }

String sampleLoopText(int slot) {
  const Engine::Sample *s = slot >= 0 && slot < SLOTS ? engine.sample(slot) : nullptr;
  if (!s || s->loop.bpm <= 0) return String();
  const String bpm = fabsf(s->loop.bpm - roundf(s->loop.bpm)) < 0.05f ? String((int)lroundf(s->loop.bpm)) : String(s->loop.bpm, 1);
  return "loop, " + String((int)s->loop.beats) + " beats at " + bpm + " bpm";
}

const char *samplesPutWav(int slot, const String &name, const String &file, uint8_t *wav, size_t len) {
  const char *why = nullptr;
  WavInfo w;
  int16_t *out = nullptr;
  if (slot < 0 || slot >= SLOTS) why = "Sample slots are 1 to 16";
  else if (!storeNameOk(name)) why = "Sample names are 1 to 24 letters, digits, spaces, - or _";
  else {
    const float inFile = wavTempo(wav, len);
    if (!(why = decodeWav(wav, len, w, out))) why = putSample(slot, name, w, out, tempoSaid(file.c_str(), inFile, w.frames / (float)w.rate));
  }
  if (wav) heap_caps_free(wav);
  if (!why) webSendSampleList();
  return why;
}

void samplesStart(WebServer &server) {
  http = &server;
  http->on("/sample", HTTP_POST, onUpload, onChunk);
  http->on("/table", HTTP_POST, onTable, onChunk);
  http->on("/table.clear", HTTP_POST, [] {
    const int t = http->arg("n").toInt() - 1;
    if (t < 0 || t >= WT_USER) return answer(false, "Imported tables are User 1 to User 4");
    audioQuietBegin();
    LittleFS.remove(tablePath(t));
    audioQuietEnd();
    engine.clearTable(t);
    tableNames[t] = "";
    answer(true, "");
  });
  http->on("/sample.clear", HTTP_POST, [] {
    const int slot = slotArg();
    if (slot < 0) return answer(false, "Sample slots are 1 to 16");
    audioQuietBegin();
    LittleFS.remove(path(slot));
    audioQuietEnd();
    engine.setSample(slot, nullptr, 0, 0);
    names[slot] = "";
    answer(true, "");
  });
  http->on("/sample.wav", HTTP_GET, [] {
    const int slot = slotArg();
    const Engine::Sample *s = slot >= 0 ? engine.sample(slot) : nullptr;
    if (!s) return http->send(404, "text/plain", "No sound in that slot");
    uint8_t h[44];
    wavHeader(h, (uint32_t)s->rate, s->len);
    http->sendHeader("Content-Disposition", "attachment; filename=\"" + names[slot] + ".wav\"");
    http->sendHeader("Cache-Control", "no-store");
    http->setContentLength(44 + 2 * (size_t)s->len);
    http->send(200, "audio/wav", "");
    http->sendContent((const char *)h, 44);
    for (size_t at = 0; at < 2 * (size_t)s->len; at += 4096)
      http->sendContent((const char *)s->data + at, min((size_t)4096, 2 * (size_t)s->len - at));
  });
  http->on("/sample.peaks", HTTP_GET, [] {
    const int slot = slotArg();
    const Engine::Sample *s = slot >= 0 ? engine.sample(slot) : nullptr;
    if (!s) return http->send(404, "text/plain", "No sound in that slot");
    static auto &peaks = engineBig<int8_t[1024]>();
    for (int i = 0; i < 512; i++) {
      const uint32_t a = (uint64_t)s->len * i / 512, b = max(a + 1, (uint32_t)((uint64_t)s->len * (i + 1) / 512));
      int lo = 32767, hi = -32768;
      for (uint32_t k = a; k < b && k < s->len; k++) { lo = min(lo, (int)s->data[k]); hi = max(hi, (int)s->data[k]); }
      peaks[2 * i] = (int8_t)(lo >> 8); peaks[2 * i + 1] = (int8_t)(hi >> 8);
    }
    http->sendHeader("Cache-Control", "no-store");
    http->setContentLength(sizeof(peaks));
    http->send(200, "application/octet-stream", "");
    http->sendContent((const char *)peaks, sizeof(peaks));
  });
}
