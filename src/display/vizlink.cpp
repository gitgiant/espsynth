#include "vizlink.h"
#include <math.h>
#include <string.h>

namespace vizlink {
static uint8_t *head(uint8_t *to, uint8_t kind) { to[0] = 'M'; to[1] = 'X'; to[2] = VERSION; to[3] = kind; return to + 4; }
static bool is(const uint8_t *m, size_t len, uint8_t kind) { return len >= 4 && m[0] == 'M' && m[1] == 'X' && m[2] == VERSION && m[3] == kind; }
static uint8_t byteOf(float x) { return x <= 0 ? 0 : x >= 1 ? 255 : (uint8_t)(x * 255 + 0.5f); }
template <class T> static void put(uint8_t *&to, const T &v) { memcpy(to, &v, sizeof v); to += sizeof v; }
template <class T> static void get(const uint8_t *&m, T &v) { memcpy(&v, m, sizeof v); m += sizeof v; }

size_t packHello(uint8_t *to, const Hello &h) {
  uint8_t *p = head(to, HELLO);
  *p++ = (uint8_t)h.source;
  *p++ = h.grid;
  return p - to;
}
bool readHello(const uint8_t *m, size_t len, Hello &h) {
  if (!is(m, len, HELLO) || len != 6 || (int8_t)m[4] < -1 || (int8_t)m[4] > 7) return false;
  h = {(int8_t)m[4], m[5] != 0};
  return true;
}

static const size_t FRAME_LEN = 4 + 2 + 1 + 1 + VizData::BANDS + SCOPE + 8 + 1 + 3 * VizData::NOTES + 4 + 4 + 1;
static const size_t GRID_LEN = 4 + VizData::GRID_W * VizData::GRID_H;
static_assert(FRAME_LEN <= MOST && GRID_LEN <= MOST, "MOST");

size_t packFrame(uint8_t *to, uint16_t number, const VizData &d, float tempo) {
  uint8_t *p = head(to, FRAME);
  put(p, number);
  *p++ = (d.sound ? 1 : 0) | (d.playing ? 2 : 0);
  *p++ = byteOf(d.level);
  for (float b : d.band) *p++ = byteOf(b);
  for (int i = 0; i < SCOPE; i++) *p++ = (uint8_t)(d.scope[2 * i] >> 8);
  memcpy(p, d.chLevel, 8); p += 8;
  *p++ = (uint8_t)d.noteN;
  for (int i = 0; i < VizData::NOTES; i++) {
    const VizData::Note n = i < d.noteN ? d.notes[i] : VizData::Note{0, 0, 0};
    *p++ = n.ch; *p++ = n.key; *p++ = n.vel;
  }
  put(p, d.beat);
  put(p, tempo);
  *p++ = (uint8_t)(int8_t)d.playStep;
  return p - to;
}
size_t packGrid(uint8_t *to, const VizData &d) {
  uint8_t *p = head(to, GRID);
  memcpy(p, d.grid, sizeof d.grid);
  return GRID_LEN;
}

void Receiver::note(const VizData::Note &n) {
  if (now.noteN == VizData::NOTES) memmove(now.notes, now.notes + 1, sizeof now.notes - sizeof now.notes[0]), now.noteN--;
  now.notes[now.noteN++] = n;
}

bool Receiver::take(const uint8_t *m, size_t len, int64_t nowUs) {
  if (is(m, len, GRID) && len == GRID_LEN) { memcpy(now.grid, m + 4, sizeof now.grid); return true; }
  if (!is(m, len, FRAME) || len != FRAME_LEN) return false;
  const uint8_t *p = m + 4;
  uint16_t n;
  get(p, n);
  const int16_t step = (int16_t)(n - number);
  if (fresh(nowUs)) {
    if (step <= 0 && step > -100) return false;   // came late or twice; further back: the other board started again
    if (step > 1) lost += step - 1;
  } else now.noteN = 0;
  number = n;
  got = true;
  at = nowUs;
  frames++;
  const uint8_t flags = *p++;
  now.sound = flags & 1;
  now.playing = flags & 2;
  now.level = *p++ / 255.0f;
  for (float &b : now.band) b = *p++ / 255.0f;
  for (int i = 0; i < SCOPE; i++) now.scope[2 * i] = (int16_t)((int8_t)p[i] * 256);
  for (int i = 0; i < SCOPE; i++) now.scope[2 * i + 1] = i + 1 < SCOPE ? (now.scope[2 * i] + now.scope[2 * i + 2]) / 2 : now.scope[2 * i];
  p += SCOPE;
  for (uint8_t &l : now.chLevel) { if (*p > l) l = *p; p++; }   // the loudest until it is read
  const int notes = *p++;
  for (int i = 0; i < VizData::NOTES; i++, p += 3) if (i < notes && p[0] < 8 && p[1] < 128) note({p[0], p[1], p[2]});
  float beat, bpm;
  get(p, beat);
  get(p, bpm);
  now.beat = beat >= 0 && beat < 1e7f ? beat : 0;   // also false for not-a-number
  tempo = bpm >= 1 && bpm <= 1000 ? bpm : 120;
  now.playStep = (int8_t)*p;
  if (now.playStep < -1 || now.playStep >= VizData::GRID_W) now.playStep = -1;
  return true;
}

void Receiver::read(VizData &d, int64_t nowUs) {
  d = now;
  if (d.playing) {
    float on = (nowUs - at) / 1e6f;
    if (on > 0.25f) on = 0.25f;   // frames stopped coming: do not run far ahead
    d.beat += on * tempo / 60;
    if (d.beat < lastBeat && lastBeat - d.beat < 0.25f) d.beat = lastBeat;   // a frame that put it back a little: wait, or a beat would come twice
    lastBeat = d.beat;
  } else lastBeat = 0;
  now.noteN = 0;
  memset(now.chLevel, 0, sizeof now.chLevel);
}
}
