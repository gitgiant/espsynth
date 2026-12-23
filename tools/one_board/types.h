// The test's types, in a header because the Arduino builder puts its prototypes above the .ino's own.
#pragma once
#include <stdint.h>
enum Screen { IDLE, PARTIAL, FULL };
struct Set { int id; float v; };
struct Result { float cpu, peak, second, core0, core1; int low, high; uint32_t late, updates; };
