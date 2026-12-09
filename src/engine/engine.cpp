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
static ENGINE_HOT_DATA const int COMB_LEN[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static ENGINE_HOT_DATA const int AP_LEN[4] = {556, 441, 341, 225};

enum { SINE, TRIANGLE, SAW, SQUARE };
enum { LP12, LP24, BAND, HIGH };
enum : uint8_t { ATTACK, DECAY, RELEASE };

static const float TAB_AMP = 27000.0f;       // wave tables are stored as 16-bit numbers this large
static const float GT_PER_OCT = 16.0f, GT_BASE_HZ = 20.0f;
static const float VOICE_GAIN = 0.15f;       // one voice at full level, 12 dB under a channel's full scale

void Engine::init(float sampleRate) {
  sr = sampleRate;

  // Wave tables. The saw tables are built by adding sine harmonics; combBuf is free to use
  // as working space here because it is cleared just below.
  for (int i = 0; i <= TAB; i++) sineTab[i] = (int16_t)lrintf(sinf(2.0f * (float)M_PI * i / TAB) * TAB_AMP);
  float *acc = combBuf[0];
  for (int t = 0; t < SAW_TABLES; t++) {
    const int harmonics = (1 << t) < 400 ? (1 << t) : 400;
    for (int i = 0; i < TAB; i++) acc[i] = 0;
    for (int h = 1; h <= harmonics; h++) {
      const float a = -2.0f / ((float)M_PI * h);
      for (int i = 0; i < TAB; i++) acc[i] += a * sineTab[(h * i) & (TAB - 1)];
    }
    for (int i = 0; i < TAB; i++) sawTab[t][i] = (int16_t)lrintf(acc[i]);
    sawTab[t][TAB] = sawTab[t][0];
  }

  gtN = 0;
  for (int i = 0; i < GT_MAX; i++) {
    const float f = GT_BASE_HZ * powf(2.0f, i / GT_PER_OCT);
    if (f > 0.45f * sr) break;
    gTab[gtN++] = tanf((float)M_PI * f / sr);
  }

  if (!echoBuf) echoBuf = (int16_t *)engineBigAlloc(DELAY_MAX * sizeof(int16_t));
  memset(echoBuf, 0, DELAY_MAX * sizeof(int16_t));
  memset(combBuf, 0, sizeof(combBuf));
  memset(apBuf, 0, sizeof(apBuf));
  memset(combStore, 0, sizeof(combStore));
  memset(combPos, 0, sizeof(combPos));
  memset(apPos, 0, sizeof(apPos));
  memset(chanPeak, 0, sizeof(chanPeak));
  smoothK = 1.0f - expf(-BLOCK / (0.010f * sr));          // 10 ms glide
  limiterRelease = 1.0f - expf(-BLOCK / (0.150f * sr));   // 150 ms

  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    bendRatio[ch].store(1.0f);
    for (int i = 0; i < PARAM_COUNT; i++) { cur[ch][i] = PARAM_INFO[i].def; target[ch][i].store(cur[ch][i]); }
  }
  for (int ch = 0; ch < NUM_CHANNELS; ch++) updateChannel(ch);
  updateGlobal();
  updateMixer();
  for (int ch = 0; ch < NUM_CHANNELS; ch++) mix[ch] = {cc[ch].gainL, cc[ch].gainR, cc[ch].echoSend, cc[ch].revSend};
  volNow = g.vol;
}

// ---------- control thread ----------

void Engine::push(Event e) {
  uint32_t h = evHead.load(std::memory_order_relaxed);
  if (h - evTail.load(std::memory_order_acquire) >= EVQ) return;   // full: drop
  evq[h % EVQ] = e;
  evHead.store(h + 1, std::memory_order_release);
}

static inline bool channelOk(int ch) { return ch >= 0 && ch < Engine::NUM_CHANNELS; }

void Engine::noteOn(int ch, uint8_t note, uint8_t velocity) {
  if (channelOk(ch)) push({EV_ON, (uint8_t)ch, (uint8_t)(note & 127), velocity});
}
void Engine::noteOff(int ch, uint8_t note) {
  if (channelOk(ch)) push({EV_OFF, (uint8_t)ch, (uint8_t)(note & 127), 0});
}
void Engine::allNotesOff(int ch) { push({EV_ALL_OFF, (uint8_t)(channelOk(ch) ? ch : 255), 0, 0}); }

