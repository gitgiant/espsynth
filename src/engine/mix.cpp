// The block: voices spread over two cores, the channels' effects, mixer and reverb (Engine::renderBlock).
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>


static inline float blockPeak(const float *x) {
  float peak = 0;
  for (int i = 0; i < Engine::BLOCK; i++) { const float mag = fabsf(x[i]); if (mag > peak) peak = mag; }
  return peak;
}

// How much of a strip goes to the reverb. An FX channel's fader works on the reverb when it comes back there,
// else (it comes back on the master, or two FX channels have one) on what is sent.
inline float Engine::reverbSendOf(int ch) const {
  const ChanCoefs &c = cc[ch];
  return ch >= NUM_CHANNELS && ch < MASTER && ch != revBus ? c.revSend * 0.5f * (c.gainL + c.gainR) : c.revSend;
}

// One effect of strip ch, in place on one block of sound. Every setting moves in a straight line across
// the block from where the last block left it. `first`: it did not run in the last block, so it starts
// from rest. keys: how loud each channel's voices are in this block, for the compressor's Follows.
// link: the loudness that the compressor and the limiter go by, when it is not x's own (-1).
ENGINE_HOT void Engine::effectBlock(int ch, InsState &s, uint8_t fx, bool first, float *x, const float *keys, float link) {
  const auto &c = cc[ch].ins;
  const float PER_SAMPLE = 1.0f / BLOCK;
  const bool bus = ch >= NUM_CHANNELS && ch < MASTER;
  switch (fx) {

  // Drive: gain into a soft clipper, then a 6 dB low-pass (Tone) to take the edge off.
  case FX_DRIVE: {
    if (first) { s.drvPre = c.drvPre; s.drvPost = c.drvPost; s.drvK = c.drvK; s.drvLp = 0; }
    float pre = s.drvPre, post = s.drvPost, k = s.drvK, lp = s.drvLp;
    const float dpre = (c.drvPre - pre) * PER_SAMPLE, dpost = (c.drvPost - post) * PER_SAMPLE, dk = (c.drvK - k) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) {
      pre += dpre; post += dpost; k += dk;
      const float y = softClip(x[i] * pre) * post;
      const float v = (y - lp) * k;
      const float out = v + lp;
      lp = out + v;
      x[i] = out;
    }
    s.drvPre = c.drvPre; s.drvPost = c.drvPost; s.drvK = c.drvK; s.drvLp = lp;
  } break;

  // EQ: a low shelf and a high shelf (6 dB filters: the sound plus more or less of its low or
  // high part) and a mid band (a state-variable filter, as in the voices). A band at 0 dB is skipped.
  case FX_EQ: {
    if (first) {
      s.lowG = c.lowG; s.lowK = c.lowK; s.highG = c.highG; s.highK = c.highK;
      s.a1 = c.a1; s.a2 = c.a2; s.a3 = c.a3; s.m1 = c.m1;
      s.lowS = s.highS = s.ic1 = s.ic2 = 0;
    }
    if (s.lowG != 0 || c.lowG != 0) {
      float gain = s.lowG, k = s.lowK, z = s.lowS;
      const float dgain = (c.lowG - gain) * PER_SAMPLE, dk = (c.lowK - k) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        gain += dgain; k += dk;
        const float v = (x[i] - z) * k;
        const float low = v + z;
        z = low + v;
        x[i] += low * gain;
      }
      s.lowS = z;
    } else s.lowS = 0;
    if (s.m1 != 0 || c.m1 != 0) {
      float a1 = s.a1, a2 = s.a2, a3 = s.a3, m1 = s.m1, ic1 = s.ic1, ic2 = s.ic2;
      const float d1 = (c.a1 - a1) * PER_SAMPLE, d2 = (c.a2 - a2) * PER_SAMPLE, d3 = (c.a3 - a3) * PER_SAMPLE, dm = (c.m1 - m1) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        a1 += d1; a2 += d2; a3 += d3; m1 += dm;
        const float v3 = x[i] - ic2;
        const float v1 = a1 * ic1 + a2 * v3;      // band-pass
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        x[i] += v1 * m1;
      }
      s.ic1 = ic1; s.ic2 = ic2;
    } else s.ic1 = s.ic2 = 0;
    if (s.highG != 0 || c.highG != 0) {
      float gain = s.highG, k = s.highK, z = s.highS;
      const float dgain = (c.highG - gain) * PER_SAMPLE, dk = (c.highK - k) * PER_SAMPLE;
      for (int i = 0; i < BLOCK; i++) {
        gain += dgain; k += dk;
        const float in = x[i];
        const float v = (in - z) * k;
        const float low = v + z;
        z = low + v;
        x[i] = in + (in - low) * gain;
      }
      s.highS = z;
    } else s.highS = 0;
    s.lowG = c.lowG; s.lowK = c.lowK; s.highG = c.highG; s.highK = c.highK;
    s.a1 = c.a1; s.a2 = c.a2; s.a3 = c.a3; s.m1 = c.m1;
  } break;

  // Compressor: once per block, the block's loudest sample is compared with the threshold;
  // what is over it is turned down by the ratio. The gain follows that at the attack and
  // release speeds and is ramped across the block.
  case FX_COMP: {
    if (first) { s.cpGr = 0; s.cpGain = c.cpMakeup; }
    float peak = link >= 0 ? link : blockPeak(x);
    if (c.cpKey) peak = keys[c.cpKey - 1];      // ducks under another channel (a kick, say)
    const float over = fastLog2(peak + 1e-9f) - c.cpThr;
    const float want = over > 0 ? -over * c.cpSlope : 0.0f;
    s.cpGr += (want - s.cpGr) * (want < s.cpGr ? c.cpAtk : c.cpRel);
    const float end = fastExp2(s.cpGr) * c.cpMakeup;
    float gain = s.cpGain;
    const float dgain = (end - gain) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) { gain += dgain; x[i] *= gain; }
    s.cpGain = end;
  } break;

  // Chorus: two copies of the sound, each delayed by a time that an LFO keeps moving (a
  // quarter cycle apart), mixed with the original.
  case FX_CHORUS: {
    int16_t *buf = s.cho;
    if (first) {
      if (s.choDirty) memset(buf, 0, CHO_LEN * sizeof(int16_t));
      s.choMix = c.choMix;
    }
    s.choDirty = true;
    s.choPhase += c.choInc;
    const float end1 = choBase[0] + c.choSwing * tabRead(sineTab, s.choPhase) * (1.0f / TAB_AMP);
    const float end2 = choBase[1] + c.choSwing * tabRead(sineTab, s.choPhase + 0x40000000u) * (1.0f / TAB_AMP);
    if (first) { s.choD1 = end1; s.choD2 = end2; }
    float t1 = s.choD1, t2 = s.choD2, mix = s.choMix;
    const float dt1 = (end1 - t1) * PER_SAMPLE, dt2 = (end2 - t2) * PER_SAMPLE, dmix = (c.choMix - mix) * PER_SAMPLE;
    int w = s.choPos;
    const int MASK = CHO_LEN - 1;
    for (int i = 0; i < BLOCK; i++) {
      const float in = x[i];
      float keep = in * CHO_SCALE;
      if (keep > 32767.0f) keep = 32767.0f; else if (keep < -32767.0f) keep = -32767.0f;
      buf[w] = (int16_t)keep;
      t1 += dt1; t2 += dt2; mix += dmix;
      const int i1 = (int)t1, i2 = (int)t2;
      const int a1 = buf[(w - i1) & MASK], b1 = buf[(w - i1 - 1) & MASK];
      const int a2 = buf[(w - i2) & MASK], b2 = buf[(w - i2 - 1) & MASK];
      const float wet = (float)(a1 + a2) + (float)(b1 - a1) * (t1 - i1) + (float)(b2 - a2) * (t2 - i2);
      x[i] = in * (1.0f - 0.3f * mix) + wet * mix * (0.35f / CHO_SCALE);
      w = (w + 1) & MASK;
    }
    s.choPos = w;
    s.choD1 = end1; s.choD2 = end2; s.choMix = c.choMix;
  } break;

  // Echo: the sound, and what came out of the line, go into the line; the line is added to the sound.
  case FX_ECHO: {
    if (first) { s.fill = s.quiet = 0; s.echoFb = c.echoFb; s.echoAmt = c.echoAmt; }
    const float SCALE = 8000.0f;                // the line holds 16-bit numbers: up to 4 times full scale
    int w = s.echoPos, r = w - c.echoLen;
    if (r < 0) r += DELAY_MAX;
    float fb = s.echoFb * (1.0f / SCALE), amt = s.echoAmt * (1.0f / SCALE);
    const float dfb = (c.echoFb - s.echoFb) * PER_SAMPLE * (1.0f / SCALE), damt = (c.echoAmt - s.echoAmt) * PER_SAMPLE * (1.0f / SCALE);
    const bool old = s.fill >= c.echoLen;       // else nothing has come round yet
    int loud = 0;
    for (int i = 0; i < BLOCK; i++) {
      fb += dfb; amt += damt;
      const float wet = old ? (float)s.echo[r] : 0.0f;
      float keep = (x[i] + wet * fb) * SCALE;
      if (keep > 32767.0f) keep = 32767.0f; else if (keep < -32767.0f) keep = -32767.0f;
      const int16_t k = (int16_t)keep;
      s.echo[w] = k;
      loud |= k;
      x[i] = wet * amt + (bus ? 0.0f : x[i]);   // an FX channel gives the echoes alone
      if (++w >= DELAY_MAX) w = 0;
      if (++r >= DELAY_MAX) r = 0;
    }
    s.echoPos = w;
    if (s.fill < DELAY_MAX) s.fill += BLOCK;
    s.quiet = loud ? 0 : s.quiet + BLOCK;
    s.echoFb = c.echoFb; s.echoAmt = c.echoAmt;
  } break;

  // Reverb: the sound as it is here goes to the one reverb, as loud as the channel's fader has it.
  // On an FX channel the reverb takes the sound's place.
  case FX_REVERB: {
    float gv = mix[ch].rev;
    const float to = reverbSendOf(ch), dv = (to - gv) * PER_SAMPLE;
    if (gv != 0 || to != 0) revFed = true;
    for (int i = 0; i < BLOCK; i++) { gv += dv; revIn[i] += x[i] * gv; }
    mix[ch].rev = to;
    if (ch == revBus) memcpy(x, revWork, sizeof(float) * BLOCK);          // and comes back here, for the rest of the chain
    else if (bus) memset(x, 0, sizeof(float) * BLOCK);
  } break;

  case FX_FILTER: {
    if (first) { s.fA1 = c.fA1; s.fA2 = c.fA2; s.fA3 = c.fA3; s.fK = c.fK; s.fIc1 = s.fIc2 = 0; }
    float a1 = s.fA1, a2 = s.fA2, a3 = s.fA3, k = s.fK, ic1 = s.fIc1, ic2 = s.fIc2;
    const float d1 = (c.fA1 - a1) * PER_SAMPLE, d2 = (c.fA2 - a2) * PER_SAMPLE, d3 = (c.fA3 - a3) * PER_SAMPLE, dk = (c.fK - k) * PER_SAMPLE;
    // What comes out, from the input, the band-pass and the low-pass.
    static ENGINE_HOT_DATA const float OUT[4][3] = {{0, 0, 1}, {1, -1, -1}, {0, 1, 0}, {1, -1, 0}};
    const float in = OUT[c.fltType & 3][0], band = OUT[c.fltType & 3][1], low = OUT[c.fltType & 3][2];
    for (int i = 0; i < BLOCK; i++) {
      a1 += d1; a2 += d2; a3 += d3; k += dk;
      const float v3 = x[i] - ic2;
      const float v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
      ic1 = 2.0f * v1 - ic1;
      ic2 = 2.0f * v2 - ic2;
      x[i] = in * x[i] + band * k * v1 + low * v2;
    }
    s.fIc1 = ic1; s.fIc2 = ic2;
    s.fA1 = c.fA1; s.fA2 = c.fA2; s.fA3 = c.fA3; s.fK = c.fK;
  } break;

  // Phaser: four allpass filters in a row, their corner moved by an LFO, mixed with the sound: two notches that wander.
  case FX_PHASER: {
    s.phPhase += c.phInc;
    const float gg = gAt(c.phMid + c.phSwing * tabRead(sineTab, s.phPhase) * (1.0f / TAB_AMP));
    const float end = (gg - 1.0f) / (gg + 1.0f);
    if (first) { s.phA = end; s.phFb = c.phFb; s.phMix = c.phMix; s.phLast = 0; for (float &z : s.phZ) z = 0; }
    float a = s.phA, fb = s.phFb, mx = s.phMix, y = s.phLast, z0 = s.phZ[0], z1 = s.phZ[1], z2 = s.phZ[2], z3 = s.phZ[3];
    const float da = (end - a) * PER_SAMPLE, dfb = (c.phFb - fb) * PER_SAMPLE, dmx = (c.phMix - mx) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) {
      a += da; fb += dfb; mx += dmx;
      const float in = x[i] + y * fb;
      const float y0 = a * in + z0; z0 = in - a * y0;
      const float y1 = a * y0 + z1; z1 = y0 - a * y1;
      const float y2 = a * y1 + z2; z2 = y1 - a * y2;
      y = a * y2 + z3; z3 = y2 - a * y;
      x[i] += (y - x[i]) * 0.5f * mx;
    }
    s.phA = end; s.phFb = c.phFb; s.phMix = c.phMix; s.phLast = y;
    s.phZ[0] = z0; s.phZ[1] = z1; s.phZ[2] = z2; s.phZ[3] = z3;
  } break;

  // Flanger: the sound with a copy of itself a few milliseconds late, that time moved by an LFO, fed back.
  case FX_FLANGER: {
    const float SCALE = 8000.0f;
    int16_t *buf = s.fl;
    s.flPhase += c.flInc;
    const float end = 0.0005f * sr + c.flSwing * (1.0f + tabRead(sineTab, s.flPhase) * (1.0f / TAB_AMP));
    if (first) {
      if (s.flDirty) memset(buf, 0, CHO_LEN * sizeof(int16_t));
      s.flD = end; s.flFb = c.flFb; s.flMix = c.flMix;
    }
    s.flDirty = true;
    float t = s.flD, fb = s.flFb, mx = s.flMix;
    const float dt = (end - t) * PER_SAMPLE, dfb = (c.flFb - fb) * PER_SAMPLE, dmx = (c.flMix - mx) * PER_SAMPLE;
    int w = s.flPos;
    const int MASK = CHO_LEN - 1;
    for (int i = 0; i < BLOCK; i++) {
      t += dt; fb += dfb; mx += dmx;
      const int n = (int)t;
      const int a = buf[(w - n) & MASK], b = buf[(w - n - 1) & MASK];
      const float wet = ((float)a + (float)(b - a) * (t - n)) * (1.0f / SCALE);
      float keep = (x[i] + wet * fb) * SCALE;
      if (keep > 32767.0f) keep = 32767.0f; else if (keep < -32767.0f) keep = -32767.0f;
      buf[w] = (int16_t)keep;
      x[i] = (x[i] + wet * mx) * (1.0f - 0.3f * mx);
      w = (w + 1) & MASK;
    }
    s.flPos = w;
    s.flD = end; s.flFb = c.flFb; s.flMix = c.flMix;
  } break;

  // Bitcrusher: holds a sample until the lower rate's next one is due, rounded to its steps.
  case FX_CRUSH: {
    if (first) { s.crHeld = 0; s.crPos = 1; s.crMix = c.crMix; }
    float held = s.crHeld, pos = s.crPos, mx = s.crMix;
    const float dmx = (c.crMix - mx) * PER_SAMPLE, step = c.crStep, per = fastExp2(-fastLog2(step));
    for (int i = 0; i < BLOCK; i++) {
      mx += dmx;
      pos += c.crInc;
      if (pos >= 1.0f) {
        pos -= (float)(int)pos;
        const float v = x[i] * per;
        held = (float)(int)(v < 0 ? v - 0.5f : v + 0.5f) * step;
      }
      x[i] += (held - x[i]) * mx;
    }
    s.crHeld = held; s.crPos = pos; s.crMix = c.crMix;
  } break;

  // Limiter: Gain, then down at once (within a quarter of a block) when that would pass the Ceiling, and back up at
  // the release speed. What the first moment still lets through is cut off at the Ceiling.
  case FX_LIMITER: {
    if (first) s.limGr = c.limGain;
    const float peak = link >= 0 ? link : blockPeak(x);
    const float want = peak * c.limGain > c.limCeil ? c.limCeil / peak : c.limGain;
    const float end = want < s.limGr ? want : s.limGr + (want - s.limGr) * c.limRel;
    const int ramp = want < s.limGr ? BLOCK / 4 : BLOCK;
    float gain = s.limGr;
    const float dgain = (end - gain) / ramp, top = c.limCeil;
    for (int i = 0; i < BLOCK; i++) {
      if (i < ramp) gain += dgain;
      const float y = x[i] * gain;
      x[i] = y > top ? top : y < -top ? -top : y;
    }
    s.limGr = end;
  } break;

  // Tremolo: an LFO on the volume, or (Pan) on where the channel is between left and right (the mixer does it).
  case FX_TREMOLO: {
    s.trmPhase += c.trmSync ? syncInc[c.trmSync] : c.trmInc;
    const float lfo = tabRead(sineTab, s.trmPhase) * (1.0f / TAB_AMP);
    s.pan = c.trmPan ? lfo * c.trmDepth : 0.0f;
    const float end = c.trmPan ? 1.0f : 1.0f - c.trmDepth * 0.5f * (1.0f + lfo);
    if (first) s.trmGain = end;
    float gain = s.trmGain;
    const float dgain = (end - gain) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) { gain += dgain; x[i] *= gain; }
    s.trmGain = end;
  } break;
  }
}

