#include "display.h"
#include "audio.h"
#include "pins.h"
#include "src/display/max7219.h"
#include "src/display/effects.h"
#include <WiFi.h>
#include <new>
#include <esp_heap_caps.h>

static const int FPS = 30;

// One physical display. frame() draws and sends the frame; it reads its settings itself.
class Output {
public:
  virtual ~Output() {}
  virtual void begin() = 0;
  virtual void frame(const VizData &d, uint32_t now) = 0;
  virtual String state() = 0;
  virtual void scroll(const char *text) = 0;   // show this once, over whatever is playing
};

static float param(int id) { return engine.getParam(0, id); }

// The MAX7219 4-in-1 (32 x 8). Settings: the "LED matrix 32x8" parameters.
class MatrixOutput : public Output {
public:
  void begin() override {
    chip.begin(PIN_MATRIX_DIN, PIN_MATRIX_CLK, PIN_MATRIX_CS, 4);
  }
  void frame(const VizData &d, uint32_t now) override {
    const int mode = (int)param(P_dspMatrix);
    if (mode == 0 && !text.active()) { if (lit) { chip.power(false); lit = false; } return; }
    if (!lit) { chip.power(true); lit = true; }
    if (d.sound || lastSound == 0) lastSound = now;
    static const uint32_t IDLE_MS[] = {0, 30000, 60000, 300000};
    const uint32_t idleAfter = IDLE_MS[(int)param(P_dspMatrixIdle) & 3];
    const bool idle = idleAfter && now - lastSound > idleAfter && !text.active();
    const int light = (int)(param(P_dspMatrixLight) * 15 + 0.5f);
    const int want = idle ? 0 : light;   // the idle dot at the dimmest
    if (want != shownLight) { chip.brightness(want); shownLight = want; }

    c.clear();
    if (text.active()) text.draw(c);
    else if (idle) idler.draw(c, d);
    else if (mode == 1) meters.draw(c, d);
    else if (mode == 2) spectrum.draw(c, d);
    else if (mode == 3) scope.draw(c, d);
    // This module's chip nearest DIN is on the right; upside down turns everything round.
    const bool turned = param(P_dspMatrixTurn) >= 0.5f;
    chip.show(c, {!turned, turned, turned});
  }
  String state() override {
    static const char *const MODES[] = {"Off", "Meters", "Spectrum", "Scope"};
    return String("On: ") + MODES[(int)param(P_dspMatrix) & 3];
  }
  void scroll(const char *t) override { text.start(t, c.w); }

private:
  Max7219 chip;
  Canvas c{32, 8};
  Meters meters;
  Spectrum spectrum;
  Scope scope;
  Idle idler;
  Scroller text;
  uint32_t lastSound = 0;
  int shownLight = -1;
  bool lit = true;
};

static MatrixOutput matrix;
static Output *const OUTPUTS[] = {&matrix};

String displayStateText() { return (int)param(P_dspMatrix) ? matrix.state() : String("Off"); }

static void displayTask(void *) {
  // In PSRAM (about 15 KB): internal RAM is for Wi-Fi.
  Analyzer &analyzer = *new (heap_caps_malloc(sizeof(Analyzer), MALLOC_CAP_SPIRAM)) Analyzer();
  VizData &d = *(VizData *)heap_caps_calloc(1, sizeof(VizData), MALLOC_CAP_SPIRAM);
  int16_t *samples = (int16_t *)heap_caps_calloc(Analyzer::FFT_N, 2, MALLOC_CAP_SPIRAM);
  bool told = false;   // the address has been scrolled
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000 / FPS));
    float peaks[VizData::CHANNELS];
    engine.takeChannelPeaks(peaks);
    audioTapRead(samples, Analyzer::FFT_N);
    analyzer.update(d, samples, peaks, AUDIO_SAMPLE_RATE);
    // Once the board has an address, say it: on home Wi-Fi, or on its own network.
    if (!told && (WiFi.status() == WL_CONNECTED || WiFi.getMode() == WIFI_AP_STA)) {
      told = true;
      char msg[64];
      snprintf(msg, sizeof msg, "%s  synth.local",
               WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "ESP32-Synth 192.168.4.1");
      for (Output *o : OUTPUTS) o->scroll(msg);
    }
    const uint32_t now = millis();
    for (Output *o : OUTPUTS) o->frame(d, now);
  }
}

void displayStart() {
  for (Output *o : OUTPUTS) o->begin();
  audioTap(true);
  // Core 1 below the audio and MIDI tasks: it takes what they leave.
  xTaskCreatePinnedToCore(displayTask, "display", 6144, nullptr, 1, nullptr, 1);
}
