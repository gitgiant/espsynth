// The settings kept in NVS: a file each, beside the synth's own.
#pragma once
#include <LittleFS.h>
class Preferences {
  String at;
  String path(const char *k) { return at + k; }
 public:
  bool begin(const char *space, bool = false) { LittleFS.begin(true); LittleFS.mkdir("/nvs"); at = String("/nvs/") + space + "."; return true; }
  void end() {}
  size_t getBytesLength(const char *k) { return LittleFS.exists(path(k)) ? LittleFS.open(path(k)).size() : 0; }
  size_t getBytes(const char *k, void *to, size_t n) { return getBytesLength(k) > n || !getBytesLength(k) ? 0 : LittleFS.open(path(k)).read((uint8_t *)to, n); }
  size_t putBytes(const char *k, const void *from, size_t n) { return LittleFS.open(path(k), "w").write((const uint8_t *)from, n); }
  uint8_t getUChar(const char *k, uint8_t or_ = 0) { uint8_t v; return getBytes(k, &v, 1) ? v : or_; }
  void putUChar(const char *k, uint8_t v) { putBytes(k, &v, 1); }
  bool getBool(const char *k, bool or_ = false) { return getUChar(k, or_); }
  void putBool(const char *k, bool v) { putUChar(k, v); }
  String getString(const char *k, const char *or_ = "") { return LittleFS.exists(path(k)) ? LittleFS.open(path(k)).readString() : String(or_); }
  void putString(const char *k, const String &v) { putBytes(k, v.c_str(), v.length()); }
};
