// ESP32-S3 web synth: 8 channels sharing 24 voices and a pattern sequencer, played from a web page and over MIDI.
// Open http://synth.local (or the IP printed on serial) on a device on the same Wi-Fi.
//
// Files:
//   src/engine/    the synth itself, plain C++ (also builds on a PC: tools/render.cpp)
//   audio.*        I2S output and the audio task        midi.*   USB and serial MIDI
//   web.*          page, WebSocket, Wi-Fi firmware update   protocol.h  the WebSocket messages
//   store.*        patches and settings in flash (LittleFS)
//   web/           the page's source; tools/build.py packs it into page_gz.h
//
// Build and flash with tools/build.py (it makes page_gz.h first):
//   python tools/build.py usb      over the CH343 "COM" port
//   python tools/build.py ota      over Wi-Fi
// Board settings are in sketch.yaml: TinyUSB (for USB MIDI), OPI PSRAM, 16 MB flash.
//
// Wiring (MAX98357A): BCLK -> GPIO 5, LRC -> GPIO 6, DIN -> GPIO 7, VIN -> 3V3 or 5V, GND -> GND
//
// Wi-Fi credentials live in secrets.h (see secrets.example.h), which is private.
// If Wi-Fi fails, the board starts its own network "ESP32-Synth" (password synth1234);
// join it and open http://192.168.4.1.

#include <WiFi.h>
#include <ESPmDNS.h>
#include "audio.h"
#include "midi.h"
#include "store.h"
#include "samples.h"
#include "web.h"
#include "secrets.h"

// Backup network while home Wi-Fi is down; home Wi-Fi keeps retrying in loop().
void startBackupNetwork() {
  if (WiFi.getMode() == WIFI_AP_STA) return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("ESP32-Synth", "synth1234");
  Serial.println("\nWi-Fi failed. Join network ESP32-Synth (password synth1234), open http://192.168.4.1. Still retrying home Wi-Fi.");
}

void keepWifiUp() {
  static uint32_t lastTry = 0, downSince = 0;
  if (WiFi.status() == WL_CONNECTED) {
    downSince = 0;
    if (WiFi.getMode() == WIFI_AP_STA) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      WiFi.setSleep(false);
      Serial.printf("Wi-Fi back. Open http://synth.local or http://%s\n", WiFi.localIP().toString().c_str());
    }
    return;
  }
  if (!downSince) downSince = millis();
  if (millis() - downSince > 30000) startBackupNetwork();
  if (millis() - lastTry > 10000) {
    lastTry = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

void setup() {
  Serial.begin(115200);
  audioStart();
  midiStart();
  Serial.printf("\nESP32 Synth. PSRAM: %u KB, flash: %u MB\n",
                (unsigned)(ESP.getPsramSize() / 1024), (unsigned)(ESP.getFlashChipSize() >> 20));
  storeStart();   // loads the saved settings
  samplesLoad();  // and the Sampler's sounds

  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    Serial.printf("\nWi-Fi disconnected, reason %d\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("synth");
  Serial.print("Connecting to Wi-Fi");
  // Some routers reject the first attempt or two ("auth expired"), so retry for about 30 s.
  for (int attempt = 0; attempt < 3 && WiFi.status() != WL_CONNECTED; attempt++) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(250); Serial.print('.'); }
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
  }
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.setSleep(false);  // Wi-Fi power saving adds 100+ ms of lag to key presses
    Serial.printf("\nOpen http://synth.local or http://%s\n", WiFi.localIP().toString().c_str());
  } else {
    startBackupNetwork();
  }
  MDNS.begin("synth");
  MDNS.addService("http", "tcp", 80);
  webStart();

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
  keepWifiUp();
  webLoop();
  delay(1);
}
