#include "midi.h"
#include <Arduino.h>
#include "USB.h"
#include "USBMIDI.h"
#include "audio.h"
#include "web.h"

static USBMIDI usbMidi("ESP32 Synth");
static const int CHANNELS = Engine::NUM_CHANNELS;
static bool sustainPedal[CHANNELS];
static bool sustainedNotes[CHANNELS][128];

// MIDI channels 1-8 play synth channels 1-8; channels 9-16 are ignored.
// Controllers come from the parameter table (param_list.h; CC1 is the mod wheel, which the
// patch's matrix sends wherever it likes). Also: CC64 sustain pedal, CC120/123 all notes off, pitch bend +/-2 semitones.
// `at` is when the message arrived (esp_timer microseconds), for recording.
static void handleMidi(uint8_t status, uint8_t d1, uint8_t d2, int64_t at) {
  const uint8_t type = status & 0xF0;
  const int ch = status & 0x0F;
  if (ch >= CHANNELS) return;
  d1 &= 127;
  d2 &= 127;
  const int64_t heard = audioHeardSample(at);
  if (type == 0x90 && d2 > 0) { sustainedNotes[ch][d1] = false; engine.noteOn(ch, d1, d2); recorder.noteOn(ch, d1, d2, heard); }
  else if (type == 0x80 || type == 0x90) {
    if (sustainPedal[ch]) sustainedNotes[ch][d1] = true; else { engine.noteOff(ch, d1); recorder.noteOff(ch, d1, heard); }
  }
  else if (type == 0xB0) {
    if (d1 == 64) {
      sustainPedal[ch] = d2 >= 64;
      if (!sustainPedal[ch])
        for (int n = 0; n < 128; n++)
          if (sustainedNotes[ch][n]) { sustainedNotes[ch][n] = false; engine.noteOff(ch, n); recorder.noteOff(ch, n, heard); }
      return;
    }
    if (d1 == 120 || d1 == 123) {
      memset(sustainedNotes[ch], 0, sizeof(sustainedNotes[ch]));
      engine.allNotesOff(ch);
      return;
    }
    const int id = paramByCc(d1);
    if (id < 0) return;
    const ParamInfo &p = PARAM_INFO[id];
    engine.setParam(ch, id, p.curve == PC_ENUM ? roundf(d2 / 127.0f * p.hi) : d2 / 127.0f);
    webSendParam(ch, id, engine.getParam(ch, id));   // move the slider on every open page
    recorder.param(ch, id, engine.getParam(ch, id), heard);
  }
  else if (type == 0xE0) {
    engine.setBend(ch, (((d2 << 7) | d1) - 8192) / 8192.0f * 2.0f);
  }
}

// MIDI is read by a small task of its own every millisecond, which notes when each message came
// (recording places notes by it); loop() then plays them (midiLoop), as the one thread that
// talks to the engine.
struct MidiIn { int64_t at; uint8_t b[3]; };
static QueueHandle_t midiQueue;
static void queueMidi(uint8_t a, uint8_t b, uint8_t c) {
  const MidiIn m{esp_timer_get_time(), {a, b, c}};
  xQueueSend(midiQueue, &m, 0);
}

// Raw MIDI bytes arriving on the COM port (running status supported; sysex/realtime ignored).
static void readSerialMidi() {
  static uint8_t status = 0, data[2], count = 0;
  while (Serial.available()) {
    const uint8_t b = Serial.read();
    if (b >= 0xF8) continue;                          // clock, start/stop, active sensing
    if (b & 0x80) { status = (b < 0xF0) ? b : 0; count = 0; continue; }
    if (!status) continue;
    data[count++] = b;
    const uint8_t need = ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0) ? 1 : 2;
    if (count == need) { queueMidi(status, data[0], need == 2 ? data[1] : 0); count = 0; }
  }
}

static void midiTask(void *) {
  for (;;) {
    midiEventPacket_t pkt;
    while (usbMidi.readPacket(&pkt)) queueMidi(pkt.byte1, pkt.byte2, pkt.byte3);
    readSerialMidi();
    vTaskDelay(1);
  }
}

void midiStart() {
  usbMidi.begin();
  USB.productName("ESP32 Synth");
  USB.usbPower(100);   // ask for 100 mA, not 500: an iPhone refuses more. The board is powered from the COM port.
  USB.begin();
  midiQueue = xQueueCreate(256, sizeof(MidiIn));
  xTaskCreatePinnedToCore(midiTask, "midi", 3072, nullptr, 3, nullptr, 1);
}

void midiLoop() {
  MidiIn m;
  while (xQueueReceive(midiQueue, &m, 0) == pdTRUE) handleMidi(m.b[0], m.b[1], m.b[2], m.at);
}
