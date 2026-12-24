#include "midi.h"
#include "board.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/idf_additions.h>
#include "usb_midi_host.h"
#include "audio.h"
#include "web.h"
#include "midimap.h"
#include "src/engine/clockin.h"

static const int CHANNELS = Engine::NUM_CHANNELS;
static bool sustainPedal[CHANNELS];
static uint32_t sustained[CHANNELS][4];         // the keys let go while the pedal is down, a bit each
static bool isSustained(int ch, int n) { return sustained[ch][n >> 5] >> (n & 31) & 1; }
static void setSustained(int ch, int n, bool on) { if (on) sustained[ch][n >> 5] |= 1u << (n & 31); else sustained[ch][n >> 5] &= ~(1u << (n & 31)); }

// ---------- MIDI clock ----------
// In (the global parameter "Follow"): the tempo comes from the clock's ticks, and its Start,
// Continue and Stop work the transport; started that way, the position heard is kept on the
// clock's (ClockIn). Out ("Send"): clock, start and stop to the device on the USB port, from the
// MIDI task, a millisecond at most after each is due.
static ClockIn clockIn;
static bool clockLed;                          // the engine is on the clock's tempo

static void setTempoParam(float bpm) {
  const ParamInfo &t = PARAM_INFO[P_tempo];
  engine.setParam(0, P_tempo, (roundf(bpm * 10.0f) * 0.1f - t.lo) / (t.hi - t.lo));
  webSendParam(0, P_tempo, engine.getParam(0, P_tempo));
}

// The clock is no longer followed: carry on at the tempo it had.
static void clockLetGo() {
  if (clockLed && clockIn.measured()) setTempoParam(clockIn.measured() * 0.001f);
  clockLed = false;
  engine.setClockTempo(0);
  clockIn.reset();
}

static void clockMessage(uint8_t status, int64_t at) {
  if (engine.getParam(0, P_clockIn) < 0.5f) return;
  if (status == 0xFA || status == 0xFB) clockIn.start();
  else if (status == 0xFC) { clockIn.stop(); webTransport(false); }
  if (status != 0xF8) return;
  // How far the transport has played, as heard at the moment the tick came.
  Engine::SeqClock c;
  engine.seqClock(c);
  double heard = -1;
  if (c.on && c.total >= c.countEnd)
    heard = ((double)(c.total - c.countEnd) + (double)c.inc * (double)(audioHeardSample(at) - (int64_t)c.sample) / Engine::BLOCK) / 4294967296.0;
  const int milli = clockIn.tick(at, heard);
  if (clockIn.first()) webTransport(true);     // the first tick after Start: play
  if (milli) { engine.setClockTempo(milli); clockLed = true; }
}

static void clockLoop() {
  static uint32_t shown = 0;
  const int64_t now = esp_timer_get_time();
  if (clockLed && (engine.getParam(0, P_clockIn) < 0.5f || clockIn.lost(now))) clockLetGo();
  // The pages' tempo shows the clock's, to a tenth, looked at once a second.
  if (clockLed && millis() - shown >= 1000) {
    shown = millis();
    const float bpm = roundf(clockIn.measured() * 0.01f) * 0.1f;
    if (fabsf(bpm - paramReal(P_tempo, engine.getParam(0, P_tempo))) >= 0.05f) setTempoParam(bpm);
  }
}

// Called every millisecond by the MIDI task.
static void clockOut() {
  static bool was = false;
  static int64_t sent = 0, nextFree = 0;
  if (engine.getParam(0, P_clockOut) < 0.5f || !usbMidiHostConnected()) { was = false; return; }
  Engine::SeqClock c;
  engine.seqClock(c);
  const int64_t now = esp_timer_get_time();
  // Ticks heard since play started (negative: not heard yet, or counting in).
  const int64_t t = c.on ? (int64_t)(c.total - c.countEnd) + (int64_t)c.inc * (audioHeardSample(now) - (int64_t)c.sample) / Engine::BLOCK : -1;
  const bool playing = t >= 0;
  if (playing) {
    if (!was) { usbMidiHostRealtime(0xFA); sent = 0; }
    if (sent < t / (4ll << 32) + 1 && usbMidiHostRealtime(0xF8)) sent++;   // 24 to a quarter note; the first with the start
  } else {
    if (was) usbMidiHostRealtime(0xFC);
    // Stopped: the clock goes on at the tempo, so that what listens to it already has it.
    const int64_t every = (int64_t)(60e6f / (engine.tempoNow() * 24.0f));
    if (now >= nextFree) { usbMidiHostRealtime(0xF8); nextFree = nextFree + every > now ? nextFree + every : now + every; }
  }
  was = playing;
}

