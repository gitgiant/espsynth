// One voice: oscillators, FM, pluck and wavetable sources, filter and envelopes (Engine::renderVoice).
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>


// Adds one block of an oscillator to out. The pitch, the gain and (for a pulse) the width
// all move in a straight line across the block. WAVE is a compile-time constant, so each
// wave gets its own tight loop. A pulse is two saws a pulse-width apart.
template <int WAVE>
static ENGINE_INLINE void oscLoop(float *out, uint32_t &phase, uint32_t inc, int32_t dinc, float g, float dg,
                                  const int16_t *tab, uint32_t width, int32_t dwidth) {
  uint32_t p = phase;
  for (int i = 0; i < Engine::BLOCK; i++) {
    float s;
    if (WAVE == TRIANGLE) s = fabsf((float)(int32_t)p) * (2.0f * TAB_AMP / 2147483648.0f) - TAB_AMP;
    else if (WAVE == PULSE) { s = tabRead(tab, p + width) - tabRead(tab, p); width += dwidth; }
    else s = tabRead(tab, p);
    out[i] += s * g;
    g += dg;
    p += inc;
    inc += dinc;
  }
  phase = p;
}

static ENGINE_HOT void oscRun(int wave, float *out, uint32_t &phase, uint32_t inc, int32_t dinc, float g, float dg,
                              const int16_t *tab, uint32_t width, int32_t dwidth) {
  switch (wave) {
    case SINE: oscLoop<SINE>(out, phase, inc, dinc, g, dg, tab, width, dwidth); break;
    case TRIANGLE: oscLoop<TRIANGLE>(out, phase, inc, dinc, g, dg, tab, width, dwidth); break;
    case SAW: oscLoop<SAW>(out, phase, inc, dinc, g, dg, tab, width, dwidth); break;
    default: oscLoop<PULSE>(out, phase, inc, dinc, g, dg, tab, width, dwidth); break;
  }
}

// One sample of a wavetable level that is 2^bits samples long.
static ENGINE_INLINE float wtRead(const int16_t *tab, uint32_t phase, int bits) {
  const uint32_t i = phase >> (32 - bits);
  const float frac = (float)((phase << bits) >> 8) * (1.0f / 16777216.0f);
  const int a = tab[i], b = tab[i + 1];
  return (float)a + (float)(b - a) * frac;
}

// Adds one block of a wavetable oscillator to out: two neighbouring frames, each with its own
// gain moving in a straight line (the blend between them and the oscillator's level in one).
// With `two` false only the first frame is read: the position is resting exactly on it.
static ENGINE_HOT void wtRun(float *out, uint32_t &phase, uint32_t inc, int32_t dinc, const int16_t *fa, const int16_t *fb, int bits,
                             float ga, float dga, float gb, float dgb, bool two) {
  uint32_t p = phase;
  if (two) {
    for (int i = 0; i < Engine::BLOCK; i++) {
      out[i] += wtRead(fa, p, bits) * ga + wtRead(fb, p, bits) * gb;
      ga += dga; gb += dgb;
      p += inc;
      inc += dinc;
    }
  } else {
    for (int i = 0; i < Engine::BLOCK; i++) {
      out[i] += wtRead(fa, p, bits) * ga;
      ga += dga;
      p += inc;
      inc += dinc;
    }
  }
  phase = p;
}

// A wave worked out directly from its phase s (0..1), with sharp edges. Matches the shapes
// and polarity of the table oscillators. Only used for a synced oscillator.
template <int WAVE>
static ENGINE_INLINE float rawWave(float s, float edge, float dc, const int16_t *sine) {
  if (WAVE == SAW) return 2.0f * s - 1.0f;
  if (WAVE == PULSE) return (s < edge ? 1.0f : -1.0f) + dc;
  if (WAVE == TRIANGLE) return 1.0f - 4.0f * fabsf(s - 0.5f);
  return tabRead(sine, (uint32_t)(s * 4294967296.0f)) * (1.0f / TAB_AMP);
}

