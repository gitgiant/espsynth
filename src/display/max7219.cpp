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
  // Smooth shading: each pixel starts its sum at its own place, so a grey area does not blink as one.
  for (int y = 0; y < 8; y++) for (int x = 0; x < 64; x++) acc[y][x] = (uint8_t)(((x * 5 + y * 3) & 7) * 32);
  sendAll(REG_SHUTDOWN, 1);
  valid = false;
}

// The setup registers. Sent again now and then: a glitch on a 3.3 V line can leave a chip in
// test mode (every LED on) or with a short scan limit, and this puts it right.
void Max7219::setup() {
  sendAll(REG_TEST, 0);
  sendAll(REG_DECODE, 0);
  sendAll(REG_SCANLIMIT, 7);
  sendRow(REG_INTENSITY, level);
  sendAll(REG_SHUTDOWN, on ? 1 : 0);
}

void Max7219::brightness(uint8_t l) { memset(level, l > 15 ? 15 : l, sizeof level); sendRow(REG_INTENSITY, level); }
void Max7219::brightness(const uint8_t *perBlock, Layout l) {
  for (int d = 0; d < chips; d++) {
    const uint8_t v = perBlock[l.reverse ? chips - 1 - d : d];
    level[d] = v > 15 ? 15 : v;
  }
  sendRow(REG_INTENSITY, level);
}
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

// Smooth shading: a value's share of on time, in 256ths, on the eye's curve (about the square), at
// least 32 (1 tick in 8: 62 Hz at 500 ticks a second, past where it flickers).
static uint16_t smoothDuty(uint8_t v) { return v == 0 ? 0 : 32 + (uint16_t)(224u * v * v / 65025u); }

void Max7219::show(const Canvas &c, Layout l, int sub, int steps, bool smooth) {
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
        bool lit;
        if (smooth) {
          const uint16_t sum = acc[y][x] + smoothDuty(v);
          lit = sum >= 256 || v == 255;
          acc[y][x] = (uint8_t)sum;
        } else lit = steps ? (sub + x + 2 * y) % steps < (v * steps + 127) / 255 : v != 0;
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
