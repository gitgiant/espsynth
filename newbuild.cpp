#include "newbuild.h"
#include <WebServer.h>
#include <WiFi.h>
#include <Preferences.h>
#include "secrets.h"
#if BOARD_PANEL
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <mbedtls/platform.h>
#include "audio.h"
#include "terminal.h"
#endif

static WebServer *http;

// What the page has set. Until it has, the second network is the one in secrets.h, if that names one.
static String network, password, key;
static void restore() {
  static bool done = false;
  if (done) return;
  done = true;
#ifdef SECOND_SSID
  network = SECOND_SSID;
  password = SECOND_PASSWORD;
#endif
  Preferences p;
  if (!p.begin("away", true)) return;
  if (p.isKey("net")) { network = p.getString("net", ""); password = p.getString("pass", ""); }
  if (p.isKey("key")) key = p.getString("key", "");
  p.end();
}
const String &secondNetwork() { restore(); return network; }
const String &secondPassword() { restore(); return password; }

static String quoted(const String &s) {
  String r = "\"";
  for (char c : s) { if (c == '"' || c == '\\') r += '\\'; if ((uint8_t)c >= 32) r += c; }
  return r + "\"";
}

#if BOARD_PANEL
#define BUILDS "https://api.github.com/repos/gitgiant/espsynth-builds/contents/" BOARD_NAME
enum Step : uint8_t { IDLE, ASKED, LOOK, TAKE };
static Step step = IDLE;
static String said;                 // how it went, for the page
static NetworkClientSecure *tls;
static HTTPClient *get;
static uint8_t *piece;
static const size_t PIECE = 4096;
static size_t size, have;
static uint32_t heardAt;

