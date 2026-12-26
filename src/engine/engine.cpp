// The engine's set-up and control side: init, events from other threads, notes, parameters,
// working out each channel's coefficients, mixer, globals and the reverb.
// Arduino builds with -Os; the audio code is worth optimising for speed.
#pragma GCC optimize("O2")

#include "engine_dsp.h"
#include "drums.h"
#include <algorithm>
#include <initializer_list>

void Engine::init(float sampleRate, void (*wait)()) {
  sr = sampleRate;
  invSr = 1.0f / sr;
  incA4 = 440.0f / sr;
  clickDecay = expf(-1.0f / (0.012f * sr));   // the metronome's click dies away in about 12 ms
  song.init(wait);
  for (int ch = 0; ch < NUM_CHANNELS; ch++) { monoN[ch] = 0; lastPitch[ch] = -1; }

  // The reverb's delay lines, in PSRAM. combBuf[0] is also working space for the saw tables just
  // below: it is cleared after them.
  if (!combBuf[0]) {
    for (auto &b : combBuf) b = (float *)engineBigAlloc(COMB_MAX * sizeof(float));
    for (auto &b : apBuf) b = (float *)engineBigAlloc(AP_MAX * sizeof(float));
    preBuf = (float *)engineBigAlloc(PRE_MAX * sizeof(float));
    shimBuf = (float *)engineBigAlloc(SHIM_LEN * sizeof(float));
  }

  // Wave tables. The saw tables are built by adding sine harmonics.
  for (int i = 0; i <= TAB; i++) sineTab[i] = (int16_t)lrintf(sinf(2.0f * (float)M_PI * i / TAB) * TAB_AMP);
  float *acc = combBuf[0];
  for (int t = 0; t < SAW_TABLES; t++) {
    const int harmonics = (1 << t) < 400 ? (1 << t) : 400;
    for (int i = 0; i < TAB; i++) acc[i] = 0;
    for (int h = 1; h <= harmonics; h++) {
      const float a = -2.0f / ((float)M_PI * h);
      for (int i = 0; i < TAB; i++) acc[i] += a * sineTab[(h * i) & (TAB - 1)];
    }
    for (int i = 0; i < TAB; i++) sawTab[t][i] = (int16_t)lrintf(acc[i]);
    sawTab[t][TAB] = sawTab[t][0];
  }

  gtN = 0;
  for (int i = 0; i < GT_MAX; i++) {
    const float f = GT_BASE_HZ * powf(2.0f, i / GT_PER_OCT);
    if (f > 0.45f * sr) break;
    gTab[gtN++] = tanf((float)M_PI * f / sr);
  }

  if (!echoBuf) echoBuf = (int16_t *)engineBigAlloc((STRIPS + 1) * DELAY_MAX * sizeof(int16_t));   // read only where the echo has written (InsState::fill)
  for (auto b : combBuf) memset(b, 0, COMB_MAX * sizeof(float));
  for (auto b : apBuf) memset(b, 0, AP_MAX * sizeof(float));
  memset(preBuf, 0, PRE_MAX * sizeof(float));
  memset(shimBuf, 0, SHIM_LEN * sizeof(float));
  prePos = shimPos = shimPhase = 0;
  shimHpIn = shimHpOut = shimLp = shimLp2 = 0;
  revType = -1;
  revClear = 0;
  memset(combStore, 0, sizeof(combStore));
  memset(combPos, 0, sizeof(combPos));
  memset(apPos, 0, sizeof(apPos));
  memset(chanPeak, 0, sizeof(chanPeak));
  memset(chanLfoPhase, 0, sizeof(chanLfoPhase));
  memset(chanLfo, 0, sizeof(chanLfo));
  for (auto &ch : chanLfoHeld) for (float &x : ch) x = randomUnit();
  if (!scopeBuf) scopeBuf = (int16_t *)engineBigAlloc(SCOPE_LEN * sizeof(int16_t));
  if (!ksBuf) ksBuf = (float *)engineBigAlloc(NUM_VOICES * KS_LEN * sizeof(float));
  for (int i = 0; i < NUM_VOICES; i++) voices[i].ks = ksBuf + i * KS_LEN;
  if (!extraBuf) extraBuf = (uint8_t *)engineBigAlloc(NUM_VOICES * EXTRA_BYTES);
  memset(extraBuf, 0, NUM_VOICES * EXTRA_BYTES);
  for (int i = 0; i < NUM_VOICES; i++) voices[i].extra = extraBuf + i * EXTRA_BYTES;
  if (!aw) aw = &engineBig<AwayRooms>();
  if (!choBuf) choBuf = (int16_t *)engineBigAlloc(2 * (STRIPS + 1) * CHO_LEN * sizeof(int16_t));
  memset(choBuf, 0, 2 * (STRIPS + 1) * CHO_LEN * sizeof(int16_t));
  for (int ch = 0; ch <= STRIPS; ch++) {
    ins[ch] = InsState();
    ins[ch].cho = choBuf + ch * CHO_LEN;
    ins[ch].fl = choBuf + (STRIPS + 1 + ch) * CHO_LEN;
    ins[ch].echo = echoBuf + ch * DELAY_MAX;
  }
  if (!wtBuf) {
    wtBuf = (int16_t *)engineBigAlloc(WT_SAMPLES * sizeof(int16_t));
    float *work = (float *)engineBigAlloc(2562 * sizeof(float));
    wavetableBuild(wtBuf, wtGain, sineTab, TAB_AMP, work);
    engineBigFree(work);
  }
  // The cutoff knob is exponential, so it is a straight line in gTab steps.
  cutBase = GT_PER_OCT * log2f(PARAM_INFO[P_cutoff].lo / GT_BASE_HZ);
  cutSpan = GT_PER_OCT * log2f(PARAM_INFO[P_cutoff].hi / PARAM_INFO[P_cutoff].lo);
  // The same for the other knobs that set a filter's frequency, and for the fixed ones.
  auto knob = [](int id, float &base, float &span) {
    base = GT_PER_OCT * log2f(PARAM_INFO[id].lo / GT_BASE_HZ);
    span = GT_PER_OCT * log2f(PARAM_INFO[id].hi / PARAM_INFO[id].lo);
  };
  knob(P_drvTone, toneBase, toneSpan);
  knob(P_eqMidHz, midBase, midSpan);
  knob(P_fltCut, fltBase, fltSpan);
  eqLowIdx = GT_PER_OCT * log2f(EQ_LOW_HZ / GT_BASE_HZ);
  eqHighIdx = GT_PER_OCT * log2f(EQ_HIGH_HZ / GT_BASE_HZ);
  ratioBase = log2f(PARAM_INFO[P_cpRatio].lo);
  ratioSpan = log2f(PARAM_INFO[P_cpRatio].hi / PARAM_INFO[P_cpRatio].lo);
  choBase[0] = 0.009f * sr;
  choBase[1] = 0.014f * sr;
  blockShare = sr / (BLOCK * engineTicksPerSecond());
  budgetNow = OSC_BUDGET;
  smoothK = 1.0f - expf(-BLOCK / (0.010f * sr));          // 10 ms glide
  limiterRelease = 1.0f - expf(-BLOCK / (0.150f * sr));   // 150 ms

  kitScale = 1.0f / (incA4 * powf(2.0f, -9.0f / 12.0f) * sr);
  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    for (int pad = 0; pad < KIT_PADS; pad++) kit[ch][pad] = kitDefault(pad);
    bendRatio[ch].store(1.0f);
  }
  if (!target) target = (std::atomic<float>(*)[PARAM_COUNT])engineBigAlloc(STRIPS * sizeof(*target));
  for (int ch = 0; ch < STRIPS; ch++)
    for (int i = 0; i < PARAM_COUNT; i++) { cur[ch][i] = PARAM_INFO[i].def; target[ch][i].store(cur[ch][i]); }
  for (auto &c : cc) {      // nothing has been worked out yet (knob positions are never negative)
    for (EnvCoefs *e : {&c.amp, &c.filt, &c.mod[0], &c.mod[1], &c.fmEnv[0], &c.fmEnv[1], &c.fmEnv[2], &c.fmEnv[3]}) e->seen[0] = -1;
    c.lfoRateSeen[0] = c.lfoRateSeen[1] = c.plDecaySeen = -1;
    c.ins.cpSeen[0] = c.ins.cpSeen[1] = c.ins.choRateSeen = c.ins.echoTimeSeen = -1;
    for (float &x : c.ins.rateSeen) x = -1;
  }
  for (int ch = 0; ch < STRIPS; ch++) updateChannel(ch, true);
  updateGlobal();
  updateMixer();
  for (int ch = 0; ch < STRIPS; ch++) mix[ch] = {cc[ch].gainL, cc[ch].gainR, cc[ch].revSend, {cc[ch].send[0], cc[ch].send[1]}};
  volNow = g.vol;
}

