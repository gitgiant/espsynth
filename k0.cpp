#include "k0.h"
#include "control.h"
#include "usb_midi_host.h"

namespace {

enum : uint8_t { CMD_IDENTIFY = 0x01, CMD_STATE = 0x02, CMD_PUSH = 0x03, CMD_LOAD = 0x10, CMD_READ = 0x11, CMD_WRITE = 0x12,
                 CMD_COMMIT = 0x13, CMD_SAVE = 0x14, CMD_LIGHT_KEY = 0x20, CMD_SELECT = 0x30, CMD_ACTION = 0x31,
                 CMD_KEY = 0x34, CMD_KNOB = 0x35, CMD_ACK = 0x7F };
// Actions, run as a tap of a key (CMD_ACTION), and the chord modifiers in the numpad's order.
enum : uint8_t { ACT_ALL_NOTES_OFF = 9, ACT_LATCH = 17, ACT_CHORD_MOD = 19 };
enum : uint8_t { MOD_MAJOR, MOD_MINOR, MOD_SUS, MOD_DIM, MOD_SEVENTH, MOD_SUS2 = 10 };   // MOD_SUS2: a bit of the state only
enum : uint8_t { Q_OWN, Q_MAJOR, Q_MINOR, Q_SUS4, Q_SUS2, Q_DIM };
const int NAME = 16;
const uint8_t SYSEX_ID = 0x7D, PROTOCOL = 1, LIVE = 0x7F;
const int HEAD = 23, CHORD_AT = 22;   // the start of a profile: name (16), ..., the chord
const uint32_t TAP_MS = 1000;
const int QUEUE = 32;
const uint32_t ANSWER_MS = 400, IDENTIFY_MS = 1000;
const int IDENTIFY_TRIES = 5;

K0State st;
uint32_t version = 1, seenConnections;
bool connected;

// What is asked of the numpad, one at a time: the next goes when the answer has come.
struct Request { uint8_t len; uint8_t b[8]; };   // command, payload
Request requests[QUEUE];
int first, count;
bool waiting;
uint8_t waitingFor;
uint32_t sentAt, identifyAt;
int identifyTries;

uint16_t profileSize;    // 0: a profile format this code does not know, so the chord is left alone
uint8_t checksum;        // of the numpad's buffer, as loaded
int wantedChord = -1;    // a chord to write once the profile's start has been read
uint8_t loaded = LIVE;   // what the numpad's buffer holds: a place, or the live profile

// The chord modifiers and latch can only be tapped, as their keys are: a tap switches one on or
// off (sus: sus4, sus2, off). So what is wanted is steered to, a tap at a time, each sent when
// the numpad has said what the tap before it did.
uint8_t want[K0_SETTINGS];   // taps left for each: a setting that will not move (its key is held down) is given up on
uint8_t wanted[K0_SETTINGS];
const uint8_t TAPS = 3;      // sus2 from another quality takes two
bool tapOut, tapTaken;   // a tap was sent; the numpad has acknowledged it
uint32_t tapAt;

void request(std::initializer_list<uint8_t> bytes) {
  if (count == QUEUE) return;
  Request &r = requests[(first + count++) % QUEUE];
  r.len = 0;
  for (uint8_t b : bytes) r.b[r.len++] = b;
}

// Ahead of everything that waits: for what must follow the answer just read.
void requestNext(std::initializer_list<uint8_t> bytes) {
  if (count == QUEUE) return;
  first = (first + QUEUE - 1) % QUEUE;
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

void tap(uint8_t type, uint8_t a) {
  request({CMD_ACTION, 0, type, 0, a, 0});   // a packed action: the top bits, then type, flags, a, b
  request({CMD_STATE});                      // what it did, even if that is nothing
  tapOut = true;
  tapTaken = false;
  tapAt = millis();
}

// One tap towards what is wanted, if anything still differs.
void steer() {
  if (tapOut) return;
  for (int i = K0_QUALITY; i < K0_SETTINGS; i++) {
    if (!want[i]) continue;
    if (wanted[i] == st.v[i]) { want[i] = 0; continue; }
    want[i]--;
    if (i == K0_LATCH) tap(ACT_LATCH, 0);
    else if (i != K0_QUALITY) tap(ACT_CHORD_MOD, MOD_SEVENTH + (i - K0_SEVENTH));
    else {
      static const uint8_t KEY[] = {0, MOD_MAJOR, MOD_MINOR, MOD_SUS, MOD_SUS, MOD_DIM};
      // Off: the key of the one that is on (sus4 takes two). On: its own key (sus2 by way of sus4).
      tap(ACT_CHORD_MOD, KEY[wanted[i] == Q_OWN ? st.v[i] : wanted[i]]);
    }
    return;
  }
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
  if (command == CMD_ACK && n >= 1 && d[0] == CMD_ACTION) tapTaken = true;
  switch (command) {
    case CMD_KEY:   // host mode
      if (n >= 2) controlKey(d[0], d[1]);
      break;
    case CMD_KNOB:
      if (n >= 1) controlKnob(d[0]);
      break;
    case CMD_IDENTIFY:
      if (n < 10 || st.present) break;
      st.present = true;
      st.firmware[0] = d[1];
      st.firmware[1] = d[2];
      profileSize = d[3] == 2 ? d[8] << 7 | d[9] : 0;
      Serial.printf("USB: the number pad, firmware %d.%d\n", d[1], d[2]);
      request({CMD_PUSH, 1});
      request({CMD_STATE});
      for (uint8_t place = 0; place < K0_PROFILES; place++) {   // the profiles' names
        request({CMD_LOAD, place});
        request({CMD_READ, 0, 0, NAME});
      }
      readProfile();
      changed();
      break;
    case CMD_STATE: {
      if (n < 8) break;
      uint8_t now[K0_SETTINGS] = {d[0], d[1], d[2], d[3], d[4], d[5], d[7], st.v[K0_CHORD]};
      // The chord modifiers that are on, a bit each (firmware 0.7 on).
      const uint16_t mods = n >= 10 ? d[8] << 7 | d[9] : 0;
      now[K0_QUALITY] = mods >> MOD_MAJOR & 1 ? Q_MAJOR : mods >> MOD_MINOR & 1 ? Q_MINOR : mods >> MOD_DIM & 1 ? Q_DIM
                        : !(mods >> MOD_SUS & 1) ? Q_OWN : mods >> MOD_SUS2 & 1 ? Q_SUS2 : Q_SUS4;
      for (int i = K0_SEVENTH; i <= K0_BASS; i++) now[i] = mods >> (MOD_SEVENTH + i - K0_SEVENTH) & 1;
      now[K0_LATCH] = d[6];
      const bool otherProfile = now[K0_PROFILE] != st.v[K0_PROFILE];
      if (memcmp(now, st.v, sizeof now)) { memcpy(st.v, now, sizeof now); changed(); }
      if (otherProfile) readProfile();
      if (tapOut && tapTaken) tapOut = false;   // said after the tap was taken: it tells what the tap did
      steer();
      break;
    }
    case CMD_LOAD:
      if (n >= 6) { loaded = d[0]; checksum = (d[4] << 7 | d[5]) & 0xFF; }
      break;
    case CMD_READ: {
      uint8_t head[HEAD];
      const int place = loaded == LIVE ? st.v[K0_PROFILE] : loaded;
      if (n < 3 || d[0] || d[1] || place >= K0_PROFILES) break;
      const int got = unpack(d + 2, n - 2, head, HEAD);
      if (got < NAME) break;
      char name[NAME + 1] = {};
      memcpy(name, head, NAME);
      for (char *c = name; *c; c++) if ((uint8_t)*c < 32 || (uint8_t)*c > 126) *c = '?';
      if (strcmp(name, st.names[place])) { strcpy(st.names[place], name); changed(); }
      if (loaded != LIVE || got != HEAD) break;
      if (st.v[K0_CHORD] != head[CHORD_AT]) { st.v[K0_CHORD] = head[CHORD_AT]; changed(); }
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
  memset(want, 0, sizeof want);
  tapOut = false;
  if (st.present) { st = K0State(); changed(); }
}

const char *const LABELS[K0_SETTINGS] = {"Profile", "Layout", "Scale", "Root", "Octave", "MIDI channel", "Keys", "Chord",
                                        "Quality", "7th", "9th", "11th", "13th", "Sub bass", "Bass note", "Latch"};
const uint8_t MOST[K0_SETTINGS] = {7, 4, 28, 11, 10, 16, 2, 21, 5, 1, 1, 1, 1, 1, 1, 1};
const char *const QUALITIES[] = {"Scale's own", "Major", "Minor", "Sus4", "Sus2", "Diminished"};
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
    case K0_PROFILE: return String(value + 1) + (st.names[value][0] ? String(": ") + st.names[value] : String());
    case K0_LAYOUT: return LAYOUTS[value];
    case K0_SCALE: return value < 21 ? String(SCALES[value]) : "Custom " + String(value - 20);
    case K0_ROOT: return ROOTS[value];
    case K0_OCTAVE: return String(value - 1);
    case K0_MODE: return value == 2 ? "Control" : value ? "Number pad" : "Controller";
    case K0_CHORD: return value < 14 ? String(CHORDS[value]) : "Custom " + String(value - 13);
    case K0_QUALITY: return QUALITIES[value];
    case K0_CHANNEL: return String(value);
  }
  return value ? "On" : "Off";
}

void k0Set(uint8_t what, uint8_t value) {
  if (!st.present || what >= K0_SETTINGS || value < k0Min(what) || value > k0Max(what)) return;
  if (what >= K0_QUALITY) {
    want[what] = TAPS;
    wanted[what] = value;
    steer();
  } else if (what == K0_CHORD) {
    if (!profileSize) return;
    if (wantedChord < 0) readProfile();   // the write follows what is read: see answer()
    wantedChord = value;
  } else request({CMD_SELECT, what, value});   // the numpad then pushes its state
}

bool k0Hosting() { return st.present && st.v[K0_MODE] == 2; }

bool k0Light(uint8_t key, uint8_t r, uint8_t g, uint8_t b, uint8_t effect, uint8_t rate) {
  if (!st.present) return true;   // nothing to light: done
  if (usbMidiHostSendRoom() < 6) return false;   // room kept for requests and the MIDI clock
  const uint8_t m[] = {0xF0, SYSEX_ID, PROTOCOL, CMD_LIGHT_KEY, key, (uint8_t)(r & 127), (uint8_t)(g & 127), (uint8_t)(b & 127),
                       effect, rate, 0xF7};
  return usbMidiHostSend(m, sizeof m);
}

void k0Save() {
  if (st.present) request({CMD_SAVE, 0});
}

void k0Panic() {
  if (st.present) request({CMD_ACTION, 0, ACT_ALL_NOTES_OFF, 0, 0, 0});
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
  if (tapOut && now - tapAt > TAP_MS) { tapOut = false; steer(); }   // its answer was lost
  if (!waiting && count) {
    const Request &r = requests[first];
    uint8_t out[16] = {0xF0, SYSEX_ID, PROTOCOL};
    memcpy(out + 3, r.b, r.len);
    out[3 + r.len] = 0xF7;
    usbMidiHostSend(out, r.len + 4);
    waiting = true;
    waitingFor = r.b[0];
    sentAt = now;
    first = (first + 1) % QUEUE;
    count--;
  }
}
