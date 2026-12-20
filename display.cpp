#include "display.h"
#include "audio.h"
#include "pins.h"
#include "knobs.h"
#include "src/display/max7219.h"
#include "src/display/tm1637.h"
#include "src/display/segtext.h"
#include "midimap.h"
#include "src/display/effects.h"
#include <WiFi.h>
#include <new>
#include <esp_heap_caps.h>
#include <esp_timer.h>

// The task ticks 500 times a second: an output draws when its own frame rate is due, and one that
// fakes grey sends a sub-frame on every tick.
static const int TICK_HZ = 500;

static float param(int id) { return engine.getParam(0, id); }

// One physical display. tick() is called TICK_HZ times a second; it reads its settings itself
// and draws when a frame is due.
class Output {
public:
  virtual ~Output() {}
  virtual void begin() = 0;
  virtual void tick(int64_t nowUs) = 0;
  virtual String state() = 0;
  virtual void scroll(const char *text) = 0;   // show this once, over whatever is playing
};

// The MAX7219 4-in-1 (32 x 8). Settings: the "LED matrix 32x8" parameters.
class MatrixOutput : public Output {
public:
  void begin() override {
    chip.begin(PIN_MATRIX_DIN, PIN_MATRIX_CLK, PIN_MATRIX_CS, 4);
    // In PSRAM (about 14 KB): internal RAM is for Wi-Fi.
    analyzer = new (heap_caps_malloc(sizeof(Analyzer), MALLOC_CAP_SPIRAM)) Analyzer();
    d = (VizData *)heap_caps_calloc(1, sizeof(VizData), MALLOC_CAP_SPIRAM);
    samples = (int16_t *)heap_caps_calloc(Analyzer::FFT_N, 2, MALLOC_CAP_SPIRAM);
  }

  void tick(int64_t nowUs) override {
    static const int FPS[] = {15, 30, 60};
    const int fps = FPS[(int)param(P_dspMatrixFps) % 3];
    static const int STEPS[] = {0, 3, 7};   // sub-frames a cycle: 4 or 8 shades with off
    const int steps = STEPS[(int)param(P_dspMatrixShades) % 3];
    const bool turned = param(P_dspMatrixTurn) >= 0.5f;
    const Max7219::Layout layout = {!turned, turned, turned};   // this module's chip nearest DIN is on the right
    c.grey = steps != 0;
    if (nowUs < nextFrame) {   // no new frame: with shades, the next sub-frame of this one
      if (steps && lit) {
        chip.show(c, layout, sub = (sub + 1) % steps, steps);
        busyUs += esp_timer_get_time() - nowUs;
      }
      account(nowUs);
      return;
    }
    nextFrame += 1000000 / fps;
    if (nowUs - nextFrame > 100000) nextFrame = nowUs + 1000000 / fps;   // fell behind: from now
    const float dt = last ? (nowUs - last) / 1e6f : 0;
    last = nowUs;
    const int mode = (int)param(P_dspMatrix);
    if (mode == 0 && !text.active()) { if (lit) { chip.power(false); lit = false; } audioTapChannel(-1); notesSeen = engine.noteCount(); account(nowUs); return; }
    if (!lit) { chip.power(true); lit = true; }

    // What it shows: the mix, or one channel.
    const int source = (int)param(P_dspMatrixSource) - 1;
    if (source >= 0) audioTapChannel(source);
    audioTapRead(source, samples, Analyzer::FFT_N);
    analyzer->update(*d, samples, AUDIO_SAMPLE_RATE);
    readNotes(source);
    Engine::SeqClock clock;
    engine.seqClock(clock);
    d->playing = clock.on;
    d->beat = clock.on ? (float)((double)clock.total / 4294967296.0 / Song::TPQ) : 0;
    // A new tempo is shown for a moment.
    const int bpm = (int)(param(P_tempo) + 0.5f);
    if (shownBpm && bpm != shownBpm) { char t[8]; snprintf(t, sizeof t, "%d", bpm); popup.show(t, 1.5f); }
    shownBpm = bpm;

    const uint32_t now = (uint32_t)(nowUs / 1000);
    if (d->sound || lastSound == 0) lastSound = now;
    static const uint32_t IDLE_MS[] = {0, 30000, 60000, 300000};
    const uint32_t idleAfter = IDLE_MS[(int)param(P_dspMatrixIdle) & 3];
    const bool idle = idleAfter && now - lastSound > idleAfter && !text.active();
    const int light = (int)(param(P_dspMatrixLight) * 15 + 0.5f);
    const int want = idle ? 0 : light;   // the idle dot at the dimmest
    if (want != shownLight) { chip.brightness(want); shownLight = want; }

    c.clear();
    if (text.active()) text.draw(c, dt);
    else if (idle) idler.draw(c, *d, dt);
    else if (Effect *e = EFFECTS[mode < MODES ? mode : 0]) e->draw(c, *d, dt);
    if (!text.active() && !idle) popup.draw(c, dt);
    chip.show(c, layout, sub = steps ? (sub + 1) % steps : 0, steps);
    const int64_t tookUs = esp_timer_get_time() - nowUs;
    busyUs += tookUs;
    frameMs += (tookUs / 1000.0f - frameMs) * 0.05f;
    account(nowUs);
  }