// MIDI channels 1-8 play synth channels 1-8; channels 9-16 only reach the MIDI mappings.
// The mappings (midimap.h) come first: controllers and notes they listen to go to them, not to the
// synth (the defaults come from param_list.h; CC1 is the mod wheel, which the patch's matrix sends
// wherever it likes). Also: CC64 sustain pedal, CC120/123 all notes off, pitch bend +/-2 semitones.
// `at` is when the message arrived (esp_timer microseconds), for recording.
static void handleMidi(uint8_t status, uint8_t d1, uint8_t d2, int64_t at) {
  if (status >= 0xF8) { clockMessage(status, at); return; }
  const uint8_t type = status & 0xF0;
  const int ch = status & 0x0F;
  d1 &= 127;
  d2 &= 127;
  const int64_t heard = audioHeardSample(at);
  if (midimapHandle(type, ch, d1, d2, heard) || ch >= CHANNELS) return;
  if (type == 0x90 && d2 > 0) { setSustained(ch, d1, false); engine.noteOn(ch, d1, d2); recorder.noteOn(ch, d1, d2, heard); }
  else if (type == 0x80 || type == 0x90) {
    if (sustainPedal[ch]) setSustained(ch, d1, true); else { engine.noteOff(ch, d1); recorder.noteOff(ch, d1, heard); }
  }
  else if (type == 0xB0) {
    if (d1 == 64) {
      sustainPedal[ch] = d2 >= 64;
      if (!sustainPedal[ch])
        for (int n = 0; n < 128; n++)
          if (isSustained(ch, n)) { setSustained(ch, n, false); engine.noteOff(ch, n); recorder.noteOff(ch, n, heard); }
      return;
    }
    if (d1 == 120 || d1 == 123) {
      memset(sustained[ch], 0, sizeof(sustained[ch]));
      engine.allNotesOff(ch);
      for (int n = 0; n < 128; n++) recorder.noteOff(ch, n, heard);
      return;
    }
  }
  else if (type == 0xE0) {
    engine.setBend(ch, (((d2 << 7) | d1) - 8192) / 8192.0f * 2.0f);
  }
}

// MIDI comes in on tasks of its own (the USB host's, and one reading the COM port every
// millisecond), which note when each message came (recording places notes by it); loop() then
// plays them (midiLoop), as the one thread that talks to the engine.
struct MidiIn { int64_t at; uint8_t b[3], slide; };   // slide: b is {channel, from, to}, see midiSlide(); 2: {channel, note}, midiDrop()
static QueueHandle_t midiQueue;
static void queueMidi(uint8_t a, uint8_t b, uint8_t c) {
  const MidiIn m{esp_timer_get_time(), {a, b, c}, 0};
  xQueueSend(midiQueue, &m, 0);
}

// Raw MIDI bytes arriving on the COM port (running status supported; sysex ignored; the clock's
// real-time bytes go to the queue by themselves).
#if BOARD_PANEL
void panelTest(uint8_t b);   // panel_here.cpp
#endif
static void readSerialMidi() {
  static uint8_t status = 0, data[2], count = 0;
  while (Serial.available()) {
    const uint8_t b = Serial.read();
#if BOARD_PANEL
    if (b == 0xF9 || b == 0xFD) panelTest(b);
#endif
    if (b >= 0xF8) { if (b == 0xF8 || (b >= 0xFA && b <= 0xFC)) queueMidi(b, 0, 0); continue; }   // clock, start, continue, stop
    if (b & 0x80) { status = (b < 0xF0) ? b : 0; count = 0; continue; }
    if (!status) continue;
    data[count++] = b;
    const uint8_t need = ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0) ? 1 : 2;
    if (count == need) { queueMidi(status, data[0], need == 2 ? data[1] : 0); count = 0; }
  }
}

static void midiTask(void *) {
  for (;;) {
    readSerialMidi();
    clockOut();
    vTaskDelay(1);
  }
}

void midiStart() {
#if BOARD_NUMPAD   // 4 KB of messages and the task's stack in PSRAM: internal RAM is for
                   // Wi-Fi and Bluetooth. No USB host either: nothing is on the USB pins there
  static StaticQueue_t queue;
  uint8_t *room = (uint8_t *)heap_caps_malloc(256 * sizeof(MidiIn), MALLOC_CAP_SPIRAM);
  midiQueue = room ? xQueueCreateStatic(256, sizeof(MidiIn), room, &queue) : xQueueCreate(256, sizeof(MidiIn));
  if (xTaskCreatePinnedToCoreWithCaps(midiTask, "midi", 3072, nullptr, 3, nullptr, 1, MALLOC_CAP_SPIRAM) == pdPASS) return;
#else
  midiQueue = xQueueCreate(256, sizeof(MidiIn));
  usbMidiHostStart(queueMidi);   // a controller on the native USB port (usb_midi_host.cpp)
#endif
  xTaskCreatePinnedToCore(midiTask, "midi", 3072, nullptr, 3, nullptr, 1);
}

void midiLoop() {
  MidiIn m;
  while (xQueueReceive(midiQueue, &m, 0) == pdTRUE) {
    if (!m.slide) { handleMidi(m.b[0], m.b[1], m.b[2], m.at); continue; }
    if (m.slide == 2) { engine.noteDrop(m.b[0], m.b[1]); continue; }
    const int64_t heard = audioHeardSample(m.at);
    engine.noteSlide(m.b[0], m.b[1], m.b[2]);
    recorder.noteOff(m.b[0], m.b[1], heard);   // recorded as steps: a slide note would take the channel's other notes along
    recorder.noteOn(m.b[0], m.b[2], 100, heard);
  }
  clockLoop();
}

#if BOARD_NUMPAD
void midiInject(uint8_t a, uint8_t b, uint8_t c) { queueMidi(a, b, c); }   // blepad.cpp, padplay.cpp
// One held note glides to another; the channel's other notes stay. In the same queue, so it keeps its place.
void midiSlide(uint8_t ch, uint8_t from, uint8_t to) {
  const MidiIn m{esp_timer_get_time(), {ch, from, to}, 1};
  xQueueSend(midiQueue, &m, 0);
}
void midiDrop(uint8_t ch, uint8_t note) {   // two have come together on a note: one of them ends
  const MidiIn m{esp_timer_get_time(), {ch, note, 0}, 2};
  xQueueSend(midiQueue, &m, 0);
}
#endif
