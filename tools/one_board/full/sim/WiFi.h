#pragma once
#include <Arduino.h>
struct WiFiClient : SimSerial { bool connected() { return false; } void stop() {} void setNoDelay(bool) {} explicit operator bool() { return false; } };
struct WiFiServer { WiFiServer(int) {} void begin() {} void setNoDelay(bool) {} WiFiClient accept() { return {}; } };
