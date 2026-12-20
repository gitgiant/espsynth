// The block: insert effects, voices spread over two cores, mixer, echo and reverb (Engine::renderBlock).
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>


// A channel's insert effects, in place on one block of its buffer: drive, EQ, compressor,
// chorus, each only if it is switched on. Every setting moves in a straight line across the
// block from where the last block left it. An effect that did not run in the last block
// starts from rest.
ENGINE_HOT void Engine::insertBlock(int ch, float *x) {
  const auto &c = cc[ch].ins;
  InsState &s = ins[ch];
  const float PER_SAMPLE = 1.0f / BLOCK;
  const uint8_t fresh = c.on & ~s.was;
  s.was = c.on;

  // Drive: gain into a soft clipper, then a 6 dB low-pass (Tone) to take the edge off.
  if (c.on & INS_DRIVE) {
    if (fresh & INS_DRIVE) { s.drvPre = c.drvPre; s.drvPost = c.drvPost; s.drvK = c.drvK; s.drvLp = 0; }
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
  }

  // EQ: a low shelf and a high shelf (6 dB filters: the sound plus more or less of its low or
  // high part) and a mid band (a state-variable filter, as in the voices). A band at 0 dB is skipped.
  if (c.on & INS_EQ) {
    if (fresh & INS_EQ) {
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
  }

  // Compressor: once per block, the block's loudest sample is compared with the threshold;
  // what is over it is turned down by the ratio. The gain follows that at the attack and
  // release speeds and is ramped across the block.
  if (c.on & INS_COMP) {
    if (fresh & INS_COMP) { s.cpGr = 0; s.cpGain = c.cpMakeup; }
    float peak = 0;
    for (int i = 0; i < BLOCK; i++) { const float mag = fabsf(x[i]); if (mag > peak) peak = mag; }
    const float over = fastLog2(peak + 1e-9f) - c.cpThr;
    const float want = over > 0 ? -over * c.cpSlope : 0.0f;
    s.cpGr += (want - s.cpGr) * (want < s.cpGr ? c.cpAtk : c.cpRel);
    const float end = fastExp2(s.cpGr) * c.cpMakeup;
    float gain = s.cpGain;
    const float dgain = (end - gain) * PER_SAMPLE;
    for (int i = 0; i < BLOCK; i++) { gain += dgain; x[i] *= gain; }
    s.cpGain = end;
  }

  // Chorus: two copies of the sound, each delayed by a time that an LFO keeps moving (a
  // quarter cycle apart), mixed with the original.
  if (c.on & INS_CHORUS) {
    int16_t *buf = s.cho;
    if (fresh & INS_CHORUS) {
      if (s.choDirty) memset(buf, 0, CHO_LEN * sizeof(int16_t));
      s.choMix = c.choMix;
    }
    s.choDirty = true;
    s.choPhase += c.choInc;
    const float end1 = choBase[0] + c.choSwing * tabRead(sineTab, s.choPhase) * (1.0f / TAB_AMP);
    const float end2 = choBase[1] + c.choSwing * tabRead(sineTab, s.choPhase + 0x40000000u) * (1.0f / TAB_AMP);
    if (fresh & INS_CHORUS) { s.choD1 = end1; s.choD2 = end2; }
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
  }
}

// Renders voices from the block's list until none are left. Both audio threads run this at
// the same time, each with channel buffers of its own.
ENGINE_HOT void Engine::workVoices(float (*bufs)[BLOCK], uint32_t &usedMask, uint32_t &ticks, uint32_t &count) {
  for (;;) {
    const int32_t i = jobsLeft.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (i < 0) return;
    Voice &v = *jobs[i];
    float *cb = bufs[v.ch];
    if (!(usedMask & (1u << v.ch))) { memset(cb, 0, sizeof(float) * BLOCK); usedMask |= 1u << v.ch; }
    const uint32_t t0 = engineTicks();
    renderVoice(v, cb);
    ticks += engineTicks() - t0;
    count++;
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
  workVoices(helpBuf, helpUsed, helpTicks, helpCount);
}

void Engine::releaseNote(int ch, int note) {
  for (auto &v : voices) {
    if (!v.active || (ch != 255 && v.ch != ch) || (note != 255 && v.note != note)) continue;
    // A sample set to play to the end ignores its key coming up (unless it loops: it would never end).
    if (note != 255 && v.mode == MODE_SAMPLER && cc[v.ch].smpToEnd && !cc[v.ch].smpLoop) continue;
    if (note != 255 && v.mode == MODE_KIT) continue;   // a drum plays to its end
    if (v.stage != CHOKE) v.stage = RELEASE;
    v.fStage = v.mStage[0] = v.mStage[1] = RELEASE;
    for (uint8_t &stage : v.fmStage) stage = RELEASE;
  }
}


ENGINE_HOT void Engine::renderBlock(float *left, float *right) {
  const uint32_t t0 = engineTicks();

  followParams();    // before the notes, so that a note sent right after a patch change starts with it
  if (clockMilli.load(std::memory_order_relaxed) != clockSeen) updateTempo();   // a MIDI clock's tempo

  // Note and transport events.
  uint32_t tail = evTail.load(std::memory_order_relaxed);
  const uint32_t head = evHead.load(std::memory_order_acquire);
  for (; tail != head; tail++) {
    const Event e = evq[tail % EVQ];
    switch (e.type) {
      case EV_ON: noteStart(e.ch, e.a, e.b, e.a); break;
      case EV_OFF: noteEnd(e.ch, e.a); break;
      case EV_ALL_OFF:
        releaseNote(e.ch, 255);
        for (int ch = 0; ch < NUM_CHANNELS; ch++) if (e.ch == 255 || e.ch == ch) monoN[ch] = 0;
        break;
      case EV_PLAY:
      case EV_PLAY_SONG:
        seqReleaseAll();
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
        break;
      case EV_STOP: seqReleaseAll(); seqOn = false; seqCount = 0; countEnd = 0; break;
      case EV_COUNT: countNext = e.ch; break;
      case EV_PATTERN: seqPat = e.ch; break;
    }
  }
  evTail.store(tail, std::memory_order_release);
  {                                            // the clock, for stamping played notes (seqClock)
    const uint32_t s = clockSeq.load(std::memory_order_relaxed);
    clockSeq.store(s + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    uint64_t len, start = 0;
    if (!seqSong) seqBounds(start, len);
    else if (recSong.load(std::memory_order_relaxed)) len = (uint64_t)Song::MAX_SONG << 32;
    else { const uint32_t e = song.liveList()->end; len = (uint64_t)(e ? e : Song::BAR) << 32; }
    clockPub = {rendered, seqPos, seqInc, len, start, seqTotal, countEnd, seqLoops, swingA, seqOn, seqSong, seqPat};
    clockSeq.store(s + 2, std::memory_order_release);
  }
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
  uint32_t mainTicks = 0, mainCount = 0;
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
    workVoices(chanBuf, used, mainTicks, mainCount);
    while (jobsDone.load(std::memory_order_acquire) != sounding) {}
    for (int ch = 0; helpUsed >> ch; ch++) {
      if (!(helpUsed & (1u << ch))) continue;
      if (used & (1u << ch)) for (int i = 0; i < BLOCK; i++) chanBuf[ch][i] += helpBuf[ch][i];
      else memcpy(chanBuf[ch], helpBuf[ch], sizeof(float) * BLOCK);
    }
    used |= helpUsed;
    ticksHelper += helpTicks;
    ticksWork += mainTicks + helpTicks;
    helpTicks = helpCount = 0;
  }
  const uint32_t voiceTicks = engineTicks() - tv;

  // Insert effects, on each channel that has sound in it. After a channel's last voice they
  // run on for a moment (the chorus is still sounding), then stop until the next note.
  const uint32_t ti = engineTicks();
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    InsState &st = ins[ch];
    const uint8_t on = cc[ch].ins.on;
    if (!on) { st.was = 0; st.tail = 0; continue; }
    if (used & (1u << ch)) st.tail = INS_TAIL;
    else if (st.tail > 0) {
      st.tail--;
      memset(chanBuf[ch], 0, sizeof(float) * BLOCK);
      used |= 1u << ch;
    } else {
      if (st.was & on & INS_CHORUS) st.choDirty = false;   // it ran through the whole tail: its line is empty again
      st.was = 0;
      continue;
    }
    insertBlock(ch, chanBuf[ch]);
  }
  ticksInserts += engineTicks() - ti;

  // Mixer: each channel to the left/right bus and to the echo and reverb sends.
  memset(left, 0, sizeof(float) * BLOCK);
  memset(right, 0, sizeof(float) * BLOCK);
  memset(echoIn, 0, sizeof(echoIn));
  memset(revIn, 0, sizeof(float) * BLOCK);
  revFed = false;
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
      float gl = m.l, gr = m.r, ge = m.echo, gv = m.rev, peak = 0;
      if (gv != 0 || c.revSend != 0) revFed = true;
      const float dl = (c.gainL - gl) * (1.0f / BLOCK), dr = (c.gainR - gr) * (1.0f / BLOCK);
      const float de = (c.echoSend - ge) * (1.0f / BLOCK), dv = (c.revSend - gv) * (1.0f / BLOCK);
      for (int i = 0; i < BLOCK; i++) {
        const float s = cb[i];
        gl += dl; gr += dr; ge += de; gv += dv;
        left[i] += s * gl;
        right[i] += s * gr;
        echoIn[i] += s * ge;
        revIn[i] += s * gv;
        const float mag = fabsf(s);
        if (mag > peak) peak = mag;
      }
      peak *= 0.5f * (c.gainL + c.gainR);
      if (ch == tapping) {
        const uint32_t at = tapWritten.load(std::memory_order_relaxed);
        const float g = 0.5f * (c.gainL + c.gainR) * 30000.0f;   // the output's scale (render())
        for (int i = 0; i < BLOCK; i++) {
          const float v = cb[i] * g;
          tapBuf[(at + i) & tapMask] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        tapWritten.store(at + BLOCK, std::memory_order_release);
      }
      if (peak > chanPeak[ch]) chanPeak[ch] = peak;
      if (peak > dispPeak[ch].load(std::memory_order_relaxed)) dispPeak[ch].store(peak, std::memory_order_relaxed);
    }
    m = {c.gainL, c.gainR, c.echoSend, c.revSend};
  }

  // Shared effects and master volume. (setMuted fades the master over 4 blocks.)
  const float muteTarget = muted.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
  if (muteNow < muteTarget) muteNow += 0.25f;
  else if (muteNow > muteTarget) muteNow -= 0.25f;
  const float dvol = (g.vol * muteNow - volNow) * (1.0f / BLOCK);
  if (revOn) {                                 // the reverb: wait for the helper if it took it, else do it here
    if (!reverbJob(false)) while (revJob.load(std::memory_order_acquire) != 3) {}
    revQuiet = revPeak > 1e-6f ? 0 : revQuiet + 1;
    ticksHelpFx += revHelpTicks;
  }
  if (clickAmp > 1e-4f) {                      // the metronome, into the master (revWork holds the reverb's output now)
    for (int i = 0; i < BLOCK; i++) {
      const float y = clickK * clickY1 - clickY2;
      clickY2 = clickY1;
      clickY1 = y;
      revWork[i] += y * clickAmp;
      clickAmp *= clickDecay;
    }
  }
  const float echoFb = g.echoFb;
  const int echoLen = g.echoLen;
  float peak = 0;
  for (int i = 0; i < BLOCK; i++) {
    int readPos = echoPos - echoLen;
    if (readPos < 0) readPos += DELAY_MAX;
    const float echo = echoBuf[readPos] * (1.0f / 32768.0f);
    float keep = echoIn[i] + echo * echoFb;
    if (keep > 1.0f) keep = 1.0f; else if (keep < -1.0f) keep = -1.0f;
    echoBuf[echoPos] = (int16_t)(keep * 32767.0f);
    if (++echoPos >= DELAY_MAX) echoPos = 0;
    const float wet = echo + revWork[i];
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
  const uint32_t total = engineTicks() - t0;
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
