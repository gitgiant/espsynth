#pragma once
#include <Arduino.h>
#include <map>
#include <string>
struct Preferences {
  static std::map<std::string, std::string> &all() { static std::map<std::string, std::string> m; return m; }
  bool begin(const char *, bool) { return true; }
  void end() {}
  size_t getBytes(const char *k, void *to, size_t n) { const std::string &s = all()[k]; if (s.size() > n) return 0; memcpy(to, s.data(), s.size()); return s.size(); }
  size_t putBytes(const char *k, const void *from, size_t n) { all()[k].assign((const char *)from, n); return n; }
};
