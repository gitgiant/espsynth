// eink/apps/terminal as a task on core 0, below everything that makes sound (the voices' helper,
// Wi-Fi), so the screen slows down sooner than the sound breaks. Also stands in for led.cpp and
// display.cpp: the synth board's LED (GPIO 48) is the panel's BUSY line here, and there are no
// displays. Prints a line of figures over serial every 5 seconds.
#include "panel_here.h"
#include <eink.h>
#include <freertos/stream_buffer.h>
#include <freertos/idf_additions.h>
#include "audio.h"
#include "spectro.h"
#include "wallpaper.h"
#include "songview.h"
#include "display.h"
#include "led.h"
#include "terminal.h"
#include "src/engine/platform.h"
#include <Preferences.h>

// One end of the link. One task reads and one writes each buffer, as a stream buffer needs.
class Pipe : public Stream {
 public:
  StreamBufferHandle_t in = nullptr, out = nullptr;
  uint32_t lost = 0;
  int available() override { return n_ - at_ + (int)xStreamBufferBytesAvailable(in); }
  int read() override { return fill() ? buf_[at_++] : -1; }
  int peek() override { return fill() ? buf_[at_] : -1; }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *p, size_t n) override {   // waits up to 0.2 s for room; the CRC catches a cut frame
    const size_t did = xStreamBufferSend(out, p, n, pdMS_TO_TICKS(200));
    lost += n - did;
    return did;
  }
 private:
  uint8_t buf_[256];
  int at_ = 0, n_ = 0;
  bool fill() {
    if (at_ < n_) return true;
    at_ = 0;
    n_ = xStreamBufferReceive(in, buf_, sizeof buf_, 0);
    return n_ > 0;
  }
};

static Pipe host, term;
static eink::Panel panel;
static eink::Keys keys;
static eink::Link &link_ = *new (engineBigAlloc(sizeof(eink::Link))) eink::Link();   // its buffers: internal RAM is for Wi-Fi
static eink::Ui ui;
static eink::Files files;
static volatile uint32_t sliceTop, slices;   // the visualizer: the longest time a slice took (us), how many there were

static void onFrame(uint8_t channel, const uint8_t *data, int len) {
  if (channel == eink::CH_FILES) files.onMessage(link_, data, len);
  else if (channel == eink::CH_UI) ui.onMessage(data, len);
}
static Spectro spectro;
static Wallpaper wallpaper;
static SongView songView;
void panelSong(const SongLook &look) { songView.show(look); }
void panelFx(const FxLook *look) { songView.show(look); }
void panelChords(const ChordLook &look) { songView.show(look); }
void panelSound(const SoundLook &look) { songView.show(look); }
void panelSlices(const SliceLook *look) { songView.show(look); }
void panelTouched() { wallpaper.touch(); }
static volatile int visual;
static volatile bool beats;            // from the synth's meter, 10 times a second: does it play, how far it has come and when
static volatile uint32_t beatTicks, beatAt;
static const int TIMING_STEP = 25, OUTPUT_MS = 12;   // the sound is heard this much after the engine makes it (audio.cpp's buffers)
static volatile int timing = TIMING_MOST / 2;
static float tickMs() {
  const ParamInfo &p = PARAM_INFO[P_tempo];
  return 60000 / ((p.lo + (p.hi - p.lo) * engine.getParam(0, P_tempo)) * Song::TPQ);
}
static void beatLoop() {            // tells the wallpaper where the music is, as it is heard; it sees to it that its steps are seen on the beat
  const float tick = tickMs();
  const int late = (int)(millis() - beatAt) - OUTPUT_MS + (timing - TIMING_MOST / 2) * TIMING_STEP;
  wallpaper.beat(Song::BAR * tick, beats ? max(0.0f, (beatTicks + late / tick) / Song::BAR) : -1);
}
static TaskHandle_t panelTask_;
static volatile int offBeat;         // the last step of a wallpaper: how long after its beat (a half bar) it was seen, ms (before it: negative)
static void offBeatLoop() {
  static uint32_t steps;
  if (wallpaper.steps() == steps) return;
  steps = wallpaper.steps();
  if (!beats) return;
  const float tick = tickMs(), half = Song::BAR / 2;
  float past = fmodf(beatTicks + ((int)(panel.doneAt() - beatAt) - OUTPUT_MS) / tick, half);
  if (past < 0) past += half;
  offBeat = lroundf((past > half / 2 ? past - half : past) * tick);
}
static void visualLoop() {           // also while the panel refreshes, so that no sound is missed
  static uint32_t last;
  static int16_t *samples;
  if (visual >= VISUAL_WALL) beatLoop();
  if (!visual || (visual >= VISUAL_WALL && !wallpaper.hears()) || !ui.pictureShown() || millis() - last < Spectro::SLICE_MS) return;
  last = millis();
  if (!samples && !(samples = (int16_t *)engineBigAlloc(2 * Spectro::HEARD))) return;
  audioTapRead(-1, samples, Spectro::HEARD);
  const int64_t t = esp_timer_get_time();
  spectro.slice(samples, AUDIO_SAMPLE_RATE);
  if (visual >= VISUAL_WALL) wallpaper.sound(spectro.newest());
  slices = slices + 1;
  sliceTop = max((uint32_t)sliceTop, (uint32_t)(esp_timer_get_time() - t));
}
static void pump() {
  link_.poll();
  visualLoop();
  eink::KeyEvent e;
  while (keys.poll(e)) ui.onKey(e);
  vTaskDelay(1);   // called again and again while the panel refreshes: must give the core away
}
static void artTask(void *) { for (;;) { wallpaper.work(); vTaskDelay(pdMS_TO_TICKS(5)); } }   // draws the wallpaper's next picture, below all else
static void panelTask(void *) {
  keys.begin();
  files.begin();
  link_.begin(term, onFrame);
  ui.begin(panel, link_, keys);
  ui.picture(&songView, 1);
  panel.begin(pump);
  for (;;) { pump(); ui.tick(); offBeatLoop(); files.tick(); }
}

