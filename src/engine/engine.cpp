// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>
#include "platform.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Freeverb: 8 parallel damped combs into 4 series allpasses, mono.
static ENGINE_HOT_DATA const int COMB_LEN[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static ENGINE_HOT_DATA const int AP_LEN[4] = {556, 441, 341, 225};

enum { SINE, TRIANGLE, SAW, PULSE };
enum { LP12, LP24, BAND, HIGH };
enum : uint8_t { ATTACK, DECAY, RELEASE, CHOKE };   // CHOKE: fading out fast to make room
enum { LFO_SINE, LFO_TRIANGLE, LFO_SAW, LFO_SQUARE, LFO_RANDOM };
// Matrix sources and destinations, in the order of the choices in param_list.h.
enum { MS_NONE, MS_LFO1, MS_LFO2, MS_ENV1, MS_ENV2, MS_VELOCITY, MS_WHEEL, MS_LFO1_WHEEL, MS_COUNT };
enum { MD_NONE, MD_PITCH, MD_PITCH2, MD_PITCH3, MD_WIDTH, MD_CUTOFF, MD_RES, MD_VOLUME,
       MD_LEVEL1, MD_LEVEL2, MD_LEVEL3, MD_NOISE, MD_FM, MD_TABLE, MD_COUNT };
enum { MODE_ANALOG, MODE_FM, MODE_PLUCK, MODE_WAVETABLE };
enum { PLAY_POLY, PLAY_MONO, PLAY_LEGATO };

// Parameters that the engine reads by position inside a block of param_list.h.
enum { O_WAVE, O_OCT, O_SEMI, O_FINE, O_WIDTH, O_LEVEL };
static const uint8_t OSC_PARAM[3] = {P_o1Wave, P_o2Wave, P_o3Wave};
static const uint8_t LFO_PARAM[2] = {P_l1Wave, P_l2Wave};
enum { F_RATIO, F_FINE, F_LEVEL, F_ATTACK };
static const uint8_t FM_PARAM[4] = {P_f1Ratio, P_f2Ratio, P_f3Ratio, P_f4Ratio};
static_assert(P_f1Release - P_f1Ratio == 6 && P_f2Release - P_f2Ratio == 6 && P_f3Release - P_f3Ratio == 6 &&
              P_f4Release - P_f4Ratio == 6, "param_list.h: an FM operator's lines are out of order");
static_assert(P_o1Level - P_o1Wave == O_LEVEL && P_o2Level - P_o2Wave == O_LEVEL && P_o3Level - P_o3Wave == O_LEVEL,
              "param_list.h: an oscillator's lines are out of order");
static_assert(P_release - P_attack == 3 && P_fRelease - P_fAttack == 3 && P_e1Release - P_e1Attack == 3 &&
              P_e2Release - P_e2Attack == 3, "param_list.h: an envelope's lines are out of order");
static_assert(P_l1Key - P_l1Wave == 2 && P_l2Key - P_l2Wave == 2, "param_list.h: an LFO's lines are out of order");
static_assert(P_m8Amt - P_m1Src == 3 * 8 - 1, "param_list.h: the matrix slots are out of order");

static const float TAB_AMP = 27000.0f;       // wave tables are stored as 16-bit numbers this large
static const float GT_PER_OCT = 16.0f, GT_BASE_HZ = 20.0f;
static const float VOICE_GAIN = 0.15f;       // one voice at full level, 12 dB under a channel's full scale
static const float MAX_INC = 0.45f;          // highest oscillator pitch, in cycles per sample

// FM. Which operators modulate each operator (bit 0 = operator 1), and which are heard
// (the carriers), for each Algorithm in param_list.h. Operators run 4, 3, 2, 1, so a
// modulator is always worked out before the operator it feeds.
static ENGINE_HOT_DATA const uint8_t FM_MODS[8][4] = {
  {0x2, 0x4, 0x8, 0}, {0x2, 0xC, 0, 0}, {0xA, 0x4, 0, 0}, {0x6, 0, 0x8, 0},
  {0x2, 0, 0x8, 0},   {0x8, 0x8, 0x8, 0}, {0, 0, 0x8, 0}, {0, 0, 0, 0}};
static ENGINE_HOT_DATA const uint8_t FM_CARRIERS[8] = {0x1, 0x1, 0x1, 0x1, 0x5, 0x7, 0x7, 0xF};
// Keeps several carriers level. One carrier is 1.5: about as loud as an Analog patch's two oscillators.
static ENGINE_HOT_DATA const float FM_NORM[8] = {1.5f, 1.5f, 1.5f, 1.5f, 1.06f, 0.866f, 0.866f, 0.75f};
static const float FM_DEPTH = 2.0f;          // a modulator at full level swings the phase by 2 cycles each way
static const float FM_FEEDBACK = 0.15f;      // operator 4's feedback at 100%, same unit, for each of the two samples it adds

// How much oscillator work may run at once. A voice costs 2 plus 1 for every table read
// per sample (a pulse is two reads; stacked copies multiply), and when the voices together
// pass the budget the oldest are faded out. See "Measurements (phase 1d)" in PLAN.md.
// This is the most that two cores carry; with setGovernor the budget in use also follows
// the clock, down to BUDGET_MIN, when blocks take too long (the other core is busy, or the
// insert effects are).
static const int OSC_BUDGET = 160, BUDGET_MIN = 16;
// The second thread is only woken for this much work: under it, waking costs more than it saves.
static const int HELPER_FROM = 12;

// Insert effects, in the order they run.
enum : uint8_t { INS_DRIVE = 1, INS_EQ = 2, INS_COMP = 4, INS_CHORUS = 8 };
static const int INS_TAIL = 40;              // blocks an idle channel's effects keep running: longer than a chorus line
static const float DB_TO_LOG2 = 0.16609640f; // decibels to powers of two (20 dB is a factor 10)
static const float EQ_LOW_HZ = 200.0f, EQ_HIGH_HZ = 4000.0f, EQ_MID_K = 1.25f;   // shelf corners; 1 / the mid band's Q
static const float CHO_SCALE = 24000.0f;     // the chorus line holds 16-bit numbers: 1.0 is stored as this

// Stacked copies are detuned by these shares of the Detune knob, and turned down to keep
// the loudness about level.
static ENGINE_HOT_DATA const float UNI_SPREAD[4][4] = {{0, 0, 0, 0}, {-1, 1, 0, 0}, {-1, 0, 1, 0}, {-1, -0.33333f, 0.33333f, 1}};
static ENGINE_HOT_DATA const float UNI_GAIN[4] = {1.0f, 0.70711f, 0.57735f, 0.5f};

// 2 to the power x, for x within +/-16. Good to about a fifth of a cent.
static ENGINE_INLINE float fastExp2(float x) {
  if (x > 16.0f) x = 16.0f; else if (x < -16.0f) x = -16.0f;
  int whole = (int)x;
  if (x < whole) whole--;
  const float f = x - whole;
  union { float f; uint32_t u; } r;
  r.f = 1.0f + f * (0.693147f + f * (0.240227f + f * (0.0555041f + f * (0.00961813f + f * 0.00150563f))));
  r.u += (uint32_t)whole << 23;
  return r.f;
}

// The base-2 logarithm of a positive number, good to 0.0001.
static ENGINE_INLINE float fastLog2(float x) {
  union { float f; uint32_t u; } v;
  v.f = x;
  const float whole = (float)((int)((v.u >> 23) & 255) - 127);
  v.u = (v.u & 0x7FFFFFu) | 0x3F800000u;
  const float m = v.f;                         // 1 to 2
  return whole + 1.442695f * (-1.7417939f + m * (2.8212026f + m * (-1.4699568f + m * (0.44717955f - m * 0.056570851f))));
}

void Engine::init(float sampleRate, void (*wait)()) {
  sr = sampleRate;
  incA4 = 440.0f / sr;
  song.init(wait);
  for (int ch = 0; ch < NUM_CHANNELS; ch++) { monoN[ch] = 0; lastPitch[ch] = -1; }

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
  memset(chanLfoPhase, 0, sizeof(chanLfoPhase));
  memset(chanLfo, 0, sizeof(chanLfo));
  for (auto &ch : chanLfoHeld) for (float &x : ch) x = randomUnit();
  if (!scopeBuf) scopeBuf = (int16_t *)engineBigAlloc(SCOPE_LEN * sizeof(int16_t));
  if (!ksBuf) ksBuf = (float *)engineBigAlloc(NUM_VOICES * KS_LEN * sizeof(float));
  for (int i = 0; i < NUM_VOICES; i++) voices[i].ks = ksBuf + i * KS_LEN;
  if (!choBuf) choBuf = (int16_t *)engineBigAlloc(NUM_CHANNELS * CHO_LEN * sizeof(int16_t));
  memset(choBuf, 0, NUM_CHANNELS * CHO_LEN * sizeof(int16_t));
  for (int ch = 0; ch < NUM_CHANNELS; ch++) { ins[ch] = InsState(); ins[ch].cho = choBuf + ch * CHO_LEN; }
  if (!wtBuf) {
    wtBuf = (int16_t *)engineBigAlloc(WT_SAMPLES * sizeof(int16_t));
    float *work = (float *)engineBigAlloc(2562 * sizeof(float));
    wavetableBuild(wtBuf, wtGain, sineTab, TAB_AMP, work);
    engineBigFree(work);
  }
  // The cutoff knob is exponential, so it is a straight line in gTab steps.
  cutBase = GT_PER_OCT * log2f(PARAM_INFO[P_cutoff].lo / GT_BASE_HZ);
  cutSpan = GT_PER_OCT * log2f(PARAM_INFO[P_cutoff].hi / PARAM_INFO[P_cutoff].lo);
  // The same for the other knobs that set a filter's frequency, and for the fixed ones.
  auto knob = [](int id, float &base, float &span) {
    base = GT_PER_OCT * log2f(PARAM_INFO[id].lo / GT_BASE_HZ);
    span = GT_PER_OCT * log2f(PARAM_INFO[id].hi / PARAM_INFO[id].lo);
  };
  knob(P_drvTone, toneBase, toneSpan);
  knob(P_eqMidHz, midBase, midSpan);
  eqLowIdx = GT_PER_OCT * log2f(EQ_LOW_HZ / GT_BASE_HZ);
  eqHighIdx = GT_PER_OCT * log2f(EQ_HIGH_HZ / GT_BASE_HZ);
  ratioBase = log2f(PARAM_INFO[P_cpRatio].lo);
  ratioSpan = log2f(PARAM_INFO[P_cpRatio].hi / PARAM_INFO[P_cpRatio].lo);
  choBase[0] = 0.009f * sr;
  choBase[1] = 0.014f * sr;
  blockShare = sr / (BLOCK * engineTicksPerSecond());
  budgetNow = OSC_BUDGET;
  smoothK = 1.0f - expf(-BLOCK / (0.010f * sr));          // 10 ms glide
  limiterRelease = 1.0f - expf(-BLOCK / (0.150f * sr));   // 150 ms

  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    bendRatio[ch].store(1.0f);
    for (int i = 0; i < PARAM_COUNT; i++) { cur[ch][i] = PARAM_INFO[i].def; target[ch][i].store(cur[ch][i]); }
  }
  for (auto &c : cc) {      // nothing has been worked out yet (knob positions are never negative)
    for (EnvCoefs *e : {&c.amp, &c.filt, &c.mod[0], &c.mod[1], &c.fmEnv[0], &c.fmEnv[1], &c.fmEnv[2], &c.fmEnv[3]}) e->seen[0] = -1;
    c.lfoRateSeen[0] = c.lfoRateSeen[1] = c.plDecaySeen = -1;
    c.ins.cpSeen[0] = c.ins.cpSeen[1] = c.ins.choRateSeen = -1;
  }
  for (int ch = 0; ch < NUM_CHANNELS; ch++) updateChannel(ch, true);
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

void Engine::seqPlay(int pattern, int fromTick) {
  if (pattern < 0 || pattern >= Song::PATTERNS) return;
  if (fromTick < 0 || fromTick > 65535) fromTick = 0;
  push({EV_PLAY, (uint8_t)pattern, (uint8_t)(fromTick & 255), (uint8_t)(fromTick >> 8)});
}
void Engine::seqPlaySong(uint32_t fromTick) {
  if (fromTick >= Song::MAX_SONG) fromTick = 0;
  push({EV_PLAY_SONG, (uint8_t)(fromTick >> 16), (uint8_t)(fromTick & 255), (uint8_t)(fromTick >> 8)});
}
void Engine::seqStop() { push({EV_STOP, 0, 0, 0}); }
void Engine::seqPattern(int pattern) {
  if (pattern >= 0 && pattern < Song::PATTERNS) push({EV_PATTERN, (uint8_t)pattern, 0, 0});
}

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

// Starts a voice at `pitch` (semitones; it may glide on from there, see glideTo). With `v` given,
// that voice is taken over (Mono); otherwise one is found.
Engine::Voice *Engine::startNote(uint8_t ch, uint8_t note, uint8_t velocity, float pitch, Voice *v) {
  if (!v) for (auto &x : voices) if (x.active && x.ch == ch && x.note == note) v = &x;   // retrigger the same note
  if (!v) for (auto &x : voices) if (!x.active) { v = &x; break; }               // a free voice
  if (!v) for (auto &x : voices) if (x.stage >= RELEASE && (!v || x.level < v->level)) v = &x;
  if (!v) for (auto &x : voices) if (!v || x.started < v->started) v = &x;       // steal the oldest
  if (!v->active) {
    // A voice that was silent starts clean. One that is taken over while sounding keeps its
    // phases, filter and level, so there is no click.
    v->level = v->fLevel = v->gain = 0;
    v->mLevel[0] = v->mLevel[1] = 0;
    v->ic1 = v->ic2 = v->ic3 = v->ic4 = 0;
    v->primed = false;
    for (int o = 0; o < OSCS; o++) {
      v->phase[o][0] = 0;                        // the first copy starts every note the same way (drums)
      for (int u = 1; u < UNISON_MAX; u++) { rng = rng * 1664525u + 1013904223u; v->phase[o][u] = rng; }
    }
    v->subPhase = 0;
    for (float &x : v->syncHold) x = 0;
    for (int o = 0; o < FM_OPS; o++) { v->fmPhase[o] = 0; v->fmLevel[o] = 0; }
    v->fmOut1 = v->fmOut2 = 0;
  }
  const ChanCoefs &c = cc[ch];
  v->mode = c.mode;
  for (uint8_t &stage : v->fmStage) stage = ATTACK;
  v->active = true;
  v->ch = ch;
  v->note = note;
  v->pitch = v->pitchTo = pitch;
  v->glideLeft = 0;
  v->inc = incA4 * powf(2.0f, (pitch - 69.0f) / 12.0f);
  v->stage = v->fStage = v->mStage[0] = v->mStage[1] = ATTACK;
  for (int l = 0; l < 2; l++) { v->lfoPhase[l] = 0; v->lfoHeld[l] = randomUnit(); }
  rng = rng * 1664525u + 1013904223u;
  v->noise = rng;
  float x = velocity / 127.0f;
  v->velRaw = x;
  v->vel = 0.25f + 0.75f * x * x;  // soft keys stay audible
  if (v->mode == MODE_PLUCK) {
    // Pick the string: one cycle of noise goes in, and until it has, nothing comes round.
    // Each trip round the string keeps `ksKeep` of the sound, set so that any note takes the
    // same time to fade.
    const float hz = v->inc * c.ratio[0] * sr;
    int cycle = (int)(sr / hz);
    v->ksFill = cycle < 2 ? 2 : cycle >= KS_LEN ? KS_LEN - 1 : cycle;
    v->ksKeep = expf(-6.9f / (c.plDecay * hz));
    v->ksIn1 = v->ksOut1 = v->ksPrev = v->ksPick = 0;
    // The pick's noise must add up to nothing. Whatever it adds up to goes round the string as
    // a steady offset that no damping takes away, and stays long after the note has faded. So
    // the same noise is run through once here to find its average, which is then left out.
    uint32_t n = v->noise;
    float pick = 0, sum = 0;
    for (int i = 0; i < v->ksFill; i++) {
      n = n * 1664525u + 1013904223u;
      pick += c.plTone * ((float)(int32_t)n * (1.0f / 2147483648.0f) - pick);
      sum += pick;
    }
    v->ksMean = sum / v->ksFill;
    v->ksTone = c.plTone;
  }
  v->started = ++noteCounter;
  return v;
}

// Sends a voice's pitch to `pitch` in a straight line (in semitones) over `blocks` blocks, or at once.
void Engine::glideTo(Voice &v, float pitch, int blocks) {
  v.pitchTo = pitch;
  if (blocks <= 0) {
    v.pitch = pitch;
    v.glideLeft = 0;
    v.inc = incA4 * powf(2.0f, (pitch - 69.0f) / 12.0f);
    return;
  }
  v.glideStep = (pitch - v.pitch) / blocks;
  v.glideLeft = blocks;
}

Engine::Voice *Engine::heldVoice(int ch) {
  Voice *v = nullptr;
  for (auto &x : voices)
    if (x.active && x.ch == ch && x.stage < RELEASE && (!v || x.started > v->started)) v = &x;
  return v;
}

// A key goes down. Poly: a voice of its own. Mono: the channel's one voice takes the new key and
// starts its envelopes again. Legato: the same, but if a key was already held the envelopes carry
// on and only the pitch moves. Glide: Poly and Mono glide from the channel's last note whenever
// Glide is on; Legato only between keys held together (otherwise it starts on its own pitch).
void Engine::noteStart(int ch, uint8_t key, uint8_t velocity, float pitch) {
  const ChanCoefs &c = cc[ch];
  const float from = lastPitch[ch];
  lastPitch[ch] = pitch;
  const int glide = from >= 0 ? c.glideBlocks : 0;
  if (c.play == PLAY_POLY) {
    glideTo(*startNote(ch, key, velocity, glide ? from : pitch), pitch, glide);
    return;
  }
  MonoKey *keys = monoKeys[ch];
  int &n = monoN[ch];
  for (int i = 0; i < n; i++) if (keys[i].key == key) { for (int j = i + 1; j < n; j++) keys[j - 1] = keys[j]; n--; break; }
  if (n == MONO_KEYS) { for (int j = 1; j < n; j++) keys[j - 1] = keys[j]; n--; }   // full: forget the oldest
  keys[n++] = {key, pitch};
  Voice *held = heldVoice(ch);
  if (held && c.play == PLAY_LEGATO) {
    held->note = key;
    glideTo(*held, pitch, c.glideBlocks);
    return;
  }
  // Mono (or Legato with no key held): take over the channel's voice, so that it does not click,
  // or the one still fading out; start the envelopes again.
  Voice *v = held;
  if (!v) for (auto &x : voices) if (x.active && x.ch == ch && x.stage != CHOKE && (!v || x.started > v->started)) v = &x;
  const bool slides = glide && c.play == PLAY_MONO;
  v = startNote(ch, key, velocity, slides ? from : pitch, v);
  glideTo(*v, pitch, slides ? glide : 0);
  for (auto &x : voices) if (&x != v && x.active && x.ch == ch && x.stage < RELEASE) x.stage = RELEASE;   // (left from Poly)
}

// A key comes up. Mono and Legato: if it was the key sounding and another is still held, the
// voice goes back to that one without starting again.
void Engine::noteEnd(int ch, int key) {
  if (cc[ch].play != PLAY_POLY) {
    MonoKey *keys = monoKeys[ch];
    int &n = monoN[ch];
    for (int i = 0; i < n; i++) if (keys[i].key == key) { for (int j = i + 1; j < n; j++) keys[j - 1] = keys[j]; n--; break; }
    Voice *v = heldVoice(ch);
    if (v && v->note == key && n > 0) {
      v->note = keys[n - 1].key;
      glideTo(*v, keys[n - 1].pitch, cc[ch].glideBlocks);
      lastPitch[ch] = keys[n - 1].pitch;
      return;
    }
  }
  releaseNote(ch, key);
}

// A slide note: every voice of the channel whose key is still down glides by the step from the
// newest one's pitch to the slide's, arriving after `blocks` blocks.
void Engine::slideTo(int ch, float pitch, int blocks) {
  Voice *ref = heldVoice(ch);
  if (!ref) return;
  const float by = pitch - ref->pitchTo;
  for (auto &v : voices) if (v.active && v.ch == ch && v.stage < RELEASE) glideTo(v, v.pitchTo + by, blocks);
  lastPitch[ch] = pitch;
}

// Parameters glide to their targets; a channel's coefficients are only recalculated while
// one of its parameters is moving.
void Engine::followParams() {
  moving |= dirty.exchange(0, std::memory_order_acquire);
  if (!moving) return;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    if (!(moving & (1u << ch))) continue;
    bool gliding = false, steps = false;
    for (int i = 0; i < PARAM_COUNT; i++) {
      const float t = target[ch][i].load(std::memory_order_relaxed);
      if (cur[ch][i] == t) continue;
      if (PARAM_INFO[i].smooth == PF_SMOOTH && fabsf(t - cur[ch][i]) > 1e-4f) {
        cur[ch][i] += (t - cur[ch][i]) * smoothK;
        gliding = true;
      } else {
        cur[ch][i] = t;
        if (PARAM_INFO[i].smooth == PF_STEP) steps = true;
      }
    }
    if (!gliding) moving &= ~(1u << ch);
    updateChannel(ch, steps);
    if (ch == 0) updateGlobal();
  }
  updateMixer();
}