// Oscillator 2 synced to oscillator 1: each time the master (phase m) starts a new cycle,
// the slave starts again too. That restart is a sharp step, as are a saw's and a pulse's
// own edges, and a sharp step would alias; so each step is rounded off over the sample
// before and the sample after it (PolyBLEP). To reach the sample before, the output runs
// one sample late (`hold`).
template <int WAVE>
static ENGINE_INLINE void syncLoop(float *out, uint32_t m, uint32_t mInc, int32_t mDinc, uint32_t &phase, float sInc, float sDinc,
                                   float width, float g, float dg, float &holdRef, const int16_t *sine) {
  float s = (float)(phase >> 8) * (1.0f / 16777216.0f);
  float hold = holdRef;
  const float edge = 1.0f - width, dc = 2.0f * width - 1.0f;
  // One division per block instead of one per step: 1 / (the middle of the block's pitch).
  const float mPerSample = 1.0f / ((float)mInc + 16.0f * (float)mDinc + 1.0f);
  const float sPerSample = 1.0f / (sInc + 16.0f * sDinc + 1e-9f);
  const float start = rawWave<WAVE>(0.0f, edge, dc, sine);
  for (int i = 0; i < Engine::BLOCK; i++) {
    const uint32_t before = m;
    m += mInc;
    mInc += mDinc;
    s += sInc;
    float step = 0, t = 0;                     // a step this high happened t samples ago (0..1)
    if (m < before) {                          // the master wrapped: restart the slave
      t = (float)m * mPerSample;
      if (t > 1.0f) t = 1.0f;
      float was = s - t * sInc;                // where the slave had got to
      if (was >= 1.0f) was -= 1.0f;
      step = start - rawWave<WAVE>(was, edge, dc, sine);
      s = t * sInc;
    } else if (s >= 1.0f) {                    // the slave's own wrap
      s -= 1.0f;
      t = s * sPerSample;
      step = WAVE == SAW ? -2.0f : WAVE == PULSE ? 2.0f : 0.0f;
    } else if (WAVE == PULSE && s >= edge && s - sInc < edge) {   // a pulse's falling edge
      t = (s - edge) * sPerSample;
      step = -2.0f;
    }
    if (t > 1.0f) t = 1.0f;
    const float u = 1.0f - t;
    out[i] += (hold + 0.5f * step * t * t) * g;
    hold = rawWave<WAVE>(s, edge, dc, sine) - 0.5f * step * u * u;
    g += dg;
    sInc += sDinc;
  }
  if (s >= 1.0f) s = 0;
  phase = (uint32_t)(s * 4294967296.0f);
  holdRef = hold;
}

