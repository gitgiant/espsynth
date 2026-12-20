#include "max7219.h"
#include <Arduino.h>
#include <SPI.h>
#include <driver/gpio.h>

static SPIClass spi(FSPI);
// The chip takes 10 MHz. Was 1 MHz (kind to loose wires); fake grey sends rows hundreds of
// times a second, so 4 MHz. The setup sent again every second puts a glitch right.
static const uint32_t SPI_HZ = 4000000;

enum : uint8_t { REG_DIGIT0 = 1, REG_DECODE = 9, REG_INTENSITY = 10, REG_SCANLIMIT = 11, REG_SHUTDOWN = 12, REG_TEST = 15 };

void Max7219::begin(int din, int clk, int csPin, int n) {
  cs = csPin; chips = n > 8 ? 8 : n;
  pinMode(cs, OUTPUT);
  digitalWrite(cs, HIGH);
  spi.begin(clk, -1, din, -1);
  // The weakest drive: slower edges ring less on long jumper wires, and a ringing clock edge
  // counts twice at the first chip's input, which shifts the data for every chip after it.
  for (int p : {din, clk, csPin}) gpio_set_drive_capability((gpio_num_t)p, GPIO_DRIVE_CAP_0);
  setup();
  for (int r = 0; r < 8; r++) sendAll(REG_DIGIT0 + r, 0);
  sendAll(REG_SHUTDOWN, 1);
  valid = false;
}

// The setup registers. Sent again now and then: a glitch on a 3.3 V line can leave a chip in
// test mode (every LED on) or with a short scan limit, and this puts it right.
void Max7219::setup() {
  sendAll(REG_TEST, 0);
  sendAll(REG_DECODE, 0);
  sendAll(REG_SCANLIMIT, 7);
  sendAll(REG_INTENSITY, level);
  sendAll(REG_SHUTDOWN, on ? 1 : 0);
}

void Max7219::brightness(uint8_t l) { level = l > 15 ? 15 : l; sendAll(REG_INTENSITY, level); }
void Max7219::power(bool o) { on = o; sendAll(REG_SHUTDOWN, on ? 1 : 0); }

void Max7219::sendAll(uint8_t reg, uint8_t value) {
  uint8_t v[8];
  memset(v, value, sizeof v);
  sendRow(reg, v);
}

// The first 16 bits shifted out travel to the far end of the chain, so the last chip goes first.
void Max7219::sendRow(uint8_t reg, const uint8_t *perChip) {
  if (cs < 0) return;
  spi.beginTransaction(SPISettings(SPI_HZ, MSBFIRST, SPI_MODE0));
  digitalWrite(cs, LOW);
  uint8_t buf[16];
  int n = 0;
  for (int d = chips - 1; d >= 0; d--) { buf[n++] = reg; buf[n++] = perChip[d]; }
  spi.writeBytes(buf, n);
  digitalWrite(cs, HIGH);
  spi.endTransaction();
}

void Max7219::show(const Canvas &c, Layout l, int sub, int steps) {
  uint8_t rows[8][8] = {};
  for (int d = 0; d < chips; d++) {
    const int block = l.reverse ? chips - 1 - d : d;   // which 8 columns of the canvas chip d shows
    for (int r = 0; r < 8; r++) {
      const int y = l.flip ? 7 - r : r;
      uint8_t bits = 0;
      for (int b = 0; b < 8; b++) {
        const int x = block * 8 + (l.mirror ? b : 7 - b);   // bit 7 is the block's left column unless mirrored
        const uint8_t v = c.get(x, y);
        // Lit for q of the steps sub-frames, from the pixel's own phase on.
        const bool lit = steps ? (sub + x + 2 * y) % steps < (v * steps + 127) / 255 : v != 0;
        if (lit) bits |= 1 << b;
      }
      rows[r][d] = bits;
    }
  }
  for (int r = 0; r < 8; r++) {
    if (valid && memcmp(rows[r], shown[r], chips) == 0) continue;
    sendRow(REG_DIGIT0 + r, rows[r]);
    memcpy(shown[r], rows[r], chips);
  }
  valid = true;
  // Once a second, the setup again and every row (a chip that lost a row is put right too).
  if (millis() - lastSetup > 1000) { lastSetup = millis(); setup(); valid = false; }
}