// Works out a channel's coefficients from its parameters. This runs on the audio thread in
// every block while a knob glides, so the part that follows SMOOTH parameters uses only
// cheap arithmetic; the slow functions (expf, powf) are kept to the STEP parameters, which
// are redone only when one of them changed (`steps`).
void Engine::updateChannel(int ch, bool steps) {
  const float *p = cur[ch];
  ChanCoefs &c = cc[ch];
  if (steps) {
    // Envelope rates are per block: the level moves once per block and is ramped in between.
    // Each piece is redone only if its own knobs moved: a preset changes dozens of STEP
    // parameters in one block, and working everything out again would make that block late.
    auto env = [&](EnvCoefs &e, int first) {
      if (e.seen[0] == p[first] && e.seen[1] == p[first + 1] && e.seen[2] == p[first + 2] && e.seen[3] == p[first + 3]) return;
      for (int i = 0; i < 4; i++) e.seen[i] = p[first + i];
      e.attackStep = BLOCK / (paramReal(first, p[first]) * sr);
      e.decayCoef = expf(-BLOCK / (paramReal(first + 1, p[first + 1]) * sr));
      e.sustain = p[first + 2];
      e.releaseCoef = expf(-BLOCK / (paramReal(first + 3, p[first + 3]) * sr));
    };
    env(c.amp, P_attack);
    env(c.filt, P_fAttack);
    env(c.mod[0], P_e1Attack);
    env(c.mod[1], P_e2Attack);
    for (int l = 0; l < 2; l++) {
      const int first = LFO_PARAM[l];
      c.lfoWave[l] = (uint8_t)p[first];
      if (c.lfoRateSeen[l] != p[first + 1]) {
        c.lfoRateSeen[l] = p[first + 1];
        c.lfoInc[l] = (uint32_t)(paramReal(first + 1, p[first + 1]) * BLOCK / sr * 4294967296.0f);
      }
      c.lfoKey[l] = p[first + 2] >= 0.5f;
    }
    for (int o = 0; o < OSCS; o++) {
      const int first = OSC_PARAM[o];
      c.wave[o] = (uint8_t)p[first + O_WAVE];
      c.semis[o] = (p[first + O_OCT] - 2.0f) * 12.0f + roundf(paramReal(first + O_SEMI, p[first + O_SEMI]));
    }
    c.mode = (uint8_t)p[P_mode];
    const uint8_t play = (uint8_t)p[P_play];
    if (play != c.play) { c.play = play; monoN[ch] = 0; }   // a key list from before means nothing now
    c.glideBlocks = p[P_glide] > 0 ? (int)(paramReal(P_glide, p[P_glide]) * sr / BLOCK + 0.5f) : 0;
    c.fmAlgo = (uint8_t)p[P_fmAlgo] & 7;
    for (int o = 0; o < FM_OPS; o++) {
      const int first = FM_PARAM[o];
      c.fmCoarse[o] = p[first + F_RATIO] < 0.5f ? 0.5f : p[first + F_RATIO];   // the first choice is 0.5, then 1, 2, 3 ...
      env(c.fmEnv[o], first + F_ATTACK);
    }
    c.wtTable = (uint8_t)p[P_wtTable] % WT_TABLES;
    if (c.plDecaySeen != p[P_plDecay]) { c.plDecaySeen = p[P_plDecay]; c.plDecay = paramReal(P_plDecay, p[P_plDecay]); }
    c.plTone = 0.02f + 0.98f * p[P_plTone] * p[P_plTone];
    c.plGain = 1.2f * sqrtf((2.0f - c.plTone) / c.plTone);        // the filtered noise is quieter: turn it back up
    c.sync = p[P_o2Sync] >= 0.5f;
    c.subWave = p[P_subWave] >= 0.5f;
    c.unison = 1 + (uint8_t)p[P_unison];
    c.filterType = (uint8_t)p[P_filterType];
    c.keyIdx = p[P_keyTrack] * GT_PER_OCT / 12.0f;                 // steps per semitone away from middle C
  }

  // Matrix. Amounts are -1..1 on the knob and are scaled here to what the destination
  // counts in: octaves, gTab steps, shares of a cycle, or shares of full level.
  uint32_t targets = 0;                                            // a bit per destination in use
  c.slots = 0;
  for (int s = 0; s < SLOTS; s++) {
    const int first = P_m1Src + 3 * s;
    const int src = (int)p[first], dst = (int)p[first + 1];
    float a = p[first + 2] * 2.0f - 1.0f;
    if (src == MS_NONE || dst == MD_NONE || a == 0) continue;
    // Pitch: the knob is squared, so that small vibrato and four-octave sweeps both fit on it.
    if (dst <= MD_PITCH3) a *= fabsf(a) * 4.0f;
    else if (dst == MD_WIDTH) a *= 0.5f;
    else if (dst == MD_CUTOFF) a *= 8.0f * GT_PER_OCT;
    c.slot[c.slots++] = {(uint8_t)src, (uint8_t)dst, a};
    targets |= 1u << dst;
  }

  // Oscillators.
  int reads = 0;                                                   // table reads per sample for one copy
  for (int o = 0; o < OSCS; o++) {
    const int first = OSC_PARAM[o];
    c.ratio[o] = fastExp2((c.semis[o] + (p[first + O_FINE] - 0.5f)) * (1.0f / 12.0f));   // fine: +/-50 cents
    c.level[o] = p[first + O_LEVEL];
    c.width[o] = 0.05f + 0.9f * p[first + O_WIDTH];
    const bool on = c.level[o] > 0 || (targets & (1u << (MD_LEVEL1 + o))) || (o < 2 && p[P_ring] > 0);
    // (A wavetable oscillator reads two frames. It has no waves and no sync.)
    if (on) reads += (c.mode == MODE_WAVETABLE || c.wave[o] == PULSE || (o == 1 && c.sync)) ? 2 : 1;
  }
  c.ring = p[P_ring];
  c.sub = p[P_sub];
  c.noise = p[P_noise];
  const float spread = p[P_uniDetune] * (50.0f / 1200.0f);         // up to 50 cents either way
  for (int u = 0; u < UNISON_MAX; u++) c.uniRatio[u] = fastExp2(UNI_SPREAD[c.unison - 1][u] * spread);
  c.uniGain = UNI_GAIN[c.unison - 1];
  if (c.ring > 0) reads++;
  int cost = 2 + reads * c.unison;
  if (c.sub > 0) cost += c.subWave ? 2 : 1;
  if (c.noise > 0 || (targets & (1u << MD_NOISE))) cost++;
  c.wtPos = p[P_wtPos] * (WT_FRAMES - 1);
  c.plDamp = 0.5f * p[P_plDamp];
  c.fmFeedback = p[P_fmFeedback] * FM_FEEDBACK;
  int ops = 0;
  for (int o = 0; o < FM_OPS; o++) {
    const int first = FM_PARAM[o];
    c.fmRatio[o] = c.fmCoarse[o] * (1.0f + p[first + F_FINE]);
    c.fmLevel[o] = p[first + F_LEVEL] * p[first + F_LEVEL];
    if (c.fmLevel[o] > 0) ops++;
  }
  if (c.mode == MODE_FM) cost = 2 + 2 * ops;
  else if (c.mode == MODE_PLUCK) cost = 4;
  c.cost = (uint8_t)cost;

  // Filter. The cutoff is kept as a position in gTab (16 steps per octave), so that the
  // envelope, key tracking and the matrix are plain additions for each voice.
  c.cutIdx = cutBase + cutSpan * p[P_cutoff];
  c.envIdx = (p[P_filterEnv] * 2.0f - 1.0f) * 8.0f * GT_PER_OCT;   // up to 8 octaves either way
  c.res = p[P_resonance];
  c.k = 2.0f - 1.9f * c.res;
  if (c.filterType == LP24) c.k = sqrtf(c.k);                      // two stages: each needs half the peak (in dB)

  // Insert effects. Gains are worked out as powers of two, so that none of this needs a slow function.
  auto &n = c.ins;
  n.on = (p[P_drvOn] >= 0.5f ? INS_DRIVE : 0) | (p[P_eqOn] >= 0.5f ? INS_EQ : 0) |
         (p[P_cpOn] >= 0.5f ? INS_COMP : 0) | (p[P_choOn] >= 0.5f ? INS_CHORUS : 0);
  // Drive: up to 30 dB into the clipper, and half of that (in dB) taken off again after it,
  // so that turning it up makes the sound dirtier rather than just louder.
  n.drvPre = fastExp2(p[P_drvAmt] * 5.0f);
  n.drvPost = fastExp2(p[P_drvAmt] * -2.5f);
  auto pole = [&](float idx) { const float gg = gAt(idx); return gg / (1.0f + gg); };   // a 6 dB filter's coefficient
  n.drvK = pole(toneBase + toneSpan * p[P_drvTone]);
  // EQ. A shelf's corner moves with its gain (by half the gain), which makes a cut the exact
  // opposite of the same boost.
  const float lowDb = paramReal(P_eqLow, p[P_eqLow]), midDb = paramReal(P_eqMid, p[P_eqMid]), highDb = paramReal(P_eqHigh, p[P_eqHigh]);
  const float half = GT_PER_OCT * DB_TO_LOG2 * 0.5f;
  n.lowG = fastExp2(lowDb * DB_TO_LOG2) - 1.0f;
  n.lowK = pole(eqLowIdx - lowDb * half);
  n.highG = fastExp2(highDb * DB_TO_LOG2) - 1.0f;
  n.highK = pole(eqHighIdx + highDb * half);
  const float gm = gAt(midBase + midSpan * p[P_eqMidHz]);
  const float amp = fastExp2(midDb * (DB_TO_LOG2 * 0.5f)), km = EQ_MID_K * fastExp2(midDb * (DB_TO_LOG2 * -0.5f));
  n.a1 = 1.0f / (1.0f + gm * (gm + km));
  n.a2 = gm * n.a1;
  n.a3 = gm * n.a2;
  n.m1 = km * (amp * amp - 1.0f);
  // Compressor: levels are counted in powers of two (6 dB each).
  n.cpThr = paramReal(P_cpThresh, p[P_cpThresh]) * DB_TO_LOG2;
  n.cpSlope = 1.0f - fastExp2(-(ratioBase + ratioSpan * p[P_cpRatio]));
  n.cpMakeup = fastExp2(paramReal(P_cpGain, p[P_cpGain]) * DB_TO_LOG2);
  n.choSwing = p[P_choDepth] * 0.004f * sr;                        // up to 4 ms either way
  n.choMix = p[P_choMix];
  if (steps) {
    if (n.cpSeen[0] != p[P_cpAttack]) { n.cpSeen[0] = p[P_cpAttack]; n.cpAtk = 1.0f - expf(-BLOCK / (paramReal(P_cpAttack, p[P_cpAttack]) * sr)); }
    if (n.cpSeen[1] != p[P_cpRelease]) { n.cpSeen[1] = p[P_cpRelease]; n.cpRel = 1.0f - expf(-BLOCK / (paramReal(P_cpRelease, p[P_cpRelease]) * sr)); }
    if (n.choRateSeen != p[P_choRate]) {
      n.choRateSeen = p[P_choRate];
      n.choInc = (uint32_t)(paramReal(P_choRate, p[P_choRate]) * BLOCK / sr * 4294967296.0f);
    }
  }
}

