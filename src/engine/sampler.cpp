// The Sampler mode: a sound from a WAV file played at the note's pitch (Engine::samplerSource),
// and the slots that hold the sounds (Engine::setSample). Also the imported wavetables.
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"

void Engine::setSample(int slot, int16_t *data, uint32_t len, float rate) {
  if (slot < 0 || slot >= SAMPLE_SLOTS || (data && len < 2)) {
    if (data) engineBigFree(data);
    return;
  }
  Sample *s = data ? new Sample{data, len, rate} : nullptr;
  Sample *old = smp[slot].exchange(s, std::memory_order_acq_rel);
  if (!old) return;
  // A block that started before the exchange may still be reading the old sound; one that
  // starts after it sees that its voice's sound has gone and stops the voice.
  song.waitBlocks(2);
  engineBigFree(old->data);
  delete old;
}

void Engine::importTable(int user, const int16_t *cycles, int count, int len) {
  if (user < 0 || user >= WT_USER || count < 1 || len < 2 || len > 4096) return;
  float *work = (float *)engineBigAlloc(2562 * sizeof(float));
  if (!work) return;
  wavetableImport(tableData(user), tableGains(user), cycles, count, len, sineTab, TAB_AMP, work);
  engineBigFree(work);
}

void Engine::clearTable(int user) {
  if (user < 0 || user >= WT_USER) return;
  for (int i = 0; i < WT_FRAMES; i++) tableGains(user)[i] = 0;
  memset(tableData(user), 0, WT_FRAMES * WT_FRAME_LEN * sizeof(int16_t));
}

const Engine::Sample *Engine::sample(int slot) const {
  return slot >= 0 && slot < SAMPLE_SLOTS ? smp[slot].load(std::memory_order_acquire) : nullptr;
}

// One block of the sound, read between two samples (straight-line interpolation) at a step
// that puts the root key at the sound's own speed. Start, End and Loop from are knob
// positions, so they follow the length of whatever sound is in the slot.
ENGINE_HOT void Engine::samplerSource(Voice &v, const ChanCoefs &c, float base, float *tmp) {
  const Sample *s = smp[v.smpSlot].load(std::memory_order_acquire);
  if (!s || s != v.smp) { v.stage = CHOKE; return; }       // the slot was emptied or given a new sound
  const uint32_t last = s->len - 1;
  const bool kit = v.mode == MODE_KIT;         // a drum: the whole sound, once, at its pad's tuning
  uint32_t a = kit ? 0 : (uint32_t)(c.smpStart * last), b = kit ? last : (uint32_t)(c.smpEnd * last + 0.5f);
  if (a >= last) a = last - 1;
  if (b <= a) b = a + 1;
  uint32_t l = a + (uint32_t)(c.smpLoopAt * (b - a));
  if (l >= b) l = b - 1;
  const uint64_t end = (uint64_t)b << 32, loopLen = (uint64_t)(b - l) << 32;
  float f = base * (kit ? kitScale : c.smpScale) * s->rate;
  if (f > 64.0f) f = 64.0f;
  // At the root key the step is exactly one sample, so the sound comes out as it went in.
  const uint64_t step = fabsf(f - 1.0f) < 1e-6f ? (1ull << 32) : (uint64_t)(f * 4294967296.0f);
  const int16_t *d = s->data;
  uint64_t pos = v.smpPos;
  for (int i = 0; i < BLOCK; i++) {
    if (pos >= end) {
      if (kit || !c.smpLoop) {                   // the end: the voice fades out (fast) on silence
        v.stage = CHOKE;
        break;
      }
      pos -= loopLen;
      if (pos >= end) pos -= ((pos - end) / loopLen + 1) * loopLen;   // far past it: End or the loop was moved
    }
    const uint32_t k = (uint32_t)(pos >> 32);    // k < b <= last, so k + 1 is always in the sound
    const float x0 = d[k], x1 = d[k + 1];
    tmp[i] = (x0 + (x1 - x0) * ((uint32_t)pos * (1.0f / 4294967296.0f))) * (1.0f / 32768.0f);
    pos += step;
  }
  v.smpPos = pos;
}
