// The Keychron K0 Max as a Bluetooth Low Energy keyboard (its switch on BT, in number pad mode:
// Fn + minus; pairing: Fn + Esc for 4 s, once). Its number keys play notes or chords on
// the panel's channel (padplay.cpp; + held switches, + tapped moves the root). The knob
// is the mod wheel on the home screen, its press puts it to 0. Tab opens and closes the menu; in it the knob is the
// panel's dial (scroll, or turn a value), its press or Enter picks, Esc goes back. M1-M4 (F13-F16) are play / stop, record, channel down and up. Found by name, or by its address once paired (NVS).
#include <Arduino.h>
#include "blepad.h"
#include "padplay.h"
#include "terminal.h"
#include <NimBLEDevice.h>

bool terminalHome();                                // from terminal.cpp (the same)
void midiInject(uint8_t a, uint8_t b, uint8_t c);   // from midi.cpp (a line build.sh adds to its copy)

static NimBLEAddress target;
static volatile bool found, linked;
static volatile uint32_t reports, drops;
static uint8_t held[6], wheel;
static volatile uint8_t channel, pressed;     // the panel's channel; M1-M4 pressed, a bit each, until loop() has done them
static volatile bool atHome = true;            // the home screen is open: the knob is the mod wheel
static volatile int clicks;                    // knob clicks for the menus, clockwise +, until loop() has done them
enum : uint8_t { DO_OK = 0x10, DO_BACK = 0x20, DO_MENU = 0x40 };   // more bits of `pressed`
static unsigned ramBefore, ramAfter;

static unsigned ram() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
static bool in(const uint8_t *list, uint8_t k) { for (int i = 0; i < 6; i++) if (list[i] == k) return true; return false; }
static SemaphoreHandle_t lock;              // padplay.cpp is used by the Bluetooth task and by loop()
void blepadLock(bool on) { if (on) xSemaphoreTake(lock, portMAX_DELAY); else xSemaphoreGive(lock); }
void k0Restore();                           // from k0_ble.cpp
void padSend(uint8_t a, uint8_t b, uint8_t c) { midiInject(a, b, c); }
// For the title bar: what was played and where the knob is.
String blepadText() {
  if (!linked) return "No numpad";
  char t[96];
  xSemaphoreTake(lock, portMAX_DELAY); padText(t, sizeof t); xSemaphoreGive(lock);
  return String(t) + " knob " + wheel;
}

static volatile bool heard;                    // a key has come since the numpad was switched on
int blepadHelp() {
  if (!linked) return HELP_NO_NUMPAD;
  if (!heard) return HELP_SILENT;
  xSemaphoreTake(lock, portMAX_DELAY); const bool chords = padGet(PAD_CHORDS); xSemaphoreGive(lock);
  return chords ? HELP_CHORDS : HELP_NOTES;
}

static void onReport(NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) {
  reports = reports + 1;
  heard = true;
  if (n == 8) {
    const uint8_t *now = d + 2;
    xSemaphoreTake(lock, portMAX_DELAY); padKeys(now, channel, atHome, millis()); xSemaphoreGive(lock);
    for (int i = 0; i < 6; i++) if (now[i] && !in(held, now[i])) {
      if (now[i] >= 0x68 && now[i] <= 0x6B) __atomic_fetch_or(&pressed, 1 << (now[i] - 0x68), __ATOMIC_RELAXED);
      const uint8_t menu = now[i] == 0x2B ? DO_MENU : now[i] == 0x29 ? DO_BACK : now[i] == 0x58 ? DO_OK : 0;   // Tab, Esc, Enter
      if (menu) __atomic_fetch_or(&pressed, menu, __ATOMIC_RELAXED);
    }
    memcpy(held, now, 6);
  } else if (n == 2) {
    const uint16_t use = d[0] | d[1] << 8;
    if (!atHome) {
      if (use == 0xE9 || use == 0xEA) __atomic_fetch_add(&clicks, use == 0xE9 ? 1 : -1, __ATOMIC_RELAXED);
      else if (use == 0xE2) __atomic_fetch_or(&pressed, DO_OK, __ATOMIC_RELAXED);
      return;
    }
    if (use == 0xE9) wheel = min(127, wheel + 4);
    else if (use == 0xEA) wheel = max(0, wheel - 4);
    else if (use == 0xE2) wheel = 0;
    else return;
    midiInject(0xB0 | channel, 1, wheel);
  }
}