// g = tan(pi f / sr) for a position in gTab (16 steps per octave from 20 Hz).
float Engine::gAt(float idx) const {
  if (idx < 0) idx = 0; else if (idx > gtN - 1.001f) idx = gtN - 1.001f;
  const int i = (int)idx;
  return gTab[i] + (gTab[i + 1] - gTab[i]) * (idx - i);
}

void Engine::updateMixer() {
  bool anySolo = false;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) if (cur[ch][P_solo] >= 0.5f) anySolo = true;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const float *p = cur[ch];
    ChanCoefs &c = cc[ch];
    const bool on = p[P_mute] < 0.5f && (!anySolo || p[P_solo] >= 0.5f);
    c.silent = !on;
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
  g.cpuLimit = paramReal(P_cpuLimit, p[P_cpuLimit]) * 0.01f;
  // Tempo in hundredths of a beat per minute exactly, so that 120 is 120 and not 119.99992.
  const int centiBpm = (int)lroundf(paramReal(P_tempo, p[P_tempo]) * 100.0f);
  if (centiBpm != seqCentiBpm) {
    seqCentiBpm = centiBpm;
    // Ticks per block in 32.32 fixed point. Rounding loses under 2^-32 of a tick a block: less than
    // a sample in a year.
    seqInc = (uint64_t)(centiBpm / 100.0 * Song::TPQ * BLOCK / (60.0 * sr) * 4294967296.0 + 0.5);
  }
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

