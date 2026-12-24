// Pages connect only in node, where as_board.js gives them this end: Module.onWs(client, bytes) takes what the synth
// sends, simWs() (host.cpp) brings what a page sends.
#pragma once
#include <Arduino.h>
#define WEBSOCKETS_SERVER_CLIENT_MAX 5
#define WEBSOCKETS_MAX_HEADER_SIZE 14
enum WStype_t { WStype_ERROR, WStype_DISCONNECTED, WStype_CONNECTED, WStype_TEXT, WStype_BIN };
void simWsSend(int client, const uint8_t *p, size_t n);
struct WebSocketsServer {
  typedef void (*Event)(uint8_t, WStype_t, uint8_t *, size_t);
  inline static Event event;
  inline static bool open[WEBSOCKETS_SERVER_CLIENT_MAX];
  WebSocketsServer(int) {}
  void begin() {}
  void loop() {}
  void onEvent(Event e) { event = e; }
  void enableHeartbeat(int, int, int) {}
  int connectedClients() { int n = 0; for (bool o : open) n += o; return n; }
  bool clientIsConnected(int c) { return open[c]; }
  bool sendBIN(int c, const uint8_t *p, size_t n, bool room = false) { if (open[c]) simWsSend(c, p + (room ? WEBSOCKETS_MAX_HEADER_SIZE : 0), n); return open[c]; }
  bool broadcastBIN(const uint8_t *p, size_t n) { for (int c = 0; c < WEBSOCKETS_SERVER_CLIENT_MAX; c++) sendBIN(c, p, n); return true; }
};
