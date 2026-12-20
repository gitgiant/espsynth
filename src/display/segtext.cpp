#include "segtext.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void segText(float value, bool whole, char *out) {
  if (!(value == value)) { strcpy(out, "----"); return; }
  bool neg = value < 0;
  float a = fabsf(value);
  if (!neg && a >= 9999.5f) { a /= 1000; whole = false; }   // thousands
  const int room = neg ? 3 : 4;                             // digits, beside the minus
  int dec = whole ? 0 : a < 9.995f ? 2 : a < 99.95f ? 1 : 0;
  long scale = dec == 2 ? 100 : dec == 1 ? 10 : 1, top = room == 3 ? 999 : 9999;
  long n = lroundf(a * scale);
  if (n > top) n = top;
  if (n == 0) neg = false;                                  // no "-0.00"
  char num[12];
  if (dec) snprintf(num, sizeof num, "%s%ld.%0*ld", neg ? "-" : "", n / scale, dec, n % scale);
  else snprintf(num, sizeof num, "%s%ld", neg ? "-" : "", n);
  const int places = (int)strlen(num) - (dec ? 1 : 0);
  int at = 0;
  for (int i = places; i < 4; i++) out[at++] = ' ';
  strcpy(out + at, num);
}

int segChoice(const char *choices, int index) {
  const char *p = choices;
  for (int i = 0; i < index && p; i++) { p = strchr(p, '|'); if (p) p++; }
  if (p) {
    char *end;
    const long n = strtol(p, &end, 10);
    if (end != p && (*end == '|' || *end == 0)) return (int)n;
  }
  return index + 1;
}
