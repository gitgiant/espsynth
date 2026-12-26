// What the synth uses of ESP-IDF and FreeRTOS, for one thread (host.cpp takes the tasks' turns itself).
#pragma once
#include <Arduino.h>
#include <deque>
#include <vector>

extern int64_t simMicros;
inline int64_t esp_timer_get_time() { return simMicros; }
#define RTC_NOINIT_ATTR
#define IRAM_ATTR
#define MALLOC_CAP_DEFAULT 0
inline void heap_caps_free(void *p) { free(p); }
inline void *heap_caps_realloc(void *p, size_t n, int) { return realloc(p, n); }
inline size_t heap_caps_get_minimum_free_size(int) { return 0; }
inline size_t heap_caps_get_largest_free_block(int) { return 6 << 20; }   // about what PSRAM has: the longest sample

#define pdTRUE 1
#define pdPASS 1
typedef void *TaskHandle_t;
inline uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 0; }
struct portMUX_TYPE {};
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(m)
#define portEXIT_CRITICAL(m)
template <typename... A> int xTaskCreatePinnedToCoreWithCaps(A...) { return pdPASS; }
inline uint32_t ulTaskGetIdleRunTimeCounterForCore(int) { return 0; }

struct SimQueue { size_t most, size; std::deque<std::vector<uint8_t>> items; };
typedef SimQueue *QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t most, size_t size) { return new SimQueue{most, size, {}}; }
struct StaticQueue_t {};
inline QueueHandle_t xQueueCreateStatic(size_t most, size_t size, uint8_t *, StaticQueue_t *) { return xQueueCreate(most, size); }
inline int xQueueSend(QueueHandle_t q, const void *p, int) {
  if (q->items.size() >= q->most) return 0;
  q->items.emplace_back((const uint8_t *)p, (const uint8_t *)p + q->size);
  return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t q, void *p, int) {
  if (q->items.empty()) return 0;
  memcpy(p, q->items.front().data(), q->size);
  q->items.pop_front();
  return pdTRUE;
}

typedef std::deque<uint8_t> *StreamBufferHandle_t;
inline StreamBufferHandle_t xStreamBufferCreateWithCaps(size_t, size_t, int) { return new std::deque<uint8_t>; }
inline size_t xStreamBufferBytesAvailable(StreamBufferHandle_t b) { return b->size(); }
inline size_t xStreamBufferSend(StreamBufferHandle_t b, const uint8_t *p, size_t n, int) { b->insert(b->end(), p, p + n); return n; }
inline size_t xStreamBufferReceive(StreamBufferHandle_t b, uint8_t *p, size_t n, int) {
  n = min(n, b->size());
  std::copy(b->begin(), b->begin() + n, p);
  b->erase(b->begin(), b->begin() + n);
  return n;
}

enum esp_reset_reason_t { ESP_RST_POWERON = 1, ESP_RST_SW = 3, ESP_RST_PANIC = 4, ESP_RST_WDT = 7 };
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
struct esp_partition_t { char label[8]; };
inline const esp_partition_t *esp_ota_get_running_partition() { static const esp_partition_t p{"sim"}; return &p; }
struct SimEsp { uint32_t getFreeHeap() { return 0; } uint32_t getFreePsram() { return 0; } uint32_t getMinFreeHeap() { return 0; } void restart() {} };
extern SimEsp ESP;