static ENGINE_HOT void syncRun(int wave, float *out, uint32_t m, uint32_t mInc, int32_t mDinc, uint32_t &phase, float sInc, float sDinc,
                               float width, float g, float dg, float &hold, const int16_t *sine) {
  switch (wave) {
    case SINE: syncLoop<SINE>(out, m, mInc, mDinc, phase, sInc, sDinc, width, g, dg, hold, sine); break;
    case TRIANGLE: syncLoop<TRIANGLE>(out, m, mInc, mDinc, phase, sInc, sDinc, width, g, dg, hold, sine); break;
    case SAW: syncLoop<SAW>(out, m, mInc, mDinc, phase, sInc, sDinc, width, g, dg, hold, sine); break;
    default: syncLoop<PULSE>(out, m, mInc, mDinc, phase, sInc, sDinc, width, g, dg, hold, sine); break;
  }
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
template <class Env>
static ENGINE_INLINE float envStep(uint8_t &stage, float level, const Env &e) {
  if (stage == ATTACK) {
    level += e.attackStep;
    if (level >= 1.0f) { level = 1.0f; stage = DECAY; }
    return level;
  }
  if (stage == DECAY) return e.sustain + (level - e.sustain) * e.decayCoef;
  return level * e.releaseCoef;
}



// Analog source: three oscillators (stacked for unison), ring, sub and noise, added to tmp.
// Also the Wavetable source, which is the same except for what the three oscillators play.
ENGINE_HOT void Engine::analogSource(Voice &v, const ChanCoefs &c, float base, const float *mod, float *tmp) {
  const float PER_SAMPLE = 1.0f / BLOCK;
  // Wavetable: where in the table the block starts and ends. Two neighbouring frames are
  // blended, so within one block the position stays between the same two (it can still
  // cross the whole table in 5 ms).
  const bool wt = v.mode == MODE_WAVETABLE;
  const int16_t *wtFrame = nullptr;
  float wtA0 = 0, wtA1 = 0, wtB0 = 0, wtB1 = 0;      // the two frames' gains when the block starts and ends
  bool wtTwo = false;
  if (wt) {
    float end = clamp(c.wtPos + mod[MD_TABLE] * (WT_FRAMES - 1), 0.0f, (float)(WT_FRAMES - 1));
    if (!v.primed) v.wtPos = end;
    const float start = v.wtPos;
    int first = (int)start;
    if (end < start && first > 0 && start == first) first--;       // leaving a frame downwards
    if (first > WT_FRAMES - 2) first = WT_FRAMES - 2;
    end = clamp(end, (float)first, (float)(first + 1));
    v.wtPos = end;
    const float *gain = wtGain + c.wtTable * WT_FRAMES + first;
    const float f0 = start - first, f1 = end - first;
    wtA0 = gain[0] * (1.0f - f0); wtA1 = gain[0] * (1.0f - f1);
    wtB0 = gain[1] * f0; wtB1 = gain[1] * f1;
    wtTwo = f0 != 0 || f1 != 0;
    wtFrame = wtBuf + (c.wtTable * WT_FRAMES + first) * WT_FRAME_LEN;
    if (f0 == 1 && f1 == 1) {                    // resting on the second of the two: read only that one
      wtFrame += WT_FRAME_LEN;
      wtA0 = wtA1 = gain[1];
      wtTwo = false;
    }
  }
  // Where each oscillator's pitch, level and pulse width should be when this block ends.
  float incEnd[OSCS], gainEnd[OSCS];
  uint32_t widthEnd[OSCS];
  for (int o = 0; o < OSCS; o++) {
    float f = base * c.ratio[o];
    if (o > 0 && mod[MD_PITCH + o] != 0) f *= fastExp2(mod[MD_PITCH + o]);
    incEnd[o] = f > MAX_INC ? MAX_INC : f;
    gainEnd[o] = clamp(c.level[o] + mod[MD_LEVEL1 + o], 0.0f, 1.0f) * c.uniGain;
    widthEnd[o] = (uint32_t)(clamp(c.width[o] + mod[MD_WIDTH], 0.05f, 0.95f) * 4294967296.0f);
  }
  const float bendEnd = c.bend * clamp(1.0f + mod[MD_FM], 0.0f, 2.0f);
  const float ringEnd = c.ring * c.uniGain, subEnd = c.sub, noiseEnd = clamp(c.noise + mod[MD_NOISE], 0.0f, 1.0f);
  if (!v.primed) {
    for (int o = 0; o < OSCS; o++) { v.incNow[o] = incEnd[o]; v.oscGain[o] = gainEnd[o]; v.widthNow[o] = widthEnd[o]; }
    v.ringGain = ringEnd; v.subGain = subEnd; v.noiseGain = noiseEnd; v.bend = bendEnd;
  }
  int32_t dwidth[OSCS];
  for (int o = 0; o < OSCS; o++) dwidth[o] = (int32_t)(widthEnd[o] - v.widthNow[o]) / BLOCK;

  // Oscillators, once for each stacked copy.
  const bool bendOn = v.bend > 0 || bendEnd > 0, ringOn = v.ringGain > 0 || ringEnd > 0 || bendOn;
  for (int u = 0; u < c.unison; u++) {
    const float scale = c.uniRatio[u] * 4294967296.0f;
    uint32_t inc[OSCS];
    int32_t dinc[OSCS];
    for (int o = 0; o < OSCS; o++) {
      inc[o] = (uint32_t)(v.incNow[o] * scale);
      dinc[o] = (int32_t)((uint32_t)(incEnd[o] * scale) - inc[o]) / BLOCK;
    }
    const uint32_t master = v.phase[0][u];     // oscillator 1 before it runs: oscillator 2 may sync to it
    // Adds oscillator o to dst, its gain going from g by dg per sample (1 = full level).
    auto run = [&](int o, float *dst, float g, float dg) __attribute__((always_inline)) {
      if (g == 0 && dg == 0) {                 // silent: only keep its phase moving
        v.phase[o][u] += inc[o] * BLOCK + (uint32_t)dinc[o] * (BLOCK * (BLOCK - 1) / 2);
        return;
      }
      if (wt) {
        // The level with the most harmonics that still fit under half the sample rate.
        const uint32_t top = dinc[o] > 0 ? inc[o] + (uint32_t)dinc[o] * BLOCK : inc[o];
        int level = __builtin_clz(top | 1) - 1;
        if (level < 0) level = 0; else if (level >= WT_LEVELS) level = WT_LEVELS - 1;
        const int16_t *fa = wtFrame + WT_LEVEL_AT[level];
        const float g1 = g + dg * BLOCK;
        wtRun(dst, v.phase[o][u], inc[o], dinc[o], fa, fa + WT_FRAME_LEN, wtLevelBits(level),
              g * wtA0, (g1 * wtA1 - g * wtA0) * PER_SAMPLE, g * wtB0, (g1 * wtB1 - g * wtB0) * PER_SAMPLE, wtTwo);
        return;
      }
      if (o == 1 && c.sync) {
        syncRun(c.wave[1], dst, master, inc[0], dinc[0], v.phase[1][u], (float)inc[1] * (1.0f / 4294967296.0f),
                (float)dinc[1] * (1.0f / 4294967296.0f), (float)widthEnd[1] * (1.0f / 4294967296.0f), g, dg, v.syncHold[u], sineTab);
        return;
      }
      // The saw table with the most harmonics that still fit under half the sample rate.
      const uint32_t top = dinc[o] > 0 ? inc[o] + (uint32_t)dinc[o] * BLOCK : inc[o];
      int t = __builtin_clz(top | 1) - 1;
      if (t < 0) t = 0; else if (t >= SAW_TABLES) t = SAW_TABLES - 1;
      oscRun(c.wave[o], dst, v.phase[o][u], inc[o], dinc[o], g * (1.0f / TAB_AMP), dg * (1.0f / TAB_AMP),
             c.wave[o] >= SAW ? sawTab[t] : sineTab, v.widthNow[o], dwidth[o]);
    };
    if (ringOn) {
      // Ring modulation and FM from 2 need oscillators 1 and 2 on their own before they are mixed.
      float a[BLOCK], b[BLOCK];
      for (int i = 0; i < BLOCK; i++) a[i] = b[i] = 0;
      run(1, b, 1.0f, 0.0f);
      if (bendOn) {
        // The saw table has to leave room for what the bending adds on top.
        const float reach = (float)inc[0] + 3.0f * (bendEnd > v.bend ? bendEnd : v.bend) * (float)inc[1];
        int t = __builtin_clz((reach < 2147483648.0f ? (uint32_t)reach : 0x7FFFFFFFu) | 1) - 1;
        if (t < 0) t = 0; else if (t >= SAW_TABLES) t = SAW_TABLES - 1;
        bendRun(c.wave[0], a, v.phase[0][u], inc[0], dinc[0], 1.0f / TAB_AMP, 0, c.wave[0] >= SAW ? sawTab[t] : sineTab,
                v.widthNow[0], dwidth[0], b, v.bend, (bendEnd - v.bend) * PER_SAMPLE);
      } else run(0, a, 1.0f, 0.0f);
      float ga = v.oscGain[0], gb = v.oscGain[1], gr = v.ringGain;
      const float da = (gainEnd[0] - ga) * PER_SAMPLE, db = (gainEnd[1] - gb) * PER_SAMPLE, dr = (ringEnd - gr) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        tmp[i] += a[i] * ga + b[i] * gb + a[i] * b[i] * gr;
        ga += da; gb += db; gr += dr;
      }
    } else {
      run(0, tmp, v.oscGain[0], (gainEnd[0] - v.oscGain[0]) * PER_SAMPLE);
      run(1, tmp, v.oscGain[1], (gainEnd[1] - v.oscGain[1]) * PER_SAMPLE);
    }
    run(2, tmp, v.oscGain[2], (gainEnd[2] - v.oscGain[2]) * PER_SAMPLE);
  }

  const float fold = clamp(c.fold + mod[MD_FOLD], 0.0f, 1.0f);
  if (fold > 0 || v.foldWet > 0) foldBlock(v, fold, c.foldSide, tmp);

  // Sub oscillator: one octave under oscillator 1, not stacked.
  if (v.subGain > 0 || subEnd > 0) {
    const uint32_t inc = (uint32_t)(v.incNow[0] * 2147483648.0f);
    const int32_t dinc = (int32_t)((uint32_t)(incEnd[0] * 2147483648.0f) - inc) / BLOCK;
    int t = __builtin_clz(inc | 1) - 2;
    if (t < 0) t = 0; else if (t >= SAW_TABLES) t = SAW_TABLES - 1;
    oscRun(c.subWave ? PULSE : SINE, tmp, v.subPhase, inc, dinc, v.subGain * (1.0f / TAB_AMP),
           (subEnd - v.subGain) * (PER_SAMPLE / TAB_AMP), c.subWave ? sawTab[t] : sineTab, 0x80000000u, 0);
  }
  // White noise.
  if (v.noiseGain > 0 || noiseEnd > 0) {
    uint32_t x = v.noise;
    float g = v.noiseGain * (1.0f / 2147483648.0f);
    const float dg = (noiseEnd - v.noiseGain) * (PER_SAMPLE / 2147483648.0f);
    for (int i = 0; i < BLOCK; i++) {
      x = x * 1664525u + 1013904223u;
      tmp[i] += (float)(int32_t)x * g;
      g += dg;
    }
    v.noise = x;
  }
  for (int o = 0; o < OSCS; o++) { v.incNow[o] = incEnd[o]; v.oscGain[o] = gainEnd[o]; v.widthNow[o] = widthEnd[o]; }
  v.ringGain = ringEnd; v.subGain = subEnd; v.noiseGain = noiseEnd; v.bend = bendEnd;
}

