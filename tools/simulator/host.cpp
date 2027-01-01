// The e-ink synth on a computer: the board's own sources (build.sh's copies), with this file in place of its audio, its
// panel, its radio and its wires. One thread: simRun() renders the sound and gives every task its turn, so a second of
// the synth is 44100 frames, however fast they are asked for. simulator.js asks for them in the browser, check.js in node.
#include "board/turn.h"
#include "panel_here.cpp"   // the panel's task, whose turns are taken below
#include "board.h"
#include "k0.h"
#include "knobs.h"
#include "ensemblelink.h"
#include "matrixlink.h"
#include "midi.h"
#include "pins.h"
#include "samples.h"
#include "store.h"
#include "playlists.h"
#include "usb_midi_host.h"
#include "protocol.h"
#include "web.h"
#include <WebSocketsServer.h>
#include <emscripten.h>
#include <malloc.h>

int64_t simMicros = 1000000;
uint32_t simNow = 1000, simWrites, simOpens;
SimSerial Serial;
SimEsp ESP;
SimFS LittleFS, SD{"card"};

// ---- audio.cpp ----
Engine engine;
static const int FRAMES = 64;
static QueueHandle_t meterQueue;
static const uint32_t TAP = 8192;
static int16_t *tap, *chanTap;
static bool silentNow;
static uint16_t loudest;

static void render(int16_t *out) {
  engine.render(out, FRAMES);
  for (int i = 0; i < 2 * FRAMES; i++) loudest = max(loudest, (uint16_t)min(abs((int)out[i]), 32767));
  if (silentNow || engine.getParam(0, P_outPhones) < 0.5f) memset(out, 0, 4 * FRAMES);
#if BOARD_MONO
  for (int i = 0; i < FRAMES; i++) out[2 * i] = out[2 * i + 1] = (int16_t)(((int)out[2 * i] + out[2 * i + 1]) >> 1);
#endif
  static int since;
  if ((since += FRAMES) < AUDIO_SAMPLE_RATE / 10) return;
  since = 0;
  const Meter m{engine.takeStats(), 0};
  meterQueue->items.clear();
  xQueueSend(meterQueue, &m, 0);
}
void audioStart() { engine.init(AUDIO_SAMPLE_RATE); meterQueue = xQueueCreate(1, sizeof(Meter)); }
uint16_t audioPeak() { const uint16_t p = loudest; loudest = 0; return p; }
bool audioMeter(Meter &m) { return xQueueReceive(meterQueue, &m, 0); }
void audioSilent(bool on) { silentNow = on; }
void audioMute(bool on) { engine.setMuted(on); }
void audioStream(bool) {}
uint32_t audioStreamNow() { return 0; }
bool audioStreamRead(uint32_t &, int16_t *, uint32_t) { return false; }
int64_t audioHeardSample(int64_t micros) { return (int64_t)engine.samplesRendered() - (simMicros - micros) * AUDIO_SAMPLE_RATE / 1000000; }
void audioQuietBegin() {}
uint32_t audioQuietEnd() { return 0; }
void audioTap(bool on, int) {
  if (on && !tap) engine.setMixTap(tap = (int16_t *)calloc(TAP, 2), TAP);
  engine.tapMix(on);
}
void audioTapChannel(int) {}
void audioTapRead(int, int16_t *to, int n) {
  if (!tap) { memset(to, 0, 2 * n); return; }
  const uint32_t end = engine.mixTapCount();
  for (int i = 0; i < n; i++) to[i] = tap[(end - n + i) & (TAP - 1)];
}

// ---- what this synth does without: the wires, the links to other synths, the card ----
void usbMidiHostStart(void (*)(uint8_t, uint8_t, uint8_t)) {}
const char *usbMidiHostState() { return "Simulator"; }
bool usbMidiHostConnected() { return false; }
uint32_t usbMidiHostConnections() { return 0; }
bool usbMidiHostSend(const uint8_t *, size_t) { return false; }
bool usbMidiHostRealtime(uint8_t) { return false; }
size_t usbMidiHostReceive(uint8_t *, size_t) { return 0; }
void knobsStart() {}
void knobsLoop() {}
bool knobPresent(int) { return false; }
int knobValue(int) { return -1; }
String pinsJson() { return "{}"; }
String matrixLinkState() { return "Not in the simulator"; }
void newBuildGet() { terminalNote("Not in the simulator"); }
String newBuildVersion() { return "simulator"; }
String newBuildWifi() { return "not in the simulator"; }
void newBuildWeb(WebServer &) {}
String matrixLinkText() { return ""; }
void matrixLinkWant(bool, int, bool) {}
bool matrixLinkRead(VizData &, float &) { return false; }
void ensembleLinkLoop() {}
String ensembleLinkState() { return "Not in the simulator"; }
String ensembleLinkText() { return ""; }