// An effect with its Mix: between the sound that goes in and what the effect makes of it.
ENGINE_HOT void Engine::mixedEffect(int ch, InsState &s, uint8_t fx, bool first, float *x, const float *keys, float link) {
  const float to = cc[ch].ins.wet[fx];
  if (first) s.wet[fx] = to;
  float wet = s.wet[fx];
  if (wet == 1 && to == 1) { effectBlock(ch, s, fx, first, x, keys, link); return; }
  float dry[BLOCK];
  memcpy(dry, x, sizeof(dry));
  effectBlock(ch, s, fx, first, x, keys, link);
  const float dwet = (to - wet) * (1.0f / BLOCK);
  for (int i = 0; i < BLOCK; i++) { wet += dwet; x[i] = dry[i] + (x[i] - dry[i]) * wet; }
  s.wet[fx] = to;
  if (fx == FX_TREMOLO) s.pan *= to;
}

// A strip's effects on its block, in the chain's order.
ENGINE_HOT void Engine::insertBlock(int ch, float *x, const float *keys) {
  const auto &c = cc[ch].ins;
  InsState &s = ins[ch];
  const uint16_t fresh = c.on & ~s.was;
  s.was = c.on;
  if (!(c.on & (1u << FX_TREMOLO))) s.pan = 0;
  for (int at = 0; at < c.n; at++) mixedEffect(ch, s, c.order[at], fresh & (1u << c.order[at]), x, keys, -1);
}

