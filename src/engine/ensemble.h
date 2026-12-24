// Ensemble: two synths play one piece. One is the host (the e-ink synth: its song, its keys); it gives the
// channels chosen with the parameter ensCh to a second one, the guest, as notes with the moment each is due,
// and the guest's sound follows the host's settings. No sound is sent. Plain C++: ensemblelink.cpp sends the
// messages over Wi-Fi, tools/ensemble_check.cpp plays two engines through a bad network on a PC.
//
// Messages may be lost, doubled or late. What must arrive (notes, settings) is a numbered list: the host sends
// what is new with what was new in the message before, the guest answers with how far it has it all, and from
// there it is sent again. Sessions: a guest that is new, or lost the host, starts with the whole list.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "engine.h"

namespace ensemble {
const int PORT = 4211;                         // UDP
const size_t MOST = 1300;                      // no message is longer
const int LEAD_MS = 40;                        // how far ahead the notes of the sequencer are sent
const int64_t GONE_US = 2000000;               // the other synth is taken to be gone after this long without a word

// Which engine sample is heard at a moment (microseconds of this board).
struct Clock { int64_t us, sample; float rate; };

uint32_t tableMark();                          // the same on two boards whose parameters are the same
bool shared(int param);                        // the guest's follows the host's
bool canGo(const Engine &e, int channel);      // not the modes that need sounds the guest may not have
struct Item { uint8_t type, a, b, c; float value; int32_t us; };

class Host {
 public:
  void init(Engine &e);
  void on(bool yes, uint32_t random);          // off: every channel is played here again
  bool hear(const uint8_t *m, size_t len, int64_t now, uint32_t random);   // true: from the guest, answer to its address
  void work(int64_t now, const Clock &c);      // every few ms while there is a guest
  size_t send(uint8_t *to, int64_t now);       // the message to send now; 0: none
  bool guest() const { return session; }
  bool otherVersion(int64_t now) const { return now < strangeUntil; }
  uint8_t channels() const { return away; }    // played by the guest now
  uint32_t resent = 0;

 private:
  static const uint32_t QUEUE = 1024, KEEP = 256, NEW = 50;   // KEEP: room that settings leave for notes
  struct Kept { uint8_t type, a, b, c; float value; int64_t us; };
  struct Rooms { Kept queue[QUEUE]; float seen[Engine::STRIPS][PARAM_COUNT]; float bend[Engine::NUM_CHANNELS]; };
  void begin(uint32_t s);
  void drop();
  bool put(uint8_t type, uint8_t a, uint8_t b, uint8_t c, float value, int64_t us);
  bool settings(int64_t now, uint8_t wanted);
  Engine *eng = nullptr;
  Rooms *r = nullptr;
  bool isOn = false, sayBye = false;
  uint32_t session = 0, guestId = 0, last = 0, seenChanges = 0;
  uint32_t head = 0, acked = 0, sentTo = 0, lastFrom = 0;   // places in the list
  uint32_t readyAt[Engine::NUM_CHANNELS] = {};              // a channel goes once the guest has the list up to here
  uint8_t away = 0, known = 0, offered = 0;
  bool all = false;                            // every setting is in the list
  int again = 0;
  float tempo = 0;
  int64_t heardAt = 0, sentAt = 0, begunAt = 0, lookedAt = 0, strangeUntil = 0, ackAt = 0;
};

class Guest {
 public:
  void init(Engine &e, uint32_t id);
  void on(bool yes);
  bool hear(const uint8_t *m, size_t len, const Clock &c);   // true: from the host
  void work(int64_t now);
  size_t send(uint8_t *to, int64_t now);
  bool host() const { return session; }        // its settings are the host's while this is true
  uint32_t taken = 0, late = 0;                // items taken; notes that came after they were due

 private:
  void leave();
  Engine *eng = nullptr;
  float (*own)[PARAM_COUNT] = nullptr;         // this synth's settings, put back at the end
  bool isOn = false, sayBye = false, answer = false;
  uint32_t me = 0, session = 0, ended = 0, next = 0;
  uint32_t offset = 0, best[2] = {};           // this board's microseconds less the host's, at the quickest message
  bool has[2] = {};
  int64_t heardAt = 0, sentAt = 0, windowAt = 0;
};
}