// ---- how it looks ("Flip screen", "Dark mode", "Trails" and "Visualizer" in the menu) ----
static bool flipSaved = true;   // turned unless the user says otherwise: the case has the USB-C at the top
static bool darkSaved = true;   // white on black unless the user says otherwise
static bool trailsSaved;
static bool tallSaved;          // sideways, until the upright case is there
static int visualSaved, timingSaved = TIMING_MOST / 2;
static uint32_t lookAt, soundAt;
static void setFlip(bool on) { panel.flip(on); keys.flip(on); }
bool panelFlipped() { return panel.flipped(); }
void panelFlip(bool on) { setFlip(on); lookAt = millis(); }
bool panelTall() { return panel.isTall(); }
void panelSetTall(bool on) { panel.tall(on); lookAt = millis(); }
bool panelDark() { return panel.isDark(); }
void panelSetDark(bool on) { panel.dark(on); lookAt = millis(); }
bool panelTrails() { return ui.trails(); }
void panelSetTrails(bool on) { ui.trails(on); lookAt = millis(); }
int panelVisual() { return visual; }
static void setVisual(int v) {
  if (v && (!spectro.begin() || !wallpaper.begin())) v = VISUAL_OFF;
  if (v >= VISUAL_WALL) wallpaper.scene((Wallpaper::Scene)(v - VISUAL_WALL));
  ui.picture(v >= VISUAL_WALL ? (eink::Picture *)&wallpaper : &spectro);
  audioTap(v && (v < VISUAL_WALL || wallpaper.hears()));
  visual = v;
}
void panelSetVisual(int v) { setVisual(v); lookAt = millis(); }
int panelTiming() { return timing; }
void panelSetTiming(int v) { timing = v; lookAt = millis(); }
String panelTimingText(int v) {
  const int ms = (v - TIMING_MOST / 2) * TIMING_STEP;
  return !ms ? String("On the beat") : String(abs(ms)) + (ms > 0 ? " ms earlier" : " ms later");
}
static void lookLoop() {   // written as store.cpp writes: 3 s after the change, and only after 3 s of silence
  const uint32_t now = millis();
  if (!engine.quiet() || engine.playing()) soundAt = now;
  const bool flip = panel.flipped(), dark = panel.isDark(), trails = ui.trails(), tall = panel.isTall();
  const int vis = visual, early = timing;
  if ((flip == flipSaved && dark == darkSaved && trails == trailsSaved && tall == tallSaved && vis == visualSaved && early == timingSaved) || now - lookAt < 3000 || now - soundAt < 3000) return;
  Preferences p;
  if (p.begin("panel", false)) {
    if (flip != flipSaved) p.putBool("flip", flip);
    if (dark != darkSaved) p.putBool("dark", dark);
    if (trails != trailsSaved) p.putBool("trails", trails);
    if (tall != tallSaved) p.putBool("tall", tall);
    if (vis != visualSaved) p.putUChar("visual", vis);
    if (early != timingSaved) p.putUChar("timing", early);
  }
  p.end();
  flipSaved = flip;
  darkSaved = dark;
  trailsSaved = trails;
  tallSaved = tall;
  visualSaved = vis;
  timingSaved = early;
}