// Reverb on the master: the mix as it is here goes to the reverb, with what the channels sent it, and all of
// it comes back here. It is nowhere in the mix before this point, so it never hears itself.
ENGINE_HOT void Engine::masterReverb(float *left, float *right) {
  const float to = cc[MASTER].revSend;
  float gv = mix[MASTER].rev;
  const float dv = (to - gv) * (1.0f / BLOCK);
  if (gv != 0 || to != 0) revFed = true;
  for (int i = 0; i < BLOCK; i++) {
    gv += dv;
    revIn[i] += 0.5f * (left[i] + right[i]) * gv;
    left[i] += revWork[i];
    right[i] += revWork[i];
  }
  mix[MASTER].rev = to;
}

// The master's effects, on both sides of the mix, before the master volume. The compressor and the limiter
// turn both sides down by the louder one, so that the sound stays where it is. As with a strip (chainBlock)
// they stop some time after the last sound.
ENGINE_HOT void Engine::masterBlock(float *left, float *right, const float *keys, bool revOn) {
  const auto &c = cc[MASTER].ins;
  InsState &l = ins[MASTER], &r = ins[MASTER + 1];
  if (revBus != MASTER) mix[MASTER].rev = 0;
  if (!c.on) { l.was = r.was = 0; l.tail = 0; mastL = mastR = 1; return; }
  if ((revBus == MASTER && revOn) || blockPeak(left) > INS_SILENT || blockPeak(right) > INS_SILENT) l.tail = INS_TAIL;
  else if (l.tail > 0) l.tail--;
  else {
    for (InsState *s : {&l, &r}) {
      if (s->was & c.on & (1u << FX_CHORUS)) s->choDirty = false;
      if (s->was & c.on & (1u << FX_FLANGER)) s->flDirty = false;
      s->was = 0;
    }
    return;
  }
  const uint16_t fresh = c.on & ~l.was;
  l.was = r.was = c.on;
  if (!(c.on & (1u << FX_TREMOLO))) l.pan = 0;
  for (int at = 0; at < c.n; at++) {
    const uint8_t fx = c.order[at];
    const bool first = fresh & (1u << fx);
    if (fx == FX_REVERB) { masterReverb(left, right); continue; }
    if (first) { r.choPhase = l.choPhase; r.phPhase = l.phPhase; r.flPhase = l.flPhase; r.trmPhase = l.trmPhase; }   // the sides move together
    float link = -1;
    if (fx == FX_COMP || fx == FX_LIMITER) link = std::max(blockPeak(left), blockPeak(right));
    mixedEffect(MASTER, l, fx, first, left, keys, link);
    mixedEffect(MASTER, r, fx, first, right, keys, link);
  }
  const float toL = l.pan > 0 ? 1.0f - l.pan : 1.0f, toR = l.pan < 0 ? 1.0f + l.pan : 1.0f;   // auto-pan: the other side goes down
  if (toL != 1 || toR != 1 || mastL != 1 || mastR != 1) {
    const float dl = (toL - mastL) * (1.0f / BLOCK), dr = (toR - mastR) * (1.0f / BLOCK);
    for (int i = 0; i < BLOCK; i++) {
      mastL += dl; mastR += dr;
      left[i] *= mastL;
      right[i] *= mastR;
    }
    mastL = toL; mastR = toR;
  }
  if ((c.on & (1u << FX_ECHO)) && std::min(l.quiet, r.quiet) <= c.echoLen) l.tail = INS_TAIL;   // echoes to come
}

