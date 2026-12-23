// BLE MIDI test for a bare ESP32-S3: advertises as "ESP Synth", prints every MIDI event and the
// time since the one before it at 115200 baud, blinks the LED while notes sound, and reports free
// memory and CPU load every 5 s. Hold BOOT for 2 s to forget the remembered keyboard.
// Build and flash: see blemidi/README.md.
#include <ble_midi.h>

static const uint8_t LEDS[] = {48, 38};      // the WS2812 of DevKitC-1 v1.0 and v1.1 (and their clones)
static const uint8_t BOOT = 0;

struct Event { int64_t at, came; uint8_t b[3]; };
static QueueHandle_t events;
static volatile uint32_t lost = 0;           // the queue was full: printing is slower than playing

static void onMidi(uint8_t s, uint8_t a, uint8_t b, int64_t at) {
  const Event e{at, esp_timer_get_time(), {s, a, b}};
  if (xQueueSend(events, &e, 0) != pdTRUE) lost = lost + 1;
}

static void led(uint8_t r, uint8_t g, uint8_t b) {
  for (uint8_t pin : LEDS) rgbLedWrite(pin, r, g, b);
}

static void printEvent(const Event &e) {
  static int64_t last = 0;
  static const char *NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const uint8_t type = e.b[0] & 0xF0, a = e.b[1], b = e.b[2];
  char what[48];
  if (e.b[0] >= 0xF8) snprintf(what, sizeof what, "real-time %02X", e.b[0]);
  else if (type == 0x90 && b) snprintf(what, sizeof what, "note on   %s%d (%u) velocity %u", NAMES[a % 12], a / 12 - 1, a, b);
  else if (type == 0x80 || type == 0x90) snprintf(what, sizeof what, "note off  %s%d (%u)", NAMES[a % 12], a / 12 - 1, a);
  else if (type == 0xA0) snprintf(what, sizeof what, "key pressure %u = %u", a, b);
  else if (type == 0xB0) snprintf(what, sizeof what, "CC %u = %u", a, b);
  else if (type == 0xC0) snprintf(what, sizeof what, "program %u", a);
  else if (type == 0xD0) snprintf(what, sizeof what, "pressure %u", a);
  else snprintf(what, sizeof what, "bend %d", (b << 7 | a) - 8192);
  // The time between events as played, and how long this one waited in the air for its turn.
  Serial.printf("MIDI ch%-2u %-34s +%.1f ms  (late %.1f ms)\n", e.b[0] >= 0xF8 ? 0 : (e.b[0] & 15) + 1, what,
                last ? (e.at - last) / 1000.0 : 0.0, (e.came - e.at) / 1000.0);
  last = e.at;
}

static uint32_t count = 0;                   // events since the last report

static void report(const char *state) {
  static uint32_t idle[2], when;
  const uint32_t now = (uint32_t)esp_timer_get_time();
  float load[2];
  for (int c = 0; c < 2; c++) {
    const uint32_t i = ulTaskGetIdleRunTimeCounterForCore(c);
    load[c] = when ? 100.0f - 100.0f * (float)(i - idle[c]) / (float)(now - when) : 0;
    idle[c] = i;
  }
  when = now;
  Serial.printf("[%s] internal RAM free %u KB (lowest %u, largest block %u), PSRAM free %u KB, CPU core0 %.1f%% core1 %.1f%%, "
                "events %lu, lost %lu, malformed %lu, remembered %d\n", state,
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
                (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
                (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
                (unsigned)(ESP.getFreePsram() / 1024), load[0], load[1], (unsigned long)count, (unsigned long)lost,
                (unsigned long)bleMidiMalformed(), bleMidiOwned());
  count = 0;
}

void setup() {
  Serial.setTxBufferSize(4096);
  Serial.begin(115200);
  pinMode(BOOT, INPUT_PULLUP);
  led(0, 0, 0);
  events = xQueueCreate(256, sizeof(Event));
  Serial.printf("\nBLE MIDI test on %s, %u MB flash, %u KB PSRAM\n", ESP.getChipModel(),
                (unsigned)(ESP.getFlashChipSize() >> 20), (unsigned)(ESP.getPsramSize() / 1024));
  report("before");                          // starts the CPU count
  delay(2000);
  report("Bluetooth off");
  if (bleMidiStart("ESP Synth", onMidi)) Serial.printf("Advertising as \"ESP Synth\", %s\n", bleMidiOwned() ? "only the remembered device may connect" : "the first device to subscribe is remembered");
  else Serial.println("BLUETOOTH DID NOT START");
}

void loop() {
  static uint32_t reported = millis(), pressed = 0, blinkUntil = 0;
  static int sounding = 0;
  static bool lit = false;
  const uint32_t now = millis();
  bleMidiLoop();

  Event e;
  for (int i = 0; i < 16 && xQueueReceive(events, &e, 0) == pdTRUE; i++) {
    count++;
    const uint8_t type = e.b[0] & 0xF0;
    if (type == 0x90 && e.b[2]) { sounding++; blinkUntil = now + 60; }
    else if ((type == 0x80 || type == 0x90) && sounding) sounding--;
    if (e.b[0] != 0xF8 && e.b[0] != 0xFE) printEvent(e);     // the clock and active sensing would flood the log
  }
  const bool light = sounding > 0 || (int32_t)(blinkUntil - now) > 0;
  if (light != lit) { lit = light; led(0, light ? 40 : 0, light ? 20 : 0); }

  if (digitalRead(BOOT) == LOW) {
    if (!pressed) pressed = now | 1;
    else if (pressed != 1 && now - pressed > 2000) { pressed = 1; bleMidiForget(); Serial.println("Forgot the remembered device: open to the next one"); }
  } else pressed = 0;

  if (now - reported >= 5000) {
    reported = now;
    static const char *STATES[] = {"off", "advertising", "connected, not subscribed", "subscribed"};
    char s[40];
    snprintf(s, sizeof s, "%s%s", STATES[bleMidiState()], count ? ", busy" : ", idle");
    report(s);
  }
  delay(1);
}
