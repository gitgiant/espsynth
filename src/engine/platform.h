// The only platform-specific part of the engine: a fast clock for the CPU meter.
#pragma once
#include <stdint.h>

#ifdef ESP_PLATFORM
#include "esp_cpu.h"
#include "esp_rom_sys.h"
// CPU cycle counter. It is per core, which is fine: the audio task is pinned to one core.
static inline uint32_t engineTicks() { return (uint32_t)esp_cpu_get_cycle_count(); }
static inline float engineTicksPerSecond() { return esp_rom_get_cpu_ticks_per_us() * 1e6f; }
#else
#include <chrono>
static inline uint32_t engineTicks() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
static inline float engineTicksPerSecond() { return 1e9f; }
#endif
