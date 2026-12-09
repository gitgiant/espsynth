// WebSocket protocol between the page and the board (port 81, binary frames).
// Byte 0 is the message type. Numbers are little-endian. web/app.js mirrors this file;
// bump PROTOCOL_VERSION whenever a message changes shape.
#pragma once
#include <stdint.h>

const uint8_t PROTOCOL_VERSION = 1;
const uint8_t NUM_CHANNELS = 1;   // becomes 8 in phase 1a; every message already carries a channel

enum : uint8_t {
  // page -> board
  MSG_NOTE_ON  = 0x01,  // channel, note, velocity
  MSG_NOTE_OFF = 0x02,  // channel, note
  MSG_PARAMS   = 0x03,  // channel, then any number of { parameter id, float32 value }
                        //   also board -> page, to tell the other open pages about a change
  MSG_BEND     = 0x04,  // channel, int16 (-8192..8191 = -2..+2 semitones)
  MSG_PANIC    = 0x05,  // all notes off

  // board -> page
  MSG_HELLO    = 0x80,  // protocol version, parameter count, channel count   (sent on connect)
  MSG_STATE    = 0x81,  // channel, then one float32 per parameter            (sent on connect)
  MSG_METER    = 0x90,  // uint16 cpu, peak, perVoice, effects (each in 0.01 % of one core),
                        //   uint8 voices, uint8 max voices, uint32 dropouts   (10 times a second)
};