static class : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *d) override {
    if (!found && d->isConnectable() && (NimBLEDevice::isBonded(d->getAddress()) || (d->haveName() && d->getName().find("Keychron K0") != std::string::npos))) { target = d->getAddress(); found = true; }
  }
} scanEvents;

static class : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *, int why) override {
    linked = heard = false; drops = drops + 1;
    memset(held, 0, sizeof held);
    xSemaphoreTake(lock, portMAX_DELAY); padRelease(); xSemaphoreGive(lock);   // no hung notes
    Serial.printf("BLE numpad gone, reason %d\n", why);
  }
} clientEvents;

// The numpad's own battery level, by the standard service: -1 if it has not said.
static volatile int battery = -1;
static void readBattery(NimBLEClient *c) {
  NimBLERemoteService *b = c->getService("180F");
  NimBLERemoteCharacteristic *l = b ? b->getCharacteristic("2A19") : nullptr;
  if (!l) { Serial.println("BLE battery: not offered"); return; }
  const NimBLEAttValue v = l->readValue();
  if (v.size()) battery = v.data()[0];
  Serial.printf("BLE battery %d%% (%u bytes, notifies %d)\n", battery, (unsigned)v.size(), l->canNotify());
}

static bool join(NimBLEClient *c) {
  if (!c->connect(target) || !c->secureConnection()) return false;
  NimBLERemoteService *h = c->getService("1812");
  if (!h) return false;
  int n = 0;
  for (NimBLERemoteCharacteristic *r : h->getCharacteristics(true))
    if (r->getUUID() == NimBLEUUID((uint16_t)0x2A4D) && r->canNotify() && r->subscribe(true, onReport)) n++;
  return n > 0;
}

// One click of the knob in a menu. The panel queues 8 keys, so they go one at a time, 5 ms apart.
static void menuKnob() {
  static uint32_t sentAt, clickAt;
  if (!clicks || millis() - sentAt < 5) return;
  const uint32_t gap = millis() - clickAt;
  const bool up = clicks > 0;
  sentAt = clickAt = millis();
  __atomic_fetch_add(&clicks, up ? -1 : 1, __ATOMIC_RELAXED);
  const int param = terminalEditing() ? terminalCursorParam() : -1;
  const int steps = terminalSteps(param), by = steps < 24 || gap >= 90 ? 1 : steps < 100 ? (gap < 40 ? 3 : 1) : gap < 40 ? 8 : 4;
  if (by > 1) { terminalNudge(param, up ? by : -by); return; }   // spun fast on a long range: further a click
  // Clockwise is down a list, but more of a value (and of the selected favourite).
  const bool more = terminalEditing() || !terminalInMenu();
  terminalKey(up == more ? "up" : "down");
}

void blepadLoop() {
  atHome = terminalHome();
  if (atHome) clicks = 0;
  menuKnob();
  xSemaphoreTake(lock, portMAX_DELAY); padTick(millis()); xSemaphoreGive(lock);
  const uint8_t todo = __atomic_exchange_n(&pressed, 0, __ATOMIC_RELAXED);
  if (todo & 1) terminalPlayStop();
  if (todo & 2) terminalRecord();
  if (todo & 4 && terminalChannel() > 0) terminalSetChannel(terminalChannel() - 1);
  if (todo & 8 && terminalChannel() < 7) terminalSetChannel(terminalChannel() + 1);
  if (todo & DO_MENU) terminalKey("menu");
  if (todo & DO_BACK && !atHome) terminalKey("back");
  if (todo & DO_OK && !atHome) terminalKey("ok");
  channel = terminalChannel();
  if (todo) Serial.printf("BLE keys %x: channel %d, record %d\n", todo, channel + 1, terminalRecordOn());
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
      if (linked) readBattery(c);
      else { c->disconnect(); vTaskDelay(pdMS_TO_TICKS(2000)); }
      found = false;
    }
    if (!linked && !found && !s->isScanning()) s->start(0);
    static uint32_t batteryAt;
    if (linked && millis() - batteryAt > 60000) { if (batteryAt) readBattery(c); batteryAt = millis(); }
    if (millis() - last > 5000) { last = millis(); Serial.printf("BLE linked %d ram %u to %u reports %lu drops %lu\n", linked, ramBefore, ramAfter, (unsigned long)reports, (unsigned long)drops); }
  }
}
void blepadStart() { lock = xSemaphoreCreateMutex(); padBegin(); k0Restore(); xTaskCreatePinnedToCore(blepadTask, "blepad", 5120, nullptr, 1, nullptr, 0); }
