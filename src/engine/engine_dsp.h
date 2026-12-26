// Constants and small inline helpers shared by the engine's source files (engine.cpp, voice.cpp,
// mix.cpp, seq.cpp). Internal to the engine: nothing outside src/engine includes it.
#pragma once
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

// Reverb types, in the order of the Type choice (param_list.h). scale: delay line lengths against
// Freeverb's; fbLo + fbRange: comb feedback at Size 0 and 100 %; dampMul: on the Damping knob;
// dampLo: the least damping (Damping 0 %); apGain: the allpasses' (more is denser, plate-like); preMs: pre-delay; shimmer: octave-up feedback.
struct RevType { float scale, fbLo, fbRange, dampLo, dampMul, apGain, preMs, shimmer; };
enum { REV_HALL = 2, REV_TYPES = 7, REV_CLEAR_STEPS = 13 };
static const RevType REV_TYPE[REV_TYPES] = {
  {0.42f, 0.50f, 0.32f,  0,    1.20f, 0.50f,  0, 0},        // Small room
  {0.68f, 0.60f, 0.32f,  0,    1.10f, 0.50f,  4, 0},        // Room
  {1.00f, 0.70f, 0.28f,  0,    1.00f, 0.50f,  0, 0},        // Hall (the reverb before there were types)
  {0.55f, 0.76f, 0.225f, 0,    0.35f, 0.65f,  0, 0},        // Plate: dense and bright
  {1.80f, 0.82f, 0.155f, 0,    1.15f, 0.60f, 30, 0},        // Cathedral
  {2.30f, 0.88f, 0.115f, 0,    0.55f, 0.60f, 60, 0},        // Space
  {1.50f, 0.78f, 0.16f,  0.3f,  0.70f, 0.60f, 15, 0.06f},    // Shimmer
};

enum { SINE, TRIANGLE, SAW, PULSE };
enum { LP12, LP24, BAND, HIGH, FILTER_OFF };
enum : uint8_t { ATTACK, DECAY, RELEASE, CHOKE };   // CHOKE: fading out fast to make room
enum { LFO_SINE, LFO_TRIANGLE, LFO_SAW, LFO_SQUARE, LFO_RANDOM };
// Matrix sources and destinations, in the order of the choices in param_list.h.
enum { MS_NONE, MS_LFO1, MS_LFO2, MS_ENV1, MS_ENV2, MS_VELOCITY, MS_WHEEL, MS_LFO1_WHEEL, MS_KEY, MS_RANDOM, MS_COUNT };
enum { MD_NONE, MD_PITCH, MD_PITCH2, MD_PITCH3, MD_WIDTH, MD_CUTOFF, MD_RES, MD_VOLUME,
       MD_LEVEL1, MD_LEVEL2, MD_LEVEL3, MD_NOISE, MD_FM, MD_TABLE, MD_FOLD, MD_COUNT };
const uint8_t SAMPLE_BEATS[] = {0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 128};   // the choices of Beats; 0: as found
enum { MODE_ANALOG, MODE_FM, MODE_PLUCK, MODE_WAVETABLE, MODE_SAMPLER, MODE_KIT, MODE_FORMANT, MODE_MODAL, MODE_GRANULAR, MODE_VOICE, MODE_DRUM };
enum { DRUM_CLOSED = 6, DRUM_OPEN = 10 };     // of DRUM_NAMES
static ENGINE_INLINE bool oneShot(int mode) { return mode == MODE_KIT || mode == MODE_DRUM; }   // drums play to their end, whatever the key does
// The Sync choices of the LFOs and the Echo (param_list.h), as ticks (96 to a quarter note); 0: Off.
static const int SYNC_CHOICES = 16;
static const uint16_t SYNC_TICKS[SYNC_CHOICES] = {0, 1536, 768, 384, 192, 128, 144, 96, 64, 72, 48, 32, 36, 24, 16, 12};
static const uint8_t LFO_SYNC[2] = {P_l1Sync, P_l2Sync};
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

static const int INS_TAIL = 40;              // silent blocks before an idle channel's effects stop: longer than a chorus line
static const float INS_SILENT = 1e-5f;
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

// One table sample, with a straight line between neighbouring entries.
static ENGINE_INLINE float tabRead(const int16_t *tab, uint32_t phase) {
  const uint32_t i = phase >> 22;
  const float frac = (float)(phase & 0x3FFFFF) * (1.0f / 4194304.0f);
  const int a = tab[i], b = tab[i + 1];
  return (float)a + (float)(b - a) * frac;
}

// A phase offset in cycles (any size, either sign) as the oscillators count phase.
static ENGINE_INLINE uint32_t cyclesToPhase(float x) { return (uint32_t)(int32_t)(x * 16777216.0f) << 8; }

static ENGINE_INLINE float clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

// Rounds off peaks: straight through for quiet sound, bending to a flat top of +/-1 at 1.5.
static ENGINE_INLINE float softClip(float s) {
  if (s > 1.5f) return 1.0f;
  if (s < -1.5f) return -1.0f;
  return s - s * s * s * (4.0f / 27.0f);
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