// ---------- control thread ----------

void Engine::push(Event e) {
  uint32_t h = evHead.load(std::memory_order_relaxed);
  if (h - evTail.load(std::memory_order_acquire) >= EVQ) return;   // full: drop
  evq[h % EVQ] = e;
  evHead.store(h + 1, std::memory_order_release);
}

static inline bool stripOk(int ch) { return ch >= 0 && ch < Engine::STRIPS; }
static inline bool channelOk(int ch) { return ch >= 0 && ch < Engine::NUM_CHANNELS; }

void Engine::noteOn(int ch, uint8_t note, uint8_t velocity) {
  if (channelOk(ch)) push({EV_ON, (uint8_t)ch, (uint8_t)(note & 127), velocity});
}
void Engine::noteOff(int ch, uint8_t note) {
  if (channelOk(ch)) push({EV_OFF, (uint8_t)ch, (uint8_t)(note & 127), 0});
}
void Engine::noteSlide(int ch, uint8_t from, uint8_t to) {
  if (channelOk(ch)) push({EV_SLIDE, (uint8_t)ch, (uint8_t)(from & 127), (uint8_t)(to & 127)});
}
void Engine::noteDrop(int ch, uint8_t note) {
  if (channelOk(ch)) push({EV_DROP, (uint8_t)ch, (uint8_t)(note & 127), 0});
}
void Engine::allNotesOff(int ch) { push({EV_ALL_OFF, (uint8_t)(channelOk(ch) ? ch : 255), 0, 0}); }

void Engine::seqPlay(int pattern, int fromTick) {
  if (pattern < 0 || pattern >= Song::PATTERNS) return;
  if (fromTick < 0 || fromTick > 65535) fromTick = 0;
  wordsFrom(false, pattern, fromTick);
  push({EV_PLAY, (uint8_t)pattern, (uint8_t)(fromTick & 255), (uint8_t)(fromTick >> 8)});
}
void Engine::seqPlaySong(uint32_t fromTick) {
  if (fromTick >= Song::MAX_SONG) fromTick = 0;
  wordsFrom(true, 0, fromTick);
  push({EV_PLAY_SONG, (uint8_t)(fromTick >> 16), (uint8_t)(fromTick & 255), (uint8_t)(fromTick >> 8)});
}
void Engine::setAway(uint8_t channels, int leadSamples) { awayWant.store(channels | (uint32_t)(leadSamples / BLOCK) << 8, std::memory_order_relaxed); }
bool Engine::takeAway(Away &a) {
  const uint32_t t = awayOutTail.load(std::memory_order_relaxed);
  if (t == awayOutHead.load(std::memory_order_acquire)) return false;
  a = aw->out[t % AWAY_RING];
  awayOutTail.store(t + 1, std::memory_order_release);
  return true;
}
void Engine::playAway(const Away &a) {
  const uint32_t h = awayInHead.load(std::memory_order_relaxed);
  if (h - awayInTail.load(std::memory_order_acquire) >= AWAY_RING || a.type >= AW_TYPES || (a.ch >= NUM_CHANNELS && a.type < AW_LFO)) return;
  aw->in[h % AWAY_RING] = a;
  aw->in[h % AWAY_RING].key &= a.type == AW_GLIDE ? 255 : 127;
  awayInHead.store(h + 1, std::memory_order_release);
}

void Engine::seqStop() { push({EV_STOP, 0, 0, 0}); }

void Engine::seqClock(SeqClock &c) const {
  for (;;) {
    const uint32_t s = clockSeq.load(std::memory_order_acquire);
    if (s & 1) continue;
    c = clockPub;
    std::atomic_thread_fence(std::memory_order_acquire);
    if (clockSeq.load(std::memory_order_relaxed) == s) return;
  }
}
void Engine::seqPattern(int pattern) {
  if (pattern >= 0 && pattern < Song::PATTERNS) push({EV_PATTERN, (uint8_t)pattern, 0, 0});
}

void Engine::setBend(int ch, float semitones) {
  if (channelOk(ch)) bendRatio[ch].store(powf(2.0f, semitones / 12.0f), std::memory_order_relaxed);
}

void Engine::setParam(int ch, int id, float value) {
  if (id < 0 || id >= PARAM_COUNT || !stripOk(ch)) return;
  ch = slot(ch, id);
  value = paramClamp(id, value);
  if (target[ch][id].load(std::memory_order_relaxed) == value) return;
  target[ch][id].store(value, std::memory_order_relaxed);
  dirty.fetch_or(1u << ch, std::memory_order_release);
  changeCount.fetch_add(1, std::memory_order_relaxed);
}

// A pad is separate bytes, each read once when a note starts: the audio thread may see a
// pad half changed for one note, which is harmless.
void Engine::setKitPad(int ch, int pad, KitPad k) {
  if (!channelOk(ch) || pad < 0 || pad >= KIT_PADS) return;
  if (k.slot >= SAMPLE_SLOTS && (k.slot < SYNTH_PAD || k.slot >= SYNTH_PAD + DRUM_KINDS)) k.slot = 255;
  k.tune = k.tune < -24 ? -24 : k.tune > 24 ? 24 : k.tune;
  if (k.level > 100) k.level = 100;
  if (k.decay > 127) k.decay = 127;
  if (k.choke > 4) k.choke = 0;
  for (uint8_t *x : {&k.tone, &k.snap, &k.drive}) if (*x > 100) *x = 100;
  KitPad &now = kit[ch][pad];
  if (now == k) return;
  now = k;
  changeCount.fetch_add(1, std::memory_order_relaxed);
}

Engine::KitPad Engine::kitPad(int ch, int pad) const {
  return channelOk(ch) && pad >= 0 && pad < KIT_PADS ? kit[ch][pad] : KitPad{255, 0, 0, 0, 0};
}

float Engine::getParam(int ch, int id) const {
  if (id < 0 || id >= PARAM_COUNT || !stripOk(ch)) return 0;
  return target[slot(ch, id)][id].load(std::memory_order_relaxed);
}

// ---------- audio thread ----------

