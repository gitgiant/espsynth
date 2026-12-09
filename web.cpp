#include "web.h"
#include <Arduino.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <Update.h>
#include "audio.h"
#include "protocol.h"
#include "page_gz.h"   // made by tools/build.py from web/
#include "secrets.h"
#include "store.h"

static WebServer http(80);
static WebSocketsServer ws(81);

// ---------- WebSocket ----------

static const int CHANNELS = Engine::NUM_CHANNELS;
static const int CLIENTS = WEBSOCKETS_SERVER_CLIENT_MAX;

// Which notes each page is holding, so that a page that goes away releases its own notes
// and nobody else's (one bit per note).
static uint8_t heldBy[CLIENTS][CHANNELS][16];
static uint8_t bentBy[CLIENTS];   // a bit per channel whose pitch bend this page moved
static int scopeClient = -1;      // the page waiting for a snapshot of the output
static uint8_t silentBy;          // a bit per page that asked for silence at the amp (tests)

// Silence at the amp lasts while any page that asked for it is still connected.
static void setSilent(int client, bool on) {
  const uint8_t was = silentBy;
  if (on) silentBy |= 1 << client; else silentBy &= ~(1 << client);
  if (!was == !silentBy) return;
  audioSilent(silentBy != 0);
  Serial.println(silentBy ? "Silent: a test is running" : "Sound back on");
}

static void releaseClient(int client) {
  for (int ch = 0; ch < CHANNELS; ch++) {
    for (int n = 0; n < 128; n++) if (heldBy[client][ch][n >> 3] & (1 << (n & 7))) engine.noteOff(ch, n);
    if (bentBy[client] & (1 << ch)) engine.setBend(ch, 0);
  }
  memset(heldBy[client], 0, sizeof(heldBy[client]));
  bentBy[client] = 0;
  setSilent(client, false);
}

static void sendToOthers(const uint8_t *msg, size_t len, int exceptClient) {
  for (int i = 0; i < CLIENTS; i++)
    if (i != exceptClient && ws.clientIsConnected(i)) ws.sendBIN(i, msg, len);
}

void webSendParam(int channel, int id, float value, int exceptClient) {
  uint8_t msg[7] = {MSG_PARAMS, (uint8_t)channel, (uint8_t)id};
  memcpy(msg + 3, &value, 4);
  sendToOthers(msg, sizeof(msg), exceptClient);
}

// One channel's settings, to one page (or to all of them with client = -1).
static void sendChannel(int client, int ch) {
  uint8_t state[2 + 4 * PARAM_COUNT] = {MSG_STATE, (uint8_t)ch};
  for (int i = 0; i < PARAM_COUNT; i++) {
    const float v = engine.getParam(ch, i);
    memcpy(state + 2 + 4 * i, &v, 4);
  }
  if (client < 0) ws.broadcastBIN(state, sizeof(state)); else ws.sendBIN(client, state, sizeof(state));
}

static void sendPatchList(int client) {
  String msg;
  msg += (char)MSG_PATCH_LIST;
  msg += storeListPatches();
  if (client < 0) ws.broadcastBIN((const uint8_t *)msg.c_str(), msg.length());
  else ws.sendBIN(client, (const uint8_t *)msg.c_str(), msg.length());
}
static void sendNotice(int client, const String &text, bool problem = false) {
  uint8_t msg[2 + 120] = {MSG_NOTICE, (uint8_t)(problem ? 1 : 0)};
  const size_t n = min((size_t)text.length(), (size_t)120);
  memcpy(msg + 2, text.c_str(), n);
  if (client < 0) ws.broadcastBIN(msg, 2 + n); else ws.sendBIN(client, msg, 2 + n);
}

// A page that connects gets the protocol version, the board's current settings and the patch list.
static void sendState(uint8_t client) {
  const uint8_t hello[] = {MSG_HELLO, PROTOCOL_VERSION, PARAM_COUNT, CHANNELS};
  ws.sendBIN(client, hello, sizeof(hello));
  for (int ch = 0; ch < CHANNELS; ch++) sendChannel(client, ch);
  sendPatchList(client);
}

static void onPatchMessage(uint8_t client, uint8_t *p, size_t len) {
  const int ch = p[1];
  String name;
  for (size_t i = 2; i < len && i < 40; i++) name += (char)p[i];
  if (ch >= CHANNELS || !storeNameOk(name)) {
    sendNotice(client, "Patch names are 1 to 24 letters, digits, spaces, - or _", true);
    return;
  }
  if (p[0] == MSG_PATCH_SAVE) {
    if (storeSavePatch(ch, name)) { sendPatchList(-1); sendNotice(client, "Saved \"" + name + "\""); }
    else sendNotice(client, "Could not save \"" + name + "\"", true);
  } else if (p[0] == MSG_PATCH_LOAD) {
    if (storeLoadPatch(ch, name)) { sendChannel(-1, ch); sendNotice(client, "Loaded \"" + name + "\" into channel " + String(ch + 1)); }
    else sendNotice(client, "Could not load \"" + name + "\"", true);
  } else {
    if (storeDeletePatch(name)) { sendPatchList(-1); sendNotice(client, "Deleted \"" + name + "\""); }
    else sendNotice(client, "Could not delete \"" + name + "\"", true);
  }
}