// FM source: four sine operators. An operator's output, at its own level and envelope, either
// pushes the phase of the operators it modulates back and forth or is heard (a carrier).
// Operator 4 can also modulate itself (feedback), which turns its sine towards a saw.
ENGINE_HOT void Engine::fmSource(Voice &v, const ChanCoefs &c, float base, const float *mod, float *tmp) {
  const float PER_SAMPLE = 1.0f / BLOCK;
  const float depth = FM_DEPTH * clamp(1.0f + mod[MD_FM], 0.0f, 2.0f);
  const uint8_t *mods = FM_MODS[c.fmAlgo];
  const uint8_t carriers = FM_CARRIERS[c.fmAlgo];
  float op[FM_OPS][BLOCK];
  uint32_t live = 0;                           // operators that made a sound in this block
  for (int o = FM_OPS - 1; o >= 0; o--) {
    const float gEnd = (v.fmLevel[o] = envStep(v.fmStage[o], v.fmLevel[o], c.fmEnv[o])) * c.fmLevel[o];
    float f = base * c.fmRatio[o];
    if (f > MAX_INC) f = MAX_INC;
    if (!v.primed) { v.fmInc[o] = f; v.fmGain[o] = gEnd; }
    uint32_t inc = (uint32_t)(v.fmInc[o] * 4294967296.0f);
    const int32_t dinc = (int32_t)((uint32_t)(f * 4294967296.0f) - inc) / BLOCK;
    float g = v.fmGain[o];
    const float dg = (gEnd - g) * PER_SAMPLE;
    v.fmInc[o] = f;
    v.fmGain[o] = gEnd;
    uint32_t ph = v.fmPhase[o];
    if (g == 0 && gEnd == 0) {                 // silent: only keep its phase moving
      v.fmPhase[o] = ph + inc * BLOCK + (uint32_t)dinc * (BLOCK * (BLOCK - 1) / 2);
      continue;
    }
    float *out = op[o];
    const uint32_t from = mods[o] & live;
    if (o == FM_OPS - 1 && c.fmFeedback > 0) {
      float y1 = v.fmOut1, y2 = v.fmOut2;
      const float fb = c.fmFeedback;
      for (int i = 0; i < BLOCK; i++) {
        const float y = tabRead(sineTab, ph + cyclesToPhase((y1 + y2) * fb)) * (1.0f / TAB_AMP) * g;
        y2 = y1; y1 = y;
        out[i] = y;
        g += dg; ph += inc; inc += dinc;
      }
      v.fmOut1 = y1; v.fmOut2 = y2;
    } else if (from) {
      float pm[BLOCK];
      for (int i = 0; i < BLOCK; i++) pm[i] = 0;
      for (int m = o + 1; m < FM_OPS; m++)
        if (from & (1u << m)) for (int i = 0; i < BLOCK; i++) pm[i] += op[m][i];
      for (int i = 0; i < BLOCK; i++) {
        out[i] = tabRead(sineTab, ph + cyclesToPhase(pm[i] * depth)) * (1.0f / TAB_AMP) * g;
        g += dg; ph += inc; inc += dinc;
      }
    } else {
      for (int i = 0; i < BLOCK; i++) {
        out[i] = tabRead(sineTab, ph) * (1.0f / TAB_AMP) * g;
        g += dg; ph += inc; inc += dinc;
      }
    }
    v.fmPhase[o] = ph;
    live |= 1u << o;
  }
  const float norm = FM_NORM[c.fmAlgo];
  for (int o = 0; o < FM_OPS; o++)
    if (carriers & live & (1u << o)) for (int i = 0; i < BLOCK; i++) tmp[i] += op[o][i] * norm;
}