// Starts a voice at `pitch` (semitones; it may glide on from there, see glideTo). With `v` given,
// that voice is taken over (Mono); otherwise one is found.
Engine::Voice *Engine::startNote(uint8_t ch, uint8_t note, uint8_t velocity, float pitch, Voice *v) {
  if (!v) for (auto &x : voices) if (x.active && x.ch == ch && x.note == note) v = &x;   // retrigger the same note
  if (!v) for (auto &x : voices) if (!x.active) { v = &x; break; }               // a free voice
  if (!v) for (auto &x : voices) if (x.stage >= RELEASE && (!v || x.level < v->level)) v = &x;
  if (!v) for (auto &x : voices) if (!v || x.started < v->started) v = &x;       // steal the oldest
  if (!v->active) {
    // A voice that was silent starts clean. One that is taken over while sounding keeps its
    // phases, filter and level, so there is no click.
    v->level = v->fLevel = v->gain = 0;
    v->mLevel[0] = v->mLevel[1] = 0;
    v->ic1 = v->ic2 = v->ic3 = v->ic4 = 0;
    v->primed = false;
    for (int o = 0; o < OSCS; o++) {
      v->phase[o][0] = 0;                        // the first copy starts every note the same way (drums)
      for (int u = 1; u < UNISON_MAX; u++) { rng = rng * 1664525u + 1013904223u; v->phase[o][u] = rng; }
    }
    v->subPhase = 0;
    for (float &x : v->syncHold) x = 0;
    for (int o = 0; o < FM_OPS; o++) { v->fmPhase[o] = 0; v->fmLevel[o] = 0; }
    v->fmOut1 = v->fmOut2 = 0;
  }
  const ChanCoefs &c = cc[ch];
  if (!v->primed || v->mode != c.mode) { memset(v->extra, 0, EXTRA_BYTES); if (c.mode >= MODE_FORMANT) v->primed = false; }
  const Sample *again = v->active && v->mode == MODE_SAMPLER && c.mode == MODE_SAMPLER ? v->smp : nullptr;   // a sample cut off by its own next note
  v->mode = c.mode;
  for (uint8_t &stage : v->fmStage) stage = ATTACK;
  v->active = true;
  v->ch = ch;
  v->note = note;
  v->pitch = v->pitchTo = pitch;
  v->glideLeft = 0;
  v->inc = incA4 * powf(2.0f, (pitch - 69.0f) / 12.0f);
  v->stage = v->fStage = v->mStage[0] = v->mStage[1] = ATTACK;
  for (int l = 0; l < 2; l++) { v->lfoPhase[l] = 0; v->lfoHeld[l] = randomUnit(); }
  rng = rng * 1664525u + 1013904223u;
  v->noise = rng;
  v->random = (float)(int32_t)((rng ^ (rng >> 15)) * 2654435761u) * (1.0f / 2147483648.0f);
  v->lfoFade = 0;
  float x = velocity / 127.0f;
  v->velRaw = x;
  v->vel = 0.25f + 0.75f * x * x;  // soft keys stay audible
  if (v->mode == MODE_PLUCK) {
    // Pick the string: one cycle of noise goes in, and until it has, nothing comes round.
    // Each trip round the string keeps `ksKeep` of the sound, set so that any note takes the
    // same time to fade.
    const float hz = v->inc * c.ratio[0] * sr;
    int cycle = (int)(sr / hz);
    v->ksFill = cycle < 2 ? 2 : cycle >= KS_LEN ? KS_LEN - 1 : cycle;
    v->ksKeep = expf(-6.9f / (c.plDecay * hz));
    v->ksIn1 = v->ksOut1 = v->ksPrev = v->ksPick = 0;
    // The pick's noise must add up to nothing. Whatever it adds up to goes round the string as
    // a steady offset that no damping takes away, and stays long after the note has faded. So
    // the same noise is run through once here to find its average, which is then left out.
    uint32_t n = v->noise;
    float pick = 0, sum = 0;
    for (int i = 0; i < v->ksFill; i++) {
      n = n * 1664525u + 1013904223u;
      pick += c.plTone * ((float)(int32_t)n * (1.0f / 2147483648.0f) - pick);
      sum += pick;
    }
    v->ksMean = sum / v->ksFill;
    v->ksTone = c.plTone;
  }
  if (v->mode == MODE_MODAL) modalStrike(*v, c);
  if (v->mode == MODE_VOICE) singStart(*v);
  if (v->mode == MODE_SAMPLER || v->mode == MODE_GRANULAR) {
    v->smpSlot = c.smpSlot;
    v->smp = smp[c.smpSlot].load(std::memory_order_acquire);
    if (v->mode == MODE_SAMPLER) sampleStart(*v, again);
  }
  v->started = ++noteCounter;
  return v;
}

// Sends a voice's pitch to `pitch` in a straight line (in semitones) over `blocks` blocks, or at once.
void Engine::glideTo(Voice &v, float pitch, int blocks) {
  v.pitchTo = pitch;
  if (blocks <= 0) {
    v.pitch = pitch;
    v.glideLeft = 0;
    v.inc = incA4 * powf(2.0f, (pitch - 69.0f) / 12.0f);
    return;
  }
  v.glideStep = (pitch - v.pitch) / blocks;
  v.glideLeft = blocks;
}

Engine::Voice *Engine::heldVoice(int ch) {
  Voice *v = nullptr;
  for (auto &x : voices)
    if (x.active && x.ch == ch && x.stage < RELEASE && (!v || x.started > v->started)) v = &x;
  return v;
}