void Engine::setBend(int ch, float semitones) {
  if (channelOk(ch)) bendRatio[ch].store(powf(2.0f, semitones / 12.0f), std::memory_order_relaxed);
}

void Engine::setParam(int ch, int id, float value) {
  if (id < 0 || id >= PARAM_COUNT || !channelOk(ch)) return;
  ch = slot(ch, id);
  value = paramClamp(id, value);
  if (target[ch][id].load(std::memory_order_relaxed) == value) return;
  target[ch][id].store(value, std::memory_order_relaxed);
  dirty.fetch_or(1u << ch, std::memory_order_release);
  changeCount.fetch_add(1, std::memory_order_relaxed);
}

float Engine::getParam(int ch, int id) const {
  if (id < 0 || id >= PARAM_COUNT || !channelOk(ch)) return 0;
  return target[slot(ch, id)][id].load(std::memory_order_relaxed);
}

// ---------- audio thread ----------

void Engine::startNote(uint8_t ch, uint8_t note, uint8_t velocity) {
  Voice *v = nullptr;
  for (auto &x : voices) if (x.active && x.ch == ch && x.note == note) v = &x;   // retrigger the same note
  if (!v) for (auto &x : voices) if (!x.active) { v = &x; break; }               // a free voice
  if (!v) for (auto &x : voices) if (x.stage == RELEASE && (!v || x.level < v->level)) v = &x;
  if (!v) for (auto &x : voices) if (!v || x.started < v->started) v = &x;       // steal the oldest
  if (!v->active) {
    v->level = v->fLevel = 0;
    v->ic1 = v->ic2 = v->ic3 = v->ic4 = 0;
    v->filterReady = false;
  }
  v->active = true;
  v->ch = ch;
  v->note = note;
  v->inc = 440.0f * powf(2.0f, (note - 69) / 12.0f) / sr;
  v->stage = v->fStage = ATTACK;
  float x = velocity / 127.0f;
  v->vel = 0.25f + 0.75f * x * x;  // soft keys stay audible
  v->started = ++noteCounter;
}

// Parameters glide to their targets; a channel's coefficients are only recalculated while
// one of its parameters is moving.
void Engine::followParams() {
  moving |= dirty.exchange(0, std::memory_order_acquire);
  if (!moving) return;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    if (!(moving & (1u << ch))) continue;
    bool gliding = false;
    for (int i = 0; i < PARAM_COUNT; i++) {
      const float t = target[ch][i].load(std::memory_order_relaxed);
      if (cur[ch][i] == t) continue;
      if (PARAM_INFO[i].smooth == PF_SMOOTH && fabsf(t - cur[ch][i]) > 1e-4f) {
        cur[ch][i] += (t - cur[ch][i]) * smoothK;
        gliding = true;
      } else {
        cur[ch][i] = t;
      }
    }
    if (!gliding) moving &= ~(1u << ch);
    updateChannel(ch);
    if (ch == 0) updateGlobal();
  }
  updateMixer();
}

void Engine::updateChannel(int ch) {
  const float *p = cur[ch];
  ChanCoefs &c = cc[ch];
  auto real = [p](int id) { return paramReal(id, p[id]); };
  c.wave = (int)p[P_wave];
  // Envelope rates are per block: the level moves once per block and is ramped in between.
  c.attackStep = BLOCK / (real(P_attack) * sr);
  c.decayCoef = expf(-BLOCK / (real(P_decay) * sr));
  c.releaseCoef = expf(-BLOCK / (real(P_release) * sr));
  c.sustain = p[P_sustain];
  c.fAttackStep = BLOCK / (real(P_fAttack) * sr);
  c.fDecayCoef = expf(-BLOCK / (real(P_fDecay) * sr));
  c.fReleaseCoef = expf(-BLOCK / (real(P_fRelease) * sr));
  c.fSustain = p[P_fSustain];
  c.detune = powf(2.0f, real(P_detune) / 1200.0f);

  // Filter. The cutoff is kept as a position in gTab (16 steps per octave), so that the
  // envelope and key tracking are plain additions for each voice.
  c.filterType = (int)p[P_filterType];
  c.cutIdx = GT_PER_OCT * log2f(real(P_cutoff) / GT_BASE_HZ);
  c.envIdx = (p[P_filterEnv] * 2.0f - 1.0f) * 8.0f * GT_PER_OCT;   // up to 8 octaves either way
  c.keyIdx = p[P_keyTrack] * GT_PER_OCT / 12.0f;                   // steps per semitone away from middle C
  c.k = 2.0f - 1.9f * p[P_resonance];
  if (c.filterType == LP24) c.k = sqrtf(c.k);                      // two stages: each needs half the peak (in dB)
}

