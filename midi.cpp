#include "midi.h"
#include <Arduino.h>
#include "USB.h"
#include "USBMIDI.h"
#include "audio.h"
#include "web.h"

static USBMIDI usbMidi("ESP32 Synth");
static bool sustainPedal = false;
static bool sustainedNotes[128];

// Controllers come from the parameter table (param_list.h). Also: CC1 mod wheel -> cutoff,
// CC64 sustain pedal, CC120/123 all notes off, pitch bend +/-2 semitones.
static void handleMidi(uint8_t status, uint8_t d1, uint8_t d2) {
  const uint8_t type = status & 0xF0;
  d1 &= 127;
  d2 &= 127;
  if (type == 0x90 && d2 > 0) { sustainedNotes[d1] = false; engine.noteOn(d1, d2); }
  else if (type == 0x80 || type == 0x90) {
    if (sustainPedal) sustainedNotes[d1] = true; else engine.noteOff(d1);
  }
  else if (type == 0xB0) {
    if (d1 == 64) {
      sustainPedal = d2 >= 64;
      if (!sustainPedal) for (int n = 0; n < 128; n++) if (sustainedNotes[n]) { sustainedNotes[n] = false; engine.noteOff(n); }
      return;
    }
    if (d1 == 120 || d1 == 123) { engine.allNotesOff(); return; }
    const int id = d1 == 1 ? (int)P_cutoff : paramByCc(d1);
    if (id < 0) return;
    const ParamInfo &p = PARAM_INFO[id];
    engine.setParam(id, p.curve == PC_ENUM ? roundf(d2 / 127.0f * p.hi) : d2 / 127.0f);
    webSendParam(id, engine.getParam(id));   // move the slider on every open page
  }
  else if (type == 0xE0) {
    engine.setBend((((d2 << 7) | d1) - 8192) / 8192.0f * 2.0f);
  }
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
    if (count == need) { handleMidi(status, data[0], need == 2 ? data[1] : 0); count = 0; }
  }
}

void midiStart() {
  usbMidi.begin();
  USB.productName("ESP32 Synth");
  USB.begin();
}

void midiLoop() {
  midiEventPacket_t pkt;
  while (usbMidi.readPacket(&pkt)) handleMidi(pkt.byte1, pkt.byte2, pkt.byte3);
  readSerialMidi();
}
