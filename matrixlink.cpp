#include "matrixlink.h"
#include "board.h"
#include "audio.h"
#include "vizsource.h"
#include "src/display/vizlink.h"
#include <WiFi.h>
#include <lwip/sockets.h>
#include <freertos/idf_additions.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <new>

template <class T> static T *make() { return new (heap_caps_calloc(1, sizeof(T), MALLOC_CAP_SPIRAM)) T(); }

static int openSocket() {
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s < 0) return s;
  sockaddr_in me = {};
  me.sin_family = AF_INET;
  me.sin_port = htons(vizlink::PORT);
  const int yes = 1;
  setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
  if (bind(s, (sockaddr *)&me, sizeof me) < 0) { close(s); return -1; }
  return s;
}
// Waits up to ms for a message; its length, or 0.
static size_t hear(int s, uint8_t *buf, sockaddr_in &from, int ms) {
  const timeval wait = {ms / 1000, (ms % 1000) * 1000};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
  socklen_t size = sizeof from;
  const int n = recvfrom(s, buf, vizlink::MOST, 0, (sockaddr *)&from, &size);
  return n > 0 ? n : 0;
}
static bool tell(int s, const uint8_t *m, size_t len, const sockaddr_in &to) { return sendto(s, m, len, MSG_DONTWAIT, (const sockaddr *)&to, sizeof to) == (int)len; }
static bool on() { return engine.getParam(0, P_linkOn) >= 0.5f; }
static String addressText(uint32_t a) { return IPAddress(a).toString(); }

static volatile bool stackOutside;
static void startTask(TaskFunction_t run, int priority, int core) {   // the stack in PSRAM where that is allowed: internal RAM is for Wi-Fi
  if (xTaskCreatePinnedToCoreWithCaps(run, "link", 4096, nullptr, priority, nullptr, core, MALLOC_CAP_SPIRAM) != pdPASS)
    xTaskCreatePinnedToCore(run, "link", 4096, nullptr, priority, nullptr, core);
}

#if BOARD_PANEL
// ---- the sending end ----
static const int FPS = 40;
static const uint32_t ASKED_MS = 5000;   // it stops this long after the last call from the matrix synth
static volatile uint32_t sent, failed, workUs, client;

static void sendTask(void *) {
  Analyzer *analyzer = make<Analyzer>();
  stackOutside = esp_ptr_external_ram(&analyzer);
  VizData *d = make<VizData>();
  int16_t *samples = (int16_t *)heap_caps_calloc(Analyzer::FFT_N, 2, MALLOC_CAP_SPIRAM);
  uint8_t msg[vizlink::MOST], gridSent[sizeof d->grid];
  vizlink::Hello want = {-1, false};
  sockaddr_in to = {}, from;
  uint32_t asked = 0, gridAt = 0, seen = 0;
  uint16_t number = 0;
  int s;
  while ((s = openSocket()) < 0) vTaskDelay(pdMS_TO_TICKS(2000));
  TickType_t next = xTaskGetTickCount();
  for (;;) {
    // Nobody asks: only listen. Else look without waiting, once a frame.
    const size_t n = hear(s, msg, from, client ? 1 : 1000);
    vizlink::Hello h;
    if (n && on() && vizlink::readHello(msg, n, h)) {
      if (!client) {
        audioTap(true, TAP_LINK);
        seen = engine.noteCount();
        gridAt = 0;
        next = xTaskGetTickCount();
      }
      if (h.grid && !want.grid) gridAt = 0;
      want = h;
      to = from;
      client = from.sin_addr.s_addr;
      asked = millis();
      engine.tapChannel(want.source);
    }
    if (!client) continue;
    if (millis() - asked > ASKED_MS || !on()) {
      client = 0;
      engine.tapChannel(-1);
      audioTap(false, TAP_LINK);
      continue;
    }
    const int64_t t = esp_timer_get_time();
    audioTapRead(want.source, samples, Analyzer::FFT_N);
    analyzer->update(*d, samples, AUDIO_SAMPLE_RATE);
    vizNotes(*d, want.source, seen);
    engine.channelPeaks(d->chLevel);
    Engine::SeqClock clock;
    vizClock(*d, clock);
    d->playStep = -1;
    if (want.grid) {
      vizGrid(*d, want.source, clock);
      if (!gridAt || millis() - gridAt > 1000 || memcmp(gridSent, d->grid, sizeof gridSent)) {   // again every second: one can get lost
        gridAt = millis() | 1;
        memcpy(gridSent, d->grid, sizeof gridSent);
        tell(s, msg, vizlink::packGrid(msg, *d), to);
      }
    }
    const float tempo = paramReal(P_tempo, engine.getParam(0, P_tempo));
    if (tell(s, msg, vizlink::packFrame(msg, ++number, *d, tempo), to)) sent = sent + 1; else failed = failed + 1;
    workUs = workUs + ((int32_t)(esp_timer_get_time() - t) - (int32_t)workUs) / 16;
    if ((int32_t)(xTaskGetTickCount() - next) > 100) next = xTaskGetTickCount();   // held up: from now
    vTaskDelayUntil(&next, pdMS_TO_TICKS(1000 / FPS));
  }
}

