// Parameter table: every control the synth has, defined once in param_list.h.
#pragma once
#include <stdint.h>

enum ParamCurve : uint8_t { PC_LIN, PC_EXP, PC_ENUM };
enum ParamSmooth : uint8_t { PF_STEP, PF_SMOOTH };
enum ParamScope : uint8_t { PS_PATCH, PS_MIXER, PS_GLOBAL };   // see param_list.h

enum ParamId : uint8_t {
#define P(id, ...) P_##id,
#define M(id, ...) P_##id,
#define G(id, ...) P_##id,
#include "param_list.h"
#undef P
#undef M
#undef G
  PARAM_COUNT
};
static_assert(PARAM_COUNT < 255, "a parameter's number is one byte in messages and files, and 255 means none");

// The effects of a channel's chain, as the slots' choices count them (param_list.h).
enum : uint8_t { FX_NONE, FX_DRIVE, FX_EQ, FX_COMP, FX_CHORUS, FX_ECHO, FX_REVERB, FX_FILTER, FX_PHASER, FX_FLANGER, FX_CRUSH, FX_LIMITER, FX_TREMOLO, FX_TYPES };
// The switch of each.
static const uint8_t FX_ON[FX_TYPES] = {0, P_drvOn, P_eqOn, P_cpOn, P_choOn, P_echoOn, P_reverbOn, P_fltOn, P_phsOn, P_flgOn, P_crsOn, P_limOn, P_trmOn};
// How much of it is heard against the sound that went in. 0: it has an Amount or a Mix that it sees to itself.
static const uint8_t FX_MIX[FX_TYPES] = {0, P_drvMix, P_eqMix, P_cpMix, 0, 0, 0, P_fltMix, 0, 0, 0, P_limMix, P_trmMix};

struct ParamInfo {
  const char *name, *label, *group;
  float def;
  ParamCurve curve;
  float lo, hi;
  const char *unit;
  ParamSmooth smooth;
  int8_t cc;
  ParamScope scope;
};
extern const ParamInfo PARAM_INFO[PARAM_COUNT];

float paramClamp(int id, float value);   // a legal stored value (bad numbers become the default)
float paramReal(int id, float value);    // stored value -> real units (seconds, Hz, ...)
int paramByName(const char *name);       // -1 if unknown
