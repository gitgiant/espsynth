// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine.h"
#include <math.h>
#include <string.h>
#include "platform.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Freeverb: 8 parallel damped combs into 4 series allpasses, mono.
static const int COMB_LEN[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static const int AP_LEN[4] = {556, 441, 341, 225};

enum { SINE, TRIANGLE, SAW, SQUARE };

void Engine::init(float sampleRate) {
  sr = sampleRate;
  for (int i = 0; i < 1024; i++) sineTable[i] = sinf(2.0f * (float)M_PI * i / 1024);
  for (int i = 0; i < PARAM_COUNT; i++) { cur[i] = PARAM_INFO[i].def; target[i].store(cur[i]); }
  memset(echoBuf, 0, sizeof(echoBuf));
  memset(combBuf, 0, sizeof(combBuf));
  memset(apBuf, 0, sizeof(apBuf));
  memset(combStore, 0, sizeof(combStore));
  memset(combPos, 0, sizeof(combPos));
  memset(apPos, 0, sizeof(apPos));
  smoothK = 1.0f - expf(-BLOCK / (0.010f * sr));   // 10 ms glide
  coefsDirty = true;
}

// ---------- control thread ----------

void Engine::push(Event e) {
  uint32_t h = evHead.load(std::memory_order_relaxed);
  if (h - evTail.load(std::memory_order_acquire) >= EVQ) return;   // full: drop
  evq[h % EVQ] = e;
  evHead.store(h + 1, std::memory_order_release);
}

void Engine::noteOn(uint8_t note, uint8_t velocity) { push({EV_ON, (uint8_t)(note & 127), velocity}); }
void Engine::noteOff(uint8_t note) { push({EV_OFF, (uint8_t)(note & 127), 0}); }
void Engine::allNotesOff() { push({EV_ALL_OFF, 0, 0}); }

void Engine::setBend(float semitones) {
  bendRatio.store(powf(2.0f, semitones / 12.0f), std::memory_order_relaxed);
}

void Engine::setParam(int id, float value) {
  if (id < 0 || id >= PARAM_COUNT) return;
  target[id].store(paramClamp(id, value), std::memory_order_relaxed);
}

// ---------- audio thread ----------

void Engine::startNote(uint8_t note, uint8_t velocity) {
  Voice *v = nullptr;
  for (auto &x : voices) if (x.active && x.note == note) v = &x;           // retrigger the same note
  if (!v) for (auto &x : voices) if (!x.active) { v = &x; break; }         // a free voice
  if (!v) for (auto &x : voices) if (x.stage == Voice::RELEASE && (!v || x.level < v->level)) v = &x;
  if (!v) for (auto &x : voices) if (!v || x.started < v->started) v = &x; // steal the oldest
  v->active = true;
  v->note = note;
  v->inc = 440.0f * powf(2.0f, (note - 69) / 12.0f) / sr;
  v->stage = Voice::ATTACK;
  float x = velocity / 127.0f;
  v->vel = 0.25f + 0.75f * x * x;  // soft keys stay audible
  v->started = ++noteCounter;
}

void Engine::updateCoefs() {
  auto real = [this](int id) { return paramReal(id, cur[id]); };
  c.wave = (int)cur[P_wave];
  // Envelope rates are per block: the level moves once per block and is ramped in between.
  c.attackStep = BLOCK / (real(P_attack) * sr);
  c.decayCoef = expf(-BLOCK / (real(P_decay) * sr));
  c.releaseCoef = expf(-BLOCK / (real(P_release) * sr));
  c.sustain = cur[P_sustain];
  c.detune = powf(2.0f, real(P_detune) / 1200.0f);
  const float fc = fminf(real(P_cutoff), sr * 0.45f);
  const float g = tanf((float)M_PI * fc / sr);
  c.k = 2.0f - 1.9f * cur[P_resonance];
  c.a1 = 1.0f / (1.0f + g * (g + c.k));
  c.a2 = g * c.a1;
  c.a3 = g * c.a2;
  c.echoLen = (int)(real(P_echoTime) * sr);
  if (c.echoLen >= DELAY_MAX) c.echoLen = DELAY_MAX - 1;
  c.echoFb = cur[P_echoFeedback] * 0.85f;
  c.echoMix = cur[P_echoMix] * 0.7f;
  c.revFb = 0.7f + cur[P_reverbSize] * 0.28f;
  c.revDamp = cur[P_reverbDamp] * 0.4f;
  c.revMix = cur[P_reverbMix] * 2.5f;
  c.vol = cur[P_volume] * cur[P_volume] * 1.4f;
}

inline float Engine::reverb(float in) {
  float x = in * 0.015f, out = 0;
  for (int i = 0; i < 8; i++) {
    float y = combBuf[i][combPos[i]];
    combStore[i] = y * (1.0f - c.revDamp) + combStore[i] * c.revDamp;  // high frequencies fade faster
    combBuf[i][combPos[i]] = x + combStore[i] * c.revFb;
    if (++combPos[i] >= COMB_LEN[i]) combPos[i] = 0;
    out += y;
  }
  for (int i = 0; i < 4; i++) {
    float b = apBuf[i][apPos[i]];
    apBuf[i][apPos[i]] = out + b * 0.5f;
    out = b - out;
    if (++apPos[i] >= AP_LEN[i]) apPos[i] = 0;
  }
  return out;
}

// Removes the harsh aliasing of naive saw/square waves.
static inline float polyblep(float t, float dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
  if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
  return 0.0f;
}

// One oscillator sample. WAVE is a compile-time constant, so each wave gets its own tight loop.
template <int WAVE>
static inline float osc(float t, float dt, const float *sine) {
  if (WAVE == SINE) return sine[(int)(t * 1024) & 1023];
  if (WAVE == TRIANGLE) return 4.0f * fabsf(t - 0.5f) - 1.0f;
  if (WAVE == SAW) return 2.0f * t - 1.0f - polyblep(t, dt);
  float t2 = t + 0.5f;
  if (t2 >= 1.0f) t2 -= 1.0f;
  return (t < 0.5f ? 1.0f : -1.0f) + polyblep(t, dt) - polyblep(t2, dt);
}

// Adds one voice (two oscillators) to buf, with the gain ramping from g by dg per sample.
template <int WAVE>
static void voiceLoop(float *buf, float &phase1, float &phase2, float inc1, float inc2,
                      float g, float dg, const float *sine) {
  float p1 = phase1, p2 = phase2;
  for (int i = 0; i < Engine::BLOCK; i++) {
    g += dg;
    buf[i] += (osc<WAVE>(p1, inc1, sine) + osc<WAVE>(p2, inc2, sine)) * g;
    p1 += inc1; if (p1 >= 1.0f) p1 -= 1.0f;
    p2 += inc2; if (p2 >= 1.0f) p2 -= 1.0f;
  }
  phase1 = p1;
  phase2 = p2;
}

void Engine::renderBlock(float *buf) {
  const uint32_t t0 = engineTicks();

  // Note events.
  uint32_t tail = evTail.load(std::memory_order_relaxed);
  const uint32_t head = evHead.load(std::memory_order_acquire);
  for (; tail != head; tail++) {
    const Event e = evq[tail % EVQ];
    if (e.type == EV_ON) startNote(e.a, e.b);
    else if (e.type == EV_OFF) {
      for (auto &v : voices) if (v.active && v.note == e.a) v.stage = Voice::RELEASE;
    } else {
      for (auto &v : voices) if (v.active) v.stage = Voice::RELEASE;
    }
  }
  evTail.store(tail, std::memory_order_release);

  // Parameters follow their targets; coefficients are only recalculated when something moved.
  for (int i = 0; i < PARAM_COUNT; i++) {
    const float t = target[i].load(std::memory_order_relaxed);
    if (cur[i] == t) continue;
    if (PARAM_INFO[i].smooth == PF_SMOOTH && fabsf(t - cur[i]) > 1e-4f) cur[i] += (t - cur[i]) * smoothK;
    else cur[i] = t;
    coefsDirty = true;
  }
  if (coefsDirty) { updateCoefs(); coefsDirty = false; }
  const float bend = bendRatio.load(std::memory_order_relaxed);

  // Voices.
  memset(buf, 0, sizeof(float) * BLOCK);
  const uint32_t tv = engineTicks();
  int sounding = 0;
  for (auto &v : voices) {
    if (!v.active) continue;
    sounding++;
    const float l0 = v.level;
    float l1;
    switch (v.stage) {
      case Voice::ATTACK:
        l1 = l0 + c.attackStep;
        if (l1 >= 1.0f) { l1 = 1.0f; v.stage = Voice::DECAY; }
        break;
      case Voice::DECAY:
        l1 = c.sustain + (l0 - c.sustain) * c.decayCoef;
        break;
      default:
        l1 = l0 * c.releaseCoef;
        if (l1 < 0.0005f) { l1 = 0; v.active = false; }
        break;
    }
    v.level = l1;
    const float g = l0 * v.vel * 0.5f, dg = (l1 - l0) * v.vel * 0.5f / BLOCK;
    const float inc1 = v.inc * bend, inc2 = inc1 * c.detune;
    switch (c.wave) {
      case SINE: voiceLoop<SINE>(buf, v.phase1, v.phase2, inc1, inc2, g, dg, sineTable); break;
      case TRIANGLE: voiceLoop<TRIANGLE>(buf, v.phase1, v.phase2, inc1, inc2, g, dg, sineTable); break;
      case SAW: voiceLoop<SAW>(buf, v.phase1, v.phase2, inc1, inc2, g, dg, sineTable); break;
      default: voiceLoop<SQUARE>(buf, v.phase1, v.phase2, inc1, inc2, g, dg, sineTable); break;
    }
  }
  const uint32_t voiceTicks = engineTicks() - tv;

  // Effects on the mix.
  for (int i = 0; i < BLOCK; i++) {
    const float mix = buf[i] * 0.3f;

    // Resonant low-pass (zero-delay state-variable filter; stable at any setting).
    const float v3 = mix - ic2;
    const float v1 = c.a1 * ic1 + c.a2 * v3;
    const float v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    float s = v2;

    // Echo.
    int readPos = echoPos - c.echoLen;
    if (readPos < 0) readPos += DELAY_MAX;
    const float echo = echoBuf[readPos] / 32768.0f;
    echoBuf[echoPos] = (int16_t)(fmaxf(-1.0f, fminf(1.0f, s + echo * c.echoFb)) * 32767.0f);
    if (++echoPos >= DELAY_MAX) echoPos = 0;
    s += echo * c.echoMix;
    s = (s + reverb(s) * c.revMix) * c.vol;

    // Soft clip so loud chords saturate instead of crackling.
    if (s > 3.0f) s = 3.0f; else if (s < -3.0f) s = -3.0f;
    buf[i] = s * (27.0f + s * s) / (27.0f + 9.0f * s * s);
  }

  // Meter.
  const uint32_t total = engineTicks() - t0;
  ticksTotal += total;
  ticksVoices += voiceTicks;
  if (total > ticksPeak) ticksPeak = total;
  blocks++;
  voiceBlocks += sounding;
  voicesNow = sounding;
}

void Engine::render(int16_t *out, int frames) {
  float buf[BLOCK];
  for (int done = 0; done < frames; done += BLOCK) {
    renderBlock(buf);
    for (int i = 0; i < BLOCK; i++) {
      const int16_t s = (int16_t)(buf[i] * 30000.0f);
      *out++ = s;
      *out++ = s;
    }
  }
}

Engine::Stats Engine::takeStats() {
  Stats s{};
  s.voices = voicesNow;
  if (blocks) {
    const float blockTicks = BLOCK / sr * engineTicksPerSecond();
    s.cpu = ticksTotal / (blockTicks * blocks);
    s.peak = ticksPeak / blockTicks;
    s.effects = (ticksTotal - ticksVoices) / (blockTicks * blocks);
    if (voiceBlocks) s.perVoice = ticksVoices / (blockTicks * voiceBlocks);
  }
  ticksTotal = ticksVoices = ticksPeak = blocks = voiceBlocks = 0;
  return s;
}