// Moves an LFO on by one block and returns its value, -1..1.
// `random` is where the Random wave's numbers come from: the caller's own, because voices
// are rendered on two threads.
ENGINE_INLINE float Engine::lfoStep(int wave, uint32_t &phase, uint32_t inc, float &held, uint32_t &random) {
  const uint32_t before = phase;
  phase += inc;
  switch (wave) {
    case LFO_SINE: return tabRead(sineTab, phase) * (1.0f / TAB_AMP);
    case LFO_TRIANGLE: return fabsf((float)(int32_t)(phase + 0x40000000u)) * (2.0f / 2147483648.0f) - 1.0f;   // starts at 0, rising
    case LFO_SAW: return 1.0f - (float)phase * (2.0f / 4294967296.0f);                                       // falling
    case LFO_SQUARE: return (int32_t)phase >= 0 ? 1.0f : -1.0f;
    default:
      if (phase < before) {                      // a new random value every cycle
        random = random * 1664525u + 1013904223u;
        held = (float)(int32_t)random * (1.0f / 2147483648.0f);
      }
      return held;
  }
}

static ENGINE_INLINE float clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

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
  const float ringEnd = c.ring * c.uniGain, subEnd = c.sub, noiseEnd = clamp(c.noise + mod[MD_NOISE], 0.0f, 1.0f);
  if (!v.primed) {
    for (int o = 0; o < OSCS; o++) { v.incNow[o] = incEnd[o]; v.oscGain[o] = gainEnd[o]; v.widthNow[o] = widthEnd[o]; }
    v.ringGain = ringEnd; v.subGain = subEnd; v.noiseGain = noiseEnd;
  }
  int32_t dwidth[OSCS];
  for (int o = 0; o < OSCS; o++) dwidth[o] = (int32_t)(widthEnd[o] - v.widthNow[o]) / BLOCK;

  // Oscillators, once for each stacked copy.
    const bool ringOn = v.ringGain > 0 || ringEnd > 0;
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
      // Ring modulation needs oscillators 1 and 2 on their own before they are mixed.
      float a[BLOCK], b[BLOCK];
      for (int i = 0; i < BLOCK; i++) a[i] = b[i] = 0;
      run(0, a, 1.0f, 0.0f);
      run(1, b, 1.0f, 0.0f);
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
  v.ringGain = ringEnd; v.subGain = subEnd; v.noiseGain = noiseEnd;
}

