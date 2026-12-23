#include "ble_midi.h"
#include "ble_midi_parser.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <atomic>

static const char *SERVICE = "03B80E5A-EDE8-4B33-A751-6CE34EC4C700";
static const char *MIDI_IO = "7772E5DB-3868-4112-A1A9-F2669D106BF3";
static const uint32_t ENCRYPT_MS = 10000;      // a link not encrypted by then is dropped
static const uint16_t NO_LINK = 0xFFFF;

static BleMidiMessage deliver;
// The parser and what it feeds belong to NimBLE's host task, where every callback below runs.
static BleMidiParser parser;
static BleMidiClock clockMap;
static BleMidiHeld held;
static std::atomic<uint16_t> linkHandle{NO_LINK};
static std::atomic<uint32_t> linkSince{0};
static std::atomic<bool> trusted{false};       // the link is encrypted and is the bonded device's
static std::atomic<bool> started{false};
static NimBLEAddress owner;                    // the bonded device
static std::atomic<bool> owned{false};

static void readOwner() {
  owned = false;
  if (NimBLEDevice::getNumBonds() > 0) { owner = NimBLEDevice::getBondedAddress(0); owned = true; }
}

class ServerEvents : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, NimBLEConnInfo &info) override {
    trusted = false;
    parser.reset();
    clockMap.reset();
    linkSince = millis();
    linkHandle = info.getConnHandle();
    Serial.printf("BLE: %s connected, interval %.2f ms\n", info.getAddress().toString().c_str(), info.getConnInterval() * 1.25f);
    NimBLEDevice::startSecurity(info.getConnHandle());   // ask for encryption: the host pairs, or uses its bond
  }
  void onAuthenticationComplete(NimBLEConnInfo &info) override {
    if (!info.isEncrypted()) {
      Serial.println("BLE: pairing failed, dropped");
      NimBLEDevice::getServer()->disconnect(info.getConnHandle());
      return;
    }
    const NimBLEAddress who = info.getIdAddress();
    if (owned && who != owner) {
      Serial.printf("BLE: %s is not the paired device, dropped\n", who.toString().c_str());
      NimBLEDevice::getServer()->disconnect(info.getConnHandle());
      NimBLEDevice::deleteBond(who);
      return;
    }
    if (!owned && info.isBonded()) { owner = who; owned = true; Serial.printf("BLE: paired with %s, now closed to others\n", who.toString().c_str()); }
    trusted = true;
    Serial.println("BLE: encrypted, MIDI on");
    // Short interval for low delay; a silent link counts as lost after 2 s, and its notes are released.
    NimBLEDevice::getServer()->updateConnParams(info.getConnHandle(), 6, 12, 0, 200);
  }
  void onConnParamsUpdate(NimBLEConnInfo &info) override {
    Serial.printf("BLE: interval %.2f ms, timeout %u ms\n", info.getConnInterval() * 1.25f, info.getConnTimeout() * 10);
  }
  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int reason) override {
    trusted = false;
    linkHandle = NO_LINK;
    Serial.printf("BLE: disconnected, reason 0x%x\n", reason);
    const int64_t now = esp_timer_get_time();
    held.release([&](uint8_t s, uint8_t a, uint8_t b) { deliver(s, a, b, now); });
  }
};

class MidiEvents : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    if (!trusted) return;
    const int64_t now = esp_timer_get_time();
    const NimBLEAttValue v = c->getValue();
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
  // Bonding, no passkey, Secure Connections if the host knows them (the SMK-37's firmwares may not).
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  readOwner();
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(&serverEvents, false);
  server->advertiseOnDisconnect(true);
  NimBLEService *service = server->createService(SERVICE);
  // Reading it needs encryption too, which makes hosts that wait to be refused pair.
  NimBLECharacteristic *io = service->createCharacteristic(
      MIDI_IO, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::NOTIFY);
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
  if (!started) return;
  static uint32_t retried = 0;
  const uint32_t now = millis();
  const uint16_t l = linkHandle;
  if (l != NO_LINK) {
    if (!trusted && now - linkSince > ENCRYPT_MS) {
      linkSince = now;        // once each time round, until it is gone
      Serial.println("BLE: did not encrypt, dropped");
      NimBLEDevice::getServer()->disconnect(l);
    }
  } else if (now - retried > 1000) {
    retried = now;
    if (!NimBLEDevice::getAdvertising()->isAdvertising()) NimBLEDevice::startAdvertising();
  }
}

void bleMidiForget() {
  if (!started) return;
  owned = false;
  NimBLEDevice::deleteAllBonds();
  const uint16_t l = linkHandle;
  if (l != NO_LINK) NimBLEDevice::getServer()->disconnect(l);
}

BleMidiState bleMidiState() {
  if (!started) return BLE_MIDI_OFF;
  if (linkHandle != NO_LINK) return trusted ? BLE_MIDI_READY : BLE_MIDI_CONNECTED;
  return NimBLEDevice::getAdvertising()->isAdvertising() ? BLE_MIDI_ADVERTISING : BLE_MIDI_OFF;
}
int bleMidiBonds() { return started ? NimBLEDevice::getNumBonds() : 0; }
uint32_t bleMidiMalformed() { return parser.malformed; }