// A key goes down. Poly: a voice of its own. Mono: the channel's one voice takes the new key and
// starts its envelopes again. Legato: the same, but if a key was already held the envelopes carry
// on and only the pitch moves. Glide: Poly and Mono glide from the channel's last note whenever
// Glide is on; Legato only between keys held together (otherwise it starts on its own pitch).
void Engine::noteStart(int ch, uint8_t key, uint8_t velocity, float pitch) {
  const ChanCoefs &c = cc[ch];
  {
    const uint32_t n = noteWritten.load(std::memory_order_relaxed);
    noteRing[n & (NOTE_RING - 1)] = {(uint8_t)ch, key, velocity};
    noteWritten.store(n + 1, std::memory_order_release);
  }
  if (isAway(ch)) { sendAway(AW_ON, ch, key, velocity, pitch); return; }
  if (c.mode == MODE_KIT) {
    // Drum kit: the key picks a pad, the pad a sound. It plays to its end whatever the key does,
    // and silences what is still sounding of itself and of its choke group.
    const int pad = key - c.kitKey;
    if (pad < 0 || pad >= KIT_PADS) return;
    const KitPad k = kit[ch][pad];
    const Sample *hit = hits[ch][pad].load(std::memory_order_acquire);
    const Sample *s = hit ? hit : k.slot < SAMPLE_SLOTS ? smp[k.slot].load(std::memory_order_acquire) : nullptr;
    const bool own = !hit && k.slot >= SYNTH_PAD && k.slot != 255;
    if (!s && !own) return;
    for (auto &x : voices)
      if (x.active && x.ch == ch && x.mode == MODE_KIT && (x.note == key || (k.choke && x.kitChoke == k.choke))) { x.stage = CHOKE; x.note = 255; }
    Voice *v = startNote(ch, key, velocity, 60.0f + k.tune);
    v->smpSlot = hit ? HIT_SLOT + pad : k.slot;
    v->smp = s;
    if (!own) sampleStart(*v, nullptr);
    v->kitChoke = k.choke;
    // Decay: 10 ms at 1 to 4 s at 127, the time to fall 60 dB.
    v->kitDecay = k.decay && !own ? expf(-6.9f * BLOCK / (kitSeconds(k.decay) * sr)) : 1.0f;
    const float lv = k.level * 0.01f;
    v->vel *= lv * lv;
    if (hit) v->vel *= std::min(hit->most, hit->gain * (k.slot >= SYNTH_PAD && k.slot != 255 ? DRUMS[k.slot - SYNTH_PAD].loud : 6.0f));
    if (own) drumStart(*v, k);
    return;
  }
  if (c.mode == MODE_SAMPLER && c.smpSlice) { sliceStart(ch, key, velocity, pitch - key); return; }
  const float from = lastPitch[ch];
  lastPitch[ch] = pitch;
  const int glide = from >= 0 ? c.glideBlocks : 0;
  if (c.play == PLAY_POLY) {
    glideTo(*startNote(ch, key, velocity, glide ? from : pitch), pitch, glide);
    return;
  }
  MonoKey *keys = monoKeys[ch];
  int &n = monoN[ch];
  for (int i = 0; i < n; i++) if (keys[i].key == key) { for (int j = i + 1; j < n; j++) keys[j - 1] = keys[j]; n--; break; }
  if (n == MONO_KEYS) { for (int j = 1; j < n; j++) keys[j - 1] = keys[j]; n--; }   // full: forget the oldest
  keys[n++] = {key, pitch};
  Voice *held = heldVoice(ch);
  if (held && c.play == PLAY_LEGATO) {
    held->note = key;
    glideTo(*held, pitch, c.glideBlocks);
    return;
  }
  // Mono (or Legato with no key held): take over the channel's voice, so that it does not click,
  // or the one still fading out; start the envelopes again.
  Voice *v = held;
  if (!v) for (auto &x : voices) if (x.active && x.ch == ch && x.stage != CHOKE && (!v || x.started > v->started)) v = &x;
  const bool slides = glide && c.play == PLAY_MONO;
  v = startNote(ch, key, velocity, slides ? from : pitch, v);
  glideTo(*v, pitch, slides ? glide : 0);
  for (auto &x : voices) if (&x != v && x.active && x.ch == ch && x.stage < RELEASE) x.stage = RELEASE;   // (left from Poly)
}

// A key comes up. Mono and Legato: if it was the key sounding and another is still held, the
// voice goes back to that one without starting again.
void Engine::noteEnd(int ch, int key) {
  if (isAway(ch)) { sendAway(AW_OFF, ch, key); return; }
  if (cc[ch].mode == MODE_KIT) return;        // a drum plays to its end
  if (cc[ch].play != PLAY_POLY && !(cc[ch].mode == MODE_SAMPLER && cc[ch].smpSlice)) {
    MonoKey *keys = monoKeys[ch];
    int &n = monoN[ch];
    for (int i = 0; i < n; i++) if (keys[i].key == key) { for (int j = i + 1; j < n; j++) keys[j - 1] = keys[j]; n--; break; }
    Voice *v = heldVoice(ch);
    if (v && v->note == key && n > 0) {
      v->note = keys[n - 1].key;
      glideTo(*v, keys[n - 1].pitch, cc[ch].glideBlocks);
      lastPitch[ch] = keys[n - 1].pitch;
      return;
    }
  }
  releaseNote(ch, key);
}

// One held key turns into another: its voice carries on and only its pitch moves, over
// setSlideTime()'s time (not the channel's Glide). The channel's other notes stay as they are. A drum
// kit has nothing to bend, and a voice that was stolen meanwhile is gone: the new key is then struck.
void Engine::noteMove(int ch, uint8_t from, uint8_t to) {
  if (isAway(ch)) { sendAway(AW_MOVE, ch, from, to); return; }
  static const uint8_t VELOCITY = 100;
  Voice *v = nullptr;
  for (auto &x : voices)
    if (x.active && x.ch == ch && x.note == from && x.stage < RELEASE && (!v || x.started > v->started)) v = &x;
  if (!v || cc[ch].mode == MODE_KIT || (cc[ch].mode == MODE_SAMPLER && cc[ch].smpSlice)) { noteEnd(ch, from); noteStart(ch, to, VELOCITY, to); return; }
  MonoKey *keys = monoKeys[ch];
  int n = 0;   // each key once
  for (int i = 0; i < monoN[ch]; i++) if (keys[i].key != to) keys[n++] = keys[i];
  monoN[ch] = n;
  for (int i = 0; i < n; i++) if (keys[i].key == from) keys[i] = {to, (float)to};
  v->note = to;
  lastPitch[ch] = to;
  glideTo(*v, to, (int)(slideTime.load(std::memory_order_relaxed) * sr / BLOCK));
}

void Engine::dropOne(int ch, uint8_t key) {
  if (isAway(ch)) { sendAway(AW_DROP, ch, key); return; }
  Voice *v = nullptr;
  int count = 0;
  for (auto &x : voices)
    if (x.active && x.ch == ch && x.note == key && x.stage < RELEASE) { count++; if (!v || v->glideLeft > x.glideLeft) v = &x; }
  if (count < 2) return;
  const uint8_t others = 128;   // no key has this number
  v->note = others;
  releaseNote(ch, others);
}

// A slide note: every voice of the channel whose key is still down glides by the step from the
// newest one's pitch to the slide's, arriving after `blocks` blocks.
void Engine::slideTo(int ch, float pitch, int blocks) {
  if (isAway(ch)) { blocks = blocks > 65535 ? 65535 : blocks; sendAway(AW_GLIDE, ch, blocks & 255, blocks >> 8, pitch); return; }
  Voice *ref = heldVoice(ch);
  if (!ref) return;
  const float by = pitch - ref->pitchTo;
  for (auto &v : voices) if (v.active && v.ch == ch && v.stage < RELEASE) glideTo(v, v.pitchTo + by, blocks);
  lastPitch[ch] = pitch;
}

// Parameters glide to their targets; a channel's coefficients are only recalculated while
// one of its parameters is moving.
void Engine::followParams() {
  moving |= dirty.exchange(0, std::memory_order_acquire);
  if (!moving) return;
  for (int ch = 0; ch < STRIPS; ch++) {
    if (!(moving & (1u << ch))) continue;
    bool gliding = false, steps = false;
    for (int i = 0; i < PARAM_COUNT; i++) {
      const float t = target[ch][i].load(std::memory_order_relaxed);
      if (cur[ch][i] == t) continue;
      if (PARAM_INFO[i].smooth == PF_SMOOTH && fabsf(t - cur[ch][i]) > 1e-4f) {
        cur[ch][i] += (t - cur[ch][i]) * smoothK;
        gliding = true;
      } else {
        cur[ch][i] = t;
        if (PARAM_INFO[i].smooth == PF_STEP) steps = true;
      }
    }
    if (!gliding) moving &= ~(1u << ch);
    updateChannel(ch, steps);
    if (ch == 0) updateGlobal();
  }
  updateMixer();
}

