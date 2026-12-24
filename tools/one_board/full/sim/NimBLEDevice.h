#pragma once
#include <Arduino.h>
#include <vector>
#define BLE_HS_IO_NO_INPUT_OUTPUT 0
struct NimBLEUUID { NimBLEUUID(uint16_t) {} bool operator==(const NimBLEUUID &) const { return true; } };
struct NimBLEAddress {};
struct NimBLEAdvertisedDevice { bool isConnectable() const { return false; } NimBLEAddress getAddress() const { return {}; } bool haveName() const { return false; } std::string getName() const { return ""; } };
struct NimBLEAttValue { size_t size() const { return 0; } const uint8_t *data() const { return nullptr; } };
struct NimBLERemoteCharacteristic {
  typedef void (*Notify)(NimBLERemoteCharacteristic *, uint8_t *, size_t, bool);
  NimBLEUUID getUUID() { return 0; } bool canNotify() { return false; } bool canWrite() { return false; } bool canWriteNoResponse() { return false; } bool writeValue(const uint8_t *, size_t, bool) { return false; } bool subscribe(bool, Notify) { return false; } NimBLEAttValue readValue() { return {}; }
};
struct NimBLERemoteService { std::vector<NimBLERemoteCharacteristic *> getCharacteristics(bool) { return {}; } NimBLERemoteCharacteristic *getCharacteristic(const char *) { return nullptr; } };
struct NimBLEClient;
struct NimBLEClientCallbacks { virtual void onDisconnect(NimBLEClient *, int) {} };
struct NimBLEConnInfo { int getConnInterval() { return 0; } };
struct NimBLEClient { bool connect(NimBLEAddress) { return false; } bool secureConnection() { return false; } bool isConnected() { return false; } void disconnect() {} NimBLERemoteService *getService(const char *) { return nullptr; } NimBLEConnInfo getConnInfo() { return {}; } void setClientCallbacks(NimBLEClientCallbacks *, bool) {} };
struct NimBLEScanCallbacks { virtual void onResult(const NimBLEAdvertisedDevice *) {} };
struct NimBLEScan { void setScanCallbacks(NimBLEScanCallbacks *, bool) {} void setActiveScan(bool) {} void setInterval(int) {} void setWindow(int) {} void setMaxResults(int) {} void start(int) {} void stop() {} bool isScanning() { return true; } };
struct NimBLEDevice { static void setScanDuplicateCacheSize(int) {} static void init(const char *) {} static void setSecurityAuth(bool, bool, bool) {} static void setSecurityIOCap(int) {} static NimBLEClient *createClient() { return nullptr; } static NimBLEScan *getScan() { return nullptr; } static bool isBonded(NimBLEAddress) { return false; } };
