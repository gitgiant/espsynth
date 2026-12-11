#include "led.h"
#include "audio.h"
#include <Arduino.h>

// The ESP32-S3 DevKitC's WS2812 LED (GPIO 48 on v1.0 boards, 38 on v1.1: see pins_arduino.h).
static const uint8_t PIN = RGB_BUILTIN;
static const int BRIGHTEST = 80;           // 0..255; the LED is very bright at full
static const uint32_t RAINBOW_MS = 4000;   // once round the colours
static const float FALL = 0.90f;           // per update (20 ms): fades in about 0.4 s

void ledLoop() {
  static uint32_t last;
  static float glow;
  static uint8_t shown[3] = {1, 1, 1};
  const uint32_t now = millis();
  if (now - last < 20) return;
  last = now;
  // Rise to the loudest sample at once, then fall away, so each note gives a pulse.
  const float level = min(1.0f, audioPeak() / 16384.0f);
  glow = max(level, glow * FALL);
  const int v = (int)(glow * BRIGHTEST + 0.5f);
  // Hue wheel: three 120-degree sectors, each fading one primary into the next.
  const int h = (int)((now % RAINBOW_MS) * 768 / RAINBOW_MS);
  const int t = h % 256, sector = h / 256;
  int c[3];
  c[sector] = 255 - t;
  c[(sector + 1) % 3] = t;
  c[(sector + 2) % 3] = 0;
  uint8_t rgb[3];
  for (int i = 0; i < 3; i++) rgb[i] = (uint8_t)(c[i] * v / 255);
  if (memcmp(rgb, shown, 3) == 0) return;   // writing the LED takes time: only when it changes
  memcpy(shown, rgb, 3);
  rgbLedWrite(PIN, rgb[0], rgb[1], rgb[2]);
}
