// Can the CrowPanel 5.79's own ESP32-S3 (8 MB flash, 8 MB PSRAM) run the synth and its screen?
// The real engine and audio.cpp, the real panel driver (eink/src), notes from a script, and
// figures over serial (115200). No pages, MIDI, files or knobs here. Build: tools/one_board/build.sh
//
// Serial commands: b  benchmark (about 4 min)   B  its busy cases with Wi-Fi on   s  3 min soak   w  Wi-Fi on/off
//                  c  check that a stall is counted as late buffers
// Otherwise it plays the script (24 voices) and updates the screen for ever.
//
// "own": all audio on core 1, the screen on core 0. "shared": as the synth does it, voices also
// on core 0, above the screen task.
#include <WiFi.h>
#include <esp_random.h>
#include <eink.h>
#include "audio.h"
#include "types.h"

// ---- the screen: its own task on core 0, below everything that makes sound ----
static const char *const SCREENS[] = {"idle", "partial", "full"};
static volatile Screen want = IDLE;
static volatile bool drawing;
static volatile uint32_t updates, updateMs, drawUs;
static eink::Panel panel;
static eink::Keys keys;

static void panelBusy() {               // while the panel refreshes: read the keys, give the core away
  eink::KeyEvent e;
  while (keys.poll(e)) Serial.printf("key %s\n", eink::keyName(e.key));
  vTaskDelay(1);
}

static void drawPage(uint32_t n) {       // about what a menu page costs: text, bars, an inverted row
  GFXcanvas1 &c = panel.canvas;
  c.fillScreen(eink::WHITE);
  c.setTextColor(eink::BLACK);
  c.setTextSize(3);
  c.setCursor(10, 8);
  c.printf("One board  %lu", (unsigned long)n);
  for (int i = 0; i < 8; i++) {
    const int y = 44 + i * 28, v = (n * 37 + i * 101) % 400;
    if (i == (int)(n % 8)) { c.fillRect(0, y - 4, eink::W, 28, eink::BLACK); c.setTextColor(eink::WHITE); }
    else c.setTextColor(eink::BLACK);
    c.setCursor(10, y);
    c.printf("Channel %d  %3d", i + 1, v);
    c.fillRect(330, y, v, 20, i == (int)(n % 8) ? eink::WHITE : eink::BLACK);
  }
}

static void screenTask(void *) {
  keys.begin();
  panel.begin(panelBusy);
  for (uint32_t n = 0;; ) {
    const Screen s = want;
    if (s == IDLE && n) { panelBusy(); continue; }
    drawing = true;
    const uint32_t t = micros();
    drawPage(n++);
    drawUs = micros() - t;
    updateMs = panel.show(s == FULL);
    updates = updates + 1;
    drawing = false;
    vTaskDelay(1);
  }
}