// A phase offset in cycles (any size, either sign) as the oscillators count phase.
static ENGINE_INLINE uint32_t cyclesToPhase(float x) { return (uint32_t)(int32_t)(x * 16777216.0f) << 8; }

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

  if (v.glideLeft > 0) {                       // glide (or slide): the pitch moves once per block, ramped in between
    if (--v.glideLeft == 0) v.pitch = v.pitchTo; else v.pitch += v.glideStep;
    v.inc = incA4 * fastExp2((v.pitch - 69.0f) * (1.0f / 12.0f));
  }

  // Matrix: work out each source, then add up what reaches each destination.
  float src[MS_COUNT], mod[MD_COUNT];
  src[MS_NONE] = 0;
  for (int l = 0; l < 2; l++)
    src[MS_LFO1 + l] = c.lfoKey[l] ? lfoStep(c.lfoWave[l], v.lfoPhase[l], c.lfoInc[l], v.lfoHeld[l], v.noise) : chanLfo[v.ch][l];
  for (int e = 0; e < 2; e++) src[MS_ENV1 + e] = v.mLevel[e] = envStep(v.mStage[e], v.mLevel[e], c.mod[e]);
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
  else analogSource(v, c, base, mod, tmp);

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
  float level = v.stage == CHOKE ? v.level * 0.25f : envStep(v.stage, v.level, c.amp);
  if (v.stage >= RELEASE && level < 0.0005f) { level = 0; v.active = false; }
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
    default: filterToChannel<LP12>(tmp, out, v.ic1, v.ic2, from, d, k, gain, dg); break;
  }
}