// Works out a channel's coefficients from its parameters. This runs on the audio thread in
// every block while a knob glides, so the part that follows SMOOTH parameters uses only
// cheap arithmetic; the slow functions (expf, powf) are kept to the STEP parameters, which
// are redone only when one of them changed (`steps`).
void Engine::updateChannel(int ch, bool steps) {
  const float *p = cur[ch];
  ChanCoefs &c = cc[ch];
  if (steps) {
    // Envelope rates are per block: the level moves once per block and is ramped in between.
    // Each piece is redone only if its own knobs moved: a preset changes dozens of STEP
    // parameters in one block, and working everything out again would make that block late.
    auto env = [&](EnvCoefs &e, int first) {
      if (e.seen[0] == p[first] && e.seen[1] == p[first + 1] && e.seen[2] == p[first + 2] && e.seen[3] == p[first + 3]) return;
      for (int i = 0; i < 4; i++) e.seen[i] = p[first + i];
      e.attackStep = BLOCK / (paramReal(first, p[first]) * sr);
      e.decayCoef = expf(-BLOCK / (paramReal(first + 1, p[first + 1]) * sr));
      e.sustain = p[first + 2];
      e.releaseCoef = expf(-BLOCK / (paramReal(first + 3, p[first + 3]) * sr));
    };
    env(c.amp, P_attack);
    env(c.filt, P_fAttack);
    env(c.mod[0], P_e1Attack);
    env(c.mod[1], P_e2Attack);
    for (int l = 0; l < 2; l++) {
      const int first = LFO_PARAM[l];
      c.lfoWave[l] = (uint8_t)p[first];
      if (c.lfoRateSeen[l] != p[first + 1]) {
        c.lfoRateSeen[l] = p[first + 1];
        c.lfoInc[l] = (uint32_t)(paramReal(first + 1, p[first + 1]) * BLOCK / sr * 4294967296.0f);
      }
      c.lfoKey[l] = p[first + 2] >= 0.5f;
      c.lfoSync[l] = (uint8_t)p[LFO_SYNC[l]] % SYNC_CHOICES;
    }
    const float fade = paramReal(P_l1Fade, p[P_l1Fade]);
    c.lfoFade = fade > 0 ? BLOCK / (fade * sr) : 1.0f;
    for (int o = 0; o < OSCS; o++) {
      const int first = OSC_PARAM[o];
      c.wave[o] = (uint8_t)p[first + O_WAVE];
      c.semis[o] = (p[first + O_OCT] - 2.0f) * 12.0f + roundf(paramReal(first + O_SEMI, p[first + O_SEMI]));
    }
    c.mode = (uint8_t)p[P_mode];
    const uint8_t play = (uint8_t)p[P_play];
    if (play != c.play) { c.play = play; monoN[ch] = 0; }   // a key list from before means nothing now
    c.glideBlocks = p[P_glide] > 0 ? (int)(paramReal(P_glide, p[P_glide]) * sr / BLOCK + 0.5f) : 0;
    c.fmAlgo = (uint8_t)p[P_fmAlgo] & 7;
    for (int o = 0; o < FM_OPS; o++) {
      const int first = FM_PARAM[o];
      c.fmCoarse[o] = p[first + F_RATIO] < 0.5f ? 0.5f : p[first + F_RATIO];   // the first choice is 0.5, then 1, 2, 3 ...
      env(c.fmEnv[o], first + F_ATTACK);
    }
    c.wtTable = (uint8_t)p[P_wtTable] % WT_TABLES;
    c.smpSlot = (uint8_t)p[P_smpSlot] % SAMPLE_SLOTS;
    c.smpLoop = (uint8_t)p[P_smpLoop];
    c.smpFit = (uint8_t)p[P_smpFit];
    c.smpBeats = SAMPLE_BEATS[(uint8_t)p[P_smpBeats] % sizeof(SAMPLE_BEATS)];
    c.smpFade = paramReal(P_smpFade, p[P_smpFade]) * 0.001f;
    c.smpSlice = (uint8_t)p[P_smpSlice];
    c.smpDetail = p[P_smpDetail];
    c.smpKey = (uint8_t)roundf(paramReal(P_smpRoot, p[P_smpRoot]));
    c.smpRev++;
    c.kitKey = (uint8_t)roundf(paramReal(P_kitKey, p[P_kitKey]));
    c.smpToEnd = p[P_smpPlay] >= 0.5f;
    c.smpStart = p[P_smpStart]; c.smpEnd = p[P_smpEnd]; c.smpLoopAt = p[P_smpLoopAt];
    c.smpRoot = incA4 * powf(2.0f, (roundf(paramReal(P_smpRoot, p[P_smpRoot])) - 69.0f) / 12.0f);
    if (c.plDecaySeen != p[P_plDecay]) { c.plDecaySeen = p[P_plDecay]; c.plDecay = paramReal(P_plDecay, p[P_plDecay]); }
    c.plTone = 0.02f + 0.98f * p[P_plTone] * p[P_plTone];
    c.plGain = 1.2f * sqrtf((2.0f - c.plTone) / c.plTone);        // the filtered noise is quieter: turn it back up
    c.moMat = (uint8_t)p[P_moMat] % 6;
    c.moLoss = 6.9f / (paramReal(P_moDecay, p[P_moDecay]) * sr);
    c.moDamp = p[P_moDamp] * p[P_moDamp];
    c.moHard = p[P_moHard];
    c.grSize = paramReal(P_grSize, p[P_grSize]);
    c.grDensity = paramReal(P_grDensity, p[P_grDensity]);
    c.grSpray = p[P_grSpray];
    c.grGain = (c.grDensity > 1 ? 1.6f / sqrtf(c.grDensity) : 1.6f) * (1.0f / 32768.0f);
    c.sync = p[P_o2Sync] >= 0.5f;
    c.subWave = p[P_subWave] >= 0.5f;
    c.unison = 1 + (uint8_t)p[P_unison];
    c.filterType = (uint8_t)p[P_filterType];
    c.keyIdx = p[P_keyTrack] * GT_PER_OCT / 12.0f;                 // steps per semitone away from middle C
  }

  // Matrix. Amounts are -1..1 on the knob and are scaled here to what the destination
  // counts in: octaves, gTab steps, shares of a cycle, or shares of full level.
  uint32_t targets = 0;                                            // a bit per destination in use
  c.slots = 0;
  for (int s = 0; s < SLOTS; s++) {
    const int first = P_m1Src + 3 * s;
    const int src = (int)p[first], dst = (int)p[first + 1];
    float a = p[first + 2] * 2.0f - 1.0f;
    if (src == MS_NONE || dst == MD_NONE || a == 0) continue;
    // Pitch: the knob is squared, so that small vibrato and four-octave sweeps both fit on it.
    if (dst <= MD_PITCH3) a *= fabsf(a) * 4.0f;
    else if (dst == MD_WIDTH) a *= 0.5f;
    else if (dst == MD_CUTOFF) a *= 8.0f * GT_PER_OCT;
    c.slot[c.slots++] = {(uint8_t)src, (uint8_t)dst, a};
    targets |= 1u << dst;
  }

  // Oscillators.
  c.bend = c.mode == MODE_WAVETABLE ? 0 : p[P_o1Bend] * p[P_o1Bend];
  int reads = 0;                                                   // table reads per sample for one copy
  for (int o = 0; o < OSCS; o++) {
    const int first = OSC_PARAM[o];
    c.ratio[o] = fastExp2((c.semis[o] + (p[first + O_FINE] - 0.5f)) * (1.0f / 12.0f));   // fine: +/-50 cents
    c.level[o] = p[first + O_LEVEL];
    c.width[o] = 0.05f + 0.9f * p[first + O_WIDTH];
    const bool on = c.level[o] > 0 || (targets & (1u << (MD_LEVEL1 + o))) || (o < 2 && (p[P_ring] > 0 || (o == 1 && c.bend > 0)));
    // (A wavetable oscillator reads two frames. It has no waves and no sync.)
    if (on) reads += (c.mode == MODE_WAVETABLE || c.wave[o] == PULSE || (o == 1 && c.sync)) ? 2 : 1;
  }
  c.ring = p[P_ring];
  c.sub = p[P_sub];
  c.noise = p[P_noise];
  const float spread = p[P_uniDetune] * (50.0f / 1200.0f);         // up to 50 cents either way
  for (int u = 0; u < UNISON_MAX; u++) c.uniRatio[u] = fastExp2(UNI_SPREAD[c.unison - 1][u] * spread);
  c.uniGain = UNI_GAIN[c.unison - 1];
  if (c.ring > 0) reads++;
  if (c.bend > 0) reads++;
  int cost = 2 + reads * c.unison;
  if (c.sub > 0) cost += c.subWave ? 2 : 1;
  if (c.noise > 0 || (targets & (1u << MD_NOISE))) cost++;
  c.fold = p[P_fold];
  c.foldSide = p[P_foldSide];
  if (c.fold > 0 || (targets & (1u << MD_FOLD))) cost += 3;
  c.voVowel = p[P_voVowel];
  c.voShift = p[P_voShift] * 2.0f - 1.0f;
  c.grPos = p[P_grPos];
  c.grSpeed = paramReal(P_grSpeed, p[P_grSpeed]) * 0.01f;
  c.wtPos = p[P_wtPos] * (WT_FRAMES - 1);
  c.plDamp = 0.5f * p[P_plDamp];
  c.fmFeedback = p[P_fmFeedback] * FM_FEEDBACK;
  int ops = 0;
  for (int o = 0; o < FM_OPS; o++) {
    const int first = FM_PARAM[o];
    c.fmRatio[o] = c.fmCoarse[o] * (1.0f + p[first + F_FINE]);
    c.fmLevel[o] = p[first + F_LEVEL] * p[first + F_LEVEL];
    if (c.fmLevel[o] > 0) ops++;
  }
  if (c.mode == MODE_FM) cost = 2 + 2 * ops;
  else if (c.mode == MODE_PLUCK) cost = 4;
  else if (c.mode == MODE_SAMPLER || c.mode == MODE_KIT) cost = c.mode == MODE_SAMPLER && c.smpFit == 1 ? 4 : 3;
  else if (c.mode == MODE_FORMANT) cost += 6;
  else if (c.mode == MODE_MODAL) cost = 6;
  else if (c.mode == MODE_VOICE) cost = 12;
  else if (c.mode == MODE_GRANULAR) cost = 3 + (int)(c.grDensity * 2.0f);
  c.smpScale = c.ratio[0] / (c.smpRoot * sr);
  c.cost = (uint8_t)cost;

  // Filter. The cutoff is kept as a position in gTab (16 steps per octave), so that the
  // envelope, key tracking and the matrix are plain additions for each voice.
  c.cutIdx = cutBase + cutSpan * p[P_cutoff];
  c.envIdx = (p[P_filterEnv] * 2.0f - 1.0f) * 8.0f * GT_PER_OCT;   // up to 8 octaves either way
  c.res = p[P_resonance];
  c.k = 2.0f - 1.9f * c.res;
  if (c.filterType == LP24) c.k = sqrtf(c.k);                      // two stages: each needs half the peak (in dB)

  // Insert effects. Gains are worked out as powers of two, so that none of this needs a slow function.
  auto &n = c.ins;
  if (steps) {                                                     // the chain; an effect counts once, in its first slot
    n.n = 0;
    n.on = 0;
    for (int slot = P_fx1; slot <= P_fx6; slot++) {
      const int fx = (int)p[slot];
      if (fx <= FX_NONE || fx >= FX_TYPES || p[FX_ON[fx]] < 0.5f || (n.on & (1u << fx))) continue;
      n.on |= 1u << fx;
      n.order[n.n++] = (uint8_t)fx;
    }
  }
  // Drive: up to 30 dB into the clipper, and half of that (in dB) taken off again after it,
  // so that turning it up makes the sound dirtier rather than just louder.
  n.drvPre = fastExp2(p[P_drvAmt] * 5.0f);
  n.drvPost = fastExp2(p[P_drvAmt] * -2.5f);
  auto pole = [&](float idx) { const float gg = gAt(idx); return gg / (1.0f + gg); };   // a 6 dB filter's coefficient
  n.drvK = pole(toneBase + toneSpan * p[P_drvTone]);
  // EQ. A shelf's corner moves with its gain (by half the gain), which makes a cut the exact
  // opposite of the same boost.
  const float lowDb = paramReal(P_eqLow, p[P_eqLow]), midDb = paramReal(P_eqMid, p[P_eqMid]), highDb = paramReal(P_eqHigh, p[P_eqHigh]);
  const float half = GT_PER_OCT * DB_TO_LOG2 * 0.5f;
  n.lowG = fastExp2(lowDb * DB_TO_LOG2) - 1.0f;
  n.lowK = pole(eqLowIdx - lowDb * half);
  n.highG = fastExp2(highDb * DB_TO_LOG2) - 1.0f;
  n.highK = pole(eqHighIdx + highDb * half);
  const float gm = gAt(midBase + midSpan * p[P_eqMidHz]);
  const float amp = fastExp2(midDb * (DB_TO_LOG2 * 0.5f)), km = EQ_MID_K * fastExp2(midDb * (DB_TO_LOG2 * -0.5f));
  n.a1 = 1.0f / (1.0f + gm * (gm + km));
  n.a2 = gm * n.a1;
  n.a3 = gm * n.a2;
  n.m1 = km * (amp * amp - 1.0f);
  // Compressor: levels are counted in powers of two (6 dB each).
  n.cpThr = paramReal(P_cpThresh, p[P_cpThresh]) * DB_TO_LOG2;
  n.cpSlope = 1.0f - fastExp2(-(ratioBase + ratioSpan * p[P_cpRatio]));
  n.cpMakeup = fastExp2(paramReal(P_cpGain, p[P_cpGain]) * DB_TO_LOG2);
  n.choSwing = p[P_choDepth] * 0.004f * sr;                        // up to 4 ms either way
  n.choMix = p[P_choMix];
  for (int fx = 1; fx < FX_TYPES; fx++) n.wet[fx] = FX_MIX[fx] ? p[FX_MIX[fx]] : 1.0f;
  // Filter: the same state-variable filter as the EQ's mid band.
  const float gf = gAt(fltBase + fltSpan * p[P_fltCut]);
  n.fK = 2.0f - 1.9f * p[P_fltRes];
  n.fA1 = 1.0f / (1.0f + gf * (gf + n.fK));
  n.fA2 = gf * n.fA1;
  n.fA3 = gf * n.fA2;
  // Phaser: sweeps two octaves either way round 800 Hz. Flanger: up to 5 ms.
  n.phMid = GT_PER_OCT * 5.32f;
  n.phSwing = p[P_phsDepth] * 2.0f * GT_PER_OCT;
  n.phFb = p[P_phsFeed] * 0.9f;
  n.phMix = p[P_phsMix];
  n.flSwing = p[P_flgDepth] * 0.0025f * sr;
  n.flFb = p[P_flgFeed] * 0.9f;
  n.flMix = p[P_flgMix];
  n.crStep = 2.0f * fastExp2(-paramReal(P_crsBits, p[P_crsBits]));
  n.crInc = 500.0f / sr * fastExp2(p[P_crsRate] * 6.4627f);        // 500 Hz to 44.1 kHz (param_list.h)
  n.crMix = p[P_crsMix];
  n.limGain = fastExp2(paramReal(P_limGain, p[P_limGain]) * DB_TO_LOG2);
  n.limCeil = fastExp2(paramReal(P_limCeil, p[P_limCeil]) * DB_TO_LOG2);
  n.trmDepth = p[P_trmDepth];
  n.echoFb = p[P_echoFeedback] * 0.85f;
  n.echoAmt = p[P_echoSend] * 0.7f;
  if (steps) {
    n.cpKey = (uint8_t)p[P_cpKey];
    n.fltType = (uint8_t)p[P_fltType];
    n.trmPan = p[P_trmMode] >= 0.5f;
    n.trmSync = (uint8_t)p[P_trmSync] % SYNC_CHOICES;
    auto lfo = [&](int id, float &seen, uint32_t &inc) {
      if (seen != p[id]) { seen = p[id]; inc = (uint32_t)(paramReal(id, p[id]) * BLOCK / sr * 4294967296.0f); }
    };
    lfo(P_phsRate, n.rateSeen[0], n.phInc);
    lfo(P_flgRate, n.rateSeen[1], n.flInc);
    lfo(P_trmRate, n.rateSeen[2], n.trmInc);
    if (n.rateSeen[3] != p[P_limRelease]) { n.rateSeen[3] = p[P_limRelease]; n.limRel = 1.0f - expf(-BLOCK / (paramReal(P_limRelease, p[P_limRelease]) * sr)); }
    if (n.echoTimeSeen != p[P_echoTime]) { n.echoTimeSeen = p[P_echoTime]; n.echoFree = (int)(paramReal(P_echoTime, p[P_echoTime]) * sr + 0.5f); }
    n.echoLen = echoLength(ch);
    if (n.cpSeen[0] != p[P_cpAttack]) { n.cpSeen[0] = p[P_cpAttack]; n.cpAtk = 1.0f - expf(-BLOCK / (paramReal(P_cpAttack, p[P_cpAttack]) * sr)); }
    if (n.cpSeen[1] != p[P_cpRelease]) { n.cpSeen[1] = p[P_cpRelease]; n.cpRel = 1.0f - expf(-BLOCK / (paramReal(P_cpRelease, p[P_cpRelease]) * sr)); }
    if (n.choRateSeen != p[P_choRate]) {
      n.choRateSeen = p[P_choRate];
      n.choInc = (uint32_t)(paramReal(P_choRate, p[P_choRate]) * BLOCK / sr * 4294967296.0f);
    }
  }
}

