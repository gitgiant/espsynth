// WebSocket protocol between the page and the board (port 81, binary frames).
// Byte 0 is the message type. Numbers are little-endian. web/app.js mirrors this file;
// bump PROTOCOL_VERSION whenever a message changes shape.
// "channel" is a synth channel, 0..7. Global parameters ignore it.
#pragma once
#include <stdint.h>

const uint8_t PROTOCOL_VERSION = 4;

enum : uint8_t {
  // page -> board
  MSG_NOTE_ON      = 0x01,  // channel, note, velocity
  MSG_NOTE_OFF     = 0x02,  // channel, note
  MSG_PARAMS       = 0x03,  // channel, then any number of { parameter id, float32 value }
                            //   also board -> page, to tell the other open pages about a change
  MSG_BEND         = 0x04,  // channel, int16 (-8192..8191 = -2..+2 semitones)
  MSG_PANIC        = 0x05,  // all notes off, every channel
  MSG_SCOPE        = 0x06,  // ask for a snapshot of the output (answered with MSG_SCOPE_DATA)
  MSG_SILENT       = 0x07,  // 1 or 0: send silence to the amp while everything else carries on (snapshots,
                            //   meters and CPU load are as if it played). For tests. It lasts until the
                            //   page that asked says 0 or disconnects.
  MSG_PATCH_SAVE   = 0x10,  // channel, then the patch name: save that channel's patch
  MSG_PATCH_LOAD   = 0x11,  // channel, then the patch name: load it into that channel
  MSG_PATCH_DELETE = 0x12,  // 0, then the patch name

  // board -> page
  MSG_HELLO        = 0x80,  // protocol version, parameter count, channel count   (sent on connect)
  MSG_STATE        = 0x81,  // channel, then one float32 per parameter            (on connect, one per
                            //   channel; again for a channel after a patch is loaded into it)
  MSG_PATCH_LIST   = 0x82,  // the saved patch names, separated by '\n'    (on connect and when it changes)
  MSG_NOTICE       = 0x83,  // 0 = info or 1 = problem, then a line of text to show the user
  MSG_METER        = 0x90,  // uint16 cpu, peak, perVoice, effects (each in 0.01 % of one core),
                            //   uint8 voices, uint8 max voices, uint32 dropouts,
                            //   then one uint8 level per channel,
                            //   then uint16 inserts, second core (0.01 % of one core)   (10 times a second)
  MSG_SCOPE_DATA   = 0x91,  // uint16 sample rate / 10, then 4096 int16 samples of the output (left side)
};