// Rounds off peaks: straight through for quiet sound, bending to a flat top of +/-1 at 1.5.
static ENGINE_INLINE float softClip(float s) {
  if (s > 1.5f) return 1.0f;
  if (s < -1.5f) return -1.0f;
  return s - s * s * s * (4.0f / 27.0f);
}

// A channel's insert effects, in place on one block of its buffer: drive, EQ, compressor,
// chorus, each only if it is switched on. Every setting moves in a straight line across the
// block from where the last block left it. An effect that did not run in the last block
// starts from rest.
ENGINE_HOT void Engine::insertBlock(int ch, float *x) {
  const auto &c = cc[ch].ins;
  InsState &s = ins[ch];
  const float PER_SAMPLE = 1.0f / BLOCK;
  const uint8_t fresh = c.on & ~s.was;
  s.was = c.on;

  // Drive: gain into a soft clipper, then a 6 dB low-pass (Tone) to take the edge off.
  if (c.on & INS_DRIVE) {
    if (fresh & INS_DRIVE) { s.drvPre = c.drvPre; s.drvPost = c.drvPost; s.drvK = c.drvK; s.drvLp = 0; }
    float pre = s.drvPre, post = s.drvPost, k = s.drvK, lp = s.drvLp;
    const float dpre = (c.drvPre - pre) * PER_SAMPLE, dpost = (c.drvPost - post) * PER_SAMPLE, dk = (c.drvK - k) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) {
      pre += dpre; post += dpost; k += dk;
      const float y = softClip(x[i] * pre) * post;
      const float v = (y - lp) * k;
      const float out = v + lp;
      lp = out + v;
      x[i] = out;
    }
    s.drvPre = c.drvPre; s.drvPost = c.drvPost; s.drvK = c.drvK; s.drvLp = lp;
  }

  // EQ: a low shelf and a high shelf (6 dB filters: the sound plus more or less of its low or
  // high part) and a mid band (a state-variable filter, as in the voices). A band at 0 dB is skipped.
  if (c.on & INS_EQ) {
    if (fresh & INS_EQ) {
      s.lowG = c.lowG; s.lowK = c.lowK; s.highG = c.highG; s.highK = c.highK;
      s.a1 = c.a1; s.a2 = c.a2; s.a3 = c.a3; s.m1 = c.m1;
      s.lowS = s.highS = s.ic1 = s.ic2 = 0;
    }
    if (s.lowG != 0 || c.lowG != 0) {
      float gain = s.lowG, k = s.lowK, z = s.lowS;
      const float dgain = (c.lowG - gain) * PER_SAMPLE, dk = (c.lowK - k) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        gain += dgain; k += dk;
        const float v = (x[i] - z) * k;
        const float low = v + z;
        z = low + v;
        x[i] += low * gain;
      }
      s.lowS = z;
    } else s.lowS = 0;
    if (s.m1 != 0 || c.m1 != 0) {
      float a1 = s.a1, a2 = s.a2, a3 = s.a3, m1 = s.m1, ic1 = s.ic1, ic2 = s.ic2;
      const float d1 = (c.a1 - a1) * PER_SAMPLE, d2 = (c.a2 - a2) * PER_SAMPLE, d3 = (c.a3 - a3) * PER_SAMPLE, dm = (c.m1 - m1) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        a1 += d1; a2 += d2; a3 += d3; m1 += dm;
        const float v3 = x[i] - ic2;
        const float v1 = a1 * ic1 + a2 * v3;      // band-pass
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        x[i] += v1 * m1;
      }
      s.ic1 = ic1; s.ic2 = ic2;
    } else s.ic1 = s.ic2 = 0;
    if (s.highG != 0 || c.highG != 0) {
      float gain = s.highG, k = s.highK, z = s.highS;
      const float dgain = (c.highG - gain) * PER_SAMPLE, dk = (c.highK - k) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        gain += dgain; k += dk;
        const float in = x[i];
        const float v = (in - z) * k;
        const float low = v + z;
        z = low + v;
        x[i] = in + (in - low) * gain;
      }
      s.highS = z;
    } else s.highS = 0;
    s.lowG = c.lowG; s.lowK = c.lowK; s.highG = c.highG; s.highK = c.highK;
    s.a1 = c.a1; s.a2 = c.a2; s.a3 = c.a3; s.m1 = c.m1;
  }

  // Compressor: once per block, the block's loudest sample is compared with the threshold;
  // what is over it is turned down by the ratio. The gain follows that at the attack and
  // release speeds and is ramped across the block.
  if (c.on & INS_COMP) {
    if (fresh & INS_COMP) { s.cpGr = 0; s.cpGain = c.cpMakeup; }
    float peak = 0;
    for (int i = 0; i < BLOCK; i++) { const float mag = fabsf(x[i]); if (mag > peak) peak = mag; }
    const float over = fastLog2(peak + 1e-9f) - c.cpThr;
    const float want = over > 0 ? -over * c.cpSlope : 0.0f;
    s.cpGr += (want - s.cpGr) * (want < s.cpGr ? c.cpAtk : c.cpRel);
    const float end = fastExp2(s.cpGr) * c.cpMakeup;
    float gain = s.cpGain;
    const float dgain = (end - gain) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) { gain += dgain; x[i] *= gain; }
    s.cpGain = end;
  }

  // Chorus: two copies of the sound, each delayed by a time that an LFO keeps moving (a
  // quarter cycle apart), mixed with the original.
  if (c.on & INS_CHORUS) {
    int16_t *buf = s.cho;
    if (fresh & INS_CHORUS) {
      if (s.choDirty) memset(buf, 0, CHO_LEN * sizeof(int16_t));
      s.choMix = c.choMix;
    }
    s.choDirty = true;
    s.choPhase += c.choInc;
    const float end1 = choBase[0] + c.choSwing * tabRead(sineTab, s.choPhase) * (1.0f / TAB_AMP);
    const float end2 = choBase[1] + c.choSwing * tabRead(sineTab, s.choPhase + 0x40000000u) * (1.0f / TAB_AMP);
    if (fresh & INS_CHORUS) { s.choD1 = end1; s.choD2 = end2; }
    float t1 = s.choD1, t2 = s.choD2, mix = s.choMix;
    const float dt1 = (end1 - t1) * PER_SAMPLE, dt2 = (end2 - t2) * PER_SAMPLE, dmix = (c.choMix - mix) * PER_SAMPLE;
    int w = s.choPos;
    const int MASK = CHO_LEN - 1;
    for (int i = 0; i < BLOCK; i++) {
      const float in = x[i];
      float keep = in * CHO_SCALE;
      if (keep > 32767.0f) keep = 32767.0f; else if (keep < -32767.0f) keep = -32767.0f;
      buf[w] = (int16_t)keep;
      t1 += dt1; t2 += dt2; mix += dmix;
      const int i1 = (int)t1, i2 = (int)t2;
      const int a1 = buf[(w - i1) & MASK], b1 = buf[(w - i1 - 1) & MASK];
      const int a2 = buf[(w - i2) & MASK], b2 = buf[(w - i2 - 1) & MASK];
      const float wet = (float)(a1 + a2) + (float)(b1 - a1) * (t1 - i1) + (float)(b2 - a2) * (t2 - i2);
      x[i] = in * (1.0f - 0.3f * mix) + wet * mix * (0.35f / CHO_SCALE);
      w = (w + 1) & MASK;
    }
    s.choPos = w;
    s.choD1 = end1; s.choD2 = end2; s.choMix = c.choMix;
  }
}

