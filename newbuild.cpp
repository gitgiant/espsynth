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
#include "store.h"
#include "terminal.h"
#include "web.h"
#endif

static WebServer *http;

static String home, homePass, network, password, update;
// Kept from a build that has them (secrets.h), for the ones that don't. The page's second network stays.
static void keep(Preferences &p, const char *name, String &value, const char *built, bool over) {
  value = p.getString(name, "");
  if (built[0] && value != built && (over || !p.isKey(name))) p.putString(name, value = built);
}
static void restore() {
  static bool done = false;
  if (done) return;
  done = true;
#ifndef SECOND_SSID
#define SECOND_SSID ""
#define SECOND_PASSWORD ""
#endif
#ifndef OTA_PASSWORD
#define OTA_PASSWORD ""
#endif
  Preferences p;
  if (!p.begin("away", false)) return;
  keep(p, "home", home, WIFI_SSID, true);
  keep(p, "homePass", homePass, WIFI_PASSWORD, true);
  keep(p, "update", update, OTA_PASSWORD, true);
  const bool set = p.isKey("net");
  keep(p, "net", network, SECOND_SSID, !set);
  keep(p, "pass", password, SECOND_PASSWORD, !set);
  p.end();
}
// Whether the flash has what a build without secrets.h needs to get on the home Wi-Fi and take a load there.
[[maybe_unused]] static bool kept() {
  Preferences p;
  const bool all = p.begin("away", true) && home.length() && p.getString("home", "") == home && p.getString("homePass", "") == homePass && update.length() && p.getString("update", "") == update;
  p.end();
  return all;
}
const String &homeNetwork() { restore(); return home; }
const String &homePassword() { restore(); return homePass; }
const String &secondNetwork() { restore(); return network; }
const String &secondPassword() { restore(); return password; }
const String &updatePassword() { restore(); return update; }

static String quoted(const String &s) {
  String r = "\"";
  for (char c : s) { if (c == '"' || c == '\\') r += '\\'; if ((uint8_t)c >= 32) r += c; }
  return r + "\"";
}

#if BOARD_PANEL
#define BUILDS "https://raw.githubusercontent.com/gitgiant/espsynth/builds/" BOARD_NAME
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

// Asks for a file of the builds branch; true when its bytes are coming. HTTP 1.0, so that they come as they are, not in chunks.
static bool ask(const String &url) {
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
  const int code = get->GET();
  if (code == 200) return true;
  giveUp(code == 404 ? "No build is there"
         : code < 0 ? "GitHub can't be reached. Try again" : "GitHub answered " + String(code));
  return false;
}

void newBuildGet() {
  restore();
  if (step != IDLE) return;
  if (WiFi.status() != WL_CONNECTED) return tell("No Wi-Fi. Is the phone's hotspot on?");
  tell("Looking for new songs and firmware...");
  step = ASKED;   // the note is on the screen before the wait for GitHub
  heardAt = millis();
}

