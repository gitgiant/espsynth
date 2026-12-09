#include "web.h"
#include <Arduino.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <Update.h>
#include "audio.h"
#include "protocol.h"
#include "page_gz.h"   // made by tools/build.py from web/
#include "secrets.h"

static WebServer http(80);
static WebSocketsServer ws(81);

// ---------- WebSocket ----------

static void sendToOthers(const uint8_t *msg, size_t len, int exceptClient) {
  for (int i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++)
    if (i != exceptClient && ws.clientIsConnected(i)) ws.sendBIN(i, msg, len);
}

void webSendParam(int id, float value, int exceptClient) {
  uint8_t msg[7] = {MSG_PARAMS, 0, (uint8_t)id};
  memcpy(msg + 3, &value, 4);
  sendToOthers(msg, sizeof(msg), exceptClient);
}

// A page that connects gets the protocol version and the board's current settings.
static void sendState(uint8_t client) {
  const uint8_t hello[] = {MSG_HELLO, PROTOCOL_VERSION, PARAM_COUNT, NUM_CHANNELS};
  ws.sendBIN(client, hello, sizeof(hello));
  uint8_t state[2 + 4 * PARAM_COUNT] = {MSG_STATE, 0};
  for (int i = 0; i < PARAM_COUNT; i++) {
    const float v = engine.getParam(i);
    memcpy(state + 2 + 4 * i, &v, 4);
  }
  ws.sendBIN(client, state, sizeof(state));
}

static void onWs(uint8_t client, WStype_t type, uint8_t *p, size_t len) {
  if (type == WStype_CONNECTED) { sendState(client); return; }
  if (type == WStype_DISCONNECTED) { engine.allNotesOff(); engine.setBend(0); return; }  // no stuck notes
  if (type != WStype_BIN || len < 1) return;
  switch (p[0]) {
    case MSG_NOTE_ON:
      if (len >= 4) engine.noteOn(p[2] & 127, constrain(p[3], 1, 127));
      break;
    case MSG_NOTE_OFF:
      if (len >= 3) engine.noteOff(p[2] & 127);
      break;
    case MSG_PARAMS: {
      if (len < 7) break;
      size_t end = 2;
      for (; end + 5 <= len; end += 5) {
        if (p[end] >= PARAM_COUNT) continue;
        float v;
        memcpy(&v, p + end + 1, 4);
        engine.setParam(p[end], v);
        v = engine.getParam(p[end]);          // pass on the value the engine accepted
        memcpy(p + end + 1, &v, 4);
      }
      sendToOthers(p, end, client);
      break;
    }
    case MSG_BEND:
      if (len >= 4) {
        int16_t bend;
        memcpy(&bend, p + 2, 2);
        engine.setBend(constrain(bend, -8192, 8191) / 8192.0f * 2.0f);
      }
      break;
    case MSG_PANIC:
      engine.allNotesOff();
      engine.setBend(0);
      break;
  }
}

static void sendMeter() {
  Meter m;
  if (!audioMeter(m) || !ws.connectedClients()) return;
  auto pct = [](float x) { return (uint16_t)constrain(x * 10000.0f, 0.0f, 65535.0f); };
  const uint16_t v[4] = {pct(m.stats.cpu), pct(m.stats.peak), pct(m.stats.perVoice), pct(m.stats.effects)};
  uint8_t msg[15] = {MSG_METER};
  memcpy(msg + 1, v, 8);
  msg[9] = m.stats.voices;
  msg[10] = Engine::NUM_VOICES;
  memcpy(msg + 11, &m.dropouts, 4);
  ws.broadcastBIN(msg, sizeof(msg));
}

// ---------- firmware update over Wi-Fi ----------
// POST the compiled .bin to /update as a form upload, user "synth", password OTA_PASSWORD
// (secrets.h). tools/build.py ota does this. Without OTA_PASSWORD the endpoint is off.
#ifdef OTA_PASSWORD
static bool updateAllowed = false;

static void onUpdateChunk() {
  HTTPUpload &up = http.upload();
  if (up.status == UPLOAD_FILE_START) {
    updateAllowed = http.authenticate("synth", OTA_PASSWORD);
    if (!updateAllowed) return;
    audioMute(true);   // writing flash stalls the audio, so play silence instead of stutter
    Serial.println("Firmware update started");
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
  } else if (!updateAllowed) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_END) {
    if (Update.end(true)) Serial.printf("Firmware update done, %u bytes\n", (unsigned)up.totalSize);
    else Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    audioMute(false);
  }
}

static void onUpdateDone() {
  if (!updateAllowed) return http.requestAuthentication();
  const bool ok = !Update.hasError();
  http.sendHeader("Connection", "close");
  http.send(ok ? 200 : 500, "text/plain", ok ? "OK, restarting\n" : "Update failed\n");
  updateAllowed = false;
  if (ok) { delay(300); ESP.restart(); }
  audioMute(false);
}
#endif

// ---------- setup ----------

void webStart() {
  http.on("/", [] {
    http.sendHeader("Content-Encoding", "gzip");
    http.sendHeader("Cache-Control", "no-cache");
    http.send_P(200, "text/html", (const char *)PAGE_GZ, PAGE_GZ_LEN);
  });
#ifdef OTA_PASSWORD
  http.on("/update", HTTP_POST, onUpdateDone, onUpdateChunk);
#endif
  http.begin();
  ws.begin();
  ws.onEvent(onWs);
  // Drop pages that vanished without saying goodbye (phone asleep, Wi-Fi lost), so they
  // do not use up the few connection slots: ping every 5 s, give up after 2 missed replies.
  ws.enableHeartbeat(5000, 3000, 2);
}

void webLoop() {
  http.handleClient();
  ws.loop();
  sendMeter();
}
