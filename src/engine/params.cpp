#include "params.h"
#include <math.h>
#include <string.h>

const ParamInfo PARAM_INFO[PARAM_COUNT] = {
#define P(id, label, group, def, curve, lo, hi, unit, smooth, cc) \
  {#id, label, group, def, PC_##curve, lo, hi, unit, PF_##smooth, cc},
#include "param_list.h"
#undef P
};

float paramClamp(int id, float v) {
  const ParamInfo &p = PARAM_INFO[id];
  if (!(v == v) || isinf(v)) return p.def;
  if (p.curve == PC_ENUM) return fminf(fmaxf(roundf(v), 0.0f), p.hi);
  return fminf(fmaxf(v, 0.0f), 1.0f);
}

float paramReal(int id, float v) {
  const ParamInfo &p = PARAM_INFO[id];
  switch (p.curve) {
    case PC_LIN: return p.lo + (p.hi - p.lo) * v;
    case PC_EXP: return p.lo * powf(p.hi / p.lo, v);
    default: return v;
  }
}

int paramByName(const char *name) {
  for (int i = 0; i < PARAM_COUNT; i++) if (!strcmp(PARAM_INFO[i].name, name)) return i;
  return -1;
}

int paramByCc(int cc) {
  for (int i = 0; i < PARAM_COUNT; i++) if (PARAM_INFO[i].cc == cc) return i;
  return -1;
}
