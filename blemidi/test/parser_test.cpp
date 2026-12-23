// PC tests of ble_midi_parser.h. Run with test/run.sh.
#include "../src/ble_midi_parser.h"
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void same(const char *what, const std::string &got, const std::string &want) {
  checks++;
  if (got == want) return;
  failures++;
  printf("FAIL %s\n  got  %s\n  want %s\n", what, got.c_str(), want.c_str());
}
static std::string feed(BleMidiParser &p, std::initializer_list<uint8_t> bytes) {
  // An exact-size heap copy, so that the address sanitizer sees any read past the end.
  std::vector<uint8_t> v(bytes);
  std::string out;
  p.packet(v.data(), v.size(), [&](uint8_t s, uint8_t a, uint8_t b, uint16_t ts) {
    char t[40];
    snprintf(t, sizeof t, "%02X %d %d @%d; ", s, a, b, ts);
    out += t;
  });
  return out;
}
static std::string one(std::initializer_list<uint8_t> b) { BleMidiParser p; return feed(p, b); }

int main() {
  same("one note", one({0x81, 0x85, 0x90, 60, 100}), "90 60 100 @133; ");
  same("two full messages", one({0x80, 0x81, 0x90, 60, 100, 0x82, 0x80, 60, 0}), "90 60 100 @1; 80 60 0 @2; ");
  same("running status, own times", one({0x80, 0x81, 0x90, 60, 100, 0x83, 64, 90}), "90 60 100 @1; 90 64 90 @3; ");
  same("running status, no time", one({0x80, 0x81, 0x90, 60, 100, 64, 90, 67, 80}), "90 60 100 @1; 90 64 90 @1; 90 67 80 @1; ");
  same("one data byte", one({0x80, 0x81, 0xC3, 5, 0x82, 0xD0, 99, 98}), "C3 5 0 @1; D0 99 0 @2; D0 98 0 @2; ");
  same("low bits go round", one({0x80, 0xFF, 0x90, 60, 1, 0x80, 0x80, 60, 0}), "90 60 1 @127; 80 60 0 @128; ");
  same("all bits go round", one({0xBF, 0xFF, 0x90, 60, 1, 0x80, 0x80, 60, 0}), "90 60 1 @8191; 80 60 0 @0; ");
  same("timestamps that look like statuses", one({0x80, 0x90, 0x90, 60, 1, 0xF8, 0xF8}), "90 60 1 @16; F8 0 0 @120; ");
  same("clock between running status", one({0x80, 0x81, 0x90, 60, 1, 0x82, 0xF8, 0x83, 62, 1}), "90 60 1 @1; F8 0 0 @2; 90 62 1 @3; ");
  same("system common is skipped", one({0x80, 0x81, 0x90, 60, 1, 0x82, 0xF2, 1, 2, 0x83, 62, 1}), "90 60 1 @1; 90 62 1 @3; ");
  {
    BleMidiParser p;
    same("sysex starts", feed(p, {0x80, 0x81, 0xF0, 1, 2, 3}), "");
    same("sysex goes on, with a clock in it", feed(p, {0x80, 4, 5, 0x82, 0xF8, 6}), "F8 0 0 @2; ");
    same("sysex ends, a note follows", feed(p, {0x80, 7, 0x83, 0xF7, 0x84, 0x91, 60, 9}), "91 60 9 @4; ");
    same("sysex is no running status", feed(p, {0x80, 0x81, 0xF0, 1, 0x82, 0xF7}), "");
    same("so data after it is dropped", feed(p, {0x80, 0x81, 60, 1}), "");
  }
  {
    BleMidiParser p;
    feed(p, {0x80, 0x81, 0xF0, 1});
    feed(p, {0x80, 2, 0xF7});
    same("sysex end without a time", feed(p, {0x80, 0x81, 0x90, 60, 1}), "90 60 1 @1; ");
    feed(p, {0x80, 0x81, 0xF0, 1});
    same("unfinished sysex gives way to a note", feed(p, {0x80, 0x81, 0x90, 61, 1}), "90 61 1 @1; ");
  }
  {
    BleMidiParser p;
    feed(p, {0x80, 0x81, 0x90, 60, 1});
    same("running status into the next packet", feed(p, {0x80, 0x82, 62, 1}), "90 62 1 @2; ");
    same("half a message is dropped", feed(p, {0x80, 0x82, 0x90, 62}), "");
    same("and does not shift the next", feed(p, {0x80, 0x82, 0x80, 62, 0}), "80 62 0 @2; ");
    p.reset();
    same("reset forgets the status", feed(p, {0x80, 0x82, 62, 1}), "");
  }
  same("empty", one({}), "");
  same("header only", one({0x80}), "");
  same("no header", one({0x10, 0x90, 60, 1}), "");
  {
    // Rubbish: no reads out of bounds (sanitizers), and data bytes always 0..127.
    srand(1);
    BleMidiParser p;
    bool ok = true;
    for (int i = 0; i < 200000; i++) {
      std::vector<uint8_t> v(rand() % 24);
      for (auto &b : v) b = rand();
      p.packet(v.data(), v.size(), [&](uint8_t s, uint8_t a, uint8_t b, uint16_t ts) { ok &= s >= 0x80 && a < 128 && b < 128 && ts < 8192; });
    }
    same("rubbish", ok ? "ok" : "bad", "ok");
  }
  {
    // Notes every 20 ms, arriving in bursts every 15 ms: placed evenly again, through a wrap.
    BleMidiClock c;
    int64_t worst = 0, last = 0;
    for (int i = 0; i < 1000; i++) {
      const int64_t played = 5000000 + i * 20000, at = (played / 15000 + 1) * 15000;
      const int64_t t = c.place((uint16_t)(played / 1000 % 8192), at);
      if (i > 10) { const int64_t e = llabs((t - last) - 20000); if (e > worst) worst = e; }
      if (t > at) worst = 1 << 30;
      last = t;
    }
    same("even times", worst <= 1000 ? "ok" : std::to_string(worst), "ok");
    BleMidiClock z;                 // a sender whose timestamps stand still
    int64_t t = 0;
    for (int i = 0; i < 100; i++) t = z.place(0, i * 50000);
    same("dead timestamps", 99 * 50000 - t <= 100000 ? "ok" : std::to_string(t), "ok");
  }
  {
    BleMidiHeld h;
    std::string out;
    auto rel = [&] { out.clear(); h.release([&](uint8_t s, uint8_t a, uint8_t b) { char t[24]; snprintf(t, sizeof t, "%02X %d %d; ", s, a, b); out += t; }); return out; };
    h.track(0x90, 60, 100); h.track(0x90, 64, 100); h.track(0x90, 64, 0); h.track(0x95, 127, 1);
    h.track(0xB0, 64, 127); h.track(0xE0, 0, 80); h.track(0xE5, 0, 64);
    same("release", rel(), "B0 64 0; 80 60 0; E0 0 64; 85 127 0; ");
    same("released once", rel(), "");
    h.track(0x90, 1, 1); h.track(0xB0, 123, 0);
    same("all notes off", rel(), "");
  }
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
