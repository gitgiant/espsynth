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
    // In PSRAM (about 14 KB, and the newer effects' buffers): internal RAM is for Wi-Fi.
    analyzer = new (heap_caps_malloc(sizeof(Analyzer), MALLOC_CAP_SPIRAM)) Analyzer();
    d = (VizData *)heap_caps_calloc(1, sizeof(VizData), MALLOC_CAP_SPIRAM);
    samples = (int16_t *)heap_caps_calloc(Analyzer::FFT_N, 2, MALLOC_CAP_SPIRAM);
    old = make<Canvas>();
    Effect *more[] = {make<Steps>(), make<Meters>(), make<Waterfall>(), make<Orbit>(), make<Fire>(),
                      make<Plasma>(), make<Ripples>(), make<Fireworks>(), make<Life>()};
    for (int i = 0; i < 9; i++) EFFECTS[9 + i] = more[i];
    peek = make<Peek>();
  }

  void tick(int64_t nowUs) override {
    static const int FPS[] = {15, 30, 60};
    const int fps = FPS[(int)param(P_dspMatrixFps) % 3];
    const int shades = (int)param(P_dspMatrixShades) % 4;
    static const int STEPS[] = {0, 3, 7, 8};   // sub-frames a cycle: 4 or 8 shades with off; Smooth ticks too
    const int steps = STEPS[shades];
    const bool smooth = shades == 3;
    const bool turned = param(P_dspMatrixTurn) >= 0.5f;
    const Max7219::Layout layout = {!turned, turned, turned};   // this module's chip nearest DIN is on the right
    c.grey = steps != 0;
    if (nowUs < nextFrame) {   // no new frame: with shades, the next sub-frame of this one
      if (steps && lit) {
        chip.show(c, layout, sub = (sub + 1) % steps, steps, smooth);
        busyUs += esp_timer_get_time() - nowUs;
      }
      account(nowUs);
      return;
    }
    nextFrame += 1000000 / fps;
    if (nowUs - nextFrame > 100000) nextFrame = nowUs + 1000000 / fps;   // fell behind: from now
    const float dt = last ? (nowUs - last) / 1e6f : 0;
    last = nowUs;
    const int mode = shuffled((int)param(P_dspMatrix) % MODES, nowUs);
    if (mode == 0 && !text.active()) { if (lit) { chip.power(false); lit = false; } audioTapChannel(-1); notesSeen = engine.noteCount(); shownMode = 0; account(nowUs); return; }
    if (!lit) { chip.power(true); lit = true; }

    // What it shows: the mix, or one channel.
    const int source = (int)param(P_dspMatrixSource) - 1;
    if (source >= 0) audioTapChannel(source);
    audioTapRead(source, samples, Analyzer::FFT_N);
    analyzer->update(*d, samples, AUDIO_SAMPLE_RATE);
    readNotes(source);
    engine.channelPeaks(d->chLevel);
    Engine::SeqClock clock;
    engine.seqClock(clock);
    d->playing = clock.on;
    d->beat = clock.on ? (float)((double)clock.total / 4294967296.0 / Song::TPQ) : 0;
    if (mode == STEPS_MODE || shownMode == STEPS_MODE) fillGrid(source, clock);
    // A new tempo is shown for a moment.
    const int bpm = (int)(param(P_tempo) + 0.5f);
    if (shownBpm && bpm != shownBpm) { char t[8]; snprintf(t, sizeof t, "%d", bpm); popup.show(t, 1.5f); }
    shownBpm = bpm;
    watchParams(source, param(P_dspMatrixPeek) >= 0.5f);

    const uint32_t now = (uint32_t)(nowUs / 1000);
    if (d->sound || lastSound == 0) lastSound = now;
    static const uint32_t IDLE_MS[] = {0, 30000, 60000, 300000};
    const uint32_t idleAfter = IDLE_MS[(int)param(P_dspMatrixIdle) & 3];
    const bool idle = idleAfter && now - lastSound > idleAfter && !text.active();

    // A change of mode fades from the old one over half a second (both drawn meanwhile).
    if (mode != shownMode) {
      if (shownMode > 0 && mode) { fadeFrom = shownMode; fade = 0; }   // -1: nothing shown yet
      shownMode = mode;
    }
    c.clear();
    if (text.active()) text.draw(c, dt);
    else if (idle) idler.draw(c, *d, dt);
    else {
      if (Effect *e = EFFECTS[mode]) e->draw(c, *d, dt);
      if (fade < 1) {
        fade += dt / 0.5f;
        old->clear();
        old->grey = c.grey;
        if (Effect *e = EFFECTS[fadeFrom]) e->draw(*old, *d, dt);
        if (fade < 1) c.blend(*old, 1 - fade);
      }
      if (peek->active()) peek->draw(c, dt);
      popup.draw(c, dt);
    }

    // Brightness: the setting, each block's share (an effect may light some blocks more), the pulse.
    const int pulse = (int)param(P_dspMatrixPulse) % 3;
    if (pulse == 1 && newBeat()) beatGlow = 1;
    if (pulse == 2 && d->level - slow > 0.12f) beatGlow = 1;
    slow += (d->level - slow) * (1 - expf(-dt / 0.3f));
    beatGlow *= expf(-dt / 0.15f);
    const float light = param(P_dspMatrixLight) * 15 * (pulse ? 0.25f + 0.75f * beatGlow : 1);
    uint8_t want[Canvas::BLOCKS];
    for (int b = 0; b < Canvas::BLOCKS; b++) want[b] = idle ? 0 : (uint8_t)(light * c.block[b] / 255 + 0.5f);   // the idle dot at the dimmest
    if (memcmp(want, shownLight, 4)) { chip.brightness(want, layout); memcpy(shownLight, want, 4); }

    chip.show(c, layout, sub = steps ? (sub + 1) % steps : 0, steps, smooth);
    const int64_t tookUs = esp_timer_get_time() - nowUs;
    busyUs += tookUs;
    frameMs += (tookUs / 1000.0f - frameMs) * 0.05f;
    account(nowUs);
  }

  String state() override {
    static const char *const NAMES[MODES] = {"Off", "Spectrum", "Scope", "Cubes", "Stars", "Terrain", "Balls", "Rain", "Sweep",
                                             "Steps", "Meters", "Waterfall", "Orbit", "Fire", "Plasma", "Ripples", "Fireworks", "Life"};
    static const char *const FPS[] = {"15", "30", "60"};
    static const char *const SHADES[] = {"", ", 4 shades", ", 8 shades", ", smooth shades"};
    const int picked = (int)param(P_dspMatrix) % MODES, mode = tourMode ? tourMode : picked, source = (int)param(P_dspMatrixSource);
    if (!mode) return "Off";
    return String("On: ") + NAMES[mode] + (tourMode ? " (shuffle)" : "") + " of " + (source ? "channel " + String(source) : String("the mix")) + ", " +
           FPS[(int)param(P_dspMatrixFps) % 3] + " fps" + SHADES[(int)param(P_dspMatrixShades) % 4] + ", " +
           String(frameMs, 1) + " ms a frame, " + String(busyPct, 1) + "% of a core";
  }
  void scroll(const char *t) override { text.start(t, c.w); }