// Renders voices from the block's list until none are left. Both audio threads run this at
// the same time, each with channel buffers of its own.
ENGINE_HOT void Engine::workVoices(float (*bufs)[BLOCK], uint32_t &usedMask, uint32_t &ticks, uint32_t &count) {
  for (;;) {
    const int32_t i = jobsLeft.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (i < 0) return;
    Voice &v = *jobs[i];
    float *cb = bufs[v.ch];
    if (!(usedMask & (1u << v.ch))) { memset(cb, 0, sizeof(float) * BLOCK); usedMask |= 1u << v.ch; }
    const uint32_t t0 = engineTicks();
    renderVoice(v, cb);
    ticks += engineTicks() - t0;
    count++;
    jobsDone.fetch_add(1, std::memory_order_release);
  }
}

// The second audio thread, each time it is woken. If it comes late it finds nothing to do.
ENGINE_HOT void Engine::helperWork() { workVoices(helpBuf, helpUsed, helpTicks, helpCount); }

void Engine::releaseNote(int ch, int note) {
  for (auto &v : voices) {
    if (!v.active || (ch != 255 && v.ch != ch) || (note != 255 && v.note != note)) continue;
    if (v.stage != CHOKE) v.stage = RELEASE;
    v.fStage = v.mStage[0] = v.mStage[1] = RELEASE;
    for (uint8_t &stage : v.fmStage) stage = RELEASE;
  }
}

// ---------- sequencer (audio thread) ----------

void Engine::seqReleaseAll() {
  for (int i = 0; i < seqHeldN; i++) noteEnd(seqHeld[i].ch, seqHeld[i].key);
  seqHeldN = 0;
}

// A note's pitch in semitones: its key and its fine pitch (cents, at most a semitone either way).
static inline float notePitch(const SeqNote &n) {
  const int fine = n.fine < -100 ? -100 : n.fine > 100 ? 100 : n.fine;
  return n.key + fine * 0.01f;
}

// Ends the notes whose time is up, then starts the notes that fall in [from, to) (seqPos ticks,
// 32.32): in Pattern mode the pattern's, in Song mode every playing clip's. Ends come first, so a
// note can follow another on the same key. Slide notes go after all the notes that start with them
// (a slide on the first tick of its note bends it).
ENGINE_HOT void Engine::seqRun(uint64_t from, uint64_t to) {
  for (int i = 0; i < seqHeldN;) {
    if (seqHeld[i].end < to) { noteEnd(seqHeld[i].ch, seqHeld[i].key); seqHeld[i] = seqHeld[--seqHeldN]; }
    else i++;
  }
  for (int slides = 0; slides < 2; slides++) {
    if (!seqSong) {
      const Song::Buf &b = *song.live(seqPat);
      seqPart(b, 0, 0, b.len, from, to, slides);
      continue;
    }
    const Song::List &l = *song.liveList();
    for (int i = 0; i < l.count; i++) {        // sorted by start: stop at the first that starts later
      const Clip &c = l.clips[i];
      if (((uint64_t)c.start << 32) >= to) break;
      if (((uint64_t)(c.start + c.len) << 32) <= from || (c.flags & CLIP_MUTED) || (l.mute >> c.track & 1) || c.kind != CLIP_PATTERN) continue;
      seqPart(*song.live(c.index), c.start, c.offset, c.start + c.len, from, to, slides);
    }
  }
}

// One clip's part of [from, to): the pattern `b` placed so that its tick `offset` is at `start`,
// repeating, and heard until `end` (all in seqPos ticks). Notes are cut at the clip's end and where
// the pattern starts again. Pattern mode is one clip: start 0, offset 0, end the pattern's length.
ENGINE_HOT void Engine::seqPart(const Song::Buf &b, int64_t start, int64_t offset, int64_t end, uint64_t from, uint64_t to, bool slides) {
  const int64_t L = b.len;
  if (!L || !b.count) return;
  const int64_t F = std::max((int64_t)from, start << 32), T = std::min((int64_t)to, end << 32);
  if (F >= T) return;
  const int64_t shift = (offset - start) << 32, Lq = L << 32;
  const int64_t a = F + shift, z = T + shift;  // in clip time: pattern ticks counted on through the repeats
  for (int64_t k = a / Lq; k * Lq < z; k++) {
    const int64_t sa = std::max(a, k * Lq) - k * Lq, sb = std::min(z, (k + 1) * Lq) - k * Lq;   // in the pattern
    const int64_t base = start - offset + k * L;                // where the pattern's tick 0 is, this time round
    const int64_t cut = std::min(end, base + L);
    int lo = 0, hi = b.count;                  // the first note at or after sa
    while (lo < hi) {
      const int mid = (lo + hi) / 2;
      if (((int64_t)b.notes[mid].start << 32) < sa) lo = mid + 1; else hi = mid;
    }
    for (int i = lo; i < b.count && ((int64_t)b.notes[i].start << 32) < sb; i++) {
      const SeqNote &n = b.notes[i];
      if (cc[n.ch].silent) continue;           // muted channels play nothing (and cost nothing)
      if (slides) {
        // The slide's length is turned into blocks at the tempo of the moment.
        if ((n.flags & NOTE_SLIDE) && seqInc) slideTo(n.ch, notePitch(n), (int)(((uint64_t)n.len << 32) / seqInc));
        continue;
      }
      if (n.flags & NOTE_SLIDE) continue;
      noteStart(n.ch, n.key, n.vel, notePitch(n));
      seqStarted++;
      const uint64_t endAt = (uint64_t)std::min(base + n.start + n.len, cut) << 32;
      int h = 0;
      while (h < seqHeldN && !(seqHeld[h].ch == n.ch && seqHeld[h].key == n.key)) h++;   // the same key again: one entry
      if (h == seqHeldN) {
        if (seqHeldN == SEQ_HELD) { noteEnd(seqHeld[0].ch, seqHeld[0].key); h = 0; }   // full: end the first one now
        else seqHeldN++;
      }
      seqHeld[h] = {n.ch, n.key, endAt};
    }
  }
}

ENGINE_HOT void Engine::seqBlock() {
  if (!seqOn) return;
  // The loop: the pattern's length, or the song's (a bar when the playlist is empty).
  uint64_t len;
  if (seqSong) { const uint32_t e = song.liveList()->end; len = (uint64_t)(e ? e : Song::BAR) << 32; }
  else len = (uint64_t)song.live(seqPat)->len << 32;
  if (seqPos >= len) { seqReleaseAll(); seqPos %= len; }   // made shorter while playing
  uint64_t end = seqPos + seqInc;
  if (end < len) {
    seqRun(seqPos, end);
  } else {                                     // the loop comes round inside this block
    seqRun(seqPos, len);
    seqReleaseAll();                           // notes are cut at the loop's end
    end -= len;
    seqRun(0, end);
  }
  seqPos = end;
  seqTotal += seqInc;
  seqSamples += BLOCK;
}