// A strip's chain on its buffer. After the last sound that comes in (`fed`) it runs on until what it still
// gives (echoes, the chorus) has died away, then stops until the next.
ENGINE_HOT bool Engine::chainBlock(int ch, bool fed, const float *keys) {
  InsState &st = ins[ch];
  float *x = chanBuf[ch];
  const uint16_t on = cc[ch].ins.on;
  if (!(on & (1u << FX_REVERB))) mix[ch].rev = 0;
  if (!on) { st.was = 0; st.tail = 0; st.pan = 0; return fed; }
  if (fed) st.tail = INS_TAIL;
  else if (st.tail > 0) {
    st.tail--;
    memset(x, 0, sizeof(float) * BLOCK);
  } else {
    if (st.was & on & (1u << FX_CHORUS)) st.choDirty = false;   // it ran on through silence: its line is empty again
    if (st.was & on & (1u << FX_FLANGER)) st.flDirty = false;
    st.was = 0;
    mix[ch].rev = reverbSendOf(ch);
    return false;
  }
  insertBlock(ch, x, keys);
  if (!fed) {
    bool rings = (on & (1u << FX_ECHO)) && st.quiet <= cc[ch].ins.echoLen;
    for (int i = 0; i < BLOCK && !rings; i += 2) rings = fabsf(x[i]) > INS_SILENT;
    if (rings) st.tail = INS_TAIL;
  }
  return true;
}