void Engine::updateMixer() {
  bool anySolo = false;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) if (cur[ch][P_solo] >= 0.5f) anySolo = true;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const float *p = cur[ch];
    ChanCoefs &c = cc[ch];
    const bool on = p[P_mute] < 0.5f && (!anySolo || p[P_solo] >= 0.5f);
    const float lv = p[P_level] * 1.25f;                // 0.8 on the knob is unity
    const float gain = on ? lv * lv : 0.0f;
    // Pan keeps left + right constant, so on today's single (mono) amp it changes nothing.
    c.gainL = gain * 2.0f * (1.0f - p[P_pan]);
    c.gainR = gain * 2.0f * p[P_pan];
    c.echoSend = gain * p[P_echoSend] * 0.7f;
    c.revSend = gain * p[P_reverbSend] * 0.0375f;
  }
}

void Engine::updateGlobal() {
  const float *p = cur[0];
  g.echoLen = (int)(paramReal(P_echoTime, p[P_echoTime]) * sr);
  if (g.echoLen >= DELAY_MAX) g.echoLen = DELAY_MAX - 1;
  g.echoFb = p[P_echoFeedback] * 0.85f;
  g.revFb = 0.7f + p[P_reverbSize] * 0.28f;
  g.revDamp = p[P_reverbDamp] * 0.4f;
  g.vol = p[P_volume] * p[P_volume] * 1.4f;
}

// Reverb for one block, in place: 8 parallel damped combs into 4 allpasses in a row.
// It works through one delay line at a time (every line is longer than a block), which
// keeps that line's position and state in registers.
ENGINE_HOT void Engine::reverbBlock(float *x) {
  float acc[BLOCK];
  for (int i = 0; i < BLOCK; i++) acc[i] = 0;
  const float damp = g.revDamp, keep = 1.0f - g.revDamp, fb = g.revFb;
  for (int c = 0; c < 8; c++) {
    float *buf = combBuf[c];
    const int len = COMB_LEN[c];
    int pos = combPos[c];
    float store = combStore[c];
    for (int i = 0; i < BLOCK; i++) {
      const float y = buf[pos];
      store = y * keep + store * damp;        // high frequencies fade faster
      buf[pos] = x[i] + store * fb;
      if (++pos >= len) pos = 0;
      acc[i] += y;
    }
    combPos[c] = pos;
    combStore[c] = store;
  }
  for (int c = 0; c < 4; c++) {
    float *buf = apBuf[c];
    const int len = AP_LEN[c];
    int pos = apPos[c];
    for (int i = 0; i < BLOCK; i++) {
      const float delayed = buf[pos], in = acc[i];
      buf[pos] = in + delayed * 0.5f;
      acc[i] = delayed - in;
      if (++pos >= len) pos = 0;
    }
    apPos[c] = pos;
  }
  for (int i = 0; i < BLOCK; i++) x[i] = acc[i];
}

// One table sample, with a straight line between neighbouring entries.
static ENGINE_INLINE float tabRead(const int16_t *tab, uint32_t phase) {
  const uint32_t i = phase >> 22;
  const float frac = (float)(phase & 0x3FFFFF) * (1.0f / 4194304.0f);
  const int a = tab[i], b = tab[i + 1];
  return (float)a + (float)(b - a) * frac;
}

// One oscillator sample at table scale. WAVE is a compile-time constant, so each wave gets
// its own tight loop.
template <int WAVE>
static ENGINE_INLINE float osc(uint32_t phase, const int16_t *tab) {
  if (WAVE == TRIANGLE) return fabsf((float)(int32_t)phase) * (2.0f * TAB_AMP / 2147483648.0f) - TAB_AMP;
  if (WAVE == SQUARE) return tabRead(tab, phase + 0x80000000u) - tabRead(tab, phase);
  return tabRead(tab, phase);
}