// The songs come in one file: for each a line "NUMBER SIZE NAME", then its .sng. Numbers only go up, and the last one saved is
// kept, so a song deleted here does not come back. One whose name is taken is left out. False: it gave up.
static String songsSaid;
static bool songs(const String &line) {
  songsSaid = "";
  const int a = line.indexOf(' '), b = line.indexOf(' ', a + 1);
  const uint32_t last = line.toInt();
  const size_t len = b > 0 ? line.substring(b + 1).toInt() : 0;
  Preferences p;
  if (!p.begin("away", false)) return true;
  uint32_t had = p.getUInt("songs", 0);
  p.end();
  if (!len || last <= had) return true;
  if (!ask(String(BUILDS "-songs-") + line.substring(a + 1, b) + ".bin")) return false;
  char *all = (char *)heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM);
  size_t n = 0;
  auto &in = get->getStream();
  for (uint32_t heard = millis(); all && n < len && millis() - heard < 10000;) {
    const int there = in.available();
    if (there <= 0) { delay(5); continue; }
    n += in.readBytes(all + n, min((size_t)there, len - n));
    heard = millis();
  }
  if (n < len) { free(all); giveUp("The songs did not come whole. Try again"); return false; }
  all[len] = 0;
  const String names = "\n" + storeListSongs() + "\n";
  int saved = 0;
  bool good = true;
  audioMute(true);
  for (char *at = all, *end = all + len; at < end && good;) {
    char *eol = (char *)memchr(at, '\n', end - at), *rest;
    if (!eol) break;
    *eol = 0;
    const uint32_t number = strtoul(at, &rest, 10);
    const size_t size = strtoul(rest, &rest, 10);
    const String name = *rest == ' ' ? rest + 1 : "";
    at = eol + 1;
    if (size > (size_t)(end - at)) break;
    if (number > had) {
      if (names.indexOf("\n" + name + "\n") < 0) { good = storeSongPut(name, (const uint8_t *)at, size); saved += good; }
      if (good) had = number;
    }
    at += size;
  }
  audioMute(false);
  free(all);
  if (p.begin("away", false)) { p.putUInt("songs", had); p.end(); }
  webSendLists();
  if (!good) { giveUp(String(saved) + " new songs; the next can't be saved. Card in?"); return false; }
  if (saved) tell(songsSaid = String(saved) + (saved == 1 ? " new song" : " new songs"));
  return true;
}

// The .txt says which is the newest: its BUILD_ID, size and MD5, a line each, then "NUMBER MD5 SIZE" of the songs. The MD5 is in the build's name too, so that a
// copy GitHub still has of the one before is not taken for it.
static void look() {
  if (!ask(BUILDS ".txt")) return;
  String t = get->getString();
  const int a = t.indexOf('\n'), b = t.indexOf('\n', a + 1);
  if (a < 0 || b < 0) return giveUp("The build's description can't be read");
  const String build = t.substring(0, a), sum = t.substring(b + 1, b + 33);
  const int c = t.indexOf('\n', b + 1);
  const size_t newest = t.substring(a + 1, b).toInt();
  if (c > 0 && !songs(t.substring(c + 1))) return;
  if (build == BUILD_ID) { hangUp(); return tell(songsSaid.length() ? songsSaid + ". The firmware is the newest" : String("Nothing new: songs and firmware are the newest")); }
  if (!ask(BUILDS "-" + sum + ".bin")) return;
  if (!(piece = (uint8_t *)heap_caps_malloc(PIECE, MALLOC_CAP_SPIRAM))) return giveUp("No memory for the download");
  audioMute(true);   // writing flash stalls the audio, so silence instead of stutter
  if (!Update.begin(size = newest) || !Update.setMD5(sum.c_str())) return giveUp("No room for it: " + String(Update.errorString()));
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

// GET says how it stands, never the passwords; "kept": they are in flash, so a build without them will do. POST sets net and pass together; get=1 looks for a build.
void newBuildWeb(WebServer &server) {
  http = &server;
  http->on("/away", HTTP_GET, [] {
    String s = "{\"net\":" + quoted(secondNetwork()) + ",\"on\":" + quoted(WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String());
#if BOARD_PANEL
    s += ",\"build\":" + quoted(BUILD_ID) + ",\"said\":" + quoted(said) +
         ",\"kept\":" + String(kept() ? "true" : "false") + ",\"stack\":" + String(uxTaskGetStackHighWaterMark(nullptr));
#endif
    http->sendHeader("Cache-Control", "no-store");
    http->send(200, "application/json", s + "}");
  });
  http->on("/away", HTTP_POST, [] {
    restore();
    const String net = http->arg("net"), pass = http->arg("pass");
    if (net.length() > 32 || pass.length() > 63 || (net.length() && pass.length() && pass.length() < 8)) return http->send(400, "text/plain", "A Wi-Fi password has 8 to 63 characters");
    Preferences p;
    if (!p.begin("away", false)) return http->send(500, "text/plain", "It can't be saved");
    if (http->hasArg("net")) { p.putString("net", network = net); p.putString("pass", password = pass); }
    p.end();
#if BOARD_PANEL
    if (http->hasArg("get")) newBuildGet();
#endif
    http->send(200, "text/plain", "OK");
  });
}
