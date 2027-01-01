// ESP32-S3 web synth: 8 channels sharing 24 voices and a pattern sequencer, played from a web page and over MIDI.
// Open http://synth.local (or the IP printed on serial) on a device on the same Wi-Fi.
//
// Files:
//   src/engine/    the synth itself, plain C++ (also builds on a PC: tools/render.cpp)
//   audio.*        I2S output and the audio task        midi.*   USB (host) and serial MIDI
//   web.*          page, WebSocket, Wi-Fi firmware update   protocol.h  the WebSocket messages
//   store.*        patches and settings in flash (LittleFS)
//   web/           the page's source; tools/build.py packs it into page_gz.h
//
// Build and flash with tools/build.py (it makes page_gz.h first):
//   python tools/build.py usb      over the CH343 "COM" port
//   python tools/build.py ota      over Wi-Fi
// Board settings are in sketch.yaml: OPI PSRAM, 16 MB flash. The native USB port is a USB host
// for a MIDI controller (usb_midi_host.*).
//
// Wiring: every pin is in pins.h.
//
// Wi-Fi credentials live in secrets.h (see secrets.example.h), which is private; the synth keeps them in flash (newbuild.h).
// If Wi-Fi fails, the board starts its own network, BACKUP_NETWORK in board.h (password synth1234);
// join it and open http://192.168.4.1.

#include <WiFi.h>
#include <ESPmDNS.h>
#include "audio.h"
#include "fxpad.h"
#include "knobs.h"
#include "midi.h"
#include "store.h"
#include "playlists.h"
#include "samples.h"
#include "web.h"
#include "led.h"
#include "display.h"
#include "matrixlink.h"
#include "ensemblelink.h"
#include "newbuild.h"
#include <Preferences.h>
#include "esp_mac.h"
#include "esp_wifi.h"
#include "board.h"
#if BOARD_PANEL
#include "blepad.h"
#endif

// Backup network while home Wi-Fi is down; home Wi-Fi keeps retrying in loop().
void startBackupNetwork() {
  if (WiFi.getMode() == WIFI_AP_STA) return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(BACKUP_NETWORK, "synth1234");
  WiFi.setAutoReconnect(false);   // the driver would retry every 10 s on its own; keepWifiUp paces the tries
  Serial.println("\nWi-Fi failed. Join network " BACKUP_NETWORK " (password synth1234), open http://192.168.4.1. Still retrying home Wi-Fi.");
}

// After a restart the router refuses the e-ink board for a while (reason 2). The driver answers each refusal with a
// new try at once, 25 a second, which took 56 s and cost sound: that board tries every 2 s instead.
const int WIFI_TRIES = BOARD_PANEL ? 15 : 2;
static volatile bool wifiRefused;
bool giveUpTry(int quarters) { return BOARD_PANEL && wifiRefused && quarters > 7; }

// Some routers stop finishing the handshake with a board (reason 204 or 15) that they let in before, with a good signal
// and the right password: on 2026-12-11 for good (another board, so another address, got in), and on 2026-12-26 two boards at once.
// So a home try that fails is followed by one made another way, each time round with a new address; what works is remembered.
enum JoinWay : uint8_t { AS_USUAL, OTHER_ADDRESS, NO_11N, NO_PMF, JOIN_WAYS };
static const char *const JOIN_WAY[JOIN_WAYS] = {"as usual", "another address", "802.11b/g only", "no protected frames"};
static uint8_t joinWay = 255, joinRound = 0;     // joinRound: which of the other addresses
static bool joinWayFailed = false;               // the last home try did not get in
static volatile bool second = true, homeAbsent;  // the last try was for the second network (newbuild.h); home was not in the air, which is no refusal

void joinHome() {
  if (joinWay == 255) {
    Preferences p;
    const uint8_t was = p.begin("wifi", true) ? p.getUChar("way", 0) : 0;
    joinWay = was % JOIN_WAYS;
    joinRound = was / JOIN_WAYS;
    p.end();
  } else if (joinWayFailed && !homeAbsent && ++joinWay == JOIN_WAYS) { joinWay = 0; joinRound = (joinRound + 1) % 60; }
  joinWayFailed = true;                          // until joinedHome
  second = homeAbsent = false;
  Serial.printf("\nJoining home Wi-Fi: %s", JOIN_WAY[joinWay]);
  uint8_t mac[6], now[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  if (joinWay == OTHER_ADDRESS) { mac[0] |= 2; mac[5] += 0x5A + joinRound; }   // one of the addresses that anyone may use
  if (esp_wifi_get_mac(WIFI_IF_STA, now) == ESP_OK && memcmp(mac, now, 6)) {   // it changes only while the radio is off
    esp_wifi_stop();
    if (const esp_err_t why = esp_wifi_set_mac(WIFI_IF_STA, mac)) Serial.printf(" (address not taken: %s)", esp_err_to_name(why));
    esp_wifi_start();
  }
  esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | (joinWay == NO_11N ? 0 : WIFI_PROTOCOL_11N));
  WiFi.begin(homeNetwork().c_str(), homePassword().c_str(), 0, nullptr, joinWay != NO_PMF);
  if (joinWay == NO_PMF) {
    wifi_config_t c;
    esp_wifi_get_config(WIFI_IF_STA, &c);
    c.sta.pmf_cfg.capable = c.sta.pmf_cfg.required = false;
    esp_wifi_set_config(WIFI_IF_STA, &c);
    esp_wifi_connect();
  }
}

