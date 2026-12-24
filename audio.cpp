#include "board.h"
#include "pins.h"
#include "audio.h"
#include <Arduino.h>
#include <driver/i2s_std.h>
#include <driver/gpio.h>

// Two outputs on the board, each on its own I2S unit, so that either can be silenced (the amp has no SD pin):
//   line out (PCM5102A DAC, SCK to GND):  BCK -> GPIO 15, LCK -> GPIO 16, DIN -> GPIO 17
//   speaker (MAX98357A amp):              BCLK -> GPIO 41, LRC -> GPIO 40, DIN -> GPIO 39
// Neither uses GPIO 1-10: those are the analog inputs that work with Wi-Fi on, kept for the knobs (knobs.cpp).
// The global parameters Speaker and Headphones (the Output box) turn each on or off. Browser, the
// third, is a copy of the sound kept for web.cpp to send to the pages (see `ring` below).
struct Pins { int bclk, ws, dout; };
static const Pins PINS_LINE = {PIN_DAC_BCK, PIN_DAC_LCK, PIN_DAC_DIN}, PINS_SPEAKER = {PIN_AMP_BCLK, PIN_AMP_LRC, PIN_AMP_DIN};
// The DAC's XSMT (soft mute) pin: low = muted. It is held low until the audio has run for a moment
// (no pop at power-on) and whenever the line out is faded out, so the DAC is quiet, not just fed zeros.
static const gpio_num_t PIN_LINE_UNMUTE = (gpio_num_t)PIN_DAC_XSMT;
// The DAC's FLT, DEMP and FMT pins are soldered low on its board (pads H1L, H2L, H4L).
static const int UNMUTE_AFTER = AUDIO_SAMPLE_RATE / 10 / 64;   // buffers (about 0.1 s) of running before the DAC unmutes
static const int SR = AUDIO_SAMPLE_RATE;
static const int FRAMES = 64;   // frames per I2S write (two engine blocks)

Engine engine;
static volatile uint16_t outPeak;   // loudest sample since audioPeak() last read it

static i2s_chan_handle_t txLine, txSpeaker;
static const bool HAS_SPEAKER = PIN_AMP_BCLK >= 0;   // a board without that amp has no second output
static QueueHandle_t meterQueue;
static volatile uint32_t dropouts = 0;
static volatile bool silent = false;

// The browser output: the last RING frames rendered, written by the audio task only while a
// page wants them. ringCount is how many frames were ever written (its low bits are the place).
static const uint32_t RING = 8192;   // frames; a power of two and a multiple of FRAMES
static int16_t *ring;
static volatile uint32_t ringCount;
static volatile bool streamOn;

static const uint32_t TAP = 8192;   // the displays' mono copy (audioTap): twice what is read at once
static int16_t *tap;
static volatile uint32_t tapCount;
static volatile bool tapOn;

// The sample clock: which engine sample is heard at a given moment, for stamping played notes.
// Before each render the audio task notes how far the engine's sample count is ahead of the
// microsecond timer; the render that comes soonest (the output had just made room) gives the
// steadiest figure, so the largest over the last half second or so is kept.
static portMUX_TYPE clockMux = portMUX_INITIALIZER_UNLOCKED;
static int64_t clockAhead = INT64_MIN;   // engine samples * 10^6 - microseconds * SR, the largest seen
static const int64_t LATENCY = 4 * 128 + 32;   // samples queued for the amp ahead of the one being rendered
static void clockNote() {
  static int64_t cur = INT64_MIN, prev = INT64_MIN;
  static int count = 0;
  const int64_t ahead = (int64_t)engine.samplesRendered() * 1000000 - esp_timer_get_time() * SR;
  if (ahead > cur) cur = ahead;
  if (++count < SR / 2 / FRAMES && clockAhead != INT64_MIN) return;
  count = 0;
  portENTER_CRITICAL(&clockMux);
  clockAhead = cur > prev ? cur : prev;
  portEXIT_CRITICAL(&clockMux);
  prev = cur;
  cur = INT64_MIN;
}
int64_t audioHeardSample(int64_t micros) {
  portENTER_CRITICAL(&clockMux);
  const int64_t ahead = clockAhead;
  portEXIT_CRITICAL(&clockMux);
  return (micros * SR + ahead) / 1000000 - LATENCY;
}

// Called by the I2S driver when it had to send a buffer that we had not refilled in time.
static bool IRAM_ATTR onLate(i2s_chan_handle_t, i2s_event_data_t *, void *) {
  dropouts = dropouts + 1;
  return false;
}

