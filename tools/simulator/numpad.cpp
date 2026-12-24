// The board's blepad.cpp with the simulated numpad in place of the Bluetooth link: key reports go in as they come over the air.
#include "blepad.cpp"
void numpadReport(const uint8_t *report, int n) {
  uint8_t r[8] = {};
  memcpy(r, report, min(n, 8));
  if (linked) onReport(nullptr, r, n, true);
}
void numpadLink(bool on, int level) {
  NimBLEClientCallbacks *events = &clientEvents;
  if (linked && !on) events->onDisconnect(nullptr, 0);
  linked = on;
  battery = level;
}