  String state() override {
    static const char *const NAMES[MODES] = {"Off", "Spectrum", "Scope", "Cubes", "Stars", "Terrain", "Balls", "Rain", "Sweep"};
    static const char *const FPS[] = {"15", "30", "60"};
    static const char *const SHADES[] = {"", ", 4 shades", ", 8 shades"};
    const int mode = (int)param(P_dspMatrix) % MODES, source = (int)param(P_dspMatrixSource);
    if (!mode) return "Off";
    return String("On: ") + NAMES[mode] + " of " + (source ? "channel " + String(source) : String("the mix")) + ", " +
           FPS[(int)param(P_dspMatrixFps) % 3] + " fps" + SHADES[(int)param(P_dspMatrixShades) % 3] + ", " +
           String(frameMs, 1) + " ms a frame, " + String(busyPct, 1) + "% of a core";
  }
  void scroll(const char *t) override { text.start(t, c.w); }

private:
  Max7219 chip;
  Canvas c{32, 8};
  Analyzer *analyzer;
  VizData *d;
  int16_t *samples;
  Spectrum spectrum;
  Scope scope;
  Cubes cubes;
  Stars stars;
  Terrain terrain;
  Balls balls;
  Rain rain;
  Sweep sweep;
  static const int MODES = 9;   // the Mode parameter's choices, in its order
  Effect *const EFFECTS[MODES] = {nullptr, &spectrum, &scope, &cubes, &stars, &terrain, &balls, &rain, &sweep};
  Popup popup;
  int shownBpm = 0;
  uint32_t notesSeen = 0;

  // The notes that started since the last frame, of the source's channel (or every channel).
  void readNotes(int source) {
    const uint32_t n = engine.noteCount();
    if (n - notesSeen > Engine::NOTE_RING) notesSeen = n - Engine::NOTE_RING;   // fell behind: the newest
    d->noteN = 0;
    for (; notesSeen != n; notesSeen++) {
      const Engine::NoteEvent e = engine.note(notesSeen);
      if (source >= 0 && e.ch != source) continue;
      if (d->noteN == VizData::NOTES) memmove(d->notes, d->notes + 1, sizeof d->notes - sizeof d->notes[0]), d->noteN--;
      d->notes[d->noteN++] = {e.ch, e.key, e.vel};
    }
  }
  // The share of core 1 this display took, over each second.
  void account(int64_t nowUs) {
    if (nowUs - busyFrom < 1000000) return;
    busyPct = busyUs * 100.0f / (nowUs - busyFrom);
    busyUs = 0;
    busyFrom = nowUs;
  }
  Idle idler;
  Scroller text;
  int64_t last = 0, nextFrame = 0, busyUs = 0, busyFrom = 0;
  int sub = 0;
  float busyPct = 0;
  uint32_t lastSound = 0;
  float frameMs = 0;
  int shownLight = -1;
  bool lit = true;
};

// The five TM1637 number displays, one above each knob, showing where that knob stands, or (Show:
// Value) the parameter that knob is mapped to, in its own units: it follows the parameter, so a
// change made on the page shows too. A knob with no mapping shows its position.
// Settings: the "Number displays" parameters. They share a clock wire, so one is written at a
// time, a byte a tick (0.2 ms), and only when its digits change.
class SegOutput : public Output {
public:
  void begin() override {
    for (int i = 0; i < SEG_COUNT; i++) chip[i].begin(PIN_SEG_CLK, PIN_SEG_DIO[i]);
  }

