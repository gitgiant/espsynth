// UDP for the two links between the synths (matrixlink.cpp, ensemblelink.cpp).
#pragma once
#include <Arduino.h>
#include <lwip/sockets.h>

static int openSocket(int port) {
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s < 0) return s;
  sockaddr_in me = {};
  me.sin_family = AF_INET;
  me.sin_port = htons(port);
  const int yes = 1;
  setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
  if (bind(s, (sockaddr *)&me, sizeof me) < 0) { close(s); return -1; }
  return s;
}
// Waits up to ms for a message; its length, or 0.
static size_t hear(int s, uint8_t *buf, size_t most, sockaddr_in &from, int ms) {
  const timeval wait = {ms / 1000, (ms % 1000) * 1000};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
  socklen_t size = sizeof from;
  const int n = recvfrom(s, buf, most, 0, (sockaddr *)&from, &size);
  return n > 0 ? n : 0;
}
static bool tell(int s, const uint8_t *m, size_t len, const sockaddr_in &to) { return sendto(s, m, len, MSG_DONTWAIT, (const sockaddr *)&to, sizeof to) == (int)len; }
