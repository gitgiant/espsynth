// No page is served here: the handlers are taken and never called.
#pragma once
#include <Arduino.h>
#define CONTENT_LENGTH_UNKNOWN ((size_t)-1)
enum { HTTP_GET, HTTP_POST };
enum { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
struct HTTPUpload { int status; size_t currentSize, totalSize; uint8_t *buf; String filename; };
struct WebServer {
  WebServer(int) {}
  template <typename... A> void on(A...) {}
  void begin() {}
  void handleClient() {}
  bool hasArg(const char *) { return false; }
  String arg(const char *) { return ""; }
  template <typename... A> void sendHeader(A...) {}
  template <typename... A> void send(A...) {}
  template <typename... A> void send_P(A...) {}
  template <typename... A> void sendContent(A...) {}
  void setContentLength(size_t) {}
  size_t clientContentLength() { return 0; }
  HTTPUpload &upload() { static HTTPUpload u; return u; }
};
