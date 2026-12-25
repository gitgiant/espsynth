// Just enough of Arduino for the panel's screens to run on a computer (screens.sh).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <type_traits>
using std::max; using std::min; using std::isnan;
#define PROGMEM
#define F(x) x
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define pgm_read_word(p) (*(const uint16_t *)(p))
#define pgm_read_dword(p) (*(const uint32_t *)(p))
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define radians(d) ((d) * M_PI / 180)
#define LOW 0
#define HIGH 1
#define INPUT_PULLUP 2
typedef bool boolean;
typedef uint8_t byte;
class __FlashStringHelper;

extern uint32_t simNow;
inline uint32_t millis() { return simNow; }
inline uint32_t micros() { return simNow * 1000; }
inline void delay(uint32_t ms) { simNow += ms; }
inline void yield() {}
inline void pinMode(int, int) {}
inline int digitalRead(int) { return HIGH; }
inline void digitalWrite(int, int) {}

class String {
  std::string s;
 public:
  String() {}
  String(const char *c) : s(c ? c : "") {}
  String(const char *c, size_t n) : s(c, n) {}
  String(const std::string &c) : s(c) {}
  explicit String(char c) : s(1, c) {}
  template <typename T, typename = typename std::enable_if<std::is_integral<T>::value && !std::is_same<T, char>::value>::type>
  explicit String(T v) : s(std::to_string(v)) {}
  explicit String(float v, int digits = 2) { char b[40]; snprintf(b, sizeof b, "%.*f", digits, v); s = b; }
  explicit String(double v, int digits = 2) { char b[40]; snprintf(b, sizeof b, "%.*f", digits, v); s = b; }
  const char *c_str() const { return s.c_str(); }
  size_t length() const { return s.size(); }
  bool isEmpty() const { return s.empty(); }
  bool concat(const char *c, size_t n) { s.append(c, n); return true; }
  bool concat(const char *c) { s += c; return true; }
  bool concat(char c) { s += c; return true; }
  bool reserve(size_t n) { s.reserve(n); return true; }
  size_t write(uint8_t c) { s += (char)c; return 1; }
  size_t write(const uint8_t *p, size_t n) { s.append((const char *)p, n); return n; }
  String &operator+=(const String &o) { s += o.s; return *this; }
  String &operator+=(const char *o) { s += o; return *this; }
  String &operator+=(char c) { s += c; return *this; }
  char operator[](size_t i) const { return i < s.size() ? s[i] : 0; }
  void setCharAt(int at, char c) { if (at < (int)s.size()) s[at] = c; }
  void replace(const String &a, const String &b) { for (size_t at = 0; (at = s.find(a.s, at)) != std::string::npos; at += b.s.size()) s.replace(at, a.s.size(), b.s); }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator!=(const String &o) const { return s != o.s; }
  int indexOf(char c, int from = 0) const { const size_t at = s.find(c, from); return at == std::string::npos ? -1 : at; }
  int indexOf(const char *c, int from = 0) const { const size_t at = s.find(c, from); return at == std::string::npos ? -1 : at; }
  int lastIndexOf(char c) const { const size_t at = s.rfind(c); return at == std::string::npos ? -1 : at; }
  String substring(int from) const { return from >= (int)s.size() ? String() : String(s.substr(from)); }
  String substring(int from, int to) const { return from >= (int)s.size() ? String() : String(s.substr(from, to - from)); }
  void remove(int at) { if (at < (int)s.size()) s.erase(at); }
  bool startsWith(const char *c) const { return s.compare(0, strlen(c), c) == 0; }
  bool endsWith(const char *c) const { const size_t n = strlen(c); return s.size() >= n && s.compare(s.size() - n, n, c) == 0; }
  void trim() {}
  void toLowerCase() { for (char &c : s) c = tolower(c); }
  int compareTo(const String &o) const { return s.compare(o.s); }
  int toInt() const { return atoi(s.c_str()); }
  float toFloat() const { return atof(s.c_str()); }
  const char *begin() const { return s.data(); }
  const char *end() const { return s.data() + s.size(); }
};
inline String operator+(const String &a, const String &b) { String r(a); r += b; return r; }
inline String operator+(const String &a, const char *b) { String r(a); r += b; return r; }
inline String operator+(const char *a, const String &b) { String r(a); r += b; return r; }
inline String operator+(const String &a, char b) { String r(a); r += b; return r; }
template <typename T, typename = typename std::enable_if<std::is_integral<T>::value && !std::is_same<T, char>::value>::type>
inline String operator+(const String &a, T b) { return a + String(b); }

class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) write(p[i]); return n; }
  size_t print(const String &s) { return write((const uint8_t *)s.c_str(), s.length()); }
  size_t print(const char *s) { return print(String(s)); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t println(const char *s = "") { return print(s) + print('\n'); }
  size_t printf(const char *f, ...) { char b[256]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return print(b); }
};
class Stream : public Print {
 public:
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int peek() = 0;
};
struct SimSerial : Stream {   // the log: thrown away
  using Print::write;
  size_t write(uint8_t) override { return 1; }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
};
extern SimSerial Serial;

// FreeRTOS and ESP-IDF: one thread here, so locks do nothing.
typedef void *SemaphoreHandle_t;
#define portMAX_DELAY 0
#define pdMS_TO_TICKS(x) (x)
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_8BIT 0
#define MALLOC_CAP_SPIRAM 0
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return nullptr; }
inline void xSemaphoreTake(SemaphoreHandle_t, int) {}
inline void xSemaphoreGive(SemaphoreHandle_t) {}
inline void vTaskDelay(int) {}
template <typename... A> void xTaskCreatePinnedToCore(A...) {}
inline void *ps_malloc(size_t n) { return malloc(n); }
inline void *heap_caps_malloc(size_t n, int) { return malloc(n); }
inline void *heap_caps_calloc(size_t n, size_t m, int) { return calloc(n, m); }
inline size_t heap_caps_get_free_size(int) { return 0; }