// g = tan(pi f / sr) for a position in gTab (16 steps per octave from 20 Hz).
float Engine::gAt(float idx) const {
  if (idx < 0) idx = 0; else if (idx > gtN - 1.001f) idx = gtN - 1.001f;
  const int i = (int)idx;
  return gTab[i] + (gTab[i + 1] - gTab[i]) * (idx - i);
}

void Engine::updateMixer() {
  bool anySolo = false;
  for (int ch = 0; ch < NUM_CHANNELS; ch++) if (cur[ch][P_solo] >= 0.5f) anySolo = true;
  for (int ch = 0; ch < STRIPS; ch++) {
    const float *p = cur[ch];
    const bool bus = ch >= NUM_CHANNELS;
    ChanCoefs &c = cc[ch];
    const bool on = p[P_mute] < 0.5f && (!anySolo || bus || p[P_solo] >= 0.5f);
    c.silent = !on;
    const float lv = p[P_level] * 1.25f;                // 0.8 on the knob is unity
    const float gain = on ? lv * lv : 0.0f;
    // Pan keeps left + right constant, so on today's single (mono) amp it changes nothing.
    c.gainL = gain * 2.0f * (1.0f - p[P_pan]);
    c.gainR = gain * 2.0f * p[P_pan];
    c.revSend = (bus ? 1.0f : gain) * p[P_reverbSend] * 0.0375f;   // on an FX channel it comes back before the fader
    for (int b = 0; b < BUSES; b++) c.send[b] = bus ? 0.0f : gain * p[P_send1 + b];
  }
}

