#include "display.h"
#include "audio.h"
#include "pins.h"
#include "src/display/max7219.h"
#include "src/display/effects.h"
#include <WiFi.h>
#include <new>
#include <esp_heap_caps.h>
#include <esp_timer.h>

// The task ticks at the fastest frame rate on offer; each output draws when its own rate is due.
static const int TICK_HZ = 60;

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
    if (nowUs - last < 1000000 / fps - 4000) return;   // a few ms early is the same tick
    const float dt = last ? (nowUs - last) / 1e6f : 0;
    last = nowUs;
    const int mode = (int)param(P_dspMatrix);
    if (mode == 0 && !text.active()) { if (lit) { chip.power(false); lit = false; } audioTapChannel(-1); notesSeen = engine.noteCount(); return; }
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
    // This module's chip nearest DIN is on the right; upside down turns everything round.
    const bool turned = param(P_dspMatrixTurn) >= 0.5f;
    chip.show(c, {!turned, turned, turned});
    const float took = (esp_timer_get_time() - nowUs) / 1000.0f;
    frameMs += (took - frameMs) * 0.05f;
  }

  String state() override {
    static const char *const NAMES[MODES] = {"Off", "Spectrum", "Scope", "Cubes", "Stars", "Terrain", "Balls", "Rain"};
    static const char *const FPS[] = {"15", "30", "60"};
    const int mode = (int)param(P_dspMatrix) % MODES, source = (int)param(P_dspMatrixSource);
    if (!mode) return "Off";
    return String("On: ") + NAMES[mode] + " of " + (source ? "channel " + String(source) : String("the mix")) + ", " +
           FPS[(int)param(P_dspMatrixFps) % 3] + " fps, " + String(frameMs, 1) + " ms a frame";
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
  static const int MODES = 8;   // the Mode parameter's choices, in its order
  Effect *const EFFECTS[MODES] = {nullptr, &spectrum, &scope, &cubes, &stars, &terrain, &balls, &rain};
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
  Idle idler;
  Scroller text;
  int64_t last = 0;
  uint32_t lastSound = 0;
  float frameMs = 0;
  int shownLight = -1;
  bool lit = true;
};

static MatrixOutput matrix;
static Output *const OUTPUTS[] = {&matrix};

String displayStateText() { return matrix.state(); }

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
