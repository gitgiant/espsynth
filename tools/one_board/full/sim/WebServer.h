#pragma once
#include <Arduino.h>
enum { HTTP_GET, HTTP_POST };
struct WebServer { template <class F> void on(const char *, int, F) {} String arg(const char *) { return ""; } void send(int, const char *, const String &) {} };