void Engine::updateGlobal() {
  const float *p = cur[0];
  int type = (int)p[P_reverbType];
  if (type < 0 || type >= REV_TYPES) type = REV_HALL;
  if (type != revType) setReverbType(type);
  const RevType &t = REV_TYPE[type];
  g.revFb = t.fbLo + p[P_reverbSize] * t.fbRange;
  g.revDamp = (t.dampLo + p[P_reverbDamp] * (1.0f - t.dampLo)) * 0.4f * t.dampMul;
  // Longer, denser rooms ring louder; trim each type to about Hall's level at the default size.
  const float fbDef = t.fbLo + 0.6f * t.fbRange, hallDef = 0.7f + 0.6f * 0.28f;
  g.revOut = sqrtf((1.0f - fbDef * fbDef) / (1.0f - hallDef * hallDef));
  g.revAp = t.apGain;
  // The reverb already runs a block late (see revWork): that much comes off the pre-delay.
  // (The shimmer's way back in passes through the pre-delay too, so its loop is 0.7 ms shorter.)
  g.revPre = (int)(t.preMs * 0.001f * sr) - BLOCK;
  if (g.revPre < 0) g.revPre = 0;
  if (g.revPre >= PRE_MAX) g.revPre = PRE_MAX - 1;
  g.revShimmer = t.shimmer;
  g.vol = p[P_volume] * p[P_volume] * 1.4f;
  g.cpuLimit = paramReal(P_cpuLimit, p[P_cpuLimit]) * 0.01f;
  // Swing: the share of a pair of sixteenths that the first one takes, 50 % (straight) to 75 %.
  const float sw = paramReal(P_swing, p[P_swing]) * 0.01f;
  if (p[P_swing] == swingOf) {}
  else if (sw < 0.505f) swingA = 0;
  else {
    const double H = 24.0 * 4294967296.0, A = 2.0 * H * sw, B = 2.0 * H - A, K = 1073741824.0;
    swingK[0] = (uint32_t)(H / A * K); swingK[1] = (uint32_t)(H / B * K);
    swingK[2] = (uint32_t)(A / H * K); swingK[3] = (uint32_t)(B / H * K);
    swingA = (uint64_t)A;
  }
  swingOf = p[P_swing];
  updateTempo();
}

// The tempo, and what follows it: the sequencer's step, the LFOs' Sync rates and a synced echo.
void Engine::updateTempo() {
  const float *p = cur[0];
  const int ext = clockMilli.load(std::memory_order_relaxed);
  clockSeen = ext;
  // The Tempo parameter in hundredths of a beat per minute exactly, so that 120 is 120 and not 119.99992.
  const int centi = (int)lroundf(paramReal(P_tempo, p[P_tempo]) * 100.0f);
  const int milli = ext > 0 ? ext : centi * 10;
  if (milli != seqMilliBpm) {
    seqMilliBpm = milli;
    tempoMilli.store(milli, std::memory_order_relaxed);
    // Ticks per block in 32.32 fixed point. Rounding loses under 2^-32 of a tick a block: less than
    // a sample in a year.
    const double bpm = ext > 0 ? milli / 1000.0 : centi / 100.0;
    seqInc = (uint64_t)(bpm * Song::TPQ * BLOCK / (60.0 * sr) * 4294967296.0 + 0.5);
    // An LFO in sync goes round once in its note value: a share of a cycle each block.
    for (int i = 1; i < SYNC_CHOICES; i++) syncInc[i] = (uint32_t)(seqInc / SYNC_TICKS[i]);
  }
  // A clock's small corrections must not move an echo (that is heard as a wobble in pitch): it
  // follows a clock only once the tempo is half a percent away from the one it was set for.
  const int away = milli > echoMilli ? milli - echoMilli : echoMilli - milli;
  if (ext > 0 && away <= echoMilli / 200) return;
  if (away == 0) return;
  echoMilli = milli;
  for (int ch = 0; ch < STRIPS; ch++) cc[ch].ins.echoLen = echoLength(ch);
}