// Pluck source (Karplus-Strong): a burst of noise, one cycle long, goes round a delay line
// that is as long as one cycle of the note. On each trip it loses a little, the high
// frequencies fastest (Damping), like a string that has been plucked. The line can only be a
// whole number of samples long, so a small all-pass filter adds the fraction that tunes it.
ENGINE_HOT void Engine::pluckSource(Voice &v, const ChanCoefs &c, float base, float *tmp) {
  float f = base * c.ratio[0];                 // oscillator 1's octave, semitone and fine tune the string
  if (f > MAX_INC) f = MAX_INC; else if (f < 1.0f / (KS_LEN - 2)) f = 1.0f / (KS_LEN - 2);
  const float damp = c.plDamp, bright = 1.0f - damp;
  const float total = 1.0f / f - damp;         // the damping filter is itself `damp` samples long
  int n = (int)(total - 0.2f);
  if (n < 1) n = 1;
  const float frac = total - n;                // 0.2 to 1.2 samples, made by the all-pass
  const float ap = (1.0f - frac) / (1.0f + frac);
  float *buf = v.ks;
  int w = v.ksPos, fill = v.ksFill;
  float in1 = v.ksIn1, out1 = v.ksOut1, prev = v.ksPrev, pick = v.ksPick;
  uint32_t x = v.noise;
  const float keep = v.ksKeep, tone = v.ksTone, gain = c.plGain, mean = v.ksMean;
  for (int i = 0; i < BLOCK; i++) {
    float in = 0, burst = 0;
    if (fill > 0) {
      fill--;
      x = x * 1664525u + 1013904223u;
      pick += tone * ((float)(int32_t)x * (1.0f / 2147483648.0f) - pick);
      burst = (pick - mean) * gain;
    } else {
      in = buf[(w - n) & (KS_LEN - 1)];
    }
    const float y = ap * in + in1 - ap * out1;
    in1 = in; out1 = y;
    const float s = (bright * y + damp * prev) * keep + burst;
    prev = y;
    buf[w] = s;
    w = (w + 1) & (KS_LEN - 1);
    tmp[i] = s;
  }
  v.ksPos = w; v.ksFill = fill;
  v.ksIn1 = in1; v.ksOut1 = out1; v.ksPrev = prev; v.ksPick = pick;
  v.noise = x;
}

