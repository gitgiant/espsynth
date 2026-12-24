#include "wav.h"
#include <string.h>

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void put32(uint8_t *p, uint32_t x) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(x >> (8 * i)); }

bool wavParse(const uint8_t *h, size_t len, size_t fileLen, WavInfo &w, const char **why) {
  w = WavInfo();
  if (len < 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { *why = "That is not a WAV file"; return false; }
  bool fmt = false;
  size_t at = 12;
  while (at + 8 <= len) {
    const uint32_t size = le32(h + at + 4);
    const uint8_t *body = h + at + 8;
    if (!memcmp(h + at, "fmt ", 4)) {
      if (size < 16 || at + 8 + 16 > len) break;
      uint16_t format = le16(body);
      w.channels = le16(body + 2);
      w.rate = le32(body + 4);
      w.bits = le16(body + 14);
      if (format == 0xFFFE && size >= 26 && at + 8 + 26 <= len) format = le16(body + 24);   // WAVE_FORMAT_EXTENSIBLE
      if (format == 3) w.isFloat = true;
      else if (format != 1) { *why = "Only plain (PCM or float) WAV files can be read, not compressed ones"; return false; }
      fmt = true;
    } else if (!memcmp(h + at, "data", 4)) {
      if (!fmt) break;
      if (w.channels < 1 || w.rate < 1000 || w.rate > 192000) { *why = "The WAV file's channels or sample rate make no sense"; return false; }
      const bool okBits = w.isFloat ? w.bits == 32 : (w.bits == 8 || w.bits == 16 || w.bits == 24 || w.bits == 32);
      if (!okBits) { *why = "The WAV file's sample size is not 8, 16, 24 or 32 bits"; return false; }
      w.dataAt = at + 8;
      uint32_t bytes = size;
      if (bytes > fileLen - w.dataAt) bytes = (uint32_t)(fileLen - w.dataAt);   // cut short, or a stream's 0xFFFFFFFF: take what is there
      w.frames = bytes / (w.channels * (w.bits / 8));
      if (w.frames < 2) { *why = "The WAV file has no sound in it"; return false; }
      return true;
    }
    if (size > len - at - 8) break;                    // (added up it could wrap round)
    at += 8 + size + (size & 1);
  }
  *why = "The WAV file has no sound in it, or it is cut short";
  return false;
}

float wavTempo(const uint8_t *h, size_t len) {
  for (size_t at = 12; at + 8 <= len;) {
    const uint32_t size = le32(h + at + 4);
    if (size > len - at - 8) break;
    if (!memcmp(h + at, "acid", 4) && size >= 24) {
      float bpm;
      memcpy(&bpm, h + at + 8 + 20, 4);
      return !(h[at + 8] & 1) && bpm >= 40 && bpm <= 240 ? bpm : 0;   // bit 0: marked as a one-shot
    }
    at += 8 + size + (size & 1);
  }
  return 0;
}

void wavDecode(const uint8_t *p, uint32_t frames, const WavInfo &w, int16_t *out) {
  const int step = w.bits / 8, n = w.channels;
  for (uint32_t f = 0; f < frames; f++) {
    int64_t sum = 0;                                   // each channel as a 32-bit sample
    for (int c = 0; c < n; c++, p += step) {
      int32_t x;
      if (w.isFloat) {
        float v;
        memcpy(&v, p, 4);
        v = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
        x = (int32_t)(v * 2147483647.0f);
      } else if (step == 1) x = (int32_t)((uint32_t)(p[0] ^ 0x80) << 24);   // 8-bit is unsigned
      else if (step == 2) x = (int32_t)((uint32_t)le16(p) << 16);
      else if (step == 3) x = (int32_t)((uint32_t)(p[0] | p[1] << 8 | p[2] << 16) << 8);
      else x = (int32_t)le32(p);
      sum += x;
    }
    out[f] = (int16_t)((sum / n) >> 16);
  }
}

void wavHeader(uint8_t *h, uint32_t rate, uint32_t frames) {
  memcpy(h, "RIFF", 4); put32(h + 4, 36 + frames * 2); memcpy(h + 8, "WAVEfmt ", 8);
  put32(h + 16, 16); h[20] = 1; h[21] = 0; h[22] = 1; h[23] = 0;
  put32(h + 24, rate); put32(h + 28, rate * 2); h[32] = 2; h[33] = 0; h[34] = 16; h[35] = 0;
  memcpy(h + 36, "data", 4); put32(h + 40, frames * 2);
}