namespace eink {
void Files::begin() { begun_ = true; }
bool Files::mount() { return mounted_ = SD.exists(""); }
void Files::close() {}
void Files::closeDir() {}
void Files::tick() {}
void Files::onMessage(Link &link, const uint8_t *d, int n) {
  if (n < 2) return;
  if (std::vector<uint8_t> file; d[0] == 'R' && n > 9 && d[8] <= n - 9 && mounted_) {   // read: the only request that it answers (files.h)
    const uint32_t at = d[2] | d[3] << 8 | d[4] << 16 | (uint32_t)d[5] << 24;
    std::vector<uint8_t> out = {(uint8_t)(d[0] | 0x80), d[1], FS_NOT_FOUND};
    if (read(String(std::string((const char *)d + 9, d[8]).c_str()), file, 1 << 24)) {
      const uint32_t head[2] = {(uint32_t)file.size(), at}, end = std::min<uint32_t>(file.size(), at + (d[6] | d[7] << 8));
      out[2] = FS_OK;
      out.insert(out.end(), (const uint8_t *)head, (const uint8_t *)(head + 2));
      if (at < end) out.insert(out.end(), file.begin() + at, file.begin() + end);
    }
    link.send(CH_FILES, out.data(), out.size());
    return;
  }
  const uint8_t none[3] = {(uint8_t)(d[0] | 0x80), d[1], FS_NO_CARD};
  link.send(CH_FILES, none, sizeof none);
}

// ---- the panel: what it shows, and that it takes its time ----
// On the board show() holds the panel's task until the picture is there. Here it returns at once, and simRun() leaves
// the screens alone until then.
static uint8_t onPanel[(W + 7) / 8 * H];
static uint32_t startsAt, doneBy, pictures;
static bool wasFull, instant;
static const bool *hurryUp;
static const uint32_t PARTIAL_MS = 430, FULL_MS = 4200;
const int Panel::BYTES;
void Panel::begin(void (*)()) { shown_ = onPanel; canvas.fillScreen(WHITE); }
uint32_t Panel::show(bool full, uint32_t seenAt, const bool *hurry) {
  const uint8_t *now = canvas.getBuffer();
  full |= first_ || turned();
  bool flip = flip_;
  static uint8_t upright[BYTES];
  if (shownTall_) { quarter<W, H>(now, flip, upright); now = upright; flip = false; }
  bool same = true;
  for (int i = 0; i < BYTES; i++) {
    const uint8_t b = (flip ? reversed(now[BYTES - 1 - i]) : now[i]) ^ (dark_ ? 0xFF : 0);
    same &= b == shown_[i];
    shown_[i] = b;
  }
  if (same && !full) return 0;
  shownFlip_ = flip_; shownDark_ = dark_; first_ = reshaped_ = false;
  partials_ = full ? 0 : partials_ + 1;
  const uint32_t t = millis(), takes = instant ? 0 : full ? FULL_MS : PARTIAL_MS;
  const int32_t wait = seenAt ? (int32_t)(seenAt - takes - t) : 0;
  startsAt = !full && wait > 0 && wait <= 2000 ? t + wait : t;
  hurryUp = hurry;
  waveMs_ = PARTIAL_MS;
  doneAt_ = doneBy = startsAt + takes;
  wasFull = full;
  pictures++;
  return max(doneBy - t, (uint32_t)1);
}
static bool panelBusy() {
  if (hurryUp && *hurryUp && (int32_t)(startsAt - millis()) > 0) { doneBy -= startsAt - millis(); startsAt = millis(); }
  return (int32_t)(doneBy - millis()) > 0;
}
}

// ---- the numpad: blepad.cpp in numpad.cpp ----
void numpadReport(const uint8_t *report, int n);
void numpadLink(bool on, int battery);
void blepadStart();
void fxpadStart();
void fxpadLoop();

EM_JS(void, simWsOut, (int client, const uint8_t *p, int n), { if (Module.onWs) Module.onWs(client, HEAPU8.slice(p, p + n)); });
void simWsSend(int client, const uint8_t *p, size_t n) { simWsOut(client, p, n); }

static int left;   // frames of the last render that were not asked for yet
static int16_t block[2 * FRAMES];

static void turn() {   // 1.45 ms of everything
  render(block);
  simMicros += 1000000LL * FRAMES / AUDIO_SAMPLE_RATE;
  simNow = simMicros / 1000;
  midiLoop();
  webLoop();
  fxpadLoop();
  ledLoop();
  pump();
  wallpaper.work();
  if (!eink::panelBusy()) { ui.tick(); offBeatLoop(); }
}