// A phone's hotspot, for away from home. An iPhone's name has a curly apostrophe where people type a straight one: each in turn.
void joinSecond() {
  static bool other = true;
  second = true;
  String name = secondNetwork();
  if ((other = !other)) { if (name.indexOf("’") >= 0) name.replace("’", "'"); else name.replace("'", "’"); }
  Serial.printf("\nJoining the second Wi-Fi, %s", name.c_str());
  esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  WiFi.begin(name.c_str(), secondPassword().length() ? secondPassword().c_str() : nullptr);
}

void joinedHome() {
  if (!joinWayFailed) return;
  joinWayFailed = false;
  Serial.printf("\nHome Wi-Fi joined: %s\n", JOIN_WAY[joinWay]);
  const uint8_t now = joinRound * JOIN_WAYS + joinWay;
  Preferences p;
  if (p.begin("wifi", false) && p.getUChar("way", 0) != now) p.putUChar("way", now);
  p.end();
}

// The home network, or in turns with it the second one. The matrix synth takes turns with the e-ink synth's own network, for when both are away from home.
#ifdef SYNTH_NETWORK
const bool JOINS_SYNTH = true;
#else
const bool JOINS_SYNTH = false;
#endif
void joinWifi() {
#ifdef SYNTH_NETWORK
  static bool synths;
  if (WiFi.getMode() == WIFI_AP_STA && (synths = !synths)) { WiFi.begin(SYNTH_NETWORK, "synth1234"); return; }
#endif
  if (secondNetwork().length() && (!second || !homeNetwork().length())) joinSecond();
  else if (homeNetwork().length()) joinHome();
}

// On the e-ink synth's network: every 3 minutes it listens for the home network, and if that is there, leaves for it. Otherwise
// it would stay for good, and with it there the e-ink synth looks for home only every 5 minutes.
void homeAgain() {
#ifdef SYNTH_NETWORK
  static uint32_t listened = 0, looked = 0;
  if (millis() - looked < 1000) return;
  looked = millis();
  if (!homeNetwork().length() || WiFi.SSID() != SYNTH_NETWORK) { listened = millis(); return; }
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  bool home = false;
  for (int i = 0; i < n; i++) home = home || WiFi.SSID(i) == homeNetwork();
  if (n >= 0) WiFi.scanDelete();
  if (home) {
    WiFi.disconnect();
    joinHome();
  } else if (millis() - listened > 180000) {
    listened = millis();
    WiFi.scanNetworks(true);
  }
#endif
}

void keepWifiUp() {
  static uint32_t lastTry = 0, downSince = 0;
  if (WiFi.status() == WL_CONNECTED) {
    lastTry = millis();
    if (joinWayFailed && WiFi.SSID() == homeNetwork()) joinedHome();
    downSince = 0;
    homeAgain();
    if (WiFi.getMode() == WIFI_AP_STA) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      WiFi.setSleep(BOARD_PANEL);
      WiFi.setAutoReconnect(true);
      Serial.printf("Wi-Fi back. Open http://" BOARD_NAME ".local or http://%s\n", WiFi.localIP().toString().c_str());
    }
    return;
  }
  if (!downSince) downSince = millis();
  if (millis() - downSince > 30000) startBackupNetwork();
  // Each try takes the radio for up to the driver's 10 s handshake timeout, which stalls the
  // backup network and costs CPU. While a device is on the backup network, try only now and then.
  const uint32_t every = WiFi.getMode() == WIFI_AP_STA && WiFi.softAPgetStationNum() > 0 ? 300000 : 20000;
  if ((homeNetwork().length() || JOINS_SYNTH || secondNetwork().length()) && millis() - lastTry > every) {   // longer than the driver's own handshake timeout (10 s), so its reason gets logged
    lastTry = millis();
    WiFi.disconnect();
    wifiRefused = false;
    joinWifi();
  }
}

