#include "ensemblelink.h"
#include "board.h"
#include "audio.h"
#include "store.h"
#include "src/engine/ensemble.h"
#include "src/engine/platform.h"
#include "linksocket.h"
#include <WiFi.h>
#include <freertos/idf_additions.h>
#include <esp_heap_caps.h>

static bool on() { return engine.getParam(0, P_ensOn) >= 0.5f; }
static ensemble::Clock clockNow() {
  const int64_t us = esp_timer_get_time();
  return {us, audioHeardSample(us), (float)AUDIO_SAMPLE_RATE};
}
static volatile uint32_t other;   // the other synth's address; 0: none
static volatile uint32_t failed, workUs;

#if BOARD_PANEL
static ensemble::Host host;
#else
static ensemble::Guest guest;
#endif

static void linkTask(void *) {
  static auto &msg = engineBig<uint8_t[ensemble::MOST]>();   // internal RAM is for Wi-Fi
  sockaddr_in from, to = {};
  to.sin_family = AF_INET;
  to.sin_port = htons(ensemble::PORT);
  int s;
  while ((s = openSocket(ensemble::PORT)) < 0) vTaskDelay(pdMS_TO_TICKS(2000));
#if BOARD_PANEL
  host.init(engine);
#else
  guest.init(engine, esp_random() | 1);
#endif
  uint32_t next = millis();
  for (;;) {
    // Alone it only listens; together it does its work every 5 ms, whatever comes in between.
    const int left = other ? (int)(next - millis()) : on() ? 200 : 1000;
    const size_t n = left > 0 ? hear(s, msg, sizeof msg, from, left) : 0;
    const ensemble::Clock c = clockNow();
#if BOARD_PANEL
    host.on(on(), esp_random());
    if (n && host.hear(msg, n, c.us, esp_random())) to.sin_addr.s_addr = from.sin_addr.s_addr;
#else
    guest.on(on());
    if (n) {
      if (!guest.host()) storeHold(true);      // before the first of the host's settings
      if (guest.hear(msg, n, c)) to.sin_addr.s_addr = other = from.sin_addr.s_addr;
    }
#endif
    if (left > 0 && n) continue;
    next = millis() + 5;
#if BOARD_PANEL
    host.work(c.us, c);
    const size_t len = host.send(msg, c.us);
    other = host.guest() ? to.sin_addr.s_addr : 0;
#else
    guest.work(c.us);
    if (!guest.host()) { storeHold(false); other = 0; }
    const size_t len = WiFi.status() == WL_CONNECTED ? guest.send(msg, c.us) : 0;
    if (!other && len && msg[3] == 1) to.sin_addr.s_addr = INADDR_BROADCAST;   // not found yet: to everybody
#endif
    if (len && !tell(s, msg, len, to)) failed = failed + 1;
    workUs = workUs + ((int32_t)(esp_timer_get_time() - c.us) - (int32_t)workUs) / 16;
  }
}

// Nothing is made until Ensemble is switched on: the task and its socket take internal RAM, the tight spot.
void ensembleLinkLoop() {
  static bool made;
  if (made || !on()) return;
  made = true;               // above the picture's link: notes have to be on time
  if (xTaskCreatePinnedToCoreWithCaps(linkTask, "ensemble", 4096, nullptr, 3, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS)
    xTaskCreatePinnedToCore(linkTask, "ensemble", 4096, nullptr, 3, nullptr, 0);
}

#if BOARD_PANEL
String ensembleLinkState() {
  if (!on()) return "Off";
  if (!host.guest()) return host.otherVersion(esp_timer_get_time()) ? "The second synth needs the same firmware" : "Looking for the second synth";
  String plays, stays;
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {
    if (engine.getParam(ch, P_ensCh) < 0.5f) continue;
    String &list = ensemble::canGo(engine, ch) ? plays : stays;
    list += (list.length() ? ", " : "") + String(ch + 1);
  }
  String text = plays.length() ? "Second synth plays " + plays : stays.length() ? String("Second synth is there") : String("Second synth is there: pick its channels");
  if (stays.length()) text += " (" + stays + " needs samples: stays here)";
  return text;
}
String ensembleLinkText() {
  return "Ensemble: " + ensembleLinkState() + "\n" + (other ? IPAddress(other).toString() + ", " : String()) + "channels now " + String(host.channels(), BIN) + ", sent again " +
         String(host.resent) + ", failed " + String((uint32_t)failed) + ", " + String((uint32_t)workUs) + " us of work each 5 ms\n";
}
#else
String ensembleLinkState() { return !on() ? "Off" : guest.host() ? "Playing with the e-ink synth" : "Looking for the e-ink synth"; }
String ensembleLinkText() {
  return "Ensemble: " + ensembleLinkState() + "\n" + (other ? IPAddress(other).toString() + ", " : String()) + String(guest.taken) + " items came, " + String(guest.late) +
         " notes late, failed " + String((uint32_t)failed) + ", " + String((uint32_t)workUs) + " us of work each 5 ms\n";
}
#endif