// Writes one block of a voice's two oscillators to out.
template <int WAVE>
static ENGINE_INLINE void oscLoop(float *out, uint32_t &phase1, uint32_t &phase2, uint32_t inc1, uint32_t inc2, const int16_t *tab) {
  uint32_t p1 = phase1, p2 = phase2;
  for (int i = 0; i < Engine::BLOCK; i++) {
    out[i] = (osc<WAVE>(p1, tab) + osc<WAVE>(p2, tab)) * (1.0f / TAB_AMP);
    p1 += inc1;
    p2 += inc2;
  }
  phase1 = p1;
  phase2 = p2;
}

// The filter is a zero-delay state-variable filter (stable at any setting). Its
// coefficients a[] move by d[] per sample, so cutoff sweeps have no steps in them.
#define FILTER_STEP \
  a1 += d[0]; a2 += d[1]; a3 += d[2]; \
  const float in = x[i]; \
  const float v3 = in - ic2; \
  const float v1 = a1 * ic1 + a2 * v3;      /* band-pass */ \
  const float v2 = ic2 + a2 * ic1 + a3 * v3; /* low-pass */ \
  ic1 = 2.0f * v1 - ic1; \
  ic2 = 2.0f * v2 - ic2;

// Low-pass filters one block in place (the first stage of the 24 dB mode).
static ENGINE_INLINE void filterStage(float *x, float &state1, float &state2, const float *a, const float *d) {
  float ic1 = state1, ic2 = state2, a1 = a[0], a2 = a[1], a3 = a[2];
  for (int i = 0; i < Engine::BLOCK; i++) {
    FILTER_STEP
    x[i] = v2;
  }
  state1 = ic1;
  state2 = ic2;
}

// Filters one block and adds it to out, with the gain ramping from `gain` by `dg` per sample.
// TYPE is a compile-time constant, so each filter type gets its own tight loop.
template <int TYPE>
static ENGINE_INLINE void filterToChannel(const float *x, float *out, float &state1, float &state2, const float *a, const float *d,
                            float k, float gain, float dg) {
  float ic1 = state1, ic2 = state2, a1 = a[0], a2 = a[1], a3 = a[2];
  for (int i = 0; i < Engine::BLOCK; i++) {
    FILTER_STEP
    gain += dg;
    if (TYPE == BAND) out[i] += v1 * gain;
    else if (TYPE == HIGH) out[i] += (in - k * v1 - v2) * gain;
    else out[i] += v2 * gain;
  }
  state1 = ic1;
  state2 = ic2;
}

// Moves an envelope on by one block and returns its new level.
static ENGINE_INLINE float envStep(uint8_t &stage, float level, float attackStep, float decayCoef, float sustain, float releaseCoef) {
  if (stage == ATTACK) {
    level += attackStep;
    if (level >= 1.0f) { level = 1.0f; stage = DECAY; }
    return level;
  }
  if (stage == DECAY) return sustain + (level - sustain) * decayCoef;
  return level * releaseCoef;
}

// Rounds off peaks: straight through for quiet sound, bending to a flat top of +/-1 at 1.5.
static ENGINE_INLINE float softClip(float s) {
  if (s > 1.5f) return 1.0f;
  if (s < -1.5f) return -1.0f;
  return s - s * s * s * (4.0f / 27.0f);
}