static void onWs(uint8_t client, WStype_t type, uint8_t *p, size_t len) {
  if (client >= CLIENTS) return;
  if (type == WStype_CONNECTED) { releaseClient(client); sendState(client); return; }
  if (type == WStype_DISCONNECTED) { releaseClient(client); return; }   // no stuck notes
  if (type != WStype_BIN || len < 1) return;
  const int ch = len >= 2 ? p[1] : 0;
  if (p[0] != MSG_PANIC && p[0] != MSG_SILENT && ch >= CHANNELS) return;
  switch (p[0]) {
    case MSG_NOTE_ON:
      if (len >= 4) {
        const int n = p[2] & 127;
        heldBy[client][ch][n >> 3] |= 1 << (n & 7);
        engine.noteOn(ch, n, constrain(p[3], 1, 127));
      }
      break;
    case MSG_NOTE_OFF:
      if (len >= 3) {
        const int n = p[2] & 127;
        heldBy[client][ch][n >> 3] &= ~(1 << (n & 7));
        engine.noteOff(ch, n);
      }
      break;
    case MSG_PARAMS: {
      if (len < 7) break;
      size_t end = 2;
      for (; end + 5 <= len; end += 5) {
        if (p[end] >= PARAM_COUNT) continue;
        float v;
        memcpy(&v, p + end + 1, 4);
        engine.setParam(ch, p[end], v);
        v = engine.getParam(ch, p[end]);      // pass on the value the engine accepted
        memcpy(p + end + 1, &v, 4);
      }
      sendToOthers(p, end, client);
      break;
    }
    case MSG_BEND:
      if (len >= 4) {
        int16_t bend;
        memcpy(&bend, p + 2, 2);
        bentBy[client] |= 1 << ch;
        engine.setBend(ch, constrain(bend, -8192, 8191) / 8192.0f * 2.0f);
      }
      break;
    case MSG_PANIC:
      engine.allNotesOff();
      for (int c = 0; c < CHANNELS; c++) engine.setBend(c, 0);
      memset(heldBy, 0, sizeof(heldBy));
      break;
    case MSG_SCOPE:
      scopeClient = client;
      engine.scopeStart();
      break;
    case MSG_SILENT:
      if (len >= 2) {
        const bool was = silentBy != 0;
        setSilent(client, p[1] != 0);
        // Everyone is told when it changes; the page that asked always gets an answer.
        sendNotice(was != (silentBy != 0) ? -1 : client, silentBy ? "Silent: a test is running" : "Sound back on");
      }
      break;
    case MSG_PATCH_SAVE:
    case MSG_PATCH_LOAD:
    case MSG_PATCH_DELETE:
      if (len >= 3) onPatchMessage(client, p, len);
      break;
  }
}

static void sendMeter() {
  Meter m;
  if (!audioMeter(m) || !ws.connectedClients()) return;
  auto pct = [](float x) { return (uint16_t)constrain(x * 10000.0f, 0.0f, 65535.0f); };
  const uint16_t v[4] = {pct(m.stats.cpu), pct(m.stats.peak), pct(m.stats.perVoice), pct(m.stats.effects)};
  uint8_t msg[19 + CHANNELS] = {MSG_METER};
  memcpy(msg + 1, v, 8);
  msg[9] = m.stats.voices;
  msg[10] = Engine::NUM_VOICES;
  memcpy(msg + 11, &m.dropouts, 4);
  memcpy(msg + 15, m.stats.level, CHANNELS);
  const uint16_t more[2] = {pct(m.stats.inserts), pct(m.stats.second)};
  memcpy(msg + 15 + CHANNELS, more, 4);
  ws.broadcastBIN(msg, sizeof(msg));
}

static void sendScope() {
  if (scopeClient < 0) return;
  const int16_t *samples = engine.scopeTake();
  if (!samples) return;
  static uint8_t msg[3 + 2 * Engine::SCOPE_LEN] = {MSG_SCOPE_DATA};
  const uint16_t rate = AUDIO_SAMPLE_RATE / 10;
  memcpy(msg + 1, &rate, 2);
  memcpy(msg + 3, samples, 2 * Engine::SCOPE_LEN);
  if (ws.clientIsConnected(scopeClient)) ws.sendBIN(scopeClient, msg, sizeof(msg));
  scopeClient = -1;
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
  sendScope();
  storeLoop();
}
