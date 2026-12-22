#include "pins.h"
#include "knobs.h"
#include "usb_midi_host.h"
#include "display.h"
#include "terminal.h"
#include <WiFi.h>

// The DevKitC-1's two headers, top (the antenna end) to bottom. Numbers are GPIOs; names are power.
static const char *const LEFT[] = {"3V3", "3V3", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46",
                                   "9", "10", "11", "12", "13", "14", "5V", "GND"};
static const char *const RIGHT[] = {"GND", "43", "44", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0",
                                    "45", "48", "47", "21", "20", "19", "GND", "GND"};

// Pins that cannot be used, and why.
struct Reserved { int gpio; const char *why; };
static const Reserved RESERVED[] = {
  {0, "Boot button; strapping pin"}, {3, "Strapping pin (JTAG source); safe once booted"},
  {45, "Strapping pin (flash voltage)"}, {46, "Strapping pin (boot mode); safe once booted"},
  {19, "USB D-: the USB MIDI host"}, {20, "USB D+: the USB MIDI host"},
  {35, "Octal PSRAM"}, {36, "Octal PSRAM"}, {37, "Octal PSRAM"},
  {43, "UART TX: the COM port (flashing, serial log)"}, {44, "UART RX: the COM port"},
  {RGB_BUILTIN, "The RGB LED (pulses with the sound)"},
};

// What is wired, part by part. `state` is filled in when the table is served.
struct Use { int gpio; const char *part, *signal, *note; };
static const Use USES[] = {
  {PIN_DAC_BCK, "DAC", "BCK", ""}, {PIN_DAC_LCK, "DAC", "LCK", ""}, {PIN_DAC_DIN, "DAC", "DIN", ""},
  {PIN_DAC_XSMT, "DAC", "XSMT", "Soft mute: keep this wire"},
  {PIN_AMP_BCLK, "Amp", "BCLK", ""}, {PIN_AMP_LRC, "Amp", "LRC", ""}, {PIN_AMP_DIN, "Amp", "DIN", ""},
  {PIN_MATRIX_DIN, "LED matrix", "DIN", ""}, {PIN_MATRIX_CS, "LED matrix", "CS", ""}, {PIN_MATRIX_CLK, "LED matrix", "CLK", ""},
  {PIN_OLED_SDA, "OLED", "SDA", ""}, {PIN_OLED_SCL, "OLED", "SCL", ""},
  {PIN_TERM_TX, "E-ink terminal", "TX", "To the terminal's RX"}, {PIN_TERM_RX, "E-ink terminal", "RX", "To the terminal's TX"},
};

// Wires that go to power, not a GPIO: shown on the part's connector.
struct Power { const char *part, *signal, *to, *note; };
static const Power POWER[] = {
  {"DAC", "VIN", "3V3", "Not 5V"}, {"DAC", "GND", "GND", ""}, {"DAC", "SCK", "GND", "A buzz means SCK is not grounded"},
  {"DAC", "FLT, DEMP, FMT", "-", "Pads H1L, H2L, H4L soldered to L"},
  {"Amp", "VIN", "3V3", ""}, {"Amp", "GND", "GND", ""},
  {"LED matrix", "VCC", "3V3", "Not 5V: at 5 V only the first block reads the clock"}, {"LED matrix", "GND", "GND", ""},
  {"OLED", "VCC", "3V3", ""}, {"OLED", "GND", "GND", ""},
  {"Knob 1", "red, yellow", "3V3, GND", "Shared wires"}, {"Knob 2", "red, yellow", "3V3, GND", "Shared wires"},
  {"Knob 3", "red, yellow", "3V3, GND", "Shared wires"}, {"Knob 4", "red, yellow", "3V3, GND", "Shared wires"},
  {"Knob 5", "red, yellow", "3V3, GND", "Shared wires"},
  {"Number displays", "VCC", "3V3", "Not 5V"}, {"Number displays", "GND", "GND", ""},
  {"E-ink terminal", "GND", "GND", "It has its own USB power"},
};

static void add(String &s, const char *key, const char *v) {
  s += '"'; s += key; s += "\":\"";
  for (; *v; v++) { if (*v == '"' || *v == '\\') s += '\\'; s += *v; }
  s += '"';
}

static String partState(const String &part) {
  if (part == "Amp") return "Not wired";
  if (part == "LED matrix") return displayStateText();
  if (part == "OLED") return displayOledStateText();
  if (part == "E-ink terminal") return terminalStateText();
  if (part == "Number displays") return displaySegStateText();
  if (part.startsWith("Knob ")) return knobPresent(part.substring(5).toInt() - 1) ? "Found" : "Not found";
  return "";
}

String pinsJson() {
  String s = "{\"left\":[";
  for (size_t i = 0; i < sizeof LEFT / sizeof *LEFT; i++) { if (i) s += ','; s += '"'; s += LEFT[i]; s += '"'; }
  s += "],\"right\":[";
  for (size_t i = 0; i < sizeof RIGHT / sizeof *RIGHT; i++) { if (i) s += ','; s += '"'; s += RIGHT[i]; s += '"'; }
  s += "],\"reserved\":[";
  for (size_t i = 0; i < sizeof RESERVED / sizeof *RESERVED; i++) {
    if (i) s += ',';
    s += "{\"gpio\":" + String(RESERVED[i].gpio) + ','; add(s, "why", RESERVED[i].why); s += '}';
  }
  s += "],\"uses\":[";
  bool first = true;
  auto use = [&](int gpio, const String &part, const char *signal, const char *note) {
    if (gpio < 0) return;
    if (!first) s += ',';
    first = false;
    s += "{\"gpio\":" + String(gpio) + ',';
    add(s, "part", part.c_str()); s += ','; add(s, "signal", signal); s += ','; add(s, "note", note); s += ',';
    add(s, "state", partState(part).c_str()); s += '}';
  };
  for (const Use &u : USES) use(u.gpio, u.part, u.signal, u.note);
  for (int k = 0; k < KNOB_COUNT; k++) {
    const String part = "Knob " + String(k + 1);
    use(KNOB_PINS[k].high, part, "red (3.3 V)", "");
    use(KNOB_PINS[k].wiper, part, "blue (wiper)", "");
    use(KNOB_PINS[k].low, part, "yellow (0 V)", "");
  }
  use(PIN_SEG_CLK, "Number displays", "CLK (all five)", "");
  static const char *const DIO[] = {"DIO 1", "DIO 2", "DIO 3", "DIO 4", "DIO 5"};
  for (int k = 0; k < SEG_COUNT && k < 5; k++) use(PIN_SEG_DIO[k], "Number displays", DIO[k], "");
  use(19, "USB host", "D-", ""); use(20, "USB host", "D+", "");
  s += "],\"power\":[";
  for (size_t i = 0; i < sizeof POWER / sizeof *POWER; i++) {
    if (i) s += ',';
    s += '{'; add(s, "part", POWER[i].part); s += ','; add(s, "signal", POWER[i].signal); s += ',';
    add(s, "to", POWER[i].to); s += ','; add(s, "note", POWER[i].note); s += '}';
  }
  s += "],";
  add(s, "usb", usbMidiHostState());
  s += '}';
  return s;
}
