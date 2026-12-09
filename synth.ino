// ESP32-S3 web synth: a 12-voice polyphonic synthesizer played from a phone.
// Open http://synth.local (or the IP printed on serial) on a device on the same Wi-Fi.
//
// Sound: 12 voices, 2 detunable oscillators per voice (sine / triangle / saw / square),
// ADSR envelope, resonant low-pass filter, echo, reverb, soft clipping.
//
// Wiring (MAX98357A, same as speaker_test):
//   BCLK -> GPIO 5, LRC -> GPIO 6, DIN -> GPIO 7, VIN -> 3V3 or 5V, GND -> GND
//
// USB MIDI: plug the board's native "USB" port into a computer, phone or tablet and it
// appears as a MIDI instrument called "ESP32 Synth". Build with USBMode=default (TinyUSB):
//   arduino-cli compile --upload -p COM11 --fqbn esp32:esp32:esp32s3:USBMode=default synth
// Serial logging stays on the CH343 "COM" port, which also accepts raw MIDI bytes at
// 115200 baud from a PC-side serial-to-MIDI bridge (e.g. midi_bridge.py).
//
// Wi-Fi credentials live in secrets.h (WIFI_SSID, WIFI_PASSWORD), which is private.
// If Wi-Fi fails, the board starts its own network "ESP32-Synth" (password synth1234);
// join it and open http://192.168.4.1.

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <WebSocketsServer.h>
#include <driver/i2s_std.h>
#include "USB.h"
#include "USBMIDI.h"
#include <math.h>
#include "secrets.h"
#include "page.h"

// ---------- audio settings ----------
const int PIN_BCLK = 5, PIN_LRC = 6, PIN_DIN = 7;
const int SR = 44100;          // sample rate
const int BLOCK = 64;          // frames rendered per loop
const int NUM_VOICES = 12;
const int DELAY_MAX = SR * 3 / 4;  // 0.75 s echo buffer

// ---------- parameters (written by the web page, read by the audio task) ----------
enum Wave { SINE, TRIANGLE, SAW, SQUARE };
struct Params {
  volatile int wave = SAW;
  volatile float volume = 0.6f;
  volatile float attack = 0.15f, decay = 0.4f, sustain = 0.7f, release = 0.45f;  // 0..1 knobs
  volatile float cutoff = 0.65f, resonance = 0.3f, detune = 0.25f;
  volatile float echoMix = 0.2f, echoTime = 0.45f, echoFeedback = 0.35f;
  volatile float reverbMix = 0.25f, reverbSize = 0.6f, reverbDamp = 0.5f;
  volatile float bend = 1.0f;  // pitch bend as a frequency ratio
} P;

// ---------- note events from the web page to the audio task ----------
struct NoteEvent { uint8_t note; uint8_t on; uint8_t vel; };  // note 255 = all notes off
QueueHandle_t noteQueue;

// ---------- voices ----------
struct Voice {
  bool active = false;
  uint8_t note = 0;
  float phase1 = 0, phase2 = 0, inc = 0;
  float level = 0;
  float vel = 1.0f;
  enum { ATTACK, DECAY, SUSTAIN, RELEASE } stage = ATTACK;
  uint32_t started = 0;
} voices[NUM_VOICES];
uint32_t noteCounter = 0;

float sineTable[1024];
int16_t echoBuf[DELAY_MAX];
int echoPos = 0;
float ic1 = 0, ic2 = 0;  // filter state
i2s_chan_handle_t tx;