// One block of one voice, added to `out` (its channel's buffer, or the helper's copy of it):
// matrix -> oscillators -> filter -> amp envelope.
// This runs on either audio thread, several voices at once: it may only write to its voice
// and to `out`.
ENGINE_HOT void Engine::renderVoice(Voice &v, float *out) {
  const ChanCoefs &c = cc[v.ch];
  const float *p = cur[v.ch];
  const float PER_SAMPLE = 1.0f / BLOCK;

  if (v.mode == MODE_VOICE && v.stage != CHOKE && singWaits(v)) return;   // sung a little later

  if (v.glideLeft > 0) {                       // glide (or slide): the pitch moves once per block, ramped in between
    if (--v.glideLeft == 0) v.pitch = v.pitchTo; else v.pitch += v.glideStep;
    v.inc = incA4 * fastExp2((v.pitch - 69.0f) * (1.0f / 12.0f));
  }

  // Matrix: work out each source, then add up what reaches each destination.
  float src[MS_COUNT], mod[MD_COUNT];
  src[MS_NONE] = 0;
  for (int l = 0; l < 2; l++)
    src[MS_LFO1 + l] = c.lfoKey[l] ? lfoStep(c.lfoWave[l], v.lfoPhase[l], lfoRate(c, l), v.lfoHeld[l], v.noise) : chanLfo[v.ch][l];
  for (int e = 0; e < 2; e++) src[MS_ENV1 + e] = v.mLevel[e] = envStep(v.mStage[e], v.mLevel[e], c.mod[e]);
  if (v.lfoFade < 1.0f) {                      // LFO 1 comes in slowly
    v.lfoFade += c.lfoFade;
    if (v.lfoFade < 1.0f) src[MS_LFO1] *= v.lfoFade;
  }
  src[MS_KEY] = clamp((v.pitch - 60.0f) * (1.0f / 36.0f), -1.0f, 1.0f);   // three octaves either way of C4
  src[MS_RANDOM] = v.random;
  src[MS_VELOCITY] = v.velRaw;
  src[MS_WHEEL] = p[P_modWheel];
  src[MS_LFO1_WHEEL] = src[MS_LFO1] * p[P_modWheel];
  for (float &m : mod) m = 0;
  for (int i = 0; i < c.slots; i++) mod[c.slot[i].dst] += src[c.slot[i].src] * c.slot[i].amt;

  float base = v.inc * bendRatio[v.ch].load(std::memory_order_relaxed);
  if (mod[MD_PITCH] != 0) base *= fastExp2(mod[MD_PITCH]);

  // The sound itself, from the source the note started with. If the patch's Mode has changed
  // since, the note is faded out fast instead of being carried over.
  float tmp[BLOCK];
  for (int i = 0; i < BLOCK; i++) tmp[i] = 0;
  if (v.mode != c.mode) v.stage = CHOKE;
  if (v.mode == MODE_FM) fmSource(v, c, base, mod, tmp);
  else if (v.mode == MODE_PLUCK) pluckSource(v, c, base, tmp);
  else if (v.mode == MODE_KIT && v.smpSlot >= SYNTH_PAD && v.smpSlot < HIT_SLOT) drumSource(v, base, tmp);
  else if (v.mode == MODE_SAMPLER || v.mode == MODE_KIT) samplerSource(v, c, base, tmp);
  else if (v.mode == MODE_MODAL) modalSource(v, c, base, tmp);
  else if (v.mode == MODE_GRANULAR) grainSource(v, c, base, mod, tmp);
  else if (v.mode == MODE_VOICE) singBlock(v, c, base, tmp);
  else {
    analogSource(v, c, base, mod, tmp);
    if (v.mode == MODE_FORMANT) formantBlock(v, c, base, mod, tmp);
  }

  // Filter: cutoff knob + envelope + key tracking + matrix, looked up as g = tan(pi f / sr).
  v.fLevel = envStep(v.fStage, v.fLevel, c.filt);
  float idx = c.cutIdx + c.envIdx * v.fLevel + c.keyIdx * (v.pitch - 60.0f) + mod[MD_CUTOFF];
  if (idx < 0) idx = 0; else if (idx > gtN - 1.001f) idx = gtN - 1.001f;
  const int gi = (int)idx;
  const float gg = gTab[gi] + (gTab[gi + 1] - gTab[gi]) * (idx - gi);
  float k = c.k;
  if (mod[MD_RES] != 0) {
    k = 2.0f - 1.9f * clamp(c.res + mod[MD_RES], 0.0f, 1.0f);
    if (c.filterType == LP24) k = sqrtf(k);
  }
  float a[3], d[3];
  a[0] = 1.0f / (1.0f + gg * (gg + k));
  a[1] = gg * a[0];
  a[2] = gg * a[1];
  if (!v.primed) { v.a1 = a[0]; v.a2 = a[1]; v.a3 = a[2]; v.primed = true; }
  d[0] = (a[0] - v.a1) * PER_SAMPLE;
  d[1] = (a[1] - v.a2) * PER_SAMPLE;
  d[2] = (a[2] - v.a3) * PER_SAMPLE;
  const float from[3] = {v.a1, v.a2, v.a3};
  v.a1 = a[0]; v.a2 = a[1]; v.a3 = a[2];

  // Amp envelope (and the matrix's Volume), ramped across the block inside the filter loop.
  float level;
  if (v.mode == MODE_VOICE && v.stage != CHOKE && singOver(v)) v.stage = CHOKE;
  if (v.stage == CHOKE) level = v.level * 0.25f;
  else if (v.mode == MODE_VOICE) level = envStep(singStage(v), v.level, c.amp);
  else if (v.mode != MODE_KIT) level = envStep(v.stage, v.level, c.amp);
  // A drum has no envelope of the patch's: full at once, then its pad's decay.
  else if (v.stage == ATTACK) { level = 1.0f; v.stage = DECAY; }
  else level = v.level * (v.stage == DECAY ? v.kitDecay : 0.5f);
  if ((v.stage >= RELEASE || v.mode == MODE_KIT) && level < 0.0005f) { level = 0; v.active = false; }
  v.level = level;
  const float gain = v.gain, gainNext = level * v.vel * VOICE_GAIN * clamp(1.0f + mod[MD_VOLUME], 0.0f, 2.0f);
  const float dg = (gainNext - gain) * PER_SAMPLE;
  v.gain = gainNext;
  switch (c.filterType) {
    case LP24:
      filterStage(tmp, v.ic3, v.ic4, from, d);
      filterToChannel<LP12>(tmp, out, v.ic1, v.ic2, from, d, k, gain, dg);
      break;
    case BAND: filterToChannel<BAND>(tmp, out, v.ic1, v.ic2, from, d, k, gain, dg); break;
    case HIGH: filterToChannel<HIGH>(tmp, out, v.ic1, v.ic2, from, d, k, gain, dg); break;
    case FILTER_OFF: {
      float g = gain;
      for (int i = 0; i < BLOCK; i++) { g += dg; out[i] += tmp[i] * g; }
      break;
    }
    default: filterToChannel<LP12>(tmp, out, v.ic1, v.ic2, from, d, k, gain, dg); break;
  }
}
