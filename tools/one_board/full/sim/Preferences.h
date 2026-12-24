#pragma once
#include <Arduino.h>
struct Preferences { bool begin(const char *, bool) { return false; } void end() {} size_t getBytes(const char *, void *, size_t) { return 0; } size_t putBytes(const char *, const void *, size_t) { return 0; } };