extern "C" {
EMSCRIPTEN_KEEPALIVE void simStart() {
  fxpadStart();
  audioStart();
  midiStart();
  files.begin();
  storeStart();
  playlistsStart();
  samplesLoad();
  webStart();
  blepadStart();
  keys.begin();
  link_.begin(term, onFrame);
  ui.begin(panel, link_, keys);
  ui.picture(&songView, 1);
  panel.begin(pump);
  wallpaper.threaded();
}
// Renders `frames` stereo frames into `out` (16 bits), everything else keeping pace. nullptr: only time passes.
EMSCRIPTEN_KEEPALIVE void simRun(int16_t *out, int frames) {
  while (frames > 0) {
    if (!left) { turn(); left = FRAMES; }
    const int n = min(left, frames);
    if (out) { memcpy(out, block + 2 * (FRAMES - left), 4 * n); out += 2 * n; }
    left -= n;
    frames -= n;
  }
}
EMSCRIPTEN_KEEPALIVE const char *simToCard(const char *song) { return storeSongToCard(song); }
EMSCRIPTEN_KEEPALIVE int simFileSize(const char *path) { int n = 0; return storeBigSend(path, [&](const uint8_t *, size_t len, size_t) { n += len; return true; }) ? n : -1; }
EMSCRIPTEN_KEEPALIVE void simReport(const uint8_t *report, int n) { numpadReport(report, n); }
EMSCRIPTEN_KEEPALIVE void simNumpad(int on, int battery) { numpadLink(on, battery); }
EMSCRIPTEN_KEEPALIVE const uint8_t *simPanel() { return eink::onPanel; }          // as the panel has it, 792 x 272, a set bit is white
EMSCRIPTEN_KEEPALIVE uint32_t simPictures() { return eink::pictures; }            // goes up with each picture
EMSCRIPTEN_KEEPALIVE int simFull() { return eink::wasFull; }                      // the last one was a full refresh
EMSCRIPTEN_KEEPALIVE int simStartsIn() { return (int)(eink::startsAt - millis()); }   // ms until it begins to show (below 0: since)
EMSCRIPTEN_KEEPALIVE int simFlipped() { return panel.flipped(); }
EMSCRIPTEN_KEEPALIVE int simTall() { return panel.isTall(); }                    // the panel stands: its left is the top
EMSCRIPTEN_KEEPALIVE void simInstant(int on) { eink::instant = on; if (on) eink::doneBy = millis(); }
EMSCRIPTEN_KEEPALIVE uint32_t simMillis() { return simNow; }
EMSCRIPTEN_KEEPALIVE uint32_t simChanges() { return simWrites; }                  // goes up when a file in data/ changes
EMSCRIPTEN_KEEPALIVE uint32_t simHeap() { return mallinfo().uordblks; }   // bytes in use: a leak shows here
EMSCRIPTEN_KEEPALIVE uint32_t simOpened() { return simOpens; }
EMSCRIPTEN_KEEPALIVE int simPlaying() { return engine.playing(); }
EMSCRIPTEN_KEEPALIVE int simRecord() { return terminalRecordOn(); }
EMSCRIPTEN_KEEPALIVE int simChannel() { return terminalChannel(); }
EMSCRIPTEN_KEEPALIVE float simParam(int ch, int id) { return engine.getParam(ch, id); }
// A page connects (1), sends (0) or leaves (-1).
EMSCRIPTEN_KEEPALIVE void simWs(int client, int what, uint8_t *p, int n) {
  if (what) WebSocketsServer::open[client] = what > 0;
  WebSocketsServer::event(client, what > 0 ? WStype_CONNECTED : what ? WStype_DISCONNECTED : WStype_BIN, p, n);
}
// A song's file: kept under that name and loaded. 0: it is not one.
EMSCRIPTEN_KEEPALIVE int simSong(const char *name, const uint8_t *data, int n) {
  if (!storeSongPut(name, data, n)) return 0;
  std::string m{(char)MSG_SONG_LOAD, 0};
  m += name;
  webTerminalMessage((uint8_t *)m.data(), m.size());
  return 1;
}
// A WAV file into a slot, from 0. "": done, or why not.
EMSCRIPTEN_KEEPALIVE const char *simSample(int slot, const char *name, const char *file, const uint8_t *data, int n) {
  uint8_t *own = (uint8_t *)malloc(n);   // samplesPutWav frees it
  memcpy(own, data, n);
  const char *why = samplesPutWav(slot, name, file, own, n);
  return why ? why : "";
}
EMSCRIPTEN_KEEPALIVE const char *simBuild() { return BUILD_ID; }
EMSCRIPTEN_KEEPALIVE int simLoudest() { return audioPeak(); }
}