// ---------- reverb (Freeverb: 8 parallel damped combs into 4 series allpasses, mono) ----------
const int COMB_LEN[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
const int AP_LEN[4] = {556, 441, 341, 225};
float combBuf[8][1617], apBuf[4][556];
int combPos[8], apPos[4];
float combStore[8];

static inline float reverb(float in, float feedback, float damp) {
  float x = in * 0.015f, out = 0;
  for (int i = 0; i < 8; i++) {
    float y = combBuf[i][combPos[i]];
    combStore[i] = y * (1.0f - damp) + combStore[i] * damp;  // high frequencies fade faster
    combBuf[i][combPos[i]] = x + combStore[i] * feedback;
    if (++combPos[i] >= COMB_LEN[i]) combPos[i] = 0;
    out += y;
  }
  for (int i = 0; i < 4; i++) {
    float b = apBuf[i][apPos[i]];
    apBuf[i][apPos[i]] = out + b * 0.5f;
    out = b - out;
    if (++apPos[i] >= AP_LEN[i]) apPos[i] = 0;
  }
  return out;
}

static inline float knobTime(float x, float lo, float hi) { return lo * powf(hi / lo, x); }

// Removes the harsh aliasing of naive saw/square waves.
static inline float polyblep(float t, float dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
  if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
  return 0.0f;
}

static inline float osc(int wave, float t, float dt) {
  switch (wave) {
    case SINE: return sineTable[(int)(t * 1024) & 1023];
    case TRIANGLE: return 4.0f * fabsf(t - 0.5f) - 1.0f;
    case SAW: return 2.0f * t - 1.0f - polyblep(t, dt);
    default: {
      float t2 = t + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
      return (t < 0.5f ? 1.0f : -1.0f) + polyblep(t, dt) - polyblep(t2, dt);
    }
  }
}

void noteOn(uint8_t note, uint8_t velocity) {
  Voice *v = nullptr;
  for (auto &x : voices) if (x.active && x.note == note) v = &x;           // retrigger same note
  if (!v) for (auto &x : voices) if (!x.active) { v = &x; break; }         // free voice
  if (!v) for (auto &x : voices) if (x.stage == Voice::RELEASE && (!v || x.level < v->level)) v = &x;
  if (!v) for (auto &x : voices) if (!v || x.started < v->started) v = &x; // steal oldest
  v->active = true;
  v->note = note;
  v->inc = 440.0f * powf(2.0f, (note - 69) / 12.0f) / SR;
  v->stage = Voice::ATTACK;
  float x = velocity / 127.0f;
  v->vel = 0.25f + 0.75f * x * x;  // soft keys stay audible
  v->started = ++noteCounter;
}

void noteOff(uint8_t note) {
  for (auto &v : voices) if (v.active && v.note == note && v.stage != Voice::RELEASE) v.stage = Voice::RELEASE;
}

void audioTask(void *) {
  static int16_t out[BLOCK * 2];
  for (;;) {
    NoteEvent e;
    while (xQueueReceive(noteQueue, &e, 0) == pdTRUE) {
      if (e.note == 255) { for (auto &v : voices) if (v.active) v.stage = Voice::RELEASE; }
      else if (e.on) noteOn(e.note, e.vel);
      else noteOff(e.note);
    }

    // Per-block coefficients from the knobs.
    const int wave = P.wave;
    const float attackStep = 1.0f / (knobTime(P.attack, 0.002f, 2.0f) * SR);
    const float decayCoef = expf(-1.0f / (knobTime(P.decay, 0.01f, 2.0f) * SR));
    const float releaseCoef = expf(-1.0f / (knobTime(P.release, 0.01f, 3.0f) * SR));
    const float sustain = P.sustain;
    const float detune = powf(2.0f, (P.detune * 30.0f) / 1200.0f);  // up to 30 cents
    const float fc = fminf(knobTime(P.cutoff, 60.0f, 16000.0f), SR * 0.45f);
    const float g = tanf(M_PI * fc / SR);
    const float k = 2.0f - 1.9f * P.resonance;
    const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const int echoLen = (int)(knobTime(P.echoTime, 0.06f, 0.74f) * SR);
    const float echoFb = P.echoFeedback * 0.85f, echoMix = P.echoMix * 0.7f;
    const float revFb = 0.7f + P.reverbSize * 0.28f, revDamp = P.reverbDamp * 0.4f, revMix = P.reverbMix * 2.5f;
    const float vol = P.volume * P.volume * 1.4f;
    const float bend = P.bend;

    for (int i = 0; i < BLOCK; i++) {
      float mix = 0;
      for (auto &v : voices) {
        if (!v.active) continue;
        switch (v.stage) {
          case Voice::ATTACK: v.level += attackStep; if (v.level >= 1.0f) { v.level = 1.0f; v.stage = Voice::DECAY; } break;
          case Voice::DECAY: v.level = sustain + (v.level - sustain) * decayCoef; break;
          case Voice::SUSTAIN: break;
          case Voice::RELEASE: v.level *= releaseCoef; if (v.level < 0.0005f) { v.active = false; continue; } break;
        }
        float inc1 = v.inc * bend, inc2 = inc1 * detune;
        mix += (osc(wave, v.phase1, inc1) + osc(wave, v.phase2, inc2)) * 0.5f * v.level * v.vel;
        v.phase1 += inc1; if (v.phase1 >= 1.0f) v.phase1 -= 1.0f;
        v.phase2 += inc2;  if (v.phase2 >= 1.0f) v.phase2 -= 1.0f;
      }
      mix *= 0.3f;

      // Resonant low-pass (zero-delay state-variable filter; stable at any setting).
      float v3 = mix - ic2;
      float v1 = a1 * ic1 + a2 * v3;
      float v2 = ic2 + a2 * ic1 + a3 * v3;
      ic1 = 2.0f * v1 - ic1;
      ic2 = 2.0f * v2 - ic2;
      float s = v2;

      // Echo.
      int readPos = echoPos - echoLen; if (readPos < 0) readPos += DELAY_MAX;
      float echo = echoBuf[readPos] / 32768.0f;
      echoBuf[echoPos] = (int16_t)(fmaxf(-1.0f, fminf(1.0f, s + echo * echoFb)) * 32767.0f);
      if (++echoPos >= DELAY_MAX) echoPos = 0;
      s += echo * echoMix;
      s = (s + reverb(s, revFb, revDamp) * revMix) * vol;

      // Soft clip so loud chords saturate instead of crackling.
      if (s > 3.0f) s = 3.0f; else if (s < -3.0f) s = -3.0f;
      s = s * (27.0f + s * s) / (27.0f + 9.0f * s * s);

      int16_t sample = (int16_t)(s * 30000.0f);
      out[2 * i] = sample;
      out[2 * i + 1] = sample;
    }
    size_t written;
    i2s_channel_write(tx, out, sizeof(out), &written, portMAX_DELAY);
  }
}

void startAudio() {
  for (int i = 0; i < 1024; i++) sineTable[i] = sinf(2.0f * M_PI * i / 1024);
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chan.dma_desc_num = 4;      // 4 x 128 frames = about 12 ms of buffering
  chan.dma_frame_num = 128;
  chan.auto_clear = true;
  i2s_new_channel(&chan, &tx, nullptr);
  i2s_std_config_t std = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SR),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED, .bclk = (gpio_num_t)PIN_BCLK, .ws = (gpio_num_t)PIN_LRC,
      .dout = (gpio_num_t)PIN_DIN, .din = I2S_GPIO_UNUSED,
      .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
    },
  };
  i2s_channel_init_std_mode(tx, &std);
  i2s_channel_enable(tx);
  noteQueue = xQueueCreate(64, sizeof(NoteEvent));
  xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, configMAX_PRIORITIES - 2, nullptr, 1);
}