void setup() {
  Serial.begin(115200);
#if BOARD_PANEL
  // Bluetooth takes about 65 KB of internal RAM: mallocs over 16 bytes go to PSRAM. The menus' texts and lists are some 330
  // pieces of 17 to 256 bytes, 13 KB in all, and grow with every feature. Drivers ask for internal RAM by name.
  heap_caps_malloc_extmem_enable(16);
#endif
  fxpadStart();
  audioStart();
  midiStart();
  knobsStart();
  displayStart();
  Serial.printf("\nESP32 Synth. PSRAM: %u KB, flash: %u MB\n",
                (unsigned)(ESP.getPsramSize() / 1024), (unsigned)(ESP.getFlashChipSize() >> 20));
  storeStart();   // loads the saved settings
  playlistsStart();
  samplesLoad();  // and the Sampler's sounds

  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    // Our own leave (8), which comes a moment after the next try has begun, is no refusal: it used to end that try after 2 s, and so on.
    if (info.wifi_sta_disconnected.reason != WIFI_REASON_ASSOC_LEAVE) wifiRefused = true;
    if (info.wifi_sta_disconnected.reason == WIFI_REASON_NO_AP_FOUND && !second) homeAbsent = true;
    Serial.printf("\nWi-Fi disconnected, reason %d\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { Serial.print("\nWi-Fi joined, waiting for an address"); },
               ARDUINO_EVENT_WIFI_STA_CONNECTED);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(BOARD_NAME);
#if BOARD_PANEL
  WiFi.setAutoReconnect(false);
#endif
  Serial.print("Connecting to Wi-Fi");
  // Some routers reject the first attempt or two ("auth expired"), so retry for about 30 s. Each try
  // outlasts the driver's handshake timeout (10 s), so a refused key logs reason 204/15, not 8 (our leave).
  const uint32_t began = millis();
  // Home first; the second network when home is not in the air. With neither there, two goes at each are enough.
  const bool two = secondNetwork().length();
  for (int attempt = 0; (homeNetwork().length() || two) && attempt < WIFI_TRIES && WiFi.status() != WL_CONNECTED; attempt++) {
    if (two && homeAbsent && second && attempt >= 4) break;
    if (attempt && millis() - began > 45000) break;   // the synth plays only after this: the rest are tried while it does
    wifiRefused = false;
    if (second || homeAbsent || BOARD_PANEL == 0) joinWifi(); else joinHome();
    for (int i = 0; i < 60 && !giveUpTry(i) && WiFi.status() != WL_CONNECTED; i++) { delay(250); Serial.print('.'); }
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
  }
  if (WiFi.status() == WL_CONNECTED) {
    if (WiFi.SSID() == homeNetwork()) joinedHome();
    WiFi.setSleep(BOARD_PANEL);  // Wi-Fi power saving adds 100+ ms of lag to key presses; with Bluetooth on it has to be on
#if BOARD_PANEL
    WiFi.setAutoReconnect(true);
#endif
    Serial.printf("\nOpen http://" BOARD_NAME ".local or http://%s\n", WiFi.localIP().toString().c_str());
  } else {
    // Say what the board can hear, so a missing or weak home network shows up in the log.
    const int n = WiFi.scanNetworks();
    bool seen = false;
    for (int i = 0; i < n; i++) {
      if (WiFi.SSID(i) != homeNetwork()) continue;
      seen = true;
      Serial.printf("\nHome network seen: channel %d, signal %d dBm (below -80 is too weak), security %d (3 WPA2, 4 WPA/WPA2, 6 WPA3, 7 WPA2/WPA3)", WiFi.channel(i), WiFi.RSSI(i), (int)WiFi.encryptionType(i));
    }
    if (!seen) Serial.printf("\nHome network not seen. %d other networks were.", n);
    WiFi.scanDelete();
    startBackupNetwork();
  }
  MDNS.begin(BOARD_NAME);
  MDNS.addService("http", "tcp", 80);
  webStart();
  matrixLinkStart();
#if BOARD_PANEL
  blepadStart();
#endif

  // Startup chime so you know it's ready. Not after a restart the board did itself (a Wi-Fi
  // firmware update), so that flashing and testing make no sound.
  if (esp_reset_reason() != ESP_RST_SW) {
    for (int n : {60, 64, 67}) { engine.noteOn(0, n, 90); delay(120); }
    delay(250);
    engine.allNotesOff();
  }
  Serial.printf("Free internal memory: %u KB (lowest so far %u KB)\n", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getMinFreeHeap() / 1024));
}

void loop() {
  midiLoop();
  knobsLoop();
  keepWifiUp();
  webLoop();
  fxpadLoop();
  ensembleLinkLoop();
  newBuildLoop();
  ledLoop();
  delay(1);
}
