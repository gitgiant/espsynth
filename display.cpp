#include "display.h"
#include "audio.h"
#include "pins.h"
#include "knobs.h"
#include "src/display/max7219.h"
#include "src/display/ssd1309.h"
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
static int tempoShown() { return (int)(paramReal(P_tempo, param(P_tempo)) + 0.5f); }

// Each channel's peak since the same reader last asked. Reading the engine's peaks clears them, so
// what one display takes is kept for the other (they run in two tasks).
enum { READER_MATRIX, READER_OLED, READERS };
static void takePeaks(int reader, uint8_t *out) {
  static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
  static uint8_t kept[READERS][8];
  uint8_t now[8];
  engine.channelPeaks(now);
  portENTER_CRITICAL(&lock);
  for (int ch = 0; ch < 8; ch++) {
    for (int r = 0; r < READERS; r++) if (kept[r][ch] < now[ch]) kept[r][ch] = now[ch];
    out[ch] = kept[reader][ch];
    kept[reader][ch] = 0;
  }
  portEXIT_CRITICAL(&lock);
}
static volatile bool oledOn = false;   // the OLED is there: it may be following a channel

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
    // How steadily ticks come (fake grey depends on it): the count a second, the longest gap, and
    // how many gaps were over 3 ms (the aim is one every 2 ms).
    if (lastTick) {
      const int64_t gap = nowUs - lastTick;
      if (gap > gapMaxUs) gapMaxUs = gap;
      if (gap > 3000) gapsLong++;
    }
    lastTick = nowUs;
    ticks++;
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
    if (mode == 0 && !text.active()) { if (lit) { chip.power(false); lit = false; } if (!oledOn) audioTapChannel(-1); notesSeen = engine.noteCount(); shownMode = 0; account(nowUs); return; }
    if (!lit) { chip.power(true); lit = true; }

    // What it shows: the mix, or one channel.
    const int source = (int)param(P_dspMatrixSource) - 1;
    if (source >= 0) audioTapChannel(source);
    audioTapRead(source, samples, Analyzer::FFT_N);
    analyzer->update(*d, samples, AUDIO_SAMPLE_RATE);
    readNotes(source);
    takePeaks(READER_MATRIX, d->chLevel);
    Engine::SeqClock clock;
    engine.seqClock(clock);
    d->playing = clock.on;
    d->beat = clock.on ? (float)((double)clock.total / 4294967296.0 / Song::TPQ) : 0;
    if (mode == STEPS_MODE || shownMode == STEPS_MODE) fillGrid(source, clock);
    // A new tempo is shown for a moment.
    const int bpm = tempoShown();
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
           String(frameMs, 1) + " ms a frame, " + String(busyPct, 1) + "% of a core, " +
           String(tickRate) + " ticks a second (longest gap " + String(gapShownUs / 1000.0f, 1) + " ms, " + String(longShown) + " over 3 ms)";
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
    tickRate = (int)(ticks * 1000000LL / (nowUs - busyFrom));
    gapShownUs = gapMaxUs;
    longShown = gapsLong;
    ticks = gapsLong = 0;
    gapMaxUs = 0;
    busyUs = 0;
    busyFrom = nowUs;
  }
  int64_t lastTick = 0, gapMaxUs = 0, gapShownUs = 0;
  int ticks = 0, gapsLong = 0, tickRate = 0, longShown = 0;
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

// The 2.42" OLED (128 x 64, SSD1309). Looked for every 2 seconds, so it can be plugged in at any
// time. A test card for 3 seconds, then the tempo, the waveform, the spectrum and a level a channel.
// Its Source and Idle after are the matrix's settings. It has a task of its own: a picture takes
// some 16 ms on its bus, and the matrix's fake grey needs a tick every 2 ms.
class OledOutput {
public:
  void start() {
    analyzer = new (heap_caps_malloc(sizeof(Analyzer), MALLOC_CAP_SPIRAM)) Analyzer();
    d = (VizData *)heap_caps_calloc(1, sizeof(VizData), MALLOC_CAP_SPIRAM);
    samples = (int16_t *)heap_caps_calloc(Analyzer::FFT_N, 2, MALLOC_CAP_SPIRAM);
    xTaskCreatePinnedToCore([](void *me) { ((OledOutput *)me)->run(); }, "oled", 4096, this, 2, nullptr, 1);   // above the matrix and the web server: it mostly waits for its bus; below MIDI and audio
  }