// ---------- web ----------
WebServer http(80);
WebSocketsServer ws(81);

void setParam(const char *name, float x) {
  x = fmaxf(0.0f, fminf(1.0f, x));
  if (!strcmp(name, "volume")) P.volume = x;
  else if (!strcmp(name, "attack")) P.attack = x;
  else if (!strcmp(name, "decay")) P.decay = x;
  else if (!strcmp(name, "sustain")) P.sustain = x;
  else if (!strcmp(name, "release")) P.release = x;
  else if (!strcmp(name, "cutoff")) P.cutoff = x;
  else if (!strcmp(name, "resonance")) P.resonance = x;
  else if (!strcmp(name, "detune")) P.detune = x;
  else if (!strcmp(name, "echoMix")) P.echoMix = x;
  else if (!strcmp(name, "echoTime")) P.echoTime = x;
  else if (!strcmp(name, "echoFeedback")) P.echoFeedback = x;
  else if (!strcmp(name, "reverbMix")) P.reverbMix = x;
  else if (!strcmp(name, "reverbSize")) P.reverbSize = x;
  else if (!strcmp(name, "reverbDamp")) P.reverbDamp = x;
}

// Messages: "on 60 100" (note, velocity), "off 60", "panic", "wave 2", "set cutoff 0.5",
// "bend 0.25" (-1..1 = -2..+2 semitones)
void onWs(uint8_t client, WStype_t type, uint8_t *payload, size_t len) {
  if (type == WStype_DISCONNECTED) { NoteEvent e{255, 0, 0}; xQueueSend(noteQueue, &e, 0); P.bend = 1.0f; return; }
  if (type != WStype_TEXT) return;
  char msg[64];
  len = min(len, sizeof(msg) - 1);
  memcpy(msg, payload, len); msg[len] = 0;
  char name[24]; float value; int n, vel = 100;
  if (sscanf(msg, "on %d %d", &n, &vel) >= 1) {
    NoteEvent e{(uint8_t)constrain(n, 0, 127), 1, (uint8_t)constrain(vel, 1, 127)}; xQueueSend(noteQueue, &e, 0);
  }
  else if (sscanf(msg, "off %d", &n) == 1) { NoteEvent e{(uint8_t)constrain(n, 0, 127), 0, 0}; xQueueSend(noteQueue, &e, 0); }
  else if (!strcmp(msg, "panic")) { NoteEvent e{255, 0, 0}; xQueueSend(noteQueue, &e, 0); P.bend = 1.0f; }
  else if (sscanf(msg, "bend %f", &value) == 1) P.bend = powf(2.0f, fmaxf(-1.0f, fminf(1.0f, value)) * 2.0f / 12.0f);
  else if (sscanf(msg, "wave %d", &n) == 1) P.wave = constrain(n, 0, 3);
  else if (sscanf(msg, "set %23s %f", name, &value) == 2) setParam(name, value);
}

