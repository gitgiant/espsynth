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
// Wi-Fi credentials live in secrets.h (see secrets.example.h), which is private.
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
#include "secrets.h"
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

// The home network. The matrix synth takes turns with the e-ink synth's own network, for when both are away from home.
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
  if (WIFI_SSID[0]) WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// On the e-ink synth's network: every 3 minutes it listens for the home network, and if that is there, leaves for it. Otherwise
// it would stay for good, and with it there the e-ink synth looks for home only every 5 minutes.
void homeAgain() {
#ifdef SYNTH_NETWORK
  static uint32_t listened = 0, looked = 0;
  if (millis() - looked < 1000) return;
  looked = millis();
  if (!WIFI_SSID[0] || WiFi.SSID() != SYNTH_NETWORK) { listened = millis(); return; }
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  bool home = false;
  for (int i = 0; i < n; i++) home = home || WiFi.SSID(i) == WIFI_SSID;
  if (n >= 0) WiFi.scanDelete();
  if (home) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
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
  if ((WIFI_SSID[0] || JOINS_SYNTH) && millis() - lastTry > every) {   // longer than the driver's own handshake timeout (10 s), so its reason gets logged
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
  for (int attempt = 0; WIFI_SSID[0] && attempt < WIFI_TRIES && WiFi.status() != WL_CONNECTED; attempt++) {
    wifiRefused = false;
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 60 && !giveUpTry(i) && WiFi.status() != WL_CONNECTED; i++) { delay(250); Serial.print('.'); }
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
  }
  if (WiFi.status() == WL_CONNECTED) {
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
      if (WiFi.SSID(i) != WIFI_SSID) continue;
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
  ledLoop();
  delay(1);
}
