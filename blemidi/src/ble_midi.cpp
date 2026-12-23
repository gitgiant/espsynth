#include "ble_midi.h"
#include "ble_midi_parser.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <atomic>

static const char *SERVICE = "03B80E5A-EDE8-4B33-A751-6CE34EC4C700";
static const char *MIDI_IO = "7772E5DB-3868-4112-A1A9-F2669D106BF3";
static const uint16_t NO_LINK = 0xFFFF;

static BleMidiMessage deliver;
// The parser and what it feeds belong to NimBLE's host task, where every callback below runs.
static BleMidiParser parser;
static BleMidiClock clockMap;
static BleMidiHeld held;
static std::atomic<uint16_t> linkHandle{NO_LINK};
static std::atomic<bool> subscribed{false};
static uint32_t packets;                       // on this link; the first few are logged
static std::atomic<bool> started{false};
// The remembered device, in flash too.
static NimBLEAddress owner;
static std::atomic<bool> owned{false};

static void loadOwner() {
  Preferences p;
  uint8_t b[7];
  owned = false;
  if (!p.begin("blemidi", true)) return;       // nothing stored yet
  if (p.getBytes("owner", b, sizeof b) == sizeof b) { owner = NimBLEAddress(b, b[6]); owned = true; }
  p.end();
}
static void storeOwner() {
  uint8_t b[7];
  memcpy(b, owner.getVal(), 6);
  b[6] = owner.getType();
  Preferences p;
  if (!p.begin("blemidi", false) || p.putBytes("owner", b, sizeof b) != sizeof b) Serial.println("BLE: could not store the device, remembered until power-off");
  p.end();
}

class ServerEvents : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *server, NimBLEConnInfo &info) override {
    subscribed = false;
    packets = 0;
    parser.reset();
    clockMap.reset();
    linkHandle = info.getConnHandle();
    const NimBLEAddress who = info.getAddress();
    Serial.printf("BLE: connected %s (type %u), interval %.2f ms, timeout %u ms\n", who.toString().c_str(), who.getType(),
                  info.getConnInterval() * 1.25f, info.getConnTimeout() * 10);
    if (owned && who != owner) {
      Serial.println("BLE: not the remembered device, dropped");
      server->disconnect(info.getConnHandle());
    }
  }
  void onMTUChange(uint16_t mtu, NimBLEConnInfo &) override { Serial.printf("BLE: MTU %u\n", mtu); }
  void onConnParamsUpdate(NimBLEConnInfo &info) override {
    Serial.printf("BLE: interval %.2f ms, timeout %u ms\n", info.getConnInterval() * 1.25f, info.getConnTimeout() * 10);
  }
  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int reason) override {
    subscribed = false;
    linkHandle = NO_LINK;
    // NimBLE's code: 0x200 + the Bluetooth one (0x208 lost, 0x213 the other side left, 0x216 we left).
    Serial.printf("BLE: disconnected, reason 0x%x (%s), %lu packets\n", reason, NimBLEUtils::returnCodeToString(reason), (unsigned long)packets);
    const int64_t now = esp_timer_get_time();
    held.release([&](uint8_t s, uint8_t a, uint8_t b) { deliver(s, a, b, now); });
  }
};

class MidiEvents : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &info, uint16_t value) override {
    Serial.printf("BLE: %s\n", value ? "subscribed" : "unsubscribed");
    subscribed = value != 0;
    if (!value || (owned && info.getAddress() != owner)) return;
    if (!owned) {
      owner = info.getAddress();
      owned = true;
      storeOwner();
      Serial.printf("BLE: %s remembered, closed to others\n", owner.toString().c_str());
    }
    // Slow links only: a short interval for low delay, and lost after 2 s of silence (notes are released then).
    if (info.getConnInterval() > 12 || info.getConnTimeout() > 400)
      NimBLEDevice::getServer()->updateConnParams(info.getConnHandle(), 6, 12, 0, 200);
  }
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &info) override {
    if (owned && info.getAddress() != owner) return;
    const int64_t now = esp_timer_get_time();
    const NimBLEAttValue v = c->getValue();
    if (packets++ < 5) {
      Serial.printf("BLE: data%s,", subscribed ? "" : " (not subscribed)");
      for (size_t i = 0; i < v.size() && i < 24; i++) Serial.printf(" %02X", v.data()[i]);
      Serial.println();
    }
    parser.packet(v.data(), v.size(), [&](uint8_t s, uint8_t a, uint8_t b, uint16_t ts) {
      held.track(s, a, b);
      deliver(s, a, b, clockMap.place(ts, now));
    });
  }
};

static ServerEvents serverEvents;
static MidiEvents midiEvents;

bool bleMidiStart(const char *name, BleMidiMessage onMessage) {
  deliver = onMessage;
  if (!NimBLEDevice::init(name)) return false;
  NimBLEDevice::setSecurityAuth(false, false, false);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  loadOwner();
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(&serverEvents, false);
  server->advertiseOnDisconnect(true);
  NimBLEService *service = server->createService(SERVICE);
  NimBLECharacteristic *io = service->createCharacteristic(
      MIDI_IO, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY);
  io->setCallbacks(&midiEvents);
  if (!server->start()) return false;
  // The service's UUID and the name do not fit in one 31-byte packet: the name is in the scan response.
  NimBLEAdvertisementData adv, scan;
  if (!adv.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP) || !adv.setCompleteServices(NimBLEUUID(SERVICE)) || !scan.setName(name)) return false;
  NimBLEAdvertising *a = NimBLEDevice::getAdvertising();
  a->enableScanResponse(true);
  if (!a->setAdvertisementData(adv) || !a->setScanResponseData(scan)) return false;
  a->setMinInterval(48);      // 30-60 ms: found quickly
  a->setMaxInterval(96);
  started = a->start();
  return started;
}

void bleMidiLoop() {
  static uint32_t retried = 0;
  if (!started || linkHandle != NO_LINK || millis() - retried <= 1000) return;
  retried = millis();
  if (!NimBLEDevice::getAdvertising()->isAdvertising()) NimBLEDevice::startAdvertising();
}

void bleMidiForget() {
  if (!started) return;
  owned = false;
  Preferences p;
  if (p.begin("blemidi", false)) { p.remove("owner"); p.end(); }
  const uint16_t l = linkHandle;
  if (l != NO_LINK) NimBLEDevice::getServer()->disconnect(l);
}

BleMidiState bleMidiState() {
  if (!started) return BLE_MIDI_OFF;
  if (linkHandle != NO_LINK) return subscribed ? BLE_MIDI_READY : BLE_MIDI_CONNECTED;
  return NimBLEDevice::getAdvertising()->isAdvertising() ? BLE_MIDI_ADVERTISING : BLE_MIDI_OFF;
}
bool bleMidiOwned() { return owned; }
uint32_t bleMidiMalformed() { return parser.malformed; }