ENGINE_HOT void Engine::renderBlock(float *left, float *right) {
  const uint32_t t0 = engineTicks();

  followParams();    // before the notes, so that a note sent right after a patch change starts with it

  // Note and transport events.
  uint32_t tail = evTail.load(std::memory_order_relaxed);
  const uint32_t head = evHead.load(std::memory_order_acquire);
  for (; tail != head; tail++) {
    const Event e = evq[tail % EVQ];
    switch (e.type) {
      case EV_ON: noteStart(e.ch, e.a, e.b, e.a); break;
      case EV_OFF: noteEnd(e.ch, e.a); break;
      case EV_ALL_OFF:
        releaseNote(e.ch, 255);
        for (int ch = 0; ch < NUM_CHANNELS; ch++) if (e.ch == 255 || e.ch == ch) monoN[ch] = 0;
        break;
      case EV_PLAY:
      case EV_PLAY_SONG:
        seqReleaseAll();
        seqOn = true;
        seqSong = e.type == EV_PLAY_SONG;
        if (seqSong) seqPos = (uint64_t)(e.a | e.b << 8 | e.ch << 16) << 32;
        else { seqPat = e.ch; seqPos = (uint64_t)(e.a | e.b << 8) << 32; }
        seqTotal = 0;
        seqSamples = seqStarted = 0;
        break;
      case EV_STOP: seqReleaseAll(); seqOn = false; break;
      case EV_PATTERN: seqPat = e.ch; break;
    }
  }
  evTail.store(tail, std::memory_order_release);
  seqBlock();
  isPlaying.store(seqOn, std::memory_order_relaxed);
  const uint32_t setupTicks = engineTicks() - t0;   // parameters and note starts: left out of the governor's figure

  // Keep the oscillator work inside the budget: fade out voices that are already being
  // released first, then the oldest.
  const int budget = governor ? budgetNow : OSC_BUDGET;
  int load = 0;
  for (auto &v : voices) if (v.active && v.stage != CHOKE) load += cc[v.ch].cost;
  const int wanted = load;
  while (load > budget) {
    Voice *drop = nullptr;
    for (auto &v : voices) {
      if (!v.active || v.stage == CHOKE) continue;
      if (!drop || (v.stage == RELEASE) > (drop->stage == RELEASE) ||
          ((v.stage == RELEASE) == (drop->stage == RELEASE) && v.started < drop->started)) drop = &v;
    }
    if (!drop) break;
    drop->stage = CHOKE;
    load -= cc[drop->ch].cost;
  }

  for (int ch = 0; ch < NUM_CHANNELS; ch++)
    for (int l = 0; l < 2; l++) chanLfo[ch][l] = lfoStep(cc[ch].lfoWave[l], chanLfoPhase[ch][l], cc[ch].lfoInc[l], chanLfoHeld[ch][l], rng);

  // Voices, each added to its channel's buffer. They go on a list that this thread and the
  // helper both take from; then this thread waits for the helper to finish the voice it is on.
  int sounding = 0;
  for (auto &v : voices) if (v.active) jobs[sounding++] = &v;
  uint32_t used = 0;       // channels with something in their buffer
  uint32_t mainTicks = 0, mainCount = 0;
  const uint32_t tv = engineTicks();
  if (sounding) {
    helpUsed = 0;
    jobsDone.store(0, std::memory_order_relaxed);
    jobsLeft.store(sounding, std::memory_order_release);
    if (wakeHelper && sounding >= 2 && load >= HELPER_FROM) wakeHelper(wakeArg);
    workVoices(chanBuf, used, mainTicks, mainCount);
    while (jobsDone.load(std::memory_order_acquire) != sounding) {}
    for (int ch = 0; helpUsed >> ch; ch++) {
      if (!(helpUsed & (1u << ch))) continue;
      if (used & (1u << ch)) for (int i = 0; i < BLOCK; i++) chanBuf[ch][i] += helpBuf[ch][i];
      else memcpy(chanBuf[ch], helpBuf[ch], sizeof(float) * BLOCK);
    }
    used |= helpUsed;
    ticksHelper += helpTicks;
    ticksWork += mainTicks + helpTicks;
    helpTicks = helpCount = 0;
  }
  const uint32_t voiceTicks = engineTicks() - tv;

  // Insert effects, on each channel that has sound in it. After a channel's last voice they
  // run on for a moment (the chorus is still sounding), then stop until the next note.
  const uint32_t ti = engineTicks();
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    InsState &st = ins[ch];
    const uint8_t on = cc[ch].ins.on;
    if (!on) { st.was = 0; st.tail = 0; continue; }
    if (used & (1u << ch)) st.tail = INS_TAIL;
    else if (st.tail > 0) {
      st.tail--;
      memset(chanBuf[ch], 0, sizeof(float) * BLOCK);
      used |= 1u << ch;
    } else {
      if (st.was & on & INS_CHORUS) st.choDirty = false;   // it ran through the whole tail: its line is empty again
      st.was = 0;
      continue;
    }
    insertBlock(ch, chanBuf[ch]);
  }
  ticksInserts += engineTicks() - ti;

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
  // Voice stealing by the clock. The budget above is a guess at what fits; this is the check.
  // When the last few blocks took longer than the CPU limit allows, the budget drops to a
  // little under what is playing, which fades out the oldest voices in the next block. It
  // comes back (1 every 6 ms, all of it in under a second) while the load is well under the limit.
  // Parameter changes and note starts are left out: they come in short bursts (a preset makes
  // one heavy block) that the output buffer rides out, and taking voices away cannot make them
  // cheaper; counted, they made the budget fall far below what the voices needed.
  if (governor) {
    loadAvg += ((float)(total - setupTicks) * blockShare - loadAvg) * 0.125f;
    if (budgetHold > 0) budgetHold--;
    // Not while nothing plays: a heavy block then is parameter work (a preset arriving), and a cut
    // from nothing would drop the budget to the bottom just before the notes come.
    if (loadAvg > g.cpuLimit && !budgetHold && wanted) {
      const int now = wanted < budgetNow ? wanted : budgetNow;
      budgetNow = now - (now >> 4) - 1;        // small steps: running over the limit for a moment is harmless, cutting too far is not
      if (budgetNow < BUDGET_MIN) budgetNow = BUDGET_MIN;
      budgetHold = 24;                         // judge again only once the cut shows: the faded voices take 6 blocks
                                               // to go and the average 16 more to follow (12 cut twice too often)
    } else if (budgetNow < OSC_BUDGET && loadAvg < g.cpuLimit * 0.85f && ++budgetWait >= 8) {
      budgetWait = 0;
      budgetNow++;
    }
  }
  ticksTotal += total;
  ticksVoices += voiceTicks;
  if (total > ticksPeak) ticksPeak = total;
  blocks++;
  voiceBlocks += sounding;
  voicesNow = sounding;
  song.blockDone();
}

ENGINE_HOT void Engine::render(int16_t *out, int frames) {
  float left[BLOCK], right[BLOCK];
  for (int done = 0; done < frames; done += BLOCK) {
    renderBlock(left, right);
    for (int i = 0; i < BLOCK; i++) {
      *out++ = (int16_t)(left[i] * 30000.0f);
      *out++ = (int16_t)(right[i] * 30000.0f);
    }
    if (scopeBuf && scopeState.load(std::memory_order_relaxed) == 1) {
      for (int i = 0; i < BLOCK && scopeFill < SCOPE_LEN; i++) scopeBuf[scopeFill++] = out[2 * (i - BLOCK)];
      if (scopeFill >= SCOPE_LEN) { scopeFill = 0; scopeState.store(2, std::memory_order_release); }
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
    s.inserts = ticksInserts / (blockTicks * blocks);
    s.second = ticksHelper / (blockTicks * blocks);
    if (voiceBlocks) s.perVoice = ticksWork / (blockTicks * voiceBlocks);
    if (ticksWork) s.helperShare = (float)ticksHelper / (float)ticksWork;
  }
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const float x = sqrtf(chanPeak[ch]) * 255.0f;   // square root: quiet sounds still show
    s.level[ch] = x > 255.0f ? 255 : (uint8_t)x;
    chanPeak[ch] = 0;
  }
  s.playing = seqOn;
  s.songMode = seqSong;
  s.pattern = seqPat;
  s.pos8 = (uint32_t)(seqPos >> 24);
  s.playTicks = (uint32_t)(seqTotal >> 32);
  s.playSamples = seqSamples;
  s.seqNotes = seqStarted;
  ticksTotal = ticksVoices = ticksPeak = blocks = voiceBlocks = 0;
  ticksWork = ticksHelper = ticksInserts = 0;
  return s;
}
