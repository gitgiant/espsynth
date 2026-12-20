#include "k0.h"
#include "usb_midi_host.h"

namespace {

enum : uint8_t { CMD_IDENTIFY = 0x01, CMD_STATE = 0x02, CMD_PUSH = 0x03, CMD_LOAD = 0x10, CMD_READ = 0x11, CMD_WRITE = 0x12,
                 CMD_COMMIT = 0x13, CMD_SAVE = 0x14, CMD_SELECT = 0x30, CMD_ACK = 0x7F };
const uint8_t SYSEX_ID = 0x7D, PROTOCOL = 1, LIVE = 0x7F;
const int HEAD = 23, CHORD_AT = 22;   // the start of a profile: name (16), ..., the chord
const uint32_t ANSWER_MS = 400, IDENTIFY_MS = 1000;
const int IDENTIFY_TRIES = 5;

K0State st;
uint32_t version = 1, seenConnections;
bool connected;

// What is asked of the numpad, one at a time: the next goes when the answer has come.
struct Request { uint8_t len; uint8_t b[8]; };   // command, payload
Request requests[16];
int first, count;
bool waiting;
uint8_t waitingFor;
uint32_t sentAt, identifyAt;
int identifyTries;

uint16_t profileSize;    // 0: a profile format this code does not know, so the chord is left alone
uint8_t checksum;        // of the numpad's buffer, as loaded
int wantedChord = -1;    // a chord to write once the profile's start has been read

void request(std::initializer_list<uint8_t> bytes) {
  if (count == 16) return;
  Request &r = requests[(first + count++) % 16];
  r.len = 0;
  for (uint8_t b : bytes) r.b[r.len++] = b;
}

// Ahead of everything that waits: for what must follow the answer just read.
void requestNext(std::initializer_list<uint8_t> bytes) {
  if (count == 16) return;
  first = (first + 15) % 16;
  count++;
  Request &r = requests[first];
  r.len = 0;
  for (uint8_t b : bytes) r.b[r.len++] = b;
}

void changed() { version++; }

// The live profile's name and chord: they are not in the state the numpad pushes.
void readProfile() {
  if (!profileSize) return;
  request({CMD_LOAD, LIVE});
  request({CMD_READ, 0, 0, HEAD});
}

// Bytes of eight bits arrive seven to a group, behind a byte holding their top bits.
int unpack(const uint8_t *d, int n, uint8_t *to, int room) {
  int got = 0;
  for (int i = 0; i < n; i += 8)
    for (int j = 0; j < 7 && i + 1 + j < n && got < room; j++) to[got++] = d[i + 1 + j] | ((d[i] >> j & 1) << 7);
  return got;
}

// The buffer's checksum after one byte changes. It is sum = sum * 31 + byte over every byte, in
// eight bits, so a byte counts 31 to the power of the bytes after it.
uint8_t checksumWith(int at, uint8_t was, uint8_t now) {
  uint8_t weight = 1;
  for (int i = at + 1; i < profileSize; i++) weight *= 31;
  return checksum + (uint8_t)(now - was) * weight;
}

void answer(const uint8_t *m, int len) {
  if (len < 5 || m[0] != 0xF0 || m[1] != SYSEX_ID || m[2] != PROTOCOL) return;
  const uint8_t command = m[3], *d = m + 4;
  const int n = len - 5;
  if (waiting && (command == waitingFor || (command == CMD_ACK && n >= 1 && d[0] == waitingFor))) waiting = false;
  switch (command) {
    case CMD_IDENTIFY:
      if (n < 10 || st.present) break;
      st.present = true;
      st.firmware[0] = d[1];
      st.firmware[1] = d[2];
      profileSize = d[3] == 2 ? d[8] << 7 | d[9] : 0;
      Serial.printf("USB: the number pad, firmware %d.%d\n", d[1], d[2]);
      request({CMD_PUSH, 1});
      request({CMD_STATE});
      readProfile();
      changed();
      break;
    case CMD_STATE: {
      if (n < 8) break;
      const uint8_t now[] = {d[0], d[1], d[2], d[3], d[4], d[5], d[7]};   // d[6] is latch
      const bool otherProfile = now[K0_PROFILE] != st.v[K0_PROFILE];
      if (memcmp(now, st.v, sizeof now)) { memcpy(st.v, now, sizeof now); changed(); }
      if (otherProfile) readProfile();
      break;
    }
    case CMD_LOAD:
      if (n >= 6) checksum = (d[4] << 7 | d[5]) & 0xFF;
      break;
    case CMD_READ: {
      uint8_t head[HEAD];
      if (n < 3 || d[0] || d[1] || unpack(d + 2, n - 2, head, HEAD) != HEAD) break;
      char name[17] = {};
      memcpy(name, head, 16);
      for (char *c = name; *c; c++) if ((uint8_t)*c < 32 || (uint8_t)*c > 126) *c = '?';
      if (strcmp(name, st.name) || st.v[K0_CHORD] != head[CHORD_AT]) {
        strcpy(st.name, name);
        st.v[K0_CHORD] = head[CHORD_AT];
        changed();
      }
      if (wantedChord >= 0 && wantedChord != head[CHORD_AT]) {
        const uint8_t sum = checksumWith(CHORD_AT, head[CHORD_AT], wantedChord);
        // Straight after this read, so that the checksum is of the buffer the write goes into.
        requestNext({CMD_COMMIT, LIVE, (uint8_t)(sum >> 7), (uint8_t)(sum & 0x7F)});
        requestNext({CMD_WRITE, 0, CHORD_AT, (uint8_t)(wantedChord >> 7), (uint8_t)(wantedChord & 0x7F)});
        readProfile();   // what it is now, whether the numpad took it or not
      }
      wantedChord = -1;
      break;
    }
  }
}

void forget() {
  first = count = 0;
  waiting = false;
  wantedChord = -1;
  if (st.present) { st = K0State(); changed(); }
}

const char *const LABELS[K0_SETTINGS] = {"Profile", "Layout", "Scale", "Root", "Octave", "MIDI channel", "Keys", "Chord"};
const uint8_t MOST[K0_SETTINGS] = {7, 4, 28, 11, 10, 16, 1, 21};
const char *const LAYOUTS[] = {"Scale", "Iso", "Chromatic", "Chord", "Drum"};
const char *const SCALES[] = {"Major", "Minor", "Harmonic minor", "Melodic minor", "Dorian", "Phrygian", "Lydian", "Mixolydian",
                              "Locrian", "Major pentatonic", "Minor pentatonic", "Blues", "Whole tone", "Hirajoshi", "In", "Kumoi",
                              "Phrygian dominant", "Double harmonic", "Bhairav", "Hungarian minor", "Chromatic"};
const char *const ROOTS[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char *const CHORDS[] = {"Triad", "Seventh", "Sus2", "Sus4", "Power", "Add9", "Ninth", "Major", "Minor", "Diminished",
                              "Augmented", "Major 7th", "Minor 7th", "Dominant 7th"};

}  // namespace

const K0State &k0State() { return st; }
uint32_t k0Version() { return version; }
const char *k0Label(uint8_t what) { return what < K0_SETTINGS ? LABELS[what] : ""; }
int k0Min(uint8_t what) { return what == K0_CHANNEL ? 1 : 0; }
int k0Max(uint8_t what) { return what < K0_SETTINGS ? MOST[what] : 0; }

String k0Text(uint8_t what, int value) {
  if (!st.present) return "Not plugged in";
  if (what >= K0_SETTINGS || value < k0Min(what) || value > k0Max(what)) return "?";
  switch (what) {
    case K0_PROFILE: return String(value + 1) + (value == st.v[K0_PROFILE] && st.name[0] ? String(": ") + st.name : String());
    case K0_LAYOUT: return LAYOUTS[value];
    case K0_SCALE: return value < 21 ? String(SCALES[value]) : "Custom " + String(value - 20);
    case K0_ROOT: return ROOTS[value];
    case K0_OCTAVE: return String(value - 1);
    case K0_MODE: return value ? "Number pad" : "Controller";
    case K0_CHORD: return value < 14 ? String(CHORDS[value]) : "Custom " + String(value - 13);
  }
  return String(value);
}

void k0Set(uint8_t what, uint8_t value) {
  if (!st.present || what >= K0_SETTINGS || value < k0Min(what) || value > k0Max(what)) return;
  if (what == K0_CHORD) {
    if (!profileSize) return;
    if (wantedChord < 0) readProfile();   // the write follows what is read: see answer()
    wantedChord = value;
  } else request({CMD_SELECT, what, value});   // the numpad then pushes its state
}

void k0Save() {
  if (st.present) request({CMD_SAVE, 0});
}

void k0Loop() {
  const uint32_t now = millis();
  if (usbMidiHostConnections() != seenConnections || usbMidiHostConnected() != connected) {
    seenConnections = usbMidiHostConnections();
    connected = usbMidiHostConnected();
    forget();
    identifyTries = connected ? IDENTIFY_TRIES : 0;
    identifyAt = now;
  }
  uint8_t m[96];
  for (size_t len; (len = usbMidiHostReceive(m, sizeof m)) != 0;) answer(m, len);
  if (!connected) return;
  // Any MIDI device may be there: one that does not answer is left alone after a few tries.
  if (!st.present && identifyTries && !count && !waiting && now - identifyAt >= IDENTIFY_MS) {
    identifyTries--;
    identifyAt = now;
    request({CMD_IDENTIFY});
  }
  if (waiting && now - sentAt > ANSWER_MS) waiting = false;
  if (!waiting && count) {
    const Request &r = requests[first];
    uint8_t out[16] = {0xF0, SYSEX_ID, PROTOCOL};
    memcpy(out + 3, r.b, r.len);
    out[3 + r.len] = 0xF7;
    usbMidiHostSend(out, r.len + 4);
    waiting = true;
    waitingFor = r.b[0];
    sentAt = now;
    first = (first + 1) % 16;
    count--;
  }
}
