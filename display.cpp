#include "display.h"
#include "pins.h"
#include "src/display/max7219.h"
#include <Arduino.h>
#include <WiFi.h>

static Max7219 matrix;
static Max7219::Layout layout = {true, false, false};   // this module: the chip nearest DIN is on the right

static void displayTask(void *) {
  Canvas c(32, 8);
  // Test pattern: the four blocks numbered 1-4 from the left, a dot in the top-left corner.
  for (int i = 0; i < 4; i++) { char s[2] = {char('1' + i), 0}; c.text(i * 8 + 2, 1, s); }
  c.set(0, 0);
  for (int i = 0; i < 200; i++) { matrix.show(c, layout); vTaskDelay(pdMS_TO_TICKS(40)); }
  // Then scroll the address over and over.
  for (int x = 32;; x--) {
    char msg[64];
    const bool ap = WiFi.getMode() == WIFI_AP_STA;
    snprintf(msg, sizeof msg, "%s  synth.local", ap ? "192.168.4.1" : WiFi.localIP().toString().c_str());
    if (x < -Canvas::textWidth(msg)) x = 32;
    c.clear();
    c.text(x, 0, msg);
    matrix.show(c, layout);
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}

void displayStart() {
  matrix.begin(PIN_MATRIX_DIN, PIN_MATRIX_CLK, PIN_MATRIX_CS, 4);
  matrix.brightness(1);
  xTaskCreatePinnedToCore(displayTask, "display", 4096, nullptr, 1, nullptr, 1);
}