// The second audio thread: a task on core 0 that renders voices alongside the audio task
// (Engine::setHelper). It sits above the Wi-Fi task, because the audio task waits for it to
// finish the voice it is on, and it never runs for longer than one block's voices.
static TaskHandle_t helperTask;
static void helperLoop(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    engine.helperWork();
  }
}
static void IRAM_ATTR wakeHelper(void *) { xTaskNotifyGive(helperTask); }

// Fades a copy of the rendered sound towards on (FRAMES) or off (0) over one buffer (1.5 ms), so
// switching an output or Silent mode does not click. `now` is how much of it is let through.
static void toOutput(const int16_t *in, int16_t *out, int &now, bool on) {
  const int target = on ? FRAMES : 0;
  if (now == target) {
    if (now) memcpy(out, in, FRAMES * 4); else memset(out, 0, FRAMES * 4);
    return;
  }
  const int step = target > now ? 1 : -1;
  for (int i = 0; i < FRAMES; i++) {
    now += step;
    out[2 * i] = (int16_t)((int32_t)in[2 * i] * now / FRAMES);
    out[2 * i + 1] = (int16_t)((int32_t)in[2 * i + 1] * now / FRAMES);
  }
}

static void audioTask(void *) {
  static int16_t out[FRAMES * 2], line[FRAMES * 2], speaker[FRAMES * 2];
  int sinceMeter = 0;
  int lineNow = 0, speakerNow = FRAMES;   // the line out fades in once the DAC is unmuted
  int warmup = UNMUTE_AFTER;
  bool unmuted = false;
  for (;;) {
    clockNote();
    engine.render(out, FRAMES);
    int peak = outPeak;
    for (int i = 0; i < FRAMES * 2; i++) peak = max(peak, abs((int)out[i]));
    outPeak = (uint16_t)min(peak, 32767);
    // Silent mode: what was rendered is thrown away here, after the engine's snapshot and
    // meters have seen it.
    if (tapOn) {
      int16_t *to = tap + (tapCount & (TAP - 1));   // FRAMES divides TAP, so a block never wraps
      for (int i = 0; i < FRAMES; i++) to[i] = (int16_t)(((int)out[2 * i] + out[2 * i + 1]) >> 1);
      tapCount = tapCount + FRAMES;
    }
    if (streamOn) {
      int16_t *to = ring + 2 * (ringCount & (RING - 1));
      if (silent) memset(to, 0, sizeof(out)); else memcpy(to, out, sizeof(out));
      ringCount = ringCount + FRAMES;
    }
    const bool lineOn = !silent && engine.getParam(0, P_outPhones) >= 0.5f && warmup == 0;
    if (warmup) warmup--;
    if (lineOn && !unmuted) { gpio_set_level(PIN_LINE_UNMUTE, 1); unmuted = true; }   // unmute, then fade in
    toOutput(out, line, lineNow, lineOn);
    if (!lineOn && unmuted && lineNow == 0) { gpio_set_level(PIN_LINE_UNMUTE, 0); unmuted = false; }   // faded out: mute
    if (HAS_SPEAKER) toOutput(out, speaker, speakerNow, !silent && engine.getParam(0, P_outSpeaker) >= 0.5f);
    size_t written;
#if BOARD_MONO
    for (int i = 0; i < FRAMES; i++) line[2 * i] = line[2 * i + 1] = (int16_t)(((int)line[2 * i] + line[2 * i + 1]) >> 1);
#endif
    i2s_channel_write(txLine, line, sizeof(line), &written, portMAX_DELAY);
    if (HAS_SPEAKER) i2s_channel_write(txSpeaker, speaker, sizeof(speaker), &written, portMAX_DELAY);
    if ((sinceMeter += FRAMES) >= SR / 10) {
      sinceMeter = 0;
      Meter m{engine.takeStats(), dropouts};
      xQueueOverwrite(meterQueue, &m);
    }
  }
}

// One I2S output: small DMA buffers (about 12 ms; the Arduino ESP_I2S wrapper's fixed buffers
// add about 45 ms of lag), 16-bit stereo. Only the line out counts late buffers: both are
// written by the same task, so they are late together.
static i2s_chan_handle_t startOutput(decltype(i2s_chan_config_t::id) port, const Pins &pins, bool countLate) {
  i2s_chan_handle_t tx;
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(port, I2S_ROLE_MASTER);
  chan.dma_desc_num = 4;
  chan.dma_frame_num = 128;
  chan.auto_clear = true;
  i2s_new_channel(&chan, &tx, nullptr);
  i2s_std_config_t std = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)SR),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED, .bclk = (gpio_num_t)pins.bclk, .ws = (gpio_num_t)pins.ws,
      .dout = (gpio_num_t)pins.dout, .din = I2S_GPIO_UNUSED,
      .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
    },
  };
  i2s_channel_init_std_mode(tx, &std);
  if (countLate) {
    i2s_event_callbacks_t callbacks = {};
    callbacks.on_send_q_ovf = onLate;
    i2s_channel_register_event_callback(tx, &callbacks, nullptr);
  }
  return tx;
}

