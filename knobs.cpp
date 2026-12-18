// Knobs: a potentiometer's 3-pin plug sits on three header pins in a row. The firmware holds one
// outer leg at 3.3 V and the other at 0 V from GPIOs (a 10 k knob draws 0.33 mA) and reads the
// wiper, so a knob needs no wire to 3V3 or GND. The wiper pin must be GPIO 1-10 (the analog
// inputs that work with Wi-Fi on). Swap high and low here to reverse a knob's direction.
#include <Arduino.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include "knobs.h"
#include "audio.h"
#include "midimap.h"

struct Knob { int high, wiper, low; };
static const Knob KNOBS[] = {
  // red, blue (wiper), yellow: the plug's three pins as they sit on the header
  {1, 2, 42},     // knob 1
  {8, 3, 46},     // knob 2 (GPIO 18 is left empty: the plug's tabs need room beside the DAC on 15-17)
  {4, 5, 6},      // knob 3
  {9, 10, 11},    // knob 4
  {-1, 7, -1},    // knob 5: on jumper wires, red -> 3V3, blue -> GPIO 7, yellow -> GND
};
static const int COUNT = sizeof(KNOBS) / sizeof(KNOBS[0]);
static const int MIDI_CH = 15, FIRST_CC = 20;   // MIDI channel 16: reaches the mappings only
static const float FULL_MV = 3050;              // the analog input tops out a little under 3.3 V

static float smooth[COUNT];
static int rest[COUNT];   // the position last sent (at the start: where the knob sits)

static bool present[COUNT];   // a knob is plugged in (an empty input floats and would send noise)

// Plugged in? The chip's weak pull-up, then its pull-down, barely move a knob's wiper but swing an
// empty pin from top to bottom.
static bool pluggedIn(int pin) {
  const gpio_num_t g = (gpio_num_t)pin;
  analogReadMilliVolts(pin);   // sets the pin up as an analog input
  gpio_pullup_en(g); delay(2); const int up = analogReadMilliVolts(pin); gpio_pullup_dis(g);
  gpio_pulldown_en(g); delay(2); const int down = analogReadMilliVolts(pin); gpio_pulldown_dis(g);
  return up - down < 1000;
}

static float position(int i) { return constrain(smooth[i] / FULL_MV, 0.0f, 1.0f) * 127; }

void knobsStart() {
  for (int i = 0; i < COUNT; i++) {
    if (KNOBS[i].high >= 0) { pinMode(KNOBS[i].high, OUTPUT); digitalWrite(KNOBS[i].high, HIGH); }
    if (KNOBS[i].low >= 0) { pinMode(KNOBS[i].low, OUTPUT); digitalWrite(KNOBS[i].low, LOW); }
  }
}

// Looks for one missing knob (they take turns, one every half second).
static void findKnob() {
  static int next;
  for (int n = 0; n < COUNT; n++) {
    const int i = (next + n) % COUNT;
    if (present[i]) continue;
    next = i + 1;
    if (!pluggedIn(KNOBS[i].wiper)) return;
    delay(2);
    present[i] = true;
    smooth[i] = analogReadMilliVolts(KNOBS[i].wiper);
    rest[i] = (int)lroundf(position(i));   // not sent: a knob does nothing until it is turned
    Serial.printf("Knob %d found (GPIO %d)\n", i + 1, KNOBS[i].wiper);
    return;
  }
}

void knobsLoop() {
  static uint32_t last;
  const uint32_t now = millis();
  if (now - last < 10) return;
  last = now;
  static int ticks;
  if (++ticks % 50 == 1) findKnob();
  for (int i = 0; i < COUNT; i++) {
    if (!present[i]) continue;
    smooth[i] += 0.25f * (analogReadMilliVolts(KNOBS[i].wiper) - smooth[i]);
    const float pos = position(i);
    if (fabsf(pos - rest[i]) < 0.8f) continue;    // within its step: noise, not a turn
    rest[i] = (int)lroundf(pos);
    midimapHandle(0xB0, MIDI_CH, FIRST_CC + i, rest[i], audioHeardSample(esp_timer_get_time()));
  }
}