int Engine::echoLength(int ch) const {
  const int sync = (int)cur[ch][P_echoSync];
  float len = cc[ch].ins.echoFree;
  if (sync > 0 && sync < SYNC_CHOICES && echoMilli > 0) {
    len = SYNC_TICKS[sync] * (60000.0f / Song::TPQ) * sr / echoMilli;
    while (len >= DELAY_MAX - 1) len *= 0.5f;    // longer than the line: half the note value, and so on
  }
  return len >= DELAY_MAX - 1 ? DELAY_MAX - 1 : len < BLOCK ? BLOCK : (int)(len + 0.5f);
}

// A new reverb type: set its delay line lengths and clear the lines, a few a block (clearing
// them all at once in PSRAM would take longer than a block). The reverb is silent until done.
void Engine::setReverbType(int type) {
  const bool first = revType < 0;
  revType = type;
  const float scale = REV_TYPE[type].scale;
  for (int c = 0; c < 8; c++) {
    combLen[c] = (int)(COMB_LEN[c] * scale);
    if (combLen[c] > COMB_MAX) combLen[c] = COMB_MAX;
    if (combPos[c] >= combLen[c]) combPos[c] = 0;
  }
  for (int c = 0; c < 4; c++) {
    apLen[c] = (int)(AP_LEN[c] * scale);
    if (apLen[c] > AP_MAX) apLen[c] = AP_MAX;
    if (apPos[c] >= apLen[c]) apPos[c] = 0;
  }
  if (!first) revClear = REV_CLEAR_STEPS;      // init cleared everything already
}

// Reverb for one block, in place: an optional pre-delay, 8 parallel damped combs into 4 allpasses
// in a row (Freeverb's design), their lengths scaled by the type. Shimmer feeds the output back in
// an octave up. It works through one delay line at a time (every line is longer than a block),
// which keeps that line's position and state in registers.
ENGINE_HOT void Engine::reverbBlock(float *x) {
  if (revClear > 0) {                          // just changed type: clear one more piece, stay silent
    const int step = REV_CLEAR_STEPS - revClear--;
    if (step < 8) memset(combBuf[step], 0, COMB_MAX * sizeof(float));
    else if (step < 12) memset(apBuf[step - 8], 0, AP_MAX * sizeof(float));
    else {
      memset(preBuf, 0, PRE_MAX * sizeof(float));
      memset(shimBuf, 0, SHIM_LEN * sizeof(float));
      for (float &v : combStore) v = 0;
      shimHpIn = shimHpOut = shimLp = shimLp2 = 0;
    }
    for (int i = 0; i < BLOCK; i++) x[i] = 0;
    revPeak = 0;
    return;
  }

  // Shimmer: two grains read the output back at double speed (an octave up), each faded in and
  // out with a Hann window, half a grain apart so the windows add to 1. A high-pass keeps low
  // rumble from piling up, and a soft clip keeps the loop from running away.
  // The reverb is loud against what it is fed (it has no input pad) and louder the longer it rings,
  // so the shimmer's feedback is small and shrinks as Size grows. Measured with tools/render.cpp:
  // it must die away at every Size and Damping (the Shimmer type keeps some damping for this).
  const float shim = g.revShimmer * sqrtf(1.0f - g.revFb) / g.revOut;
  if (shim > 0) {
    int ph = shimPhase;
    for (int i = 0; i < BLOCK; i++) {
      float y = 0;
      for (int k = 0; k < 2; k++) {
        int p = ph + k * (SHIM_GRAIN / 2);
        if (p >= SHIM_GRAIN) p -= SHIM_GRAIN;
        // This grain's delay shrinks a sample per sample, so it reads at double speed. At least a
        // block behind, so it never reads what this block has not written yet.
        int r = shimPos + i - BLOCK - (SHIM_GRAIN - p);
        if (r < 0) r += SHIM_LEN;
        const float w = sineTab[p * (TAB / 2) / SHIM_GRAIN] * (1.0f / TAB_AMP);   // sin(pi p / grain)
        y += shimBuf[r] * w * w;
      }
      if (++ph >= SHIM_GRAIN) ph = 0;
      const float hp = 0.995f * (shimHpOut + y - shimHpIn);   // a high-pass, about 35 Hz
      shimHpIn = y;
      shimHpOut = hp;
      const float fbk = hp * shim;
      x[i] += fbk / (1.0f + fabsf(fbk));
    }
    shimPhase = ph;
  }

  const int pre = g.revPre;
  if (pre > 0) {
    int pos = prePos;
    for (int i = 0; i < BLOCK; i++) {
      int r = pos - pre;
      if (r < 0) r += PRE_MAX;
      preBuf[pos] = x[i];
      x[i] = preBuf[r];
      if (++pos >= PRE_MAX) pos = 0;
    }
    prePos = pos;
  }

  float acc[BLOCK];
  for (int i = 0; i < BLOCK; i++) acc[i] = 0;
  const float damp = g.revDamp, keep = 1.0f - g.revDamp, fb = g.revFb;
  for (int c = 0; c < 8; c++) {
    float *buf = combBuf[c];
    const int len = combLen[c];
    int pos = combPos[c];
    float store = combStore[c];
    for (int i = 0; i < BLOCK; i++) {
      const float y = buf[pos];
      store = y * keep + store * damp;        // high frequencies fade faster
      buf[pos] = x[i] + store * fb;
      if (++pos >= len) pos = 0;
      acc[i] += y;
    }
    combPos[c] = pos;
    combStore[c] = store;
  }
  const float apg = g.revAp;
  for (int c = 0; c < 4; c++) {
    float *buf = apBuf[c];
    const int len = apLen[c];
    int pos = apPos[c];
    for (int i = 0; i < BLOCK; i++) {
      const float delayed = buf[pos], in = acc[i];
      buf[pos] = in + delayed * apg;
      acc[i] = delayed - in;
      if (++pos >= len) pos = 0;
    }
    apPos[c] = pos;
  }
  const float out = g.revOut;
  float top = 0;
  for (int i = 0; i < BLOCK; i++) {
    const float y = acc[i] * out;
    x[i] = y;
    const float mag = fabsf(y);
    if (mag > top) top = mag;
  }
  revPeak = top;
  if (shim > 0) {
    int pos = shimPos;
    for (int i = 0; i < BLOCK; i++) {
      // Low-passed (two poles at about 4 kHz) before it is shifted: an octave up from higher would
      // fold back below Nyquist and could feed itself for ever. This way each pass climbs an
      // octave until the filter takes it away.
      shimLp += (x[i] - shimLp) * 0.43f;
      shimLp2 += (shimLp - shimLp2) * 0.43f;
      shimBuf[pos] = shimLp2;
      if (++pos >= SHIM_LEN) pos = 0;
    }
    shimPos = pos;
  }
}