  String state() {
    if (!oledOn) return "Not found";
    return "Found at address 0x" + String(oled.address(), HEX) + ", " + (lit ? String(fps, 0) + " fps" : String("idle, off")) + ", " +
           String(oled.errors()) + " errors, " + String(oled.khz()) + " kHz, " + String(busyPct, 1) + "% of a core";
  }
  void demo() { demoAsked = true; }
  void setKhz(int n) { khzAsked = constrain(n, 100, 800); }
  void setFps(int n) { fpsMost = constrain(n, 10, 60); }
  void scroll(const char *t) { strlcpy(address, t, sizeof address); addressUntil = esp_timer_get_time() + 15000000; }

private:
  void run() {
    for (;;) {
      if (!oled.begin(PIN_OLED_SDA, PIN_OLED_SCL)) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }
      oledOn = lit = true;
      testUntil = esp_timer_get_time() + 3000000;
      lastSound = 0;
      int64_t next = esp_timer_get_time();
      for (int bad = 0; bad < 10;) {   // ten failed pictures in a row: unplugged, look again
        const int64_t from = esp_timer_get_time();
        frame(from);
        const uint32_t before = oled.errors();
        while (oled.step()) {}
        bool ok = oled.errors() == before;
        if (ok && from - checked >= 1000000) { checked = from; ok = oled.power(lit); }   // a still or dark picture sends nothing
        bad = ok ? 0 : bad + 1;
        frames++;
        next += 1000000 / fpsMost;
        const int64_t left = next - esp_timer_get_time();
        if (left < 0) next = esp_timer_get_time();   // fell behind: from now
        vTaskDelay(pdMS_TO_TICKS(left > 1000 ? (left + 500) / 1000 : 1));
      }
      oledOn = false;
      oled.end();
    }
  }

  void frame(int64_t nowUs) {
    if (nowUs - countFrom >= 1000000) {
      TaskStatus_t me;
      vTaskGetInfo(nullptr, &me, pdFALSE, eRunning);
      const uint32_t ran = me.ulRunTimeCounter;   // this task's own time, in us
      busyPct = (ran - ranBefore) * 100.0f / (nowUs - countFrom);
      ranBefore = ran;
      fps = frames * 1000000.0f / (nowUs - countFrom);
      frames = 0;
      countFrom = nowUs;
    }
    const float dt = last ? fminf((nowUs - last) / 1e6f, 0.2f) : 0;
    last = nowUs;
    if (khzAsked) { oled.speed(khzAsked); khzAsked = 0; }
    if (nowUs < testUntil) { testCard(); return; }
    if (demoAsked) { demoAsked = false; demoFrom = nowUs; demoFrame = 0; lastSound = nowUs; if (!lit) lit = oled.power(true); }
    if (demoFrom && nowUs - demoFrom < 30000000) { drawDemo((nowUs - demoFrom) / 1e6f); lastSound = nowUs; return; }
    demoFrom = 0;
    const int source = (int)param(P_dspMatrixSource) - 1;
    if (source >= 0) audioTapChannel(source);
    audioTapRead(source, samples, Analyzer::FFT_N);
    analyzer->update(*d, samples, AUDIO_SAMPLE_RATE);
    takePeaks(READER_OLED, d->chLevel);
    Engine::SeqClock clock;
    engine.seqClock(clock);
    d->playing = clock.on;
    // Off after the idle time: OLED pixels wear where they stay lit.
    if (d->sound || d->playing || !lastSound) lastSound = nowUs;
    static const int IDLE_S[] = {0, 30, 60, 300};
    const int idleS = IDLE_S[(int)param(P_dspMatrixIdle) & 3];
    const bool want = !idleS || nowUs - lastSound < idleS * 1000000LL;
    if (want != lit) { oled.power(want); lit = want; }
    if (!lit) return;
    draw(source, dt);
  }

  // A border on the outermost pixels (all four sides must show), text in two sizes, a checkerboard
  // (every other pixel) and a solid block.
  void testCard() {
    oled.clear();
    oled.frame(0, 0, 128, 64);
    oled.text(10, 6, "espsynth", 2);
    oled.text(10, 26, "OLED 128 x 64");
    for (int y = 40; y < 58; y++) for (int x = 10; x < 60; x++) if ((x + y) & 1) oled.set(x, y);
    oled.box(68, 40, 50, 18);
  }

  // First 15 seconds: the same block crossing at the full rate (top) and at half of it (bottom).
  // Then 15 of a turning cube and the rate it really runs at.
  void drawDemo(float t) {
    char s[24];
    oled.clear();
    if (t < 15) {
      if (!(demoFrame++ & 1)) demoHeld = t;
      for (int lane = 0; lane < 2; lane++) {
        const int y = lane * 32;
        snprintf(s, sizeof s, "%d fps", lane ? fpsMost / 2 : (int)fpsMost);
        oled.text(0, y, s);
        const float at = fmodf((lane ? demoHeld : t) * 120, 228);   // 120 pixels a second, there and back
        oled.box((int)lroundf(at < 114 ? at : 228 - at), y + 11, 14, 14);
        oled.box(0, y + 28, 128, 1);
      }
      return;
    }
    snprintf(s, sizeof s, "%.0f", fps);
    oled.text(0, 0, s, 2);
    oled.text(0, 18, "fps");
    const float a = t * 1.3f, b = t * 0.9f;
    int px[8], py[8];
    for (int i = 0; i < 8; i++) {
      const float x = i & 1 ? 1 : -1, y = i & 2 ? 1 : -1, z = i & 4 ? 1 : -1;
      const float x1 = x * cosf(a) + z * sinf(a), z1 = z * cosf(a) - x * sinf(a);
      const float y2 = y * cosf(b) - z1 * sinf(b), z2 = z1 * cosf(b) + y * sinf(b);
      const float k = 66 / (z2 + 4);
      px[i] = (int)lroundf(76 + x1 * k);
      py[i] = (int)lroundf(32 + y2 * k);
    }
    for (int i = 0; i < 8; i++)
      for (int bit = 1; bit < 8; bit <<= 1) if (!(i & bit)) line(px[i], py[i], px[i | bit], py[i | bit]);
  }
  void line(int x0, int y0, int x1, int y1) {
    const int n = max(max(abs(x1 - x0), abs(y1 - y0)), 1);
    for (int i = 0; i <= n; i++) oled.set(x0 + (int)lroundf((x1 - x0) * i / (float)n), y0 + (int)lroundf((y1 - y0) * i / (float)n));
  }

  void draw(int source, float dt) {
    oled.clear();
    // Top line: the address for a while after it is known, else tempo and what is shown.
    char t[24];
    if (esp_timer_get_time() < addressUntil) snprintf(t, sizeof t, "%.21s", address);
    else {
      char what[8] = "Mix";
      if (source >= 0) snprintf(what, sizeof what, "Ch %d", source + 1);
      snprintf(t, sizeof t, "%d BPM  %s  %s", tempoShown(), what, d->playing ? "Play" : "");
    }
    oled.text(0, 0, t);
    // The waveform, rows 10 to 36, held still on a rising zero crossing; quiet sounds drawn larger.
    int start = 0, peak = 1;
    for (int i = 1; i + 128 < VizData::SCOPE; i++) if (d->scope[i - 1] < 0 && d->scope[i] >= 0) { start = i; break; }
    for (int i = 0; i < VizData::SCOPE; i++) if (abs(d->scope[i]) > peak) peak = abs(d->scope[i]);
    const float aim = fminf(16, 0.95f * 32768 / peak);
    gain += (aim - gain) * (1 - expf(-dt / (aim < gain ? 0.03f : 0.6f)));
    int prev = -1;
    for (int x = 0; x < 128; x++) {
      const int y = constrain((int)lroundf(23 - d->scope[start + x] / 32768.0f * gain * 13), 10, 36);
      oled.vline(x, prev < 0 ? y : prev, y);
      prev = y;
    }
    // The spectrum, rows 40 to 63, 32 bars; then a level a channel.
    for (int b = 0; b < VizData::BANDS; b++) {
      bar[b] = fmaxf(d->band[b], bar[b] - dt * 1.5f);
      const int h = constrain((int)(bar[b] * 24), 1, 24);
      oled.box(b * 3, 64 - h, 2, h);
    }
    for (int ch = 0; ch < 8; ch++) {
      level[ch] = fmaxf(d->chLevel[ch] / 255.0f, level[ch] - dt * 1.5f);
      const int h = constrain((int)(level[ch] * 24), 1, 24);
      oled.box(98 + ch * 4, 64 - h, 2, h);
    }
  }

  Ssd1309 oled;
  Analyzer *analyzer = nullptr;
  VizData *d = nullptr;
  int16_t *samples = nullptr;
  bool lit = true;
  int64_t testUntil = 0, checked = 0, last = 0, lastSound = 0, addressUntil = 0, countFrom = 0;
  float gain = 1, bar[VizData::BANDS] = {}, level[8] = {}, fps = 0;
  int frames = 0;
  char address[40] = "";
  volatile bool demoAsked = false;
  volatile int fpsMost = 60, khzAsked = 0;
  int64_t demoFrom = 0;
  int demoFrame = 0;
  float demoHeld = 0, busyPct = 0;
  uint32_t ranBefore = 0;
};

static MatrixOutput matrix;
static OledOutput oled;
static SegOutput segs;
static Output *const OUTPUTS[] = {&matrix, &segs};

String displayStateText() { return matrix.state(); }
String displayOledStateText() { return oled.state(); }
void displayOledDemo() { oled.demo(); }
void displayOledKhz(int khz) { oled.setKhz(khz); }
void displayOledFps(int fps) { oled.setFps(fps); }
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
      oled.scroll(msg);
    }
    const int64_t now = esp_timer_get_time();
    for (Output *o : OUTPUTS) o->tick(now);
  }
}

void displayStart() {
  for (Output *o : OUTPUTS) o->begin();
  audioTap(true);
  oled.start();
  // Core 1 below the audio and MIDI tasks: it takes what they leave.
  xTaskCreatePinnedToCore(displayTask, "display", 6144, nullptr, 1, nullptr, 1);
}
