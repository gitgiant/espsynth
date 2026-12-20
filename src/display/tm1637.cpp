#include "tm1637.h"
#include <Arduino.h>

// Half a clock period: a byte takes about 0.2 ms. The chip takes far faster, but the modules'
// pull-ups and capacitors make the lines slow to rise. Raise it if displays are not found.
static const int HALF_US = 10;
static void wait() { delayMicroseconds(HALF_US); }

void Tm1637::begin(int clkPin, int dioPin) {
  clk = clkPin;
  dio = dioPin;
  pinMode(clk, OUTPUT);
  digitalWrite(clk, HIGH);
  // Open drain with the pull-up: the chip pulls the same wire low to answer.
  pinMode(dio, OUTPUT_OPEN_DRAIN | PULLUP);
  digitalWrite(dio, HIGH);
}

uint8_t Tm1637::digit(int d) {
  static const uint8_t SEG[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
  return SEG[d % 10];
}

void Tm1637::set(const uint8_t seg[4], int level, bool on) {
  for (int i = 0; i < 4; i++) want[i] = seg[i];
  want[4] = on ? 0x88 | (level & 7) : 0x80;
}

bool Tm1637::pending(uint32_t nowMs) const {
  if (dio < 0) return false;
  if (!present) return nowMs - lastTry >= 1000;   // not there: look again once a second
  // Sent again every 2 s, so a display plugged in late, or upset by a glitch, comes right.
  if (!valid || nowMs - lastSent >= 2000) return true;
  return memcmp(want, shown, sizeof want) != 0 && nowMs - lastSent >= 40;   // new digits: 25 times a second at most
}

void Tm1637::start() { digitalWrite(dio, HIGH); digitalWrite(clk, HIGH); wait(); digitalWrite(dio, LOW); wait(); digitalWrite(clk, LOW); wait(); }
void Tm1637::stop() { digitalWrite(dio, LOW); wait(); digitalWrite(clk, HIGH); wait(); digitalWrite(dio, HIGH); wait(); }

// Eight bits, lowest first, then the chip's answer: it holds the data wire low for one clock.
bool Tm1637::write(uint8_t b) {
  for (int i = 0; i < 8; i++, b >>= 1) {
    digitalWrite(dio, b & 1); wait();
    digitalWrite(clk, HIGH); wait();
    digitalWrite(clk, LOW);
  }
  digitalWrite(dio, HIGH); wait();
  digitalWrite(clk, HIGH); wait();
  const bool ack = digitalRead(dio) == LOW;
  digitalWrite(clk, LOW);
  return ack;
}

// The whole write is seven bytes in three parts: "data follows" | first digit's place and the
// four digits | on/off and brightness.
bool Tm1637::step(uint32_t nowMs) {
  if (at == 0) { memcpy(sending, want, sizeof sending); lastTry = nowMs; }
  const bool first = at == 0 || at == 1 || at == 6, last = at == 0 || at == 5 || at == 6;
  const uint8_t b = at == 0 ? 0x40 : at == 1 ? 0xC0 : at == 6 ? sending[4] : sending[at - 2];
  if (first) start();
  const bool ack = write(b);
  if (last || !ack) stop();
  if (!ack) { at = 0; present = valid = false; return false; }
  if (++at < 7) return true;
  at = 0;
  present = valid = true;
  memcpy(shown, sending, sizeof shown);
  lastSent = nowMs;
  return false;
}
