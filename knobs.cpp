// Knobs: potentiometers, outer legs to 3V3 and GND, the wiper to an analog input. The wiper pin
// must be GPIO 1-10 (the analog inputs that work with Wi-Fi on). A knob's outer legs can instead
// sit on two GPIOs (pins.h), which the firmware then holds at 3.3 V and 0 V (a 10 k knob draws
// 0.33 mA): its plug can sit straight on the header. Swap the legs to reverse a knob's direction.
#include <Arduino.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include "knobs.h"
#include "pins.h"
#include "audio.h"
#include "midimap.h"
#include "terminal.h"

#define KNOBS KNOB_PINS
static const int COUNT = KNOB_COUNT;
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
    if (terminalKnob(i, rest[i])) continue;      // it is being assigned on the screen
    midimapHandle(0xB0, KNOB_MIDI_CH, KNOB_FIRST_CC + i, rest[i], audioHeardSample(esp_timer_get_time()));
  }
}

bool knobPresent(int i) { return i >= 0 && i < COUNT && present[i]; }
int knobValue(int i) { return knobPresent(i) ? rest[i] : -1; }
