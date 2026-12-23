// The parts of BLE MIDI that need no radio, so that they can be tested on a PC (test/run.sh):
// packets to messages, the sender's timestamps to our clock, and which notes are held.
//
// A packet is a header byte (10hhhhhh: the time's high 6 bits), then messages, each with a
// timestamp byte before it (1lllllll: the low 7 bits) and then its status and data. The status may
// be left out (running status), and then the timestamp too. Times are milliseconds modulo 8192.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class BleMidiParser {
public:
  // One packet. Calls emit(status, d1, d2, timestamp) for each channel message and real-time byte.
  // System exclusive (which may run over several packets) and system common messages are skipped.
  template <class F> void packet(const uint8_t *p, size_t n, F emit) {
    if (n < 2 || !(p[0] & 0x80)) { malformed++; return; }
    uint8_t high = p[0] & 0x3F;
    int low = -1;                  // of the last timestamp in this packet
    bool stamped = false;          // the last byte was a timestamp: a status may follow
    count = skip = 0;              // only system exclusive carries on from one packet to the next
    for (size_t i = 1; i < n; i++) {
      const uint8_t b = p[i];
      if (b & 0x80) {
        if (!stamped) {
          // An end of exclusive without its timestamp, from a careless sender: nothing follows it,
          // and a timestamp with nothing after it would be meaningless.
          if (sysex && b == 0xF7 && i == n - 1) { sysex = false; continue; }
          if (low >= 0 && (b & 0x7F) < low) high = (high + 1) & 0x3F;   // the low bits went round
          low = b & 0x7F;
          stamped = true;
          continue;
        }
        stamped = false;
        const uint16_t ts = (uint16_t)(high << 7 | low);
        if (b >= 0xF8) { emit(b, (uint8_t)0, (uint8_t)0, ts); continue; }   // also inside a sysex
        if (count) { malformed++; count = 0; }
        skip = 0;
        if (b == 0xF0) { sysex = true; running = 0; }
        else if (b == 0xF7) sysex = false;
        else {
          sysex = false;
          if (b > 0xF0) skip = b == 0xF2 ? 2 : b == 0xF1 || b == 0xF3 ? 1 : 0;   // running status outlives these
          else running = b;
        }
        continue;
      }
      if (sysex) { stamped = false; continue; }
      if (stamped) {               // a time of its own, then running status
        stamped = false;
        if (count) { malformed++; count = 0; }
        skip = 0;
      }
      if (skip) { skip--; continue; }
      if (!running) { malformed++; continue; }
      if (low < 0) low = 0;        // no timestamp at all: the header's will do
      data[count++] = b;
      const uint8_t type = running & 0xF0;
      const uint8_t need = type == 0xC0 || type == 0xD0 ? 1 : 2;
      if (count == need) {
        count = 0;
        emit(running, data[0], need == 2 ? data[1] : (uint8_t)0, (uint16_t)(high << 7 | low));
      }
    }
    if (count || stamped) malformed++;
  }

  void reset() { running = count = skip = 0; sysex = false; }   // for a new connection
  uint32_t malformed = 0;          // pieces that made no sense and were dropped

private:
  uint8_t running = 0, count = 0, skip = 0, data[2];
  bool sysex = false;
};

// When each message was played, on our clock. BLE delivers in bursts, one per connection interval
// (about 7-15 ms), so arrival times are uneven; the sender's timestamps are not. The two clocks are
// matched by the messages that took the shortest way.
class BleMidiClock {
public:
  // A message with timestamp ts arrived at `at` (microseconds): when it was played. Never later
  // than `at`, never earlier than the message before it, at most LATEST earlier than `at`.
  int64_t place(uint16_t ts, int64_t at) {
    if (!synced || at - lastAt > 4000000) {       // after half a round of the timestamps, start again
      synced = true;
      sent = (int64_t)ts * 1000;
      offset = at - sent;
      lastPlaced = at;
    } else {
      int d = (ts - lastTs) & 8191;
      if (d >= 4096) d -= 8192;
      sent += (int64_t)d * 1000;
      offset += (at - lastAt) / 5000;             // lets go of an old shortest way as the clocks drift (200 ppm)
      if (sent + offset > at || at - (sent + offset) > LATEST) offset = at - sent;
    }
    lastTs = ts;
    lastAt = at;
    const int64_t t = sent + offset;
    if (t > lastPlaced) lastPlaced = t;
    return lastPlaced;
  }
  void reset() { synced = false; }

private:
  static const int64_t LATEST = 100000;           // later than this, the timestamps are not to be trusted
  bool synced = false;
  uint16_t lastTs = 0;
  int64_t sent = 0, offset = 0, lastAt = 0, lastPlaced = 0;
};

// What must be let go when the link drops: held notes, sustain pedals, pitch bends.
class BleMidiHeld {
public:
  void track(uint8_t status, uint8_t d1, uint8_t d2) {
    if (status >= 0xF0) return;
    const uint8_t ch = status & 15, type = status & 0xF0;
    const uint32_t bit = 1u << (d1 & 31);
    uint32_t &word = notes[ch][(d1 & 127) >> 5];
    if (type == 0x90 && d2) word |= bit;
    else if (type == 0x80 || type == 0x90) word &= ~bit;
    else if (type == 0xB0 && d1 == 64) pedal[ch] = d2 >= 64;
    else if (type == 0xB0 && (d1 == 120 || d1 == 123)) memset(notes[ch], 0, sizeof notes[ch]);
    else if (type == 0xE0) bent[ch] = d1 != 0 || d2 != 64;
  }
  // Calls emit(status, d1, d2) for each release: pedals first, so that no note-off is held by one.
  template <class F> void release(F emit) {
    for (uint8_t ch = 0; ch < 16; ch++) {
      if (pedal[ch]) emit((uint8_t)(0xB0 | ch), (uint8_t)64, (uint8_t)0);
      for (uint8_t n = 0; n < 128; n++)
        if (notes[ch][n >> 5] >> (n & 31) & 1) emit((uint8_t)(0x80 | ch), n, (uint8_t)0);
      if (bent[ch]) emit((uint8_t)(0xE0 | ch), (uint8_t)0, (uint8_t)64);
    }
    memset(notes, 0, sizeof notes);
    memset(pedal, 0, sizeof pedal);
    memset(bent, 0, sizeof bent);
  }

private:
  uint32_t notes[16][4] = {};
  bool pedal[16] = {}, bent[16] = {};
};