ENGINE_HOT void Engine::renderBlock(float *left, float *right) {
  const uint32_t t0 = engineTicks();

  // Note events.
  uint32_t tail = evTail.load(std::memory_order_relaxed);
  const uint32_t head = evHead.load(std::memory_order_acquire);
  for (; tail != head; tail++) {
    const Event e = evq[tail % EVQ];
    if (e.type == EV_ON) startNote(e.ch, e.a, e.b);
    else if (e.type == EV_OFF) {
      for (auto &v : voices) if (v.active && v.ch == e.ch && v.note == e.a) v.stage = v.fStage = RELEASE;
    } else {
      for (auto &v : voices) if (v.active && (e.ch == 255 || v.ch == e.ch)) v.stage = v.fStage = RELEASE;
    }
  }
  evTail.store(tail, std::memory_order_release);

  followParams();

  // Voices: oscillators -> filter -> amp envelope -> the channel's buffer.
  const uint32_t tv = engineTicks();
  uint32_t used = 0;       // channels with something in their buffer
  int sounding = 0;
  float tmp[BLOCK];
  for (auto &v : voices) {
    if (!v.active) continue;
    sounding++;
    const ChanCoefs &c = cc[v.ch];
    float *cb = chanBuf[v.ch];
    if (!(used & (1u << v.ch))) { memset(cb, 0, sizeof(float) * BLOCK); used |= 1u << v.ch; }

    const float inc = v.inc * bendRatio[v.ch].load(std::memory_order_relaxed);
    const uint32_t inc1 = (uint32_t)(inc * 4294967296.0f), inc2 = (uint32_t)(inc * c.detune * 4294967296.0f);
    // The saw table with the most harmonics that still fit under half the sample rate.
    int t = __builtin_clz(inc2 | 1) - 1;
    if (t < 0) t = 0; else if (t >= SAW_TABLES) t = SAW_TABLES - 1;
    switch (c.wave) {
      case SINE: oscLoop<SINE>(tmp, v.phase1, v.phase2, inc1, inc2, sineTab); break;
      case TRIANGLE: oscLoop<TRIANGLE>(tmp, v.phase1, v.phase2, inc1, inc2, sineTab); break;
      case SAW: oscLoop<SAW>(tmp, v.phase1, v.phase2, inc1, inc2, sawTab[t]); break;
      default: oscLoop<SQUARE>(tmp, v.phase1, v.phase2, inc1, inc2, sawTab[t]); break;
    }

    // Filter: cutoff knob + envelope + key tracking, looked up as g = tan(pi f / sr).
    v.fLevel = envStep(v.fStage, v.fLevel, c.fAttackStep, c.fDecayCoef, c.fSustain, c.fReleaseCoef);
    float idx = c.cutIdx + c.envIdx * v.fLevel + c.keyIdx * (v.note - 60);
    if (idx < 0) idx = 0; else if (idx > gtN - 1.001f) idx = gtN - 1.001f;
    const int gi = (int)idx;
    const float gg = gTab[gi] + (gTab[gi + 1] - gTab[gi]) * (idx - gi);
    float a[3], d[3];
    a[0] = 1.0f / (1.0f + gg * (gg + c.k));
    a[1] = gg * a[0];
    a[2] = gg * a[1];
    if (!v.filterReady) { v.a1 = a[0]; v.a2 = a[1]; v.a3 = a[2]; v.filterReady = true; }
    d[0] = (a[0] - v.a1) * (1.0f / BLOCK);
    d[1] = (a[1] - v.a2) * (1.0f / BLOCK);
    d[2] = (a[2] - v.a3) * (1.0f / BLOCK);
    const float from[3] = {v.a1, v.a2, v.a3};
    v.a1 = a[0]; v.a2 = a[1]; v.a3 = a[2];

    // Amp envelope, ramped across the block inside the filter loop.
    const float l0 = v.level;
    float l1 = envStep(v.stage, l0, c.attackStep, c.decayCoef, c.sustain, c.releaseCoef);
    if (v.stage == RELEASE && l1 < 0.0005f) { l1 = 0; v.active = false; }
    v.level = l1;
    const float gain = l0 * v.vel * VOICE_GAIN, dg = (l1 - l0) * v.vel * VOICE_GAIN * (1.0f / BLOCK);
    switch (c.filterType) {
      case LP24:
        filterStage(tmp, v.ic3, v.ic4, from, d);
        filterToChannel<LP12>(tmp, cb, v.ic1, v.ic2, from, d, c.k, gain, dg);
        break;
      case BAND: filterToChannel<BAND>(tmp, cb, v.ic1, v.ic2, from, d, c.k, gain, dg); break;
      case HIGH: filterToChannel<HIGH>(tmp, cb, v.ic1, v.ic2, from, d, c.k, gain, dg); break;
      default: filterToChannel<LP12>(tmp, cb, v.ic1, v.ic2, from, d, c.k, gain, dg); break;
    }
  }
  const uint32_t voiceTicks = engineTicks() - tv;

  // Mixer: each channel to the left/right bus and to the echo and reverb sends.
  memset(left, 0, sizeof(float) * BLOCK);
  memset(right, 0, sizeof(float) * BLOCK);
  memset(echoIn, 0, sizeof(echoIn));
  memset(revIn, 0, sizeof(revIn));
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const ChanCoefs &c = cc[ch];
    MixGains &m = mix[ch];
    if (used & (1u << ch)) {
      const float *cb = chanBuf[ch];
      float gl = m.l, gr = m.r, ge = m.echo, gv = m.rev, peak = 0;
      const float dl = (c.gainL - gl) * (1.0f / BLOCK), dr = (c.gainR - gr) * (1.0f / BLOCK);
      const float de = (c.echoSend - ge) * (1.0f / BLOCK), dv = (c.revSend - gv) * (1.0f / BLOCK);
      for (int i = 0; i < BLOCK; i++) {
        const float s = cb[i];
        gl += dl; gr += dr; ge += de; gv += dv;
        left[i] += s * gl;
        right[i] += s * gr;
        echoIn[i] += s * ge;
        revIn[i] += s * gv;
        const float mag = fabsf(s);
        if (mag > peak) peak = mag;
      }
      peak *= 0.5f * (c.gainL + c.gainR);
      if (peak > chanPeak[ch]) chanPeak[ch] = peak;
    }
    m = {c.gainL, c.gainR, c.echoSend, c.revSend};
  }

  // Shared effects and master volume. (setMuted fades the master over 4 blocks.)
  const float muteTarget = muted.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
  if (muteNow < muteTarget) muteNow += 0.25f;
  else if (muteNow > muteTarget) muteNow -= 0.25f;
  const float dvol = (g.vol * muteNow - volNow) * (1.0f / BLOCK);
  reverbBlock(revIn);
  const float echoFb = g.echoFb;
  const int echoLen = g.echoLen;
  float peak = 0;
  for (int i = 0; i < BLOCK; i++) {
    int readPos = echoPos - echoLen;
    if (readPos < 0) readPos += DELAY_MAX;
    const float echo = echoBuf[readPos] * (1.0f / 32768.0f);
    float keep = echoIn[i] + echo * echoFb;
    if (keep > 1.0f) keep = 1.0f; else if (keep < -1.0f) keep = -1.0f;
    echoBuf[echoPos] = (int16_t)(keep * 32767.0f);
    if (++echoPos >= DELAY_MAX) echoPos = 0;
    const float wet = echo + revIn[i];
    volNow += dvol;
    const float l = (left[i] + wet) * volNow, r = (right[i] + wet) * volNow;
    left[i] = l;
    right[i] = r;
    const float ml = fabsf(l), mr = fabsf(r);
    if (ml > peak) peak = ml;
    if (mr > peak) peak = mr;
  }
  volNow = g.vol * muteNow;

  // Limiter: turns the whole mix down when it would pass full scale, and lets it back up
  // over 150 ms. The soft clip after it rounds off whatever still gets through.
  const float want = peak > 1.0f ? 1.0f / peak : 1.0f;
  const float lim1 = want < limiterGain ? want : limiterGain + (want - limiterGain) * limiterRelease;
  float lim = limiterGain;
  const float dlim = (lim1 - lim) * (1.0f / BLOCK);
  for (int i = 0; i < BLOCK; i++) {
    lim += dlim;
    left[i] = softClip(left[i] * lim);
    right[i] = softClip(right[i] * lim);
  }
  limiterGain = lim1;
  isQuiet.store(sounding == 0 && peak < 1e-4f, std::memory_order_relaxed);

  // Meter.
  const uint32_t total = engineTicks() - t0;
  ticksTotal += total;
  ticksVoices += voiceTicks;
  if (total > ticksPeak) ticksPeak = total;
  blocks++;
  voiceBlocks += sounding;
  voicesNow = sounding;
}

ENGINE_HOT void Engine::render(int16_t *out, int frames) {
  float left[BLOCK], right[BLOCK];
  for (int done = 0; done < frames; done += BLOCK) {
    renderBlock(left, right);
    for (int i = 0; i < BLOCK; i++) {
      *out++ = (int16_t)(left[i] * 30000.0f);
      *out++ = (int16_t)(right[i] * 30000.0f);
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
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const float x = sqrtf(chanPeak[ch]) * 255.0f;   // square root: quiet sounds still show
    s.level[ch] = x > 255.0f ? 255 : (uint8_t)x;
    chanPeak[ch] = 0;
  }
  ticksTotal = ticksVoices = ticksPeak = blocks = voiceBlocks = 0;
  return s;
}