// A strip's buffer into the mix, with its level, pan (and auto-pan) and its meter.
ENGINE_HOT void Engine::mixStrip(int ch, float *left, float *right) {
  const ChanCoefs &c = cc[ch];
  MixGains &m = mix[ch];
  const float *cb = chanBuf[ch];
  float toL = c.gainL, toR = c.gainR;
  if (ins[ch].pan != 0) {                      // auto-pan: on from where Pan is, no further than the side
    const float both = toL + toR;
    float side = toR + both * 0.5f * ins[ch].pan;
    if (side < 0) side = 0; else if (side > both) side = both;
    toR = side;
    toL = both - side;
  }
  float gl = m.l, gr = m.r, peak = 0;
  const float dl = (toL - gl) * (1.0f / BLOCK), dr = (toR - gr) * (1.0f / BLOCK);
  for (int i = 0; i < BLOCK; i++) {
    const float s = cb[i];
    gl += dl; gr += dr;
    left[i] += s * gl;
    right[i] += s * gr;
    const float mag = fabsf(s);
    if (mag > peak) peak = mag;
  }
  m.l = toL; m.r = toR;
  if (ch >= NUM_CHANNELS) return;
  peak *= 0.5f * (c.gainL + c.gainR);
  if (peak > chanPeak[ch]) chanPeak[ch] = peak;
  if (peak > dispPeak[ch].load(std::memory_order_relaxed)) dispPeak[ch].store(peak, std::memory_order_relaxed);
}

// Renders voices from the block's list until none are left. Both audio threads run this at
// the same time, each with channel buffers of its own.
ENGINE_HOT void Engine::workVoices(float (*bufs)[BLOCK], uint32_t &usedMask, uint32_t &ticks) {
  for (;;) {
    const int32_t i = jobsLeft.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (i < 0) return;
    Voice &v = *jobs[i];
    float *cb = bufs[v.ch];
    if (!(usedMask & (1u << v.ch))) { memset(cb, 0, sizeof(float) * BLOCK); usedMask |= 1u << v.ch; }
    const uint32_t t0 = engineTicks();
    renderVoice(v, cb);
    ticks += engineTicks() - t0;
    jobsDone.fetch_add(1, std::memory_order_release);
  }
}

// The block's reverb, if no thread has taken it yet. False when there was nothing to take.
ENGINE_HOT bool Engine::reverbJob(bool helper) {
  int waiting = 1;
  if (!revJob.compare_exchange_strong(waiting, 2, std::memory_order_acq_rel)) return false;
  const uint32_t t0 = engineTicks();
  reverbBlock(revWork);
  if (helper) revHelpTicks = engineTicks() - t0;
  revJob.store(3, std::memory_order_release);
  return true;
}

// The second audio thread, each time it is woken: the reverb first (the audio thread leaves
// it until last), then voices. If it comes late it finds nothing to do.
ENGINE_HOT void Engine::helperWork() {
  reverbJob(true);
  workVoices(helpBuf, helpUsed, helpTicks);
}

void Engine::releaseNote(int ch, int note) {
  for (auto &v : voices) {
    if (!v.active || (ch != 255 && v.ch != ch) || (note != 255 && v.note != note)) continue;
    // A sample set to play to the end ignores its key coming up (unless it loops: it would never end).
    if (note != 255 && v.mode == MODE_SAMPLER && (cc[v.ch].smpToEnd || cc[v.ch].smpSlice) && !sampleLoops(v)) continue;
    if (note != 255 && v.mode == MODE_KIT) continue;   // a drum plays to its end
    if (v.mode == MODE_VOICE) { singEnd(v); v.note = 255; }   // it sings on to the syllable's end; its key may start another
    if (v.stage != CHOKE) v.stage = RELEASE;
    v.fStage = v.mStage[0] = v.mStage[1] = RELEASE;
    for (uint8_t &stage : v.fmStage) stage = RELEASE;
  }
}


