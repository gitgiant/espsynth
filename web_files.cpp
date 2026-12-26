// Songs and patches as files, over HTTP (port 80), for the page's Download and Upload buttons:
//   GET  /song.sng?name=N    a saved song's file; without a name, the current song (built now)
//   POST /song.sng?name=N    a song file (a form upload), checked and saved on the board as N
//   GET  /patch.txt?name=N   a saved patch
//   POST /patch.txt?name=N   a patch file, saved as N
//   POST /song.card?name=N   moves a saved song from flash to the SD card (tools/to_card.py)
//   GET  /storage            what is in flash (storeFiles)
//   GET  /simulator          the simulator, for the page's window: "/simulator.gz", on the card or in flash, is its 8-letter
//                            hash and the packed page. POST puts it there (tools/simulator/put.py), GET /simulator.id: the hash
// Uploads answer 200 "OK" or 400 with the reason, and every page gets the new lists.
#include <Arduino.h>
#include <WebServer.h>
#include <vector>
#include "esp_heap_caps.h"
#include "audio.h"
#include "samples.h"
#include "web.h"
#include "store.h"

static WebServer *http;
static std::vector<uint8_t> upload;
static bool tooBig = false;
static const size_t UPLOAD_MAX = 512 * 1024;

static void sendFile(const String &name, const char *ext, const char *type, const uint8_t *data, size_t len) {
  http->sendHeader("Content-Disposition", "attachment; filename=\"" + (name.length() ? name : String("song")) + ext + "\"");
  http->sendHeader("Cache-Control", "no-store");
  http->setContentLength(len);
  http->send(200, type, "");
  http->sendContent((const char *)data, len);
}

static void onChunk() {
  HTTPUpload &up = http->upload();
  if (up.status == UPLOAD_FILE_START) { upload.clear(); tooBig = false; }
  else if (up.status == UPLOAD_FILE_WRITE) {
    if (upload.size() + up.currentSize > UPLOAD_MAX) tooBig = true;
    else upload.insert(upload.end(), up.buf, up.buf + up.currentSize);
  } else if (up.status == UPLOAD_FILE_ABORTED) { upload.clear(); tooBig = true; }
}

static void answer(bool ok, const char *why) {
  http->send(ok ? 200 : 400, "text/plain", ok ? "OK" : why);
  upload.clear();
  upload.shrink_to_fit();
  if (ok) webSendLists();
}

static const char *const SIM_FILE = "/simulator.gz";
static const size_t SIM_ID = 8;

void webFilesStart(WebServer &server) {
  http = &server;
  http->on("/storage", HTTP_GET, [] { http->sendHeader("Cache-Control", "no-store"); http->send(200, "text/plain", storeFiles()); });
  http->on("/song.card", HTTP_POST, [] {
    if (engine.playing() || !engine.quiet()) return http->send(503, "text/plain", "The synth is playing");
    const char *why = storeSongToCard(http->arg("name"));
    http->send(why ? 400 : 200, "text/plain", why ? why : "OK");
  });
  http->on("/simulator.id", HTTP_GET, [] {
    String id;
    storeBigSend(SIM_FILE, [&](const uint8_t *data, size_t len, size_t) { for (size_t i = 0; i < SIM_ID && i < len; i++) id += (char)data[i]; return false; });
    http->sendHeader("Cache-Control", "no-store");
    http->send(id.length() == SIM_ID ? 200 : 404, "text/plain", id);
  });
  // The numpad waits a second or two while it goes out, so the browser keeps the one its address names.
  http->on("/simulator", HTTP_GET, [] {
    bool begun = false;
    storeBigSend(SIM_FILE, [&](const uint8_t *data, size_t len, size_t size) {
      if (!begun) {
        if (len <= SIM_ID) return false;
        begun = true;
        http->sendHeader("Content-Encoding", "gzip");
        http->sendHeader("Cache-Control", http->arg("v") == String((const char *)data, SIM_ID) ? "public, max-age=31536000, immutable" : "no-store");
        http->setContentLength(size - SIM_ID);
        http->send(200, "text/html", "");
        data += SIM_ID; len -= SIM_ID;
      }
      http->sendContent((const char *)data, len);
      return true;
    });
    if (!begun) http->send(404, "text/plain", "The simulator is not on this synth, or its SD card is out. tools/simulator/put.py puts it there.");
  });
  http->on("/simulator", HTTP_POST, [] {
    size_t len = 0;
    uint8_t *data = samplesTakeUpload(len);
    const char *why = !data ? "No file, or too big for the synth's memory"
                    : len < SIM_ID + 2 || data[SIM_ID] != 0x1F || data[SIM_ID + 1] != 0x8B ? "Not the simulator (tools/simulator/put.py)"
                    : !storeCardWrite(SIM_FILE, data, len) ? "No room for it, on the card or in flash" : nullptr;
    if (data) heap_caps_free(data);
    http->send(why ? 400 : 200, "text/plain", why ? why : "OK");
  }, samplesUploadChunk);
  http->on("/song.sng", HTTP_GET, [] {
    std::vector<uint8_t> data;
    const String name = http->arg("name");
    if (!storeSongFile(name, data)) return http->send(404, "text/plain", "No such song");
    sendFile(name, ".sng", "application/octet-stream", data.data(), data.size());
  });
  http->on("/song.sng", HTTP_POST, [] {
    const String name = http->arg("name");
    if (!storeNameOk(name)) return answer(false, "Song names are 1 to 24 letters, digits, spaces, - or _");
    if (tooBig) return answer(false, "The file is too big for a song");
    answer(storeSongPut(name, upload.data(), upload.size()), "That is not a song file from this synth (or it is cut short)");
  }, onChunk);
  http->on("/patch.txt", HTTP_GET, [] {
    String text;
    const String name = http->arg("name");
    if (!storePatchText(name, text)) return http->send(404, "text/plain", "No such patch");
    sendFile(name, ".txt", "text/plain", (const uint8_t *)text.c_str(), text.length());
  });
  http->on("/patch.txt", HTTP_POST, [] {
    const String name = http->arg("name");
    if (!storeNameOk(name)) return answer(false, "Patch names are 1 to 24 letters, digits, spaces, - or _");
    if (tooBig) return answer(false, "The file is too big for a patch");
    answer(storePatchPut(name, String((const char *)upload.data(), upload.size())), "That is not a patch file from this synth");
  }, onChunk);
}
