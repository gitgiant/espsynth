// USB MIDI host: the board's native "USB" port takes a USB MIDI controller (a keyboard, the
// Keychron K0 Max number pad with its MIDI firmware, ...) plugged straight into it.
// The port must put 5 V out for a controller that has no power of its own.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Starts the host. `onMessage` gets each channel message (status and two data bytes) and each
// real-time byte (clock, start, continue, stop: the status alone) as it
// arrives, on the host's own task. Plugging in and pulling out are handled and logged on serial.
void usbMidiHostStart(void (*onMessage)(uint8_t status, uint8_t d1, uint8_t d2));
// What is plugged in now, in words ("MIDI device 3434:0b10", "Nothing plugged in", ...).
const char *usbMidiHostState();

// System exclusive messages, both ways (the number pad's settings: k0.cpp). For loop().
bool usbMidiHostConnected();                 // a MIDI device is plugged in
uint32_t usbMidiHostConnections();           // how many times one has been plugged in
// Sends F0 ... F7, at most 48 bytes. False if nothing is there to take it.
bool usbMidiHostSend(const uint8_t *message, size_t len);
size_t usbMidiHostSendRoom();                // how many more messages the send queue takes now
// Sends one real-time byte (F8 clock, FA start, FB continue, FC stop). Any task.
bool usbMidiHostRealtime(uint8_t byte);
// The next message that arrived (F0 ... F7, at most 96 bytes) and its length, or 0.
size_t usbMidiHostReceive(uint8_t *message, size_t room);