// ---------- MIDI (USB) ----------
USBMIDI usbMidi("ESP32 Synth");
bool sustainPedal = false;
bool sustainedNotes[128];

// Push a knob change to every open web page so its slider moves too.
void broadcastParam(const char *name, float x) {
  char msg[48];
  snprintf(msg, sizeof(msg), "set %s %.3f", name, x);
  ws.broadcastTXT(msg);
}

void queueNote(uint8_t note, bool on, uint8_t vel) { NoteEvent e{note, on, vel}; xQueueSend(noteQueue, &e, 0); }

// Same mapping as the web page: CC1/74 cutoff, 71 resonance, 7 volume, 73 attack, 72 release, 91 reverb, 94 echo,
// 64 sustain pedal, 120/123 all notes off, pitch bend +/-2 semitones.
void handleMidi(uint8_t status, uint8_t d1, uint8_t d2) {
  uint8_t type = status & 0xF0;
  if (type == 0x90 && d2 > 0) { sustainedNotes[d1 & 127] = false; queueNote(d1 & 127, true, d2); }
  else if (type == 0x80 || type == 0x90) {
    if (sustainPedal) sustainedNotes[d1 & 127] = true; else queueNote(d1 & 127, false, 0);
  }
  else if (type == 0xB0) {
    const char *name = nullptr;
    switch (d1) {
      case 64:
        sustainPedal = d2 >= 64;
        if (!sustainPedal) for (int n = 0; n < 128; n++) if (sustainedNotes[n]) { sustainedNotes[n] = false; queueNote(n, false, 0); }
        return;
      case 120: case 123: queueNote(255, false, 0); return;
      case 1: case 74: name = "cutoff"; break;
      case 71: name = "resonance"; break;
      case 7: name = "volume"; break;
      case 73: name = "attack"; break;
      case 72: name = "release"; break;
      case 91: name = "reverbMix"; break;
      case 94: name = "echoMix"; break;
    }
    if (name) { setParam(name, d2 / 127.0f); broadcastParam(name, d2 / 127.0f); }
  }
  else if (type == 0xE0) {
    float x = (((d2 << 7) | d1) - 8192) / 8192.0f;
    P.bend = powf(2.0f, x * 2.0f / 12.0f);
  }
}

