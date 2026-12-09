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
static void handleMidi(uint8_t status, uint8_t d1, uint8_t d2) {
  const uint8_t type = status & 0xF0;
  const int ch = status & 0x0F;
  if (ch >= CHANNELS) return;
  d1 &= 127;
  d2 &= 127;
  if (type == 0x90 && d2 > 0) { sustainedNotes[ch][d1] = false; engine.noteOn(ch, d1, d2); }
  else if (type == 0x80 || type == 0x90) {
    if (sustainPedal[ch]) sustainedNotes[ch][d1] = true; else engine.noteOff(ch, d1);
  }
  else if (type == 0xB0) {
    if (d1 == 64) {
      sustainPedal[ch] = d2 >= 64;
      if (!sustainPedal[ch])
        for (int n = 0; n < 128; n++) if (sustainedNotes[ch][n]) { sustainedNotes[ch][n] = false; engine.noteOff(ch, n); }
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
  }
  else if (type == 0xE0) {
    engine.setBend(ch, (((d2 << 7) | d1) - 8192) / 8192.0f * 2.0f);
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