Stream &panelHereStart() {
  Preferences p;
  if (p.begin("panel", true)) {
    flipSaved = p.getBool("flip", true);
    darkSaved = p.getBool("dark", true);
    trailsSaved = p.getBool("trails", false);
    tallSaved = p.getBool("tall", false);
    visualSaved = p.getUChar("visual", VISUAL_OFF) % VISUALS;
    timing = timingSaved = min((int)p.getUChar("timing", TIMING_MOST / 2), TIMING_MOST);
  }
  p.end();
  setFlip(flipSaved);
  panel.dark(darkSaved);
  panel.tall(tallSaved);
  ui.trails(trailsSaved);
  setVisual(visualSaved);
  host.in = term.out = xStreamBufferCreateWithCaps(8192, 1, MALLOC_CAP_SPIRAM);
  host.out = term.in = xStreamBufferCreateWithCaps(32768, 1, MALLOC_CAP_SPIRAM);   // the whole menu tree comes at once
  xTaskCreatePinnedToCore(panelTask, "panel", 8192, nullptr, 1, &panelTask_, 0);
  if (xTaskCreatePinnedToCoreWithCaps(artTask, "art", 6144, nullptr, 0, nullptr, 0, MALLOC_CAP_SPIRAM) == pdPASS) wallpaper.threaded();   // its stack is not in internal RAM
  return host;
}

// ---- tests over serial (watch.py; bytes MIDI does not use, passed on by build.sh's line in midi.cpp) ----
static volatile bool stir, shoot;
void panelTest(uint8_t b) { if (b == 0xF9) stir = !stir; else if (b == 0xFD) shoot = true; }
static void tests() {               // from loop()
  static uint32_t last;
  static int n;
  if (stir && millis() - last > 300) {   // about as fast as the panel can follow: it is never at rest
    last = millis();
    terminalKey(n % 40 == 0 ? "menu" : n % 40 == 39 ? "back" : n % 40 < 20 ? "down" : "up");
    n++;
  }
  if (shoot) {                      // the picture, a row of hex a line
    shoot = false;
    const int w = panel.canvas.width() / 8;
    for (int y = 0; y < panel.canvas.height(); y++) {
      char line[2 * w + 1];
      for (int x = 0; x < w; x++) sprintf(line + 2 * x, "%02x", panel.canvas.getBuffer()[y * w + x]);
      Serial.printf("SHOT %d %s\n", y, line);
    }
  }
}

// ---- figures ----
static Meter meter;
static float cpuTop, secondTop, peakTop, cpuNow;
void panelMeter(const Meter &m) {   // from web.cpp's sendMeter (a line build.sh adds to its copy)
  meter = m;
  beats = m.stats.playing; beatTicks = m.stats.playTicks; beatAt = millis();
  cpuNow += (m.stats.cpu - cpuNow) * 0.1f;
  cpuTop = max(cpuTop, m.stats.cpu); secondTop = max(secondTop, m.stats.second); peakTop = max(peakTop, m.stats.peak);
}
void panelLoad(int &cpu, uint32_t &dropouts) { cpu = lroundf(cpuNow * 100); dropouts = meter.dropouts; }
void ledLoop() {                    // called from loop()
  static uint32_t last, i0, i1;
  static int64_t from;
  tests();
  lookLoop();
  if (millis() - last < 5000) return;
  last = millis();
  const uint32_t a = ulTaskGetIdleRunTimeCounterForCore(0), b = ulTaskGetIdleRunTimeCounterForCore(1);
  const int64_t now = esp_timer_get_time();
  const float span = now - from;
  if (from) Serial.printf("FIG voices %d audio %.0f helper %.0f block %.0f core0 %.0f core1 %.0f late %lu ram %u low %u block %u psram %u slice %lu us lost %lu/%lu\n",
                meter.stats.voices, cpuTop * 100, secondTop * 100, peakTop * 100, 100 - (uint32_t)(a - i0) / span * 100, 100 - (uint32_t)(b - i1) / span * 100,
                (unsigned long)meter.dropouts, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned long)sliceTop, (unsigned long)host.lost, (unsigned long)term.lost);
  from = now; i0 = a; i1 = b;
  cpuTop = secondTop = peakTop = 0;
  sliceTop = 0;
}

String panelVisualJson() {          // /visual on the web
  return "{\"visual\":" + String(visual) + ",\"slices\":" + String((uint32_t)slices) + ",\"slice_us\":" + String((uint32_t)sliceTop) +
         ",\"refresh_ms\":" + String(ui.refreshMs()) + ",\"draw_ms\":" + String(ui.drawMs()) + ",\"send_ms\":" + String(panel.sendMs()) + ",\"wave_ms\":" + String(panel.waveMs()) + ",\"art_ms\":" + String(wallpaper.artMs()) + ",\"steps\":" + String(wallpaper.steps()) + ",\"stack_left\":" + String(panelTask_ ? (int)uxTaskGetStackHighWaterMark(panelTask_) : 0) + ",\"off_beat_ms\":" + String((int)offBeat) + ",\"refreshes\":" + String(panel.partials()) + ",\"dropouts\":" + String((uint32_t)meter.dropouts) + ",\"cpu\":" + String(lroundf(cpuNow * 100)) + "}";
}

void displayStart() {}
String displayStateText() { return "Not on this board"; }
String displayOledStateText() { return "Not on this board"; }
String displaySegStateText() { return "Not on this board"; }
void displayOledDemo() {}
void displayOledKhz(int) {}
void displayOledFps(int) {}
