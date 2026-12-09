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
int paramByCc(int cc);                   // -1 if no parameter listens to this controller