void matrixLinkStart() { startTask(sendTask, 2, 0); }   // above the panel, which can take long; below all that makes sound
String matrixLinkState() { return !on() ? "Off" : client ? "Host: the matrix synth is connected" : "Host: looking for the matrix synth"; }
String matrixLinkText() {
  return matrixLinkState() + "\n" + (client ? addressText(client) + ", " : String()) + String((uint32_t)sent) + " frames sent, " + String((uint32_t)failed) +
         " failed, " + String((uint32_t)workUs) + " us of work a frame, stack in " + (stackOutside ? "PSRAM" : "internal RAM") + "\n";
}
void matrixLinkWant(bool, int, bool) {}
bool matrixLinkRead(VizData &, float &) { return false; }

#else
// ---- the receiving end ----
static vizlink::Receiver *receiver;
static SemaphoreHandle_t lock;
static volatile bool wantOn, wantGrid;
static volatile int wantSource = -1;
static volatile uint32_t server;

static void receiveTask(void *) {
  uint8_t msg[vizlink::MOST];
  sockaddr_in from;
  uint32_t called = 0;
  int source = -1;
  bool grid = false;
  int s;
  while ((s = openSocket()) < 0) vTaskDelay(pdMS_TO_TICKS(2000));
  for (;;) {
    const size_t n = hear(s, msg, from, 100);
    if (n) {
      xSemaphoreTake(lock, portMAX_DELAY);
      if (receiver->take(msg, n, esp_timer_get_time())) server = from.sin_addr.s_addr;
      xSemaphoreGive(lock);
    }
    if (!wantOn || WiFi.status() != WL_CONNECTED) continue;
    const bool changed = source != wantSource || grid != wantGrid;
    if (!changed && called && millis() - called < 2000) continue;
    called = millis() | 1;
    source = wantSource;
    grid = wantGrid;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!receiver->fresh(esp_timer_get_time())) server = 0;
    xSemaphoreGive(lock);
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(vizlink::PORT);
    to.sin_addr.s_addr = server ? (uint32_t)server : INADDR_BROADCAST;   // not found yet: to everybody
    tell(s, msg, vizlink::packHello(msg, {(int8_t)source, grid}), to);
  }
}

void matrixLinkStart() {
  receiver = make<vizlink::Receiver>();
  SemaphoreHandle_t m = xSemaphoreCreateMutex();
  startTask([](void *me) { while (!lock) vTaskDelay(1); receiveTask(me); }, 2, 0);
  lock = m;
}
void matrixLinkWant(bool on, int source, bool grid) { wantSource = source; wantGrid = grid; wantOn = on; }
bool matrixLinkRead(VizData &d, float &tempo) {
  if (!lock) return false;   // Wi-Fi is not up yet
  xSemaphoreTake(lock, portMAX_DELAY);
  const int64_t now = esp_timer_get_time();
  const bool fresh = receiver->fresh(now);
  if (fresh) { receiver->read(d, now); tempo = receiver->tempo; }
  xSemaphoreGive(lock);
  return fresh;
}
String matrixLinkState() {
  if (!on()) return "Off";
  if (!lock) return "Starting";
  xSemaphoreTake(lock, portMAX_DELAY);
  const bool fresh = receiver->fresh(esp_timer_get_time());
  xSemaphoreGive(lock);
  return fresh ? "Listener: showing the e-ink synth" : wantOn ? "Listener: looking for the e-ink synth" : "Listener: the matrix is off";
}
String matrixLinkText() {
  const String state = matrixLinkState();
  if (!lock) return state + "\n";
  xSemaphoreTake(lock, portMAX_DELAY);
  const uint32_t frames = receiver->frames, lost = receiver->lost;
  xSemaphoreGive(lock);
  return state + "\n" + (server ? addressText(server) + ", " : String()) + String(frames) + " frames came, " + String(lost) + " lost\n";
}
#endif
