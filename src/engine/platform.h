// The only platform-specific parts of the engine: a fast clock for the CPU meter, and where
// big buffers come from.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
// CPU cycle counter. It is per core, which is fine: the audio task is pinned to one core.
static inline uint32_t engineTicks() { return (uint32_t)esp_cpu_get_cycle_count(); }
static inline float engineTicksPerSecond() { return esp_rom_get_cpu_ticks_per_us() * 1e6f; }
// The render code and its small tables are kept in internal RAM. Code normally runs from
// flash through a small cache, and the web server (same core) pushes the audio code out of
// that cache between blocks, which costs about 1% of the core for every block.
#define ENGINE_HOT IRAM_ATTR
#define ENGINE_HOT_DATA DRAM_ATTR
#define ENGINE_INLINE inline __attribute__((always_inline))

// Memory for a big buffer that is read and written in order (a delay line). It comes from
// the 8 MB of PSRAM, which is slower than internal RAM but fine for in-order access, and
// leaves the scarce internal RAM to Wi-Fi. Falls back to internal RAM on a board without PSRAM.
static inline void *engineBigAlloc(size_t bytes) {
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  return p ? p : heap_caps_malloc(bytes, MALLOC_CAP_DEFAULT);
}
static inline void engineBigFree(void *p) { heap_caps_free(p); }
#else
#include <chrono>
#include <cstdlib>
#define ENGINE_HOT
#define ENGINE_HOT_DATA
#define ENGINE_INLINE inline
static inline void *engineBigAlloc(size_t bytes) { return malloc(bytes); }
static inline void engineBigFree(void *p) { free(p); }
static inline uint32_t engineTicks() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
static inline float engineTicksPerSecond() { return 1e9f; }
#endif

// A T (a plain struct or an array), zeroed, in PSRAM: made on first use and kept, for buffers that would
// otherwise be `static` and take internal RAM. `static auto &msg = engineBig<uint8_t[N]>();` keeps sizeof(msg) right.
template <typename T> static T &engineBig() {
  void *p = engineBigAlloc(sizeof(T));
  memset(p, 0, sizeof(T));
  return *(T *)p;
}
