// BLE MIDI in: the board is a BLE peripheral with the standard BLE MIDI service, and a keyboard
// that acts as the Bluetooth host (the SMK-37 in HOST mode), a phone or a computer connects to it.
//
// Pairing: "Just Works" with bonding, because the keyboard has nowhere to type a code for us and we
// have no screen here. No code means that the first pairing is open to anyone in range. So:
// - Without a bond the board accepts the first device that pairs, and remembers it.
// - From then on any other device is dropped, and its MIDI never gets through. bleMidiForget()
//   (a button) forgets the bond, to pair another one.
// - MIDI is only taken over an encrypted link. A device that connects and does not encrypt is
//   dropped after a few seconds.
// It does not stop someone who fakes the bonded device's address and pairs again: NimBLE-Arduino
// replaces the bond then. It also means that a keyboard that lost its pairing can simply pair again.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum BleMidiState : uint8_t {
  BLE_MIDI_OFF,
  BLE_MIDI_ADVERTISING,
  BLE_MIDI_CONNECTED,     // not encrypted yet: its MIDI is ignored
  BLE_MIDI_READY,
};

// One channel message or real-time byte (status alone). `at` is when it was played, on
// esp_timer's clock: the arrival, corrected by the sender's timestamps. Called on NimBLE's host
// task, so hand it to a queue. When the link drops, releases for whatever was held come this way too.
typedef void (*BleMidiMessage)(uint8_t status, uint8_t d1, uint8_t d2, int64_t at);

// Starts Bluetooth and advertises as `name` (at most 29 bytes). False if that failed.
bool bleMidiStart(const char *name, BleMidiMessage onMessage);
void bleMidiLoop();                 // from loop(): drops links that do not encrypt, keeps advertising
void bleMidiForget();               // forgets the bond and drops the link: open to pair again
BleMidiState bleMidiState();
int bleMidiBonds();
uint32_t bleMidiMalformed();        // broken pieces of packets dropped so far