// ---- patches: device_test.py's plain patch and its heavy cases ----
static void setAll(std::initializer_list<Set> list) {
  for (int ch = 0; ch < 8; ch++) for (const Set &s : list) engine.setParam(ch, s.id, s.v);
}
static const char *const PATCHES[] = {"3 x saw", "saw+matrix+reverb", "FM 4 op", "wavetable sweep"};
static const int PATCH_COUNT = 4;
static void patch(int p) {
  setAll({{P_o1Wave, 0}, {P_o1Level, 1}, {P_o2Level, 0}, {P_o3Level, 0}, {P_o2Wave, 2}, {P_o3Wave, 2}, {P_o2Fine, .5f}, {P_o3Fine, .5f},
          {P_attack, 0}, {P_decay, .5f}, {P_sustain, 1}, {P_release, .2f}, {P_filterType, 0}, {P_cutoff, 1}, {P_resonance, 0},
          {P_echoSend, 0}, {P_reverbSend, 0}, {P_level, .8f}, {P_modWheel, 0}, {P_mode, 0}, {P_fmAlgo, 0}, {P_fmFeedback, 0},
          {P_f1Attack, 0}, {P_f1Sustain, 1}, {P_f2Attack, 0}, {P_f2Sustain, 1}, {P_f2Level, 0}, {P_f3Level, 0}, {P_f4Level, 0},
          {P_wtTable, 0}, {P_wtPos, 0}});
  for (int i = 0; i < 8; i++) setAll({{P_m1Src + 3 * i, 0}});
  const std::initializer_list<Set> three = {{P_o1Wave, 2}, {P_o2Level, 1}, {P_o2Fine, .57f}, {P_o3Level, 1}, {P_o3Fine, .43f}};
  if (p == 0) setAll(three);
  if (p == 1) {
    setAll(three);
    setAll({{P_l1Key, 1}, {P_l2Key, 1}, {P_modWheel, .5f}, {P_echoSend, .2f}, {P_reverbSend, .25f}, {P_reverbType, 5}});
    const int src[] = {1, 2, 3, 4, 5, 6, 7, 2}, dst[] = {1, 4, 5, 6, 7, 2, 3, 8};
    for (int i = 0; i < 8; i++) setAll({{P_m1Src + 3 * i, (float)src[i]}, {P_m1Dst + 3 * i, (float)dst[i]}, {P_m1Amt + 3 * i, .56f}});
  }
  if (p == 2) setAll({{P_mode, 1}, {P_f2Level, 1}, {P_f2Ratio, 2}, {P_f3Level, 1}, {P_f3Ratio, 3}, {P_f3Sustain, 1}, {P_f4Level, 1}, {P_f4Sustain, 1}, {P_fmFeedback, .5f}});
  if (p == 3) {
    setAll(three);
    setAll({{P_mode, 3}, {P_wtPos, .5f}, {P_m2Src, 1}, {P_m2Dst, 13}, {P_m2Amt, 1}});
    for (int ch = 0; ch < 8; ch++) { engine.setParam(ch, P_wtTable, 2 * ch); engine.setParam(ch, P_l1Rate, .5f + .05f * ch); }
  }
}
static void notes(int count, int step = 0) {
  for (int i = 0; i < count; i++) engine.noteOn(i % 8, 36 + (3 * i + 5 * step) % 72, 100);
}