// Raw MIDI bytes arriving on the COM port (running status supported; sysex/realtime ignored).
void readSerialMidi() {
  static uint8_t status = 0, data[2], count = 0;
  while (Serial.available()) {
    uint8_t b = Serial.read();
    if (b >= 0xF8) continue;                          // clock, start/stop, active sensing
    if (b & 0x80) { status = (b < 0xF0) ? b : 0; count = 0; continue; }
    if (!status) continue;
    data[count++] = b;
    uint8_t need = ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0) ? 1 : 2;
    if (count == need) { handleMidi(status, data[0], need == 2 ? data[1] : 0); count = 0; }
  }
}

// Backup network while home Wi-Fi is down; home Wi-Fi keeps retrying in loop().
void startBackupNetwork() {
  if (WiFi.getMode() == WIFI_AP_STA) return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("ESP32-Synth", "synth1234");
  Serial.println("\nWi-Fi failed. Join network ESP32-Synth (password synth1234), open http://192.168.4.1. Still retrying home Wi-Fi.");
}

void keepWifiUp() {
  static uint32_t lastTry = 0, downSince = 0;
  if (WiFi.status() == WL_CONNECTED) {
    downSince = 0;
    if (WiFi.getMode() == WIFI_AP_STA) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      WiFi.setSleep(false);
      Serial.printf("Wi-Fi back. Open http://synth.local or http://%s\n", WiFi.localIP().toString().c_str());
    }
    return;
  }
  if (!downSince) downSince = millis();
  if (millis() - downSince > 30000) startBackupNetwork();
  if (millis() - lastTry > 10000) {
    lastTry = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

void setup() {
  Serial.begin(115200);
  startAudio();
  usbMidi.begin();
  USB.productName("ESP32 Synth");
  USB.begin();

  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    Serial.printf("\nWi-Fi disconnected, reason %d\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("synth");
  Serial.print("Connecting to Wi-Fi");
  // Some routers reject the first attempt or two ("auth expired"), so retry for about 30 s.
  for (int attempt = 0; attempt < 3 && WiFi.status() != WL_CONNECTED; attempt++) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(250); Serial.print('.'); }
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
  }
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.setSleep(false);  // Wi-Fi power saving adds 100+ ms of lag to key presses
    Serial.printf("\nOpen http://synth.local or http://%s\n", WiFi.localIP().toString().c_str());
  } else {
    startBackupNetwork();
  }
  MDNS.begin("synth");
  MDNS.addService("http", "tcp", 80);

  http.on("/", [] { http.send_P(200, "text/html", PAGE); });
  http.begin();
  ws.begin();
  ws.onEvent(onWs);

  // Startup chime so you know it's ready.
  for (int n : {60, 64, 67}) { NoteEvent e{(uint8_t)n, 1, 90}; xQueueSend(noteQueue, &e, 0); delay(120); }
  delay(250);
  NoteEvent off{255, 0, 0}; xQueueSend(noteQueue, &off, 0);
}

void loop() {
  midiEventPacket_t pkt;
  while (usbMidi.readPacket(&pkt)) handleMidi(pkt.byte1, pkt.byte2, pkt.byte3);
  readSerialMidi();
  keepWifiUp();
  http.handleClient();
  ws.loop();
  delay(1);
}