ENGINE_HOT void Engine::renderBlock(float *left, float *right) {
  const uint32_t t0 = engineTicks();

  followParams();    // before the notes, so that a note sent right after a patch change starts with it
  if (clockMilli.load(std::memory_order_relaxed) != clockSeen) updateTempo();   // a MIDI clock's tempo

  const uint32_t away = awayWant.load(std::memory_order_relaxed);
  awayLead = away >> 8;
  if ((uint8_t)away != awayNow) changeAway((uint8_t)away);
  awayBlock();

  // Note and transport events.
  uint32_t tail = evTail.load(std::memory_order_relaxed);
  const uint32_t head = evHead.load(std::memory_order_acquire);
  for (; tail != head; tail++) {
    const Event e = evq[tail % EVQ];
    switch (e.type) {
      case EV_ON: noteStart(e.ch, e.a, e.b, e.a); break;
      case EV_OFF: noteEnd(e.ch, e.a); break;
      case EV_SLIDE: noteMove(e.ch, e.a, e.b); break;
      case EV_DROP: dropOne(e.ch, e.a); break;
      case EV_ALL_OFF:
        releaseNote(e.ch, 255);
        if (awayNow) sendAway(AW_ALL_OFF, e.ch);
        for (int ch = 0; ch < NUM_CHANNELS; ch++) if (e.ch == 255 || e.ch == ch) monoN[ch] = 0;
        break;
      case EV_PLAY:
      case EV_PLAY_SONG:
        seqReleaseAll();
        singStop();
        for (int ch = 0; ch < NUM_CHANNELS; ch++) wordNext[ch] = wordStart[ch].load(std::memory_order_relaxed);
        seqOn = true;
        seqSong = e.type == EV_PLAY_SONG;
        if (seqSong) seqPos = (uint64_t)(e.a | e.b << 8 | e.ch << 16) << 32;
        else { seqPat = e.ch; seqPos = (uint64_t)(e.a | e.b << 8) << 32; }
        seqTotal = 0;
        seqSamples = seqStarted = seqLoops = 0;
        // A count-in is a whole number of blocks, so that play starts on a block like always.
        seqCount = countNext && seqInc ? (uint32_t)((((uint64_t)countNext * Song::BAR << 32) + seqInc - 1) / seqInc) : 0;
        for (int ch = 0; ch < NUM_CHANNELS; ch++)   // LFOs in sync start with the song
          for (int l = 0; l < 2; l++) if (cc[ch].lfoSync[l]) chanLfoPhase[ch][l] = 0;
        countEnd = seqCount * seqInc;
        countNext = 0;
        sungOn = false;
        seqAwayStart();
        break;
      case EV_STOP: seqReleaseAll(); singStop(); for (uint32_t &n : wordNext) n = 0; seqOn = false; seqCount = seqWait = 0; countEnd = 0; break;
      case EV_COUNT: countNext = e.ch; break;
      case EV_PATTERN: seqPat = e.ch; break;
    }
  }
  evTail.store(tail, std::memory_order_release);
  {                                            // the clock, for stamping played notes (seqClock)
    const uint32_t s = clockSeq.load(std::memory_order_relaxed);
    clockSeq.store(s + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    uint64_t len, start;
    seqRange(start, len);
    clockPub = {rendered, seqPos, seqInc, len, start, seqTotal, countEnd, seqLoops, swingA, seqOn, seqSong, seqPat};
    clockSeq.store(s + 2, std::memory_order_release);
  }
  fx.clock(seqPos, seqSong ? seqPos : seqTotal, seqInc, seqOn && !seqCount && !seqWait);
  seqBlock();
  isPlaying.store(seqOn, std::memory_order_relaxed);
  const uint32_t setupTicks = engineTicks() - t0;   // parameters and note starts: left out of the governor's figure

  // Keep the oscillator work inside the budget: fade out voices that are already being
  // released first, then the oldest.
  const int budget = governor ? budgetNow : OSC_BUDGET;
  int load = 0;
  for (auto &v : voices) if (v.active && v.stage != CHOKE) load += cc[v.ch].cost;
  const int wanted = load;
  while (load > budget) {
    Voice *drop = nullptr;
    for (auto &v : voices) {
      if (!v.active || v.stage == CHOKE) continue;
      if (!drop || (v.stage == RELEASE) > (drop->stage == RELEASE) ||
          ((v.stage == RELEASE) == (drop->stage == RELEASE) && v.started < drop->started)) drop = &v;
    }
    if (!drop) break;
    drop->stage = CHOKE;
    load -= cc[drop->ch].cost;
  }

  for (int ch = 0; ch < NUM_CHANNELS; ch++)
    for (int l = 0; l < 2; l++) chanLfo[ch][l] = lfoStep(cc[ch].lfoWave[l], chanLfoPhase[ch][l], lfoRate(cc[ch], l), chanLfoHeld[ch][l], rng);

  // Voices, each added to its channel's buffer. They go on a list that this thread and the
  // helper both take from; then this thread waits for the helper to finish the voice it is on.
  int sounding = 0;
  for (auto &v : voices) if (v.active) jobs[sounding++] = &v;
  uint32_t used = 0;       // channels with something in their buffer
  uint32_t mainTicks = 0;
  const uint32_t tv = engineTicks();
  // The reverb of the last block's sends goes out as a job too, unless it is asleep.
  { float *const t = revIn; revIn = revWork; revWork = t; }
  if (revFed || revClear > 0) revQuiet = 0;
  const bool revOn = revQuiet < REV_SLEEP;
  revHelpTicks = 0;
  if (sounding) {
    helpUsed = 0;
    jobsDone.store(0, std::memory_order_relaxed);
    jobsLeft.store(sounding, std::memory_order_release);
  }
  revJob.store(revOn ? 1 : 0, std::memory_order_release);
  // The helper is woken for the reverb only while there are voices for this thread to render
  // meanwhile: with none it would get to the reverb first anyway, or stand waiting for it.
  if (wakeHelper && sounding && (revOn || (sounding >= 2 && load >= HELPER_FROM))) wakeHelper(wakeArg);
  if (sounding) {
    workVoices(chanBuf, used, mainTicks);
    while (jobsDone.load(std::memory_order_acquire) != sounding) {}
    for (int ch = 0; helpUsed >> ch; ch++) {
      if (!(helpUsed & (1u << ch))) continue;
      if (used & (1u << ch)) for (int i = 0; i < BLOCK; i++) chanBuf[ch][i] += helpBuf[ch][i];
      else memcpy(chanBuf[ch], helpBuf[ch], sizeof(float) * BLOCK);
    }
    used |= helpUsed;
    ticksHelper += helpTicks;
    ticksWork += mainTicks + helpTicks;
    helpTicks = 0;
  }
  const uint32_t voiceTicks = engineTicks() - tv;

  // Effects, on each channel that has sound in it. After a channel's last voice they run on until
  // what they still give (echoes, the chorus) has died away, then stop until the next note.
  const uint32_t ti = engineTicks();
  memset(revIn, 0, sizeof(float) * BLOCK);
  revFed = false;
  float keys[NUM_CHANNELS];                    // for a compressor that follows another channel
  uint32_t keyed = 0;
  for (int ch = 0; ch < STRIPS; ch++)
    if ((cc[ch].ins.on & (1u << FX_COMP)) && cc[ch].ins.cpKey) keyed |= 1u << (cc[ch].ins.cpKey - 1);
  for (int ch = 0; keyed >> ch; ch++) {
    keys[ch] = 0;
    if (keyed & used & (1u << ch)) for (int i = 0; i < BLOCK; i++) { const float mag = fabsf(chanBuf[ch][i]); if (mag > keys[ch]) keys[ch] = mag; }
  }
  revBus = -1;
  int revBuses = 0;
  for (int ch = NUM_CHANNELS; ch < MASTER; ch++) if (cc[ch].ins.on & (1u << FX_REVERB)) { revBus = ch; revBuses++; }
  if (revBuses > 1) revBus = -1;
  if (cc[MASTER].ins.on & (1u << FX_REVERB)) revBus = MASTER;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) if (chainBlock(ch, used & (1u << ch), keys)) used |= 1u << ch;
  uint32_t fxTicks = 0;
  if (const int ch = fx.targetNow(); ch >= 0) {   // Live FX on one channel, which is mono until its pan
    float *x = chanBuf[ch], side[BLOCK];
    if (!(used & (1u << ch))) memset(x, 0, sizeof side);
    used |= 1u << ch;
    memcpy(side, x, sizeof side);
    const uint32_t tf = engineTicks();
    fx.process(x, side);
    fxTicks = engineTicks() - tf;
    for (int i = 0; i < BLOCK; i++) x[i] = 0.5f * (x[i] + side[i]);
  }
  ticksInserts += engineTicks() - ti;

  // Mixer: each channel to the left/right bus.
  memset(left, 0, sizeof(float) * BLOCK);
  memset(right, 0, sizeof(float) * BLOCK);
  const int tapping = tapBuf ? tapCh.load(std::memory_order_relaxed) : -1;
  if (tapping >= 0 && !(used & (1u << tapping))) {   // the tapped channel is silent: silence
    const uint32_t at = tapWritten.load(std::memory_order_relaxed);
    for (int i = 0; i < BLOCK; i++) tapBuf[(at + i) & tapMask] = 0;
    tapWritten.store(at + BLOCK, std::memory_order_release);
  }
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const ChanCoefs &c = cc[ch];
    MixGains &m = mix[ch];
    if (used & (1u << ch)) {
      const float *cb = chanBuf[ch];
      for (int b = 0; b < BUSES; b++) {        // to the FX channels, as loud as the fader has it
        float gain = m.send[b];
        if (gain == 0 && c.send[b] == 0) continue;
        const float dgain = (c.send[b] - gain) * (1.0f / BLOCK);
        float *to = chanBuf[NUM_CHANNELS + b];
        if (!(used & (1u << (NUM_CHANNELS + b)))) { memset(to, 0, sizeof(float) * BLOCK); used |= 1u << (NUM_CHANNELS + b); }
        for (int i = 0; i < BLOCK; i++) { gain += dgain; to[i] += cb[i] * gain; }
      }
      if (ch == tapping) {
        const uint32_t at = tapWritten.load(std::memory_order_relaxed);
        const float g = 0.5f * (c.gainL + c.gainR) * 30000.0f;   // the output's scale (render())
        for (int i = 0; i < BLOCK; i++) {
          const float v = cb[i] * g;
          tapBuf[(at + i) & tapMask] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        tapWritten.store(at + BLOCK, std::memory_order_release);
      }
      mixStrip(ch, left, right);
    } else {
      m.l = c.gainL; m.r = c.gainR;
    }
    for (int b = 0; b < BUSES; b++) m.send[b] = c.send[b];
  }
  if (revOn) {                                 // the reverb: wait for the helper if it took it, else do it here
    if (!reverbJob(false)) while (revJob.load(std::memory_order_acquire) != 3) {}
    revQuiet = revPeak > 1e-6f ? 0 : revQuiet + 1;
    ticksHelpFx += revHelpTicks;
  }
  const uint32_t tb = engineTicks();
  for (int ch = NUM_CHANNELS; ch < MASTER; ch++) {
    if (!(used & (1u << ch))) memset(chanBuf[ch], 0, sizeof(float) * BLOCK);
    if (chainBlock(ch, (used & (1u << ch)) || (ch == revBus && revOn), keys)) mixStrip(ch, left, right);
    else { mix[ch].l = cc[ch].gainL; mix[ch].r = cc[ch].gainR; }
  }
  if (revBus >= 0 && revBus != MASTER) memset(revWork, 0, sizeof(float) * BLOCK);   // it is in the mix already
  if (cc[MASTER].ins.on) {                     // the master's effects are for all of it, the reverb too
    if (revBus < 0) for (int i = 0; i < BLOCK; i++) { left[i] += revWork[i]; right[i] += revWork[i]; }
    masterBlock(left, right, keys, revOn);
    memset(revWork, 0, sizeof(float) * BLOCK);
  } else masterBlock(left, right, keys, revOn);
  if (fx.targetNow() == LiveFx::MIX) {
    for (int i = 0; i < BLOCK; i++) { left[i] += revWork[i]; right[i] += revWork[i]; }
    memset(revWork, 0, sizeof(float) * BLOCK);
    const uint32_t tf = engineTicks();
    fx.process(left, right);
    fxTicks = engineTicks() - tf;
  }
  ticksInserts += engineTicks() - tb;

  // Master volume. (setMuted fades the master over 4 blocks.)
  const float muteTarget = muted.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
  if (muteNow < muteTarget) muteNow += 0.25f;
  else if (muteNow > muteTarget) muteNow -= 0.25f;
  const float dvol = (g.vol * muteNow - volNow) * (1.0f / BLOCK);
  if (clickAmp > 1e-4f) {                      // the metronome, into the master (revWork holds the reverb's output now)
    for (int i = 0; i < BLOCK; i++) {
      const float y = clickK * clickY1 - clickY2;
      clickY2 = clickY1;
      clickY1 = y;
      revWork[i] += y * clickAmp;
      clickAmp *= clickDecay;
    }
  }
  if (mixTapOn.load(std::memory_order_acquire)) {   // for the displays: setMixTap
    const uint32_t at = mixTapWritten.load(std::memory_order_relaxed);
    const float k = 0.5f * 0.504f * 32767.0f * muteNow;   // both sides; the default volume, 60%
    for (int i = 0; i < BLOCK; i++) {
      const float v = (left[i] + right[i] + 2.0f * revWork[i]) * k;
      mixTapBuf[(at + i) & mixTapMask] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    mixTapWritten.store(at + BLOCK, std::memory_order_release);
  }
  float peak = 0;
  for (int i = 0; i < BLOCK; i++) {
    const float wet = revWork[i];
    volNow += dvol;
    const float l = (left[i] + wet) * volNow, r = (right[i] + wet) * volNow;
    left[i] = l;
    right[i] = r;
    const float ml = fabsf(l), mr = fabsf(r);
    if (ml > peak) peak = ml;
    if (mr > peak) peak = mr;
  }
  volNow = g.vol * muteNow;

  // Limiter: turns the whole mix down when it would pass full scale, and lets it back up
  // over 150 ms. The soft clip after it rounds off whatever still gets through.
  const float want = peak > 1.0f ? 1.0f / peak : 1.0f;
  const float lim1 = want < limiterGain ? want : limiterGain + (want - limiterGain) * limiterRelease;
  float lim = limiterGain;
  const float dlim = (lim1 - lim) * (1.0f / BLOCK);
  for (int i = 0; i < BLOCK; i++) {
    lim += dlim;
    left[i] = softClip(left[i] * lim);
    right[i] = softClip(right[i] * lim);
  }
  limiterGain = lim1;
  isQuiet.store(sounding == 0 && peak < 1e-4f, std::memory_order_relaxed);

  // Meter.
  fxLoad += ((float)fxTicks - fxLoad) * 0.0625f;
  const uint32_t total = engineTicks() - t0 - fxTicks + (uint32_t)fxLoad;
  // Voice stealing by the clock. The budget above is a guess at what fits; this is the check.
  // When the last few blocks took longer than the CPU limit allows, the budget drops to a
  // little under what is playing, which fades out the oldest voices in the next block. It
  // comes back (1 every 6 ms, all of it in under a second) while the load is well under the limit.
  // Parameter changes and note starts are left out: they come in short bursts (a preset makes
  // one heavy block) that the output buffer rides out, and taking voices away cannot make them
  // cheaper; counted, they made the budget fall far below what the voices needed.
  if (governor) {
    loadAvg += ((float)(total - setupTicks) * blockShare - loadAvg) * 0.125f;
    if (budgetHold > 0) budgetHold--;
    // Live FX held until the board is full: over 100% nothing else would run any more, the web page too.
    if (fxHold > 0) fxHold--;
    else if (loadAvg > 0.85f && fxLoad * blockShare > 0.05f) { fx.ease(); fxHold = 48; }
    // Not while nothing plays: a heavy block then is parameter work (a preset arriving), and a cut
    // from nothing would drop the budget to the bottom just before the notes come.
    if (loadAvg > g.cpuLimit && !budgetHold && wanted) {
      const int now = wanted < budgetNow ? wanted : budgetNow;
      budgetNow = now - (now >> 4) - 1;        // small steps: running over the limit for a moment is harmless, cutting too far is not
      if (budgetNow < BUDGET_MIN) budgetNow = BUDGET_MIN;
      budgetHold = 24;                         // judge again only once the cut shows: the faded voices take 6 blocks
                                               // to go and the average 16 more to follow (12 cut twice too often)
    } else if (budgetNow < OSC_BUDGET && loadAvg < g.cpuLimit * 0.85f && ++budgetWait >= 8) {
      budgetWait = 0;
      budgetNow++;
    }
  }
  ticksTotal += total;
  ticksVoices += voiceTicks;
  if (total > ticksPeak) ticksPeak = total;
  blocks++;
  voiceBlocks += sounding;
  voicesNow = sounding;
  song.blockDone();
}

ENGINE_HOT void Engine::render(int16_t *out, int frames) {
  float left[BLOCK], right[BLOCK];
  for (int done = 0; done < frames; done += BLOCK) {
    renderBlock(left, right);
    rendered += BLOCK;
    for (int i = 0; i < BLOCK; i++) {
      *out++ = (int16_t)(left[i] * 30000.0f);
      *out++ = (int16_t)(right[i] * 30000.0f);
    }
    if (scopeBuf && scopeState.load(std::memory_order_relaxed) == 1) {
      for (int i = 0; i < BLOCK && scopeFill < SCOPE_LEN; i++) scopeBuf[scopeFill++] = out[2 * (i - BLOCK)];
      if (scopeFill >= SCOPE_LEN) { scopeFill = 0; scopeState.store(2, std::memory_order_release); }
    }
  }
}

Engine::Stats Engine::takeStats() {
  Stats s{};
  s.voices = voicesNow;
  if (blocks) {
    const float blockTicks = BLOCK / sr * engineTicksPerSecond();
    s.cpu = ticksTotal / (blockTicks * blocks);
    s.peak = ticksPeak / blockTicks;
    s.effects = (ticksTotal - ticksVoices) / (blockTicks * blocks);
    s.inserts = ticksInserts / (blockTicks * blocks);
    s.second = (ticksHelper + ticksHelpFx) / (blockTicks * blocks);
    if (voiceBlocks) s.perVoice = ticksWork / (blockTicks * voiceBlocks);
    if (ticksWork) s.helperShare = (float)ticksHelper / (float)ticksWork;
  }
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    const float x = sqrtf(chanPeak[ch]) * 255.0f;   // square root: quiet sounds still show
    s.level[ch] = x > 255.0f ? 255 : (uint8_t)x;
    chanPeak[ch] = 0;
  }
  s.playing = seqOn;
  s.songMode = seqSong;
  s.pattern = seqPat;
  s.pos8 = (uint32_t)(seqPos >> 24);
  s.playTicks = (uint32_t)(seqTotal >> 32);
  s.playSamples = seqSamples;
  s.seqNotes = seqStarted;
  s.countIn = seqCount != 0;
  ticksTotal = ticksVoices = ticksPeak = blocks = voiceBlocks = 0;
  ticksWork = ticksHelper = ticksInserts = ticksHelpFx = 0;
  return s;
}
