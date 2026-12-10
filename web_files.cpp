// Songs and patches as files, over HTTP (port 80), for the page's Download and Upload buttons:
//   GET  /song.sng?name=N    a saved song's file; without a name, the current song (built now)
//   POST /song.sng?name=N    a song file (a form upload), checked and saved on the board as N
//   GET  /patch.txt?name=N   a saved patch
//   POST /patch.txt?name=N   a patch file, saved as N
// Uploads answer 200 "OK" or 400 with the reason, and every page gets the new lists.
#include <Arduino.h>
#include <WebServer.h>
#include <vector>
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

void webFilesStart(WebServer &server) {
  http = &server;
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