// ---- measuring ----
static bool wifiOn, shared = true;
static void wifiTick() { if (wifiOn && WiFi.scanComplete() != WIFI_SCAN_RUNNING) { WiFi.scanDelete(); WiFi.scanNetworks(true); } }
static void wifi(bool on) {               // no home network needed: its own (random password) and scanning without a break
  if (on) {
    WiFi.mode(WIFI_AP_STA);
    char pass[20];
    snprintf(pass, sizeof pass, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    WiFi.softAP("one-board-test", pass);
  } else { WiFi.scanDelete(); WiFi.mode(WIFI_OFF); }
  wifiOn = on;
  delay(500);
}

static Meter last;
// Runs for `ms`, or in full-refresh mode until a whole refresh was seen as well.
static Result watch(uint32_t ms, bool retrigger = false) {
  Result r{0, 0, 0, 0, 0, 99, 0, 0, 0};
  Meter m;
  while (!audioMeter(m)) delay(1);
  while (!audioMeter(m)) delay(1);
  const uint32_t late = m.dropouts, up = updates, t0 = millis();
  const int64_t us = esp_timer_get_time();
  const uint32_t i0 = ulTaskGetIdleRunTimeCounterForCore(0), i1 = ulTaskGetIdleRunTimeCounterForCore(1);
  int n = 0, step = 0;
  uint32_t nextNotes = t0;
  while (millis() - t0 < ms || (want == FULL && updates - up < 1 && millis() - t0 < 20000)) {
    if (retrigger && (int32_t)(millis() - nextNotes) >= 0) { nextNotes += 4000; engine.allNotesOff(); notes(24, step++); }
    wifiTick();
    if (audioMeter(m)) {
      r.cpu += m.stats.cpu; r.second += m.stats.second; n++;
      r.peak = max(r.peak, m.stats.peak);
      r.low = min(r.low, (int)m.stats.voices); r.high = max(r.high, (int)m.stats.voices);
    }
    delay(2);
  }
  const float span = (float)(esp_timer_get_time() - us);
  r.core0 = 1 - (uint32_t)(ulTaskGetIdleRunTimeCounterForCore(0) - i0) / span;
  r.core1 = 1 - (uint32_t)(ulTaskGetIdleRunTimeCounterForCore(1) - i1) / span;
  r.cpu /= max(n, 1); r.second /= max(n, 1);
  r.late = m.dropouts - late;
  r.updates = updates - up;
  last = m;
  return r;
}
static void head() { Serial.println("wifi,cores,patch,asked,sounding_min,sounding_max,screen,audio%,peak%,helper%,core0%,core1%,late,updates,ms_each,ram_free,ram_low,ram_block,psram_free"); }
static void row(const char *what, int asked, const Result &r) {
  Serial.printf("%s,%s,%s,%d,%d,%d,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%lu,%lu,%lu,%u,%u,%u,%u\n", wifiOn ? "on" : "off", shared ? "shared" : "own", what, asked,
                r.low, r.high, SCREENS[want], r.cpu * 100, r.peak * 100, r.second * 100, r.core0 * 100, r.core1 * 100, (unsigned long)r.late, (unsigned long)r.updates, (unsigned long)updateMs,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}
// Lets the refresh under way end first, so that it is not counted with the next kind.
static void screen(Screen s) {
  want = IDLE;
  delay(5);
  while (drawing) delay(5);
  want = s;
}
static void hush() { engine.allNotesOff(); delay(500); }

static void stallHog(void *) { const uint32_t t = millis(); while (millis() - t < 40) {} vTaskDelete(nullptr); }
static void stallCheck() {               // the late counter must see a 40 ms stall of the audio core
  Meter m;
  while (!audioMeter(m)) delay(1);
  const uint32_t was = m.dropouts;
  xTaskCreatePinnedToCore(stallHog, "hog", 3072, nullptr, configMAX_PRIORITIES - 1, nullptr, 1);
  delay(400);
  while (!audioMeter(m)) delay(1);
  Serial.printf("stall check: a 40 ms stall counted %lu late buffers\n", (unsigned long)(m.dropouts - was));
}

static void setShared(bool on);
static void bench(bool radio) {
  Serial.println("BENCH");
  head();
  wifi(radio);
  for (int c = 0; c < 2; c++) {
    hush();
    setShared(c);
    for (int p = 0; p < PATCH_COUNT; p++) {
      for (int count : {0, 8, 16, 24}) {
        if (count < (radio ? 24 : p ? 16 : 0)) continue;
        hush();
        patch(p);
        delay(100);
        notes(count);
        delay(400);
        for (Screen s : {IDLE, PARTIAL, FULL}) {
          if (s == FULL && count < 16) continue;
          screen(s);
          row(PATCHES[p], count, watch(s == PARTIAL ? 2500 : 1200));
        }
        screen(IDLE);
      }
    }
  }
  hush();
  if (radio) wifi(false);
  stallCheck();
  Serial.println("BENCH END");
}

static void soak(uint32_t minutes) {     // chords every 4 s, partial updates without a break, a full one a minute
  Serial.println("SOAK");
  head();
  patch(1);
  for (uint32_t i = 0; i < minutes; i++) {
    screen(PARTIAL); row("soak", 24, watch(50000, true));
    screen(FULL); row("soak", 24, watch(8000, true));
  }
  screen(IDLE);
  hush();
  Serial.println("SOAK END");
}

// The helper is taken off only while nothing sounds, so it is never in the middle of a voice.
extern void audioHelper(bool on);          // added to audio.cpp's copy by build.sh
static void setShared(bool on) { audioHelper(on); shared = on; delay(20); }

void setup() {
  Serial.begin(115200);
  audioStart();
  xTaskCreatePinnedToCore(screenTask, "screen", 8192, nullptr, 1, nullptr, 0);
  Serial.printf("\nOne-board test. PSRAM %u KB, flash %u MB, reset reason %d\n", (unsigned)(ESP.getPsramSize() / 1024), (unsigned)(ESP.getFlashChipSize() >> 20), (int)esp_reset_reason());
  Serial.println("b benchmark, s soak, w Wi-Fi, c stall check");
}

void loop() {
  static int step = 0;
  static uint32_t next = 0;
  wifiTick();
  if (Serial.available()) {
    const char k = Serial.read();
    if (strchr("bBswc", k)) { screen(IDLE); hush(); }
    if (k == 'b' || k == 'B') bench(k == 'B');
    if (k == 's') soak(3);
    if (k == 'w') { wifi(!wifiOn); Serial.printf("Wi-Fi %s\n", wifiOn ? "on" : "off"); }
    if (k == 'c') stallCheck();
    next = millis();
  }
  if ((int32_t)(millis() - next) >= 0) {   // the demo: a chord and a new screen every 5 s
    next = millis() + 5000;
    if (step % 12 == 0) { patch((step / 12) % PATCH_COUNT); head(); }
    engine.allNotesOff();
    notes(24, step);
    screen(step % 12 == 11 ? FULL : PARTIAL);
    row(PATCHES[(step / 12) % PATCH_COUNT], 24, watch(4000));
    step++;
  }
  delay(2);
}