// A secure connection takes some 40 KB, which the internal RAM does not have: PSRAM while this runs. free() is the same for both.
static void *roomy(size_t n, size_t each) { return heap_caps_calloc(n, each, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
static void *asBefore(size_t n, size_t each) { return heap_caps_calloc(n, each, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
extern const uint8_t CERTIFICATES[] asm("_binary_x509_crt_bundle_start");      // the public authorities', which the core carries
extern const uint8_t CERTIFICATES_END[] asm("_binary_x509_crt_bundle_end");

static void tell(const String &text) { said = text; Serial.println("New build: " + text); terminalNote(text); }

static void hangUp() {
  if (get) { get->end(); delete get; get = nullptr; }
  if (tls) { delete tls; tls = nullptr; }
  free(piece);
  piece = nullptr;
  mbedtls_platform_set_calloc_free(asBefore, heap_caps_free);
  step = IDLE;
}
static void giveUp(const String &why) {
  if (Update.isRunning()) Update.abort();
  hangUp();
  audioMute(false);
  tell(why);
}

// Asks for a file of the builds repo; true when its bytes are coming. HTTP 1.0, so that they come as they are, not in chunks.
static bool ask(const char *url) {
  if (!tls) {
    mbedtls_platform_set_calloc_free(roomy, heap_caps_free);
    tls = new NetworkClientSecure;
    tls->setCACertBundle(CERTIFICATES, CERTIFICATES_END - CERTIFICATES);
    tls->setHandshakeTimeout(15);
  }
  if (get) { get->end(); delete get; }
  get = new HTTPClient;
  get->useHTTP10(true);
  get->setConnectTimeout(10000);
  get->setTimeout(10000);
  get->setUserAgent("synth");
  if (!get->begin(*tls, url)) { giveUp("No memory for the download"); return false; }
  get->addHeader("Authorization", "Bearer " + key);
  get->addHeader("Accept", "application/vnd.github.raw+json");
  const int code = get->GET();
  if (code == 200) return true;
  giveUp(code == 401 ? "GitHub says the key is wrong or has expired" : code == 403 || code == 404 ? "The key can't see the builds, or none is there"
         : code < 0 ? "GitHub can't be reached. Try again" : "GitHub answered " + String(code));
  return false;
}

void newBuildGet() {
  restore();
  if (step != IDLE) return;
  if (WiFi.status() != WL_CONNECTED) return tell("No Wi-Fi. Is the phone's hotspot on?");
  if (!key.length()) return tell("The page's Setup needs the GitHub key first");
  tell("Looking for a new build...");
  step = ASKED;   // the note is on the screen before the wait for GitHub
  heardAt = millis();
}

// The .txt beside the build says which it is: its BUILD_ID, size and MD5, a line each.
static void look() {
  if (!ask(BUILDS ".txt")) return;
  String t = get->getString();
  const int a = t.indexOf('\n'), b = t.indexOf('\n', a + 1);
  if (a < 0 || b < 0) return giveUp("The build's description can't be read");
  const String build = t.substring(0, a), sum = t.substring(b + 1, b + 33);
  size = t.substring(a + 1, b).toInt();
  if (build == BUILD_ID) { hangUp(); return tell("This is the newest build"); }
  if (!ask(BUILDS ".bin")) return;
  if (!(piece = (uint8_t *)heap_caps_malloc(PIECE, MALLOC_CAP_SPIRAM))) return giveUp("No memory for the download");
  audioMute(true);   // writing flash stalls the audio, so silence instead of stutter
  if (!Update.begin(size) || !Update.setMD5(sum.c_str())) return giveUp("No room for it: " + String(Update.errorString()));
  have = 0;
  heardAt = millis();
  step = TAKE;
  tell("Loading " + build);
}

static void take() {
  auto &in = get->getStream();
  for (const uint32_t from = millis(); have < size && millis() - from < 40;) {   // then the screen and the keys have a turn
    const int there = in.available();
    if (there <= 0) break;
    const int n = in.readBytes(piece, min({(size_t)there, PIECE, size - have}));
    if (n <= 0) break;
    if (Update.write(piece, n) != (size_t)n) return giveUp("It can't be written: " + String(Update.errorString()));
    const size_t tenth = size / 10 + 1, was = have / tenth;
    have += n;
    heardAt = millis();
    if (have / tenth != was) tell("New build: " + String(have / tenth * 10) + " %");
  }
  if (have < size) {
    if (millis() - heardAt > 20000) giveUp("The download stopped. Try again");
    return;
  }
  if (!Update.end()) return giveUp("It came damaged. Try again");   // the MD5
  hangUp();
  tell("New build loaded, restarting");
  delay(1500);       // for the panel to show it
  ESP.restart();
}

String newBuildVersion() { return step == TAKE ? "loading, " + String(have / (size / 10 + 1) * 10) + " %" : String(BUILD_ID); }
String newBuildWifi() { return WiFi.status() == WL_CONNECTED ? WiFi.SSID() + ",  " + WiFi.localIP().toString() : String("not connected"); }

// A new build that crashes before it has run for a while is not kept: the chip starts the one before it again.
extern "C" bool verifyRollbackLater() { return true; }

void newBuildLoop() {
  static uint32_t began = millis();
  static bool proven = false;
  if (!proven && millis() - began > 10000) { proven = true; esp_ota_mark_app_valid_cancel_rollback(); }
  if (step == ASKED && millis() - heardAt > 700) step = LOOK;
  if (step == LOOK) look();
  else if (step == TAKE) take();
}
#else
void newBuildLoop() {}
#endif

// GET says how it stands, never the password or the key. POST sets what it is given: net and pass together, key; get=1 looks for a build.
void newBuildWeb(WebServer &server) {
  http = &server;
  http->on("/away", HTTP_GET, [] {
    String s = "{\"net\":" + quoted(secondNetwork()) + ",\"on\":" + quoted(WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String());
#if BOARD_PANEL
    s += ",\"key\":" + String(key.length() ? "true" : "false") + ",\"build\":" + quoted(BUILD_ID) + ",\"said\":" + quoted(said) +
         ",\"stack\":" + String(uxTaskGetStackHighWaterMark(nullptr));
#endif
    http->sendHeader("Cache-Control", "no-store");
    http->send(200, "application/json", s + "}");
  });
  http->on("/away", HTTP_POST, [] {
    restore();
    String net = http->arg("net"), pass = http->arg("pass"), k = http->arg("key");
    k.trim();
    if (net.length() > 32 || pass.length() > 63 || (net.length() && pass.length() && pass.length() < 8)) return http->send(400, "text/plain", "A Wi-Fi password has 8 to 63 characters");
    Preferences p;
    if (!p.begin("away", false)) return http->send(500, "text/plain", "It can't be saved");
    if (http->hasArg("net")) { p.putString("net", network = net); p.putString("pass", password = pass); }
    if (http->hasArg("key")) p.putString("key", key = k);
    p.end();
#if BOARD_PANEL
    if (http->hasArg("get")) newBuildGet();
#endif
    http->send(200, "text/plain", "OK");
  });
}
