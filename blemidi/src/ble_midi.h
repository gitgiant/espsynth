// BLE MIDI in: the board is a BLE peripheral with the standard BLE MIDI service, and a keyboard
// that acts as the Bluetooth host (the SMK-37 in HOST mode), a phone or a computer connects to it.
//
// No pairing and no encryption: the SMK-37's Baud Girl firmware does neither as a host. Instead:
// - The first device that connects and subscribes to the MIDI characteristic is remembered, in flash.
// - From then on any other address is dropped as it connects. bleMidiForget() (a button) forgets it.
// What this does not stop: someone who fakes that address, and anyone in range can listen in. That
// is fair for notes on a synth; do not hang anything on it that matters more.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum BleMidiState : uint8_t {
  BLE_MIDI_OFF,
  BLE_MIDI_ADVERTISING,
  BLE_MIDI_CONNECTED,     // not subscribed (yet); MIDI it sends is taken all the same
  BLE_MIDI_READY,         // subscribed
};

// One channel message or real-time byte (status alone). `at` is when it was played, on
// esp_timer's clock: the arrival, corrected by the sender's timestamps. Called on NimBLE's host
// task, so hand it to a queue. When the link drops, releases for whatever was held come this way too.
typedef void (*BleMidiMessage)(uint8_t status, uint8_t d1, uint8_t d2, int64_t at);

// Starts Bluetooth and advertises as `name` (at most 29 bytes). False if that failed.
bool bleMidiStart(const char *name, BleMidiMessage onMessage);
void bleMidiLoop();                 // from loop(): keeps advertising
void bleMidiForget();               // forgets the remembered device and drops the link: open to the next one
BleMidiState bleMidiState();
bool bleMidiOwned();                // a device is remembered
uint32_t bleMidiMalformed();        // broken pieces of packets dropped so far