private:
  template <class T> static T *make() { return new (heap_caps_malloc(sizeof(T), MALLOC_CAP_SPIRAM)) T(); }

  Max7219 chip;
  Canvas c{32, 8};
  Canvas *old = nullptr;   // the mode faded out of, drawn here while it fades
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
  static const int MODES = 18, STEPS_MODE = 9;   // the Mode parameter's choices, in its order
  Effect *EFFECTS[MODES] = {nullptr, &spectrum, &scope, &cubes, &stars, &terrain, &balls, &rain, &sweep};   // the rest made in begin()
  Popup popup;
  Peek *peek = nullptr;
  int shownBpm = 0, shownMode = -1, fadeFrom = 0;
  float fade = 1, beatGlow = 0, slow = 0, lastBeat = -1;
  uint32_t notesSeen = 0;

  bool newBeat() {
    const bool hit = d->playing && lastBeat >= 0 && floorf(d->beat) != floorf(lastBeat);
    lastBeat = d->playing ? d->beat : -1;
    return hit;
  }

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

  // Steps: the notes in the 32 steps around where the sequencer plays (stopped: the start of its
  // pattern). A pattern of one bar fills the width in 32nd notes; longer ones and songs show two
  // bars of 16ths at a time. Read from the audio thread's buffers: an edit made while this reads
  // can show wrong for a frame, nothing worse (the buffers stay allocated).
  void fillGrid(int source, const Engine::SeqClock &k) {
    memset(d->grid, 0, sizeof d->grid);
    const uint32_t pos = k.on ? (uint32_t)(k.pos >> 32) : 0;
    int stepT = Song::TPQ / 4;
    uint32_t win = 0;
    // Each note in the window, by channel or key; two passes when rows are keys (find the range).
    int lo = 127, hi = 0;
    for (int pass = source >= 0 ? 0 : 1; pass < 2; pass++) {
      auto mark = [&](uint32_t t, const SeqNote &n) {
        if (source >= 0 && n.ch != source) return;
        if (pass == 0) { if (n.key < lo) lo = n.key; if (n.key > hi) hi = n.key; return; }
        int row = n.ch;
        if (source >= 0) {
          const int span = hi - lo;
          row = span > 7 ? 7 - (n.key - lo) * 7 / span : 7 - (n.key - lo) - (7 - span) / 2;
        }
        if (row < 0 || row > 7) return;
        const int s0 = (int)(t - win) / stepT, s1 = (int)(t - win + n.len - 1) / stepT;
        for (int s = s0 + 1; s <= s1 && s < VizData::GRID_W; s++) if (!d->grid[row][s]) d->grid[row][s] = 1;
        const int v = n.flags & NOTE_MUTED ? 1 : 2 + n.vel * 2;
        if (s0 >= 0 && s0 < VizData::GRID_W) d->grid[row][s0] = v > 255 ? 255 : v;
      };
      if (!k.on || !k.song) {
        const Song::Buf *b = engine.song.live(k.pat < Song::PATTERNS ? k.pat : 0);
        if (!b->len) return;
        if (b->len <= Song::BAR) stepT = Song::BAR / 32;
        const uint32_t winLen = stepT * 32;
        win = pos % b->len / winLen * winLen;
        for (int i = 0; i < b->count; i++) {
          const SeqNote &n = b->notes[i];
          if (n.start >= win && n.start < win + winLen && n.start < b->len) mark(n.start, n);
        }
      } else {
        const uint32_t winLen = stepT * 32;
        win = pos / winLen * winLen;
        const Song::List *l = engine.song.liveList();
        for (int c = 0; c < l->count; c++) {
          const Clip &cl = l->clips[c];
          if (cl.kind != CLIP_PATTERN || cl.flags & CLIP_MUTED || l->mute >> cl.track & 1 || cl.index >= Song::PATTERNS) continue;
          if (cl.start >= win + winLen || cl.start + cl.len <= win) continue;
          const Song::Buf *b = engine.song.live(cl.index);
          if (!b->len) continue;
          for (int i = 0; i < b->count; i++) {
            const SeqNote &n = b->notes[i];
            if (n.start >= b->len) continue;
            for (uint32_t t = cl.start + (n.start + b->len - cl.offset % b->len) % b->len; t < cl.start + cl.len && t < win + winLen; t += b->len)
              if (t >= win) mark(t, n);
          }
        }
      }
    }
    d->playStep = k.on ? (int)(pos - win) / stepT : -1;
    if (d->playStep >= VizData::GRID_W) d->playStep = -1;
  }

  // Peek: a filter, amp envelope or wavetable setting that moves on any channel (only the source's,
  // when it is one) shows its shape for a moment. Automation that moves one shows it too.
  void watchParams(int source, bool on) {
    static const uint8_t IDS[] = {P_filterType, P_cutoff, P_resonance, P_attack, P_decay, P_sustain, P_release, P_wtTable, P_wtPos};
    static const uint8_t GROUP[] = {0, 0, 0, 1, 1, 1, 1, 2, 2};
    const int N = sizeof IDS;
    bool changed = false;
    for (int ch = 0; ch < 8; ch++) {
      for (int i = 0; i < N; i++) {
        const float v = engine.getParam(ch, IDS[i]);
        if (v == seen[ch][i]) continue;
        seen[ch][i] = v;
        const bool wavetable = (int)engine.getParam(ch, P_mode) == 3;
        if (watched && on && (source < 0 || ch == source) && (GROUP[i] != 2 || wavetable)) { peekCh = ch; peekGroup = GROUP[i]; changed = true; }
      }
    }
    watched = true;
    if (!on || !changed) return;
    const int ch = peekCh;
    if (peekGroup == 0)
      peek->filter((int)engine.getParam(ch, P_filterType), paramReal(P_cutoff, engine.getParam(ch, P_cutoff)), engine.getParam(ch, P_resonance));
    else if (peekGroup == 1)
      peek->envelope(paramReal(P_attack, engine.getParam(ch, P_attack)), paramReal(P_decay, engine.getParam(ch, P_decay)),
                     engine.getParam(ch, P_sustain), paramReal(P_release, engine.getParam(ch, P_release)));
    else {
      // The wave at the position: the two nearest frames mixed, 32 points.
      const float at = engine.getParam(ch, P_wtPos) * (WT_FRAMES - 1);
      const int f0 = (int)at, f1 = f0 + 1 < WT_FRAMES ? f0 + 1 : f0;
      const float m = at - f0;
      const int table = (int)engine.getParam(ch, P_wtTable) % WT_TABLES;
      const int16_t *a = engine.wavetableFrame(table, f0), *b = engine.wavetableFrame(table, f1);
      if (!a) return;
      int16_t w[32];
      for (int i = 0; i < 32; i++) w[i] = (int16_t)(a[i * 16] * (1 - m) + b[i * 16] * m);
      peek->wave(w, 32);
    }
  }
  float seen[8][9] = {};
  bool watched = false;
  int peekCh = 0, peekGroup = 0;

  // The share of core 1 this display took, over each second.
  // Shuffle: every so often it moves on to another mode (the fade in tick() joins them). The Mode
  // setting is where it starts, and picking a mode goes to it. The setting itself is left alone,
  // so nothing is written to flash. Random shows every mode once before any comes again.
  int shuffled(int picked, int64_t nowUs) {
    static const int EVERY_S[] = {5, 10, 15, 30, 60, 120, 300};
    const int how = (int)param(P_dspMatrixShuffle) % 3;
    if (!how || !picked) { tourPicked = picked; return tourMode = 0, picked; }
    if (!tourMode || picked != tourPicked) { tourMode = picked; tourAt = nowUs; tourSeen = 1u << picked; }
    else if (nowUs - tourAt >= EVERY_S[(int)param(P_dspMatrixEvery) % 7] * 1000000LL) {
      tourAt = nowUs;
      if (how == 1) tourMode = tourMode % (MODES - 1) + 1;
      else {
        const uint32_t all = ((1u << MODES) - 1) & ~1u;
        if ((tourSeen & all) == all) tourSeen = 1u << tourMode;
        int n = esp_random() % __builtin_popcount(all & ~tourSeen);
        for (int m = 1; m < MODES; m++) if (!(tourSeen >> m & 1) && n-- == 0) { tourMode = m; break; }
        tourSeen |= 1u << tourMode;
      }
    }
    tourPicked = picked;
    return tourMode;
  }
  int tourMode = 0, tourPicked = 0;   // tourMode: what shuffle shows now, 0 when it is off
  uint32_t tourSeen = 0;
  int64_t tourAt = 0;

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
  uint8_t shownLight[Canvas::BLOCKS] = {255, 255, 255, 255, 255, 255, 255, 255};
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