void audioStart() {
  gpio_reset_pin(PIN_LINE_UNMUTE);
  gpio_set_direction(PIN_LINE_UNMUTE, GPIO_MODE_OUTPUT);
  gpio_set_level(PIN_LINE_UNMUTE, 0);
  const uint32_t t0 = millis();
  engine.init(SR, [] { vTaskDelay(1); });   // the wait: a pattern edit waiting for the audio task
  Serial.printf("Engine ready in %u ms (most of it is working out the wavetables)\n", (unsigned)(millis() - t0));
  meterQueue = xQueueCreate(1, sizeof(Meter));

  txLine = startOutput(I2S_NUM_0, PINS_LINE, true);
  if (HAS_SPEAKER) txSpeaker = startOutput(I2S_NUM_1, PINS_SPEAKER, false);
  i2s_channel_enable(txLine);
  if (HAS_SPEAKER) i2s_channel_enable(txSpeaker);
  xTaskCreatePinnedToCore(helperLoop, "audio2", 4096, nullptr, configMAX_PRIORITIES - 1, &helperTask, 0);
  engine.setHelper(wakeHelper, nullptr);
  engine.setGovernor(true);
  xTaskCreatePinnedToCore(audioTask, "audio", 8192, nullptr, configMAX_PRIORITIES - 2, nullptr, 1);
}

uint16_t audioPeak() { const uint16_t p = outPeak; outPeak = 0; return p; }
bool audioMeter(Meter &m) { return xQueueReceive(meterQueue, &m, 0) == pdTRUE; }
void audioSilent(bool on) { silent = on; }
void audioMute(bool mute) { engine.setMuted(mute); }

void audioStream(bool on) {
  if (on && !ring) ring = (int16_t *)heap_caps_malloc(RING * 4, MALLOC_CAP_SPIRAM);   // kept: internal RAM is for Wi-Fi
  streamOn = on && ring;
}
uint32_t audioStreamNow() { return ringCount; }
static int16_t *chanTap;   // written by the engine (Engine::setChannelTap)
void audioTap(bool on, int user) {
  static std::atomic<uint8_t> users{0};
  if (on) users |= 1 << user; else users &= ~(1 << user);
  on = users;
  if (on && !tap) tap = (int16_t *)heap_caps_calloc(TAP, 2, MALLOC_CAP_SPIRAM);
  if (on && !chanTap && (chanTap = (int16_t *)heap_caps_calloc(TAP, 2, MALLOC_CAP_SPIRAM))) engine.setChannelTap(chanTap, TAP);
  tapOn = on && tap;
  if (!on) engine.tapChannel(-1);
}
void audioTapChannel(int ch) { engine.tapChannel(ch); }
void audioTapRead(int ch, int16_t *dst, int n) {
  const int16_t *from = ch < 0 ? tap : chanTap;
  if (!from) { memset(dst, 0, n * 2); return; }
  if (n > (int)TAP) n = TAP;
  // The audio task writes ahead of the count, at most a block or two at a time.
  const uint32_t end = ch < 0 ? (uint32_t)tapCount : engine.tapCount();
  for (int i = 0; i < n; i++) dst[i] = from[(end - n + i) & (TAP - 1)];
}
bool audioStreamRead(uint32_t &at, int16_t *dst, uint32_t frames) {
  // The oldest quarter is not handed out: the audio task may write over it during the copy.
  const uint32_t keep = RING - RING / 4;
  uint32_t now = ringCount;
  if (now - at > keep) at = now - RING / 2;
  if (now - at < frames) return false;
  const uint32_t from = at & (RING - 1), first = min(frames, RING - from);
  memcpy(dst, ring + 2 * from, first * 4);
  memcpy(dst + 2 * first, ring, (frames - first) * 4);
  now = ringCount;
  if (now - at > RING) { at = now - RING / 2; return false; }   // held up for so long that it was written over
  at += frames;
  return true;
}

static uint32_t dropoutsBefore;
void audioQuietBegin() {
  engine.setMuted(true);
  delay(20);   // the fade takes 3 ms; the rest lets the silence reach the amp
  dropoutsBefore = dropouts;
}
uint32_t audioQuietEnd() {
  delay(15);   // let the driver notice anything it missed before the count is put back
  const uint32_t caused = dropouts - dropoutsBefore;
  dropouts = dropoutsBefore;
  engine.setMuted(false);
  return caused;
}