  void tick(int64_t nowUs) override {
    const uint32_t now = (uint32_t)(nowUs / 1000);
    if (now - busyFrom >= 1000) { busyPct = busyUs * 100.0f / ((now - busyFrom) * 1000.0f); busyUs = 0; busyFrom = now; }
    if (busy >= 0) {
      if (!chip[busy].step(now)) busy = -1;
      busyUs += esp_timer_get_time() - nowUs;
      return;
    }
    if (now - lastLook >= 20) {   // what each should show, 50 times a second
      lastLook = now;
      const int mode = (int)param(P_dspSeg) % 4, level = (int)(param(P_dspSegLight) * 7 + 0.5f);
      for (int i = 0; i < SEG_COUNT; i++) {
        const int v = knobValue(i);
        char t[8];
        if (v < 0) strcpy(t, "----");   // no knob there
        else if (mode == 3) valueText(i, v, t);
        else segText(mode == 2 ? (v * 100 + 63) / 127 : v, true, t);
        memcpy(text[i], t, sizeof t);
        uint8_t seg[4] = {0, 0, 0, 0};
        int place = 0;
        for (const char *c = t; *c; c++) {
          if (*c == '.') { if (place) seg[place - 1] |= 0x80; continue; }
          if (place == 4) break;
          seg[place++] = *c == '-' ? Tm1637::DASH : *c == ' ' ? 0 : Tm1637::digit(*c - '0');
        }
        chip[i].set(seg, level, mode != 0);
      }
    }
    for (int n = 0; n < SEG_COUNT; n++) {   // the next one with something to send, in turn
      const int i = (next + n) % SEG_COUNT;
      if (!chip[i].pending(now)) continue;
      busy = i;
      next = i + 1;
      break;
    }
  }

  String state() override {
    int found = 0;
    for (int i = 0; i < SEG_COUNT; i++) found += chip[i].found();
    static const char *const SHOWS[] = {"off", "showing each knob, 0 to 127", "showing each knob in %", "showing each knob's parameter"};
    const int mode = (int)param(P_dspSeg) % 4;
    String s = String(found) + " of " + SEG_COUNT + " found, " + SHOWS[mode];
    if (mode) {   // what each is told to show, left to right
      s += " [";
      for (int i = 0; i < SEG_COUNT; i++) { char t[8]; memcpy(t, text[i], sizeof t); t[7] = 0; s += i ? " | " : ""; s += t; }
      s += "]";
    }
    return s + ", " + String(busyPct, 1) + "% of a core";
  }
  void scroll(const char *) override {}

private:
  // The parameter knob i moves, as it stands now, in its own units.
  static void valueText(int i, int position, char *t) {
    int ch, id;
    if (!midimapParamOf(KNOB_FIRST_CC + i, KNOB_MIDI_CH, ch, id)) { segText(position, true, t); return; }
    const ParamInfo &p = PARAM_INFO[id];
    const float v = engine.getParam(ch, id);
    if (p.curve == PC_ENUM) segText(segChoice(p.unit, (int)lroundf(v)), true, t);
    else segText(paramReal(id, v), !strcmp(p.unit, "st") || !strcmp(p.unit, "key") || !strcmp(p.unit, "n"), t);
  }

  Tm1637 chip[SEG_COUNT];
  char text[SEG_COUNT][8] = {};
  int busy = -1, next = 0;
  uint32_t lastLook = 0, busyFrom = 0;
  int64_t busyUs = 0;
  float busyPct = 0;
};

static MatrixOutput matrix;
static SegOutput segs;
static Output *const OUTPUTS[] = {&matrix, &segs};

String displayStateText() { return matrix.state(); }
String displaySegStateText() { return segs.state(); }

static void displayTask(void *) {
  bool told = false;   // the address has been scrolled
  int64_t next = esp_timer_get_time();
  for (;;) {
    next += 1000000 / TICK_HZ;
    const int64_t wait = next - esp_timer_get_time();
    if (wait > 0) vTaskDelay(pdMS_TO_TICKS((wait + 999) / 1000));
    else next = esp_timer_get_time();   // fell behind: start again from now
    // Once the board has an address, say it: on home Wi-Fi, or on its own network.
    if (!told && (WiFi.status() == WL_CONNECTED || WiFi.getMode() == WIFI_AP_STA)) {
      told = true;
      char msg[64];
      snprintf(msg, sizeof msg, "%s  synth.local",
               WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "ESP32-Synth 192.168.4.1");
      for (Output *o : OUTPUTS) o->scroll(msg);
    }
    const int64_t now = esp_timer_get_time();
    for (Output *o : OUTPUTS) o->tick(now);
  }
}

void displayStart() {
  for (Output *o : OUTPUTS) o->begin();
  audioTap(true);
  // Core 1 below the audio and MIDI tasks: it takes what they leave.
  xTaskCreatePinnedToCore(displayTask, "display", 6144, nullptr, 1, nullptr, 1);
}
