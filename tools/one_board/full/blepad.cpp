// The Keychron K0 Max as a Bluetooth Low Energy keyboard (its switch on BT, in number pad mode:
// Fn + minus; pairing: Fn + Esc for 4 s, once). A test: pads 1-9 play a C major scale on channel 1, the knob
// is the mod wheel, its press puts it to 0. Found by name, or by its address once paired (NVS).
#include <Arduino.h>
#include "blepad.h"
#include <NimBLEDevice.h>

void midiInject(uint8_t a, uint8_t b, uint8_t c);   // from midi.cpp (a line build.sh adds to its copy)

static NimBLEAddress target;
static volatile bool found, linked;
static volatile uint32_t reports, drops;
static uint8_t held[6], wheel;
static unsigned ramBefore, ramAfter;

static unsigned ram() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
static char keysText[40] = "";          // the last keys pressed together, by note name
static int noteOf(uint8_t k) {          // keypad 1-9 (0x59-0x61), 0 (0x62)
  static const uint8_t scale[] = {60, 62, 64, 65, 67, 69, 71, 72, 74, 59};
  return k >= 0x59 && k <= 0x62 ? scale[k - 0x59] : -1;
}
static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < 6; i++) if (list[i] == k) return true; return false; }

static void nameKeys(const uint8_t *now) {
  static const char *names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  char t[sizeof keysText] = "";
  for (int i = 0; i < 6; i++) if (int n = noteOf(now[i]); n >= 0) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%d ", names[n % 12], n / 12 - 1);
  if (*t) memcpy(keysText, t, sizeof t);   // kept after the keys are up: the panel is slow
}
// For the title bar: what was played and where the knob is.
String blepadText() { return !linked ? String("No numpad") : String("Numpad  ") + keysText + " knob " + wheel; }

static void onReport(NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) {
  reports = reports + 1;
  if (n == 8) {
    const uint8_t *now = d + 2;
    for (int i = 0; i < 6; i++) if (held[i] && !in(now, held[i]) && noteOf(held[i]) >= 0) midiInject(0x80, noteOf(held[i]), 0);
    for (int i = 0; i < 6; i++) if (now[i] && !in(held, now[i]) && noteOf(now[i]) >= 0) midiInject(0x90, noteOf(now[i]), 100);
    memcpy(held, now, 6);
    nameKeys(now);
  } else if (n == 2) {
    const uint16_t use = d[0] | d[1] << 8;
    if (use == 0xE9) wheel = min(127, wheel + 4);
    else if (use == 0xEA) wheel = max(0, wheel - 4);
    else if (use == 0xE2) wheel = 0;
    else return;
    midiInject(0xB0, 1, wheel);
  }
}

static class : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *d) override {
    if (!found && d->isConnectable() && (NimBLEDevice::isBonded(d->getAddress()) || (d->haveName() && d->getName().find("Keychron K0") != std::string::npos))) { target = d->getAddress(); found = true; }
  }
} scanEvents;

static class : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *, int why) override {
    linked = false; drops = drops + 1;
    for (uint8_t &k : held) { if (noteOf(k) >= 0) midiInject(0x80, noteOf(k), 0); k = 0; }   // no hung notes
    Serial.printf("BLE numpad gone, reason %d\n", why);
  }
} clientEvents;

static bool join(NimBLEClient *c) {
  if (!c->connect(target) || !c->secureConnection()) return false;
  NimBLERemoteService *h = c->getService("1812");
  if (!h) return false;
  int n = 0;
  for (NimBLERemoteCharacteristic *r : h->getCharacteristics(true))
    if (r->getUUID() == NimBLEUUID((uint16_t)0x2A4D) && r->canNotify() && r->subscribe(true, onReport)) n++;
  return n > 0;
}

static void blepadTask(void *) {
  ramBefore = ram();
  NimBLEDevice::setScanDuplicateCacheSize(20);
  NimBLEDevice::init("ESP Synth");
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEClient *c = NimBLEDevice::createClient();
  c->setClientCallbacks(&clientEvents, false);
  NimBLEScan *s = NimBLEDevice::getScan();
  s->setScanCallbacks(&scanEvents, true);
  s->setActiveScan(true); s->setInterval(160); s->setWindow(40); s->setMaxResults(0);   // a quarter of the radio
  s->start(0);
  ramAfter = ram();
  for (uint32_t last = 0;; vTaskDelay(pdMS_TO_TICKS(100))) {
    if (found) {
      s->stop();
      linked = join(c);
      Serial.printf("BLE numpad %s, interval %.2f ms, internal RAM %u\n", linked ? "ready" : "not joined", c->getConnInfo().getConnInterval() * 1.25, ram());
      if (!linked) { c->disconnect(); vTaskDelay(pdMS_TO_TICKS(2000)); }
      found = false;
    }
    if (!linked && !found && !s->isScanning()) s->start(0);
    if (millis() - last > 5000) { last = millis(); Serial.printf("BLE linked %d ram %u to %u reports %lu drops %lu\n", linked, ramBefore, ramAfter, (unsigned long)reports, (unsigned long)drops); }
  }
}
void blepadStart() { xTaskCreatePinnedToCore(blepadTask, "blepad", 5120, nullptr, 1, nullptr, 0); }
