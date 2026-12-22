#include "ssd1309.h"
#include "font5x7.h"
#include <Arduino.h>
#include <Wire.h>

// The chip is rated for 400 kHz (about 40 whole pictures a second). 600 was clean on jumper wires;
// 800 had failed sends. Three failed sends at 600 and it goes on at 400.
static const int HZ_FAST = 600000, HZ_RATED = 400000;

bool Ssd1309::command(const uint8_t *c, int n) {
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)0x00);   // commands follow
  Wire.write(c, n);
  return Wire.endTransmission() == 0;
}

bool Ssd1309::begin(int sda, int scl) {
  Wire.setBufferSize(W + 8);   // a whole strip in one go
  hz = HZ_FAST;
  fastFailed = 0;
  if (!Wire.begin(sda, scl, (uint32_t)hz)) return false;
  Wire.setTimeOut(20);
  addr = 0;
  for (int a : {0x3C, 0x3D}) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { addr = a; break; }
  }
  if (!addr) { Wire.end(); return false; }
  static const uint8_t SETUP[] = {
    0xAE,         // off while setting up
    0xD5, 0xF0,   // its fastest refresh: less tearing (the 4-pin board has no sync pin)
    0xA8, 0x3F,   // 64 rows
    0xD3, 0x00, 0x40,   // no vertical offset
    0x20, 0x02,   // page addressing
    0xA1, 0xC8,   // upright with the pins at the top
    0xDA, 0x12,   // row wiring
    0x81, 0x7F,   // half contrast: kinder to the pixels and the 3V3 supply
    0xD9, 0xF1, 0xDB, 0x34,   // precharge, VCOMH
    0xA4, 0xA6,   // show memory, not inverted
  };
  command(SETUP, sizeof SETUP);
  memset(valid, 0, sizeof valid);
  clear();
  while (step()) {}   // its memory starts as noise
  power(true);
  return true;
}

bool Ssd1309::power(bool on) { const uint8_t c = on ? 0xAF : 0xAE; return command(&c, 1); }
void Ssd1309::speed(int khz) { Wire.setClock(hz = khz * 1000); memset(valid, 0, sizeof valid); }
void Ssd1309::end() { Wire.end(); }

bool Ssd1309::step() {
  for (int n = 0; n < PAGES; n++) {
    const int p = (page + n) % PAGES;
    if (valid[p] && !memcmp(fb[p], shown[p], W)) continue;
    page = (p + 1) % PAGES;
    // Where it goes and the pixels in one message (0x80: one command follows; 0x40: pixels from
    // here on), so the task waits for the bus once a strip.
    const uint8_t at[] = {0x80, (uint8_t)(0xB0 | p), 0x80, 0x00, 0x80, 0x10, 0x40};
    Wire.beginTransmission(addr);
    Wire.write(at, sizeof at);
    Wire.write(fb[p], W);
    const bool ok = Wire.endTransmission() == 0;
    valid[p] = ok;
    if (!ok) {   // tried again with the next frame
      failed++;
      if (hz == HZ_FAST && ++fastFailed >= 3) Wire.setClock(hz = HZ_RATED);
      return false;
    }
    memcpy(shown[p], fb[p], W);
    return true;
  }
  return false;
}

void Ssd1309::vline(int x, int y0, int y1) {
  if (y0 > y1) { const int t = y0; y0 = y1; y1 = t; }
  for (int y = y0; y <= y1; y++) set(x, y);
}
void Ssd1309::box(int x, int y, int w, int h) { for (int i = 0; i < w; i++) vline(x + i, y, y + h - 1); }
void Ssd1309::frame(int x, int y, int w, int h) {
  box(x, y, w, 1); box(x, y + h - 1, w, 1); box(x, y, 1, h); box(x + w - 1, y, 1, h);
}

void Ssd1309::text(int x, int y, const char *s, int scale) {
  for (; *s; s++, x += 6 * scale) {
    const char c = *s >= 32 && *s <= 126 ? *s : '?';
    for (int col = 0; col < 5; col++)
      for (int row = 0; row < 7; row++)
        if (FONT5X7[c - 32][col] >> row & 1) box(x + col * scale, y + row * scale, scale, scale);
  }
}
