// PC checks of what follows the tempo and of the Drum kit mode: Swing, the time signature, the LFOs'
// and the echo's Sync, the MIDI clock follower (src/engine/clockin.h) and kit pads.
// Built and run by tools/engine_check.py (section "sync"); prints "  ok" / "  FAIL" lines.
#include <string>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>
#include "../src/engine/engine.cpp"
#include "../src/engine/voice.cpp"
#include "../src/engine/mix.cpp"
#include "../src/engine/seq.cpp"
#include "../src/engine/params.cpp"
#include "../src/engine/song.cpp"
#include "../src/engine/wavetables.cpp"
#include "../src/engine/sampler.cpp"
#include "../src/engine/loopfind.cpp"
#include "../src/engine/modes.cpp"
#include "../src/engine/drums.cpp"
#include "../src/engine/sing.cpp"
#include "../src/engine/livefx.cpp"
#include "../src/engine/wav.cpp"
#include "../src/engine/clockin.h"

static Engine eng;
static int failures = 0;
static const double SR = 44100;

static void check(const char *what, bool ok, const char *fmt = "", ...) {
  char detail[200] = "";
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(detail, sizeof(detail), fmt, ap);
  va_end(ap);
  printf("  %s  %s%s%s%s\n", ok ? "ok  " : "FAIL", what, *detail ? "  (" : "", detail, *detail ? ")" : "");
  if (!ok) failures++;
}

// Renders until `sample`, noting the sample at which each note started and keeping the output.
struct Start { int64_t sample; uint8_t ch, key; };
static std::vector<Start> starts;
static std::vector<float> heard;
static uint32_t notesSeen = 0;
static void run(int64_t sample) {
  int16_t buf[Engine::BLOCK * 2];
  while ((int64_t)eng.samplesRendered() < sample) {
    const int64_t at = eng.samplesRendered();
    eng.render(buf, Engine::BLOCK);
    for (int i = 0; i < Engine::BLOCK; i++) heard.push_back(buf[2 * i] / 32768.0f);
    for (; notesSeen != eng.noteCount(); notesSeen++) starts.push_back({at, eng.note(notesSeen).ch, eng.note(notesSeen).key});
  }
}
static int64_t now() { return eng.samplesRendered(); }
static void settle() { run(now() + 4410); starts.clear(); heard.clear(); }
static float real(int id, float v) { return (v - PARAM_INFO[id].lo) / (PARAM_INFO[id].hi - PARAM_INFO[id].lo); }

static void reset() {
  eng.seqStop();
  eng.allNotesOff();
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {
    for (int i = 0; i < PARAM_COUNT; i++) eng.setParam(ch, i, PARAM_INFO[i].def);
    for (int pad = 0; pad < Engine::KIT_PADS; pad++) eng.setKitPad(ch, pad, Engine::kitDefault(pad));
  }
  if (Song::setBar(4, false)) eng.song.rebar(Song::BAR);
  for (int p = 0; p < Song::PATTERNS; p++) { eng.song.clear(p); eng.song.setLength(p, 1); }
  eng.setClockTempo(0);
  run(now() + 22050);
  starts.clear(); heard.clear();
}

static void sixteenths(int count) {
  std::vector<Song::Op> ops;
  for (int i = 0; i < count; i++) ops.push_back({1, {(uint16_t)(i * 24), 12, 0, (uint8_t)(60 + i % 12), 100, 0, 0, 0}});
  eng.song.edit(0, ops.data(), ops.size());
}

static void swing() {
  printf("\nSwing\n");
  reset();
  sixteenths(16);
  const double spt = SR * 60 / 120 / 96;       // samples a tick at 120 bpm
  for (float pct : {50.0f, 66.0f, 75.0f}) {
    eng.seqStop();
    eng.setParam(0, P_swing, real(P_swing, pct));
    settle();
    const int64_t t0 = now();
    eng.seqPlay(0, 0);
    run(t0 + (int64_t)(spt * 384 * 2) + 64);   // two bars
    double worst = 0;
    int n = 0;
    for (const Start &s : starts) {
      if (n >= 32) break;
      const int pair = n / 2;
      const double want = (pair * 48 + (n % 2 ? 48 * pct / 100 : 0)) * spt;
      const double off = (s.sample - t0) - want;
      if (fabs(off + 16) > fabs(worst)) worst = off + 16;     // a note starts with the block it falls in
      n++;
    }
    char what[80];
    snprintf(what, sizeof(what), "swing %.0f %%: every sixteenth of two bars where it should be", pct);
    check(what, n == 32 && fabs(worst) <= 33, "%d notes, worst %.0f samples", n, worst);
    Engine::SeqClock c;
    eng.seqClock(c);
    const double pos = c.pos / 4294967296.0 + c.loops * 384.0, total = c.total / 4294967296.0;
    snprintf(what, sizeof(what), "swing %.0f %%: the bar takes the same time", pct);
    // Mid-pair the position is behind the even count by design; the loop count shows there is no drift.
    check(what, c.loops == 2 && fabs(pos - total) < 12, "position %.3f after %.3f ticks", pos, total);
  }
  // Ten minutes at 66 %: the place in the pattern has not drifted against the even count of ticks.
  eng.setParam(0, P_swing, real(P_swing, 66));
  settle();
  eng.seqPlay(0, 0);
  const int64_t t0 = now();
  run(t0 + (int64_t)(spt * 384 * 300));
  Engine::SeqClock c;
  eng.seqClock(c);
  const double ticks = c.total / 4294967296.0, pos = c.pos / 4294967296.0;
  const double place = fmod(ticks, 384.0), pair = fmod(place, 48.0);
  const double want = place - pair + (pair < 48 * 0.66 ? pair * 24 / (48 * 0.66) : 24 + (pair - 48 * 0.66) * 24 / (48 * 0.34));
  check("swing 66 %: no drift in 10 minutes", fabs(pos - want) < 0.01, "at %.4f, should be %.4f", pos, want);
  // Recording's arithmetic: the same move, forwards and back.
  const uint64_t A = c.swing;
  const int64_t p0 = (int64_t)(100.3 * 4294967296.0), d = (int64_t)(57.7 * 4294967296.0);
  const int64_t there = Engine::swingMove(p0, d, A), back = Engine::swingMove(there, -d, A);
  check("swingMove: there and back is the same place", llabs(back - p0) < 4096 && A != 0, "%lld of 2^32 out", (long long)(back - p0));
  check("swingMove agrees with the sequencer", fabs(Engine::swingMove(0, (int64_t)c.total, A) / 4294967296.0 - (pos + c.loops * 384.0)) < 0.01);
  eng.seqStop();
}

static void signature() {
  printf("\nTime signature\n");
  reset();
  check("4/4 to start with", Song::BAR == 384 && Song::BEAT == 96);
  eng.song.setLength(1, 4);
  const int old = Song::BAR;
  check("3/4 is a change", Song::setBar(3, false) && Song::BAR == 288 && Song::BEAT == 96);
  eng.song.rebar(old);
  check("patterns keep their bars", eng.song.get(0).len == 288 && eng.song.get(1).len == 4 * 288,
        "%d and %d ticks", eng.song.get(0).len, eng.song.get(1).len);
  sixteenths(16);                              // four of them are past the 3/4 bar: not played
  settle();
  const double spt = SR * 60 / 120 / 96;
  const int64_t t0 = now();
  eng.seqPlay(0, 0);
  run(t0 + (int64_t)(spt * 288 * 2) + 64);
  Engine::SeqClock c;
  eng.seqClock(c);
  check("a 3/4 pattern loops after three beats", (starts.size() == 24 || starts.size() == 25) && c.loops == 2, "%d notes, %u loops", (int)starts.size(), c.loops);
  eng.seqStop();
  const int old2 = Song::BAR;
  Song::setBar(7, true);
  eng.song.rebar(old2);
  check("7/8: bar 336, beat 48", Song::BAR == 336 && Song::BEAT == 48 && eng.song.get(0).len == 336);
  const int old3 = Song::BAR;
  Song::setBar(16, false);
  eng.song.rebar(old3);
  check("16/4: 4 bars stay 4, and 64 bars would not fit", eng.song.get(1).len == 4 * 1536 && Song::maxBars() == 42 && !eng.song.setLength(1, 43));
  // The count-in is a bar of the signature, with a click on each of its beats.
  Song::setBar(5, false);
  eng.song.rebar(1536);
  settle();
  eng.setMetronome(true);
  eng.seqCountIn(1);
  eng.seqPlay(0, 0);
  run(now() + 2205);
  eng.seqClock(c);
  check("the count-in is one bar of 5/4", fabs(c.countEnd / 4294967296.0 - 480) < 0.2, "%.2f ticks", c.countEnd / 4294967296.0);
  eng.setMetronome(false);
  eng.seqStop();
  Song::setBar(4, false);
  eng.song.rebar(480);
}

// The gaps between the moments the output gets loud (a square LFO on the volume, or an echo).
// `share`: of the loudest moment's level.
static std::vector<int> rises(float share) {
  std::vector<float> env(heard.size());
  float e = 0, top = 0;
  for (size_t i = 0; i < heard.size(); i++) { e += (fabsf(heard[i]) - e) * 0.004f; env[i] = e; if (e > top) top = e; }
  std::vector<int> at;
  bool loud = false;
  for (size_t i = 0; i < env.size(); i++) {
    if (!loud && env[i] > top * share) { loud = true; at.push_back((int)i); }
    else if (loud && env[i] < top * share * 0.4f) loud = false;
  }
  return at;
}

static void sync() {
  printf("\nLFO and echo sync\n");
  reset();
  // A square LFO 1 switching the volume off and on, in sync: 1/4 at 120 bpm is twice a second.
  eng.setParam(0, P_o1Wave, 0);
  eng.setParam(0, P_o2Level, 0);
  eng.setParam(0, P_l1Wave, 3);
  eng.setParam(0, P_m1Src, 1);
  eng.setParam(0, P_m1Dst, 7);
  eng.setParam(0, P_m1Amt, 0.0f);              // -100 %: silent on the LFO's high half
  struct { int choice; float bpm; double seconds; } cases[] = {{7, 120, 0.5}, {7, 90, 60.0 / 90}, {10, 120, 0.25}, {8, 120, 1.0 / 3}, {9, 120, 0.375}, {3, 240, 1.0}};
  for (auto &k : cases) {
    eng.setParam(0, P_tempo, real(P_tempo, k.bpm));
    eng.setParam(0, P_l1Sync, k.choice);
    settle();
    eng.noteOn(0, 69, 127);
    run(now() + (int64_t)(SR * k.seconds * 8.5));
    eng.noteOff(0, 69);
    const std::vector<int> r = rises(0.5f);
    const double period = r.size() >= 3 ? (r.back() - r[1]) / (double)(r.size() - 2) : 0;
    char what[80];
    snprintf(what, sizeof(what), "LFO sync choice %d at %.0f bpm: once every %.3f s", k.choice, k.bpm, k.seconds);
    check(what, fabs(period / SR - k.seconds) < 0.002, "%.4f s, %d cycles", period / SR, (int)r.size());
  }
  // Sync off: the Rate knob again.
  eng.setParam(0, P_l1Sync, 0);
  eng.setParam(0, P_l1Rate, logf(4.0f / 0.05f) / logf(30.0f / 0.05f));
  settle();
  eng.noteOn(0, 69, 127);
  run(now() + 44100 * 2);
  eng.noteOff(0, 69);
  std::vector<int> r = rises(0.5f);
  check("sync off: the Rate knob's 4 Hz", r.size() >= 3 && fabs((r.back() - r[1]) / (double)(r.size() - 2) / SR - 0.25) < 0.002);

  // The echo: a short note, and its first repeat one note value later.
  reset();
  eng.setParam(0, P_o1Wave, 0);
  eng.setParam(0, P_attack, 0);
  eng.setParam(0, P_decay, 0);
  eng.setParam(0, P_sustain, 0);
  eng.setParam(0, P_release, 0);
  eng.setParam(0, P_echoSend, 1);
  eng.setParam(0, P_echoOn, 1);
  eng.setParam(0, P_fx1, 5);
  eng.setParam(0, P_echoFeedback, 0);
  struct { int choice; float bpm; double seconds; } echoes[] = {{10, 120, 0.25}, {7, 120, 0.5}, {9, 100, 0.45}, {7, 60, 1.0}, {3, 120, 2.0}, {2, 120, 2.0}};
  for (auto &k : echoes) {
    eng.setParam(0, P_tempo, real(P_tempo, k.bpm));
    eng.setParam(0, P_echoSync, k.choice);
    run(now() + (int64_t)(SR * 2.5));          // what is still in the line dies away
    starts.clear(); heard.clear();
    eng.noteOn(0, 81, 127);
    run(now() + 441);
    eng.noteOff(0, 81);
    run(now() + (int64_t)(SR * (k.seconds + 0.3)));
    r = rises(0.2f);
    char what[90];
    snprintf(what, sizeof(what), "echo sync choice %d at %.0f bpm: the repeat comes %.3f s later", k.choice, k.bpm, k.seconds);
    check(what, r.size() == 2 && fabs((r[1] - r[0]) / SR - k.seconds) < 0.003, "%d sounds, %.4f s", (int)r.size(), r.size() > 1 ? (r[1] - r[0]) / SR : 0);
  }
}

// A sample: `len` samples of a sine at `hz`, fading out towards the end unless `flat`.
static void sample(int slot, int len, float hz, bool flat = false) {
  int16_t *d = (int16_t *)engineBigAlloc(len * sizeof(int16_t));
  for (int i = 0; i < len; i++) d[i] = (int16_t)(20000 * sinf(2 * (float)M_PI * hz * i / 44100) * (flat ? 1.0f : 1.0f - (float)i / len));
  eng.setSample(slot, d, len, 44100);
}
static float rmsOf(size_t from, size_t to) {
  double s = 0;
  if (to > heard.size()) to = heard.size();
  for (size_t i = from; i < to; i++) s += heard[i] * heard[i];
  return to > from ? (float)sqrt(s / (to - from)) : 0;
}
// The loudest frequency in heard[from, from + n), by counting zero crossings.
static float pitchOf(size_t from, size_t n) {
  int crossings = 0;
  for (size_t i = from + 1; i < from + n && i < heard.size(); i++) if (heard[i - 1] < 0 && heard[i] >= 0) crossings++;
  return crossings * 44100.0f / n;
}

static void drumSynth() {
  printf("\nDrum synth\n");
  reset();
  eng.setParam(0, P_mode, MODE_DRUM);
  eng.setParam(0, P_filterType, FILTER_OFF);
  settle();
  auto hit = [&](int key, double seconds) { starts.clear(); heard.clear(); eng.noteOn(0, key, 110); eng.noteOff(0, key); run(now() + (int64_t)(SR * seconds)); };
  std::string silent, endless;
  for (int k = 0; k < Engine::DRUMS; k++) {
    hit(48 + k, 6);
    if (rmsOf(0, 2205) < 0.003f) silent += std::string(DRUM_NAMES[k]) + " ";
    if (eng.takeStats().voices) endless += std::string(DRUM_NAMES[k]) + " ";
  }
  check("every key plays a drum, with the key let go at once", silent.empty(), "%s", silent.c_str());
  check("every drum ends by itself", endless.empty(), "%s", endless.c_str());
  hit(36, 0.3);
  const float kick = rmsOf(0, 13230);
  hit(60, 0.3);
  check("the kick is the kick in any octave", fabs(rmsOf(0, 13230) / kick - 1) < 0.05f);
  run(now() + 5 * 44100);
  hit(36 + DRUM_OPEN, 0.05);
  eng.noteOn(0, 36 + DRUM_CLOSED, 110);
  run(now() + 2205);
  check("a closed hat cuts the open one off", eng.takeStats().voices == 1, "%d voices", eng.takeStats().voices);
  run(now() + 44100);
  Engine::DrumPad d = Engine::drumDefault();
  d.level = 0;
  eng.setDrum(0, 0, d);
  hit(36, 0.1);
  check("level 0: not played", rmsOf(0, heard.size()) < 0.0005f && !eng.takeStats().voices);
  d = Engine::drumDefault();
  d.kit = 2;                                   // the 909's kick in the 808 kit
  eng.setDrum(0, 0, d);
  hit(36, 0.3);
  const float other = rmsOf(0, 13230);
  eng.setDrum(0, 0, Engine::drumDefault());
  eng.setParam(0, P_drumKit, 1);
  run(now() + 44100);
  hit(36, 0.3);
  check("a drum out of another kit is that kit's", fabs(rmsOf(0, 13230) / other - 1) < 0.05f && fabs(other / kick - 1) > 0.05f, "%.3f %.3f %.3f", kick, other, rmsOf(0, 13230));
}

static void kit() {
  printf("\nDrum kit\n");
  reset();
  sample(0, 22050, 440, true);                 // half a second
  sample(1, 22050, 660, true);
  sample(2, 4410, 880);
  eng.setParam(0, P_mode, MODE_KIT);
  eng.setParam(0, P_filterType, FILTER_OFF);
  for (int ch = 0; ch < 2; ch++) { eng.setParam(ch, P_reverbSend, 0); eng.setParam(ch, P_echoSend, 0); }
  settle();
  const int base = 48;
  auto hit = [&](int key, double seconds, int vel = 127) {
    starts.clear(); heard.clear();
    eng.noteOn(0, key, vel);
    run(now() + (int64_t)(SR * seconds));
  };
  hit(base, 0.3);
  check("pad 1 plays slot 1", fabs(pitchOf(2205, 8820) - 440) < 6 && rmsOf(2205, 11025) > 0.02f, "%.0f Hz, level %.3f", pitchOf(2205, 8820), rmsOf(2205, 11025));
  const float full = rmsOf(2205, 11025);
  eng.noteOff(0, base);
  run(now() + 4410);
  check("letting the key go does not stop it", rmsOf(heard.size() - 2205, heard.size()) > full * 0.8f);
  run(now() + 22050);
  check("it ends with the sound", eng.takeStats().voices == 0 && rmsOf(heard.size() - 2205, heard.size()) < 0.001f);
  hit(base + 1, 0.2);
  check("pad 2 plays slot 2", fabs(pitchOf(2205, 4410) - 660) < 15, "%.0f Hz", pitchOf(2205, 4410));
  run(now() + 22050);
  hit(base + 5, 0.2);
  check("a pad whose slot is empty plays nothing", rmsOf(0, heard.size()) < 0.0005f && eng.takeStats().voices == 0);
  hit(base - 1, 0.2);
  hit(base + 16, 0.2);
  check("keys outside the pads play nothing", rmsOf(0, heard.size()) < 0.0005f);
  // Tuning: an octave up is twice the pitch and half the time.
  Engine::KitPad k = Engine::kitDefault(0);
  k.tune = 12;
  eng.setKitPad(0, 0, k);
  hit(base, 0.2);
  check("tune +12: an octave up", fabs(pitchOf(2205, 4410) - 880) < 12, "%.0f Hz", pitchOf(2205, 4410));
  run(now() + 22050);
  check("and over in half the time", eng.takeStats().voices == 0);
  // Level.
  k = Engine::kitDefault(0);
  k.level = 50;
  eng.setKitPad(0, 0, k);
  hit(base, 0.3);
  check("level 50 %: a quarter of the size", fabs(rmsOf(2205, 11025) / full - 0.25f) < 0.02f, "%.3f of full", rmsOf(2205, 11025) / full);
  run(now() + 22050);
  // Decay: at 64 the sound has fallen 60 dB in about 0.2 s.
  k = Engine::kitDefault(0);
  k.decay = 64;
  eng.setKitPad(0, 0, k);
  hit(base, 0.5);
  const float early = rmsOf(441, 1323), late = rmsOf(8820, 9702);
  const double fall = 0.01 * pow(400.0, 63.0 / 126);
  check("decay: fades at the pad's rate", fabs(20 * log10(late / early) - (-60 * 0.19 / fall)) < 6, "%.1f dB in 0.19 s (60 dB takes %.2f s)", 20 * log10(late / early), fall);
  check("and the voice ends once it has faded", eng.takeStats().voices == 0);
  // Choke groups.
  Engine::KitPad a = Engine::kitDefault(0), b = Engine::kitDefault(1);
  a.choke = b.choke = 2;
  eng.setKitPad(0, 0, a);
  eng.setKitPad(0, 1, b);
  hit(base, 0.1);
  eng.noteOn(0, base + 1, 127);
  run(now() + 4410);
  check("a pad silences its choke group", eng.takeStats().voices == 1 && fabs(pitchOf(heard.size() - 2205, 2205) - 660) < 20, "%d voices, %.0f Hz", eng.takeStats().voices, pitchOf(heard.size() - 2205, 2205));
  run(now() + 22050);
  eng.setKitPad(0, 1, Engine::kitDefault(1));
  hit(base, 0.1);
  eng.noteOn(0, base + 1, 127);
  run(now() + 4410);
  check("pads of different groups sound together", eng.takeStats().voices == 2);
  run(now() + 22050);
  // The same pad again starts afresh and does not pile up.
  hit(base, 0.05);
  for (int i = 0; i < 5; i++) { eng.noteOn(0, base, 127); run(now() + 2205); }
  check("hitting a pad again replaces the hit before", eng.takeStats().voices == 1, "%d voices", eng.takeStats().voices);
  run(now() + 22050);
  // First key.
  eng.setParam(0, P_kitKey, real(P_kitKey, 36));
  settle();
  hit(36, 0.2);
  check("First key moves the pads", fabs(pitchOf(2205, 4410) - 440) < 15);
  run(now() + 22050);
  // The sequencer plays pads; a short note still plays the whole sound.
  eng.setParam(0, P_kitKey, real(P_kitKey, 48));
  const Song::Op op{1, {0, 6, 0, (uint8_t)(base + 2), 100, 0, 0, 0}};
  eng.song.edit(0, &op, 1);
  settle();
  eng.seqPlay(0, 0);
  run(now() + 3000);
  check("a pattern's short note plays the whole drum", rmsOf(2205, 2900) > 0.005f, "level %.4f", rmsOf(2205, 2900));
  eng.seqStop();
  // Another channel in Sampler mode is not changed by any of this.
  eng.setParam(1, P_mode, MODE_SAMPLER);
  eng.setParam(1, P_filterType, FILTER_OFF);
  eng.setParam(1, P_smpRoot, real(P_smpRoot, 69));
  settle();
  starts.clear(); heard.clear();
  eng.noteOn(1, 69, 127);
  run(now() + 8820);
  check("Sampler mode still plays by the key", fabs(pitchOf(2205, 4410) - 440) < 15);
  eng.noteOff(1, 69);
  for (int s = 0; s < 3; s++) eng.setSample(s, nullptr, 0, 0);
}

// A clock at `bpm` with `jitter` microseconds of scatter, into the follower, with an engine that
// plays at the tempo it is told.
static void clockIn() {
  printf("\nMIDI clock\n");
  reset();
  ClockIn in;
  uint32_t rnd = 7;
  auto jitter = [&](int us) { rnd = rnd * 1664525u + 1013904223u; return us ? (int)(rnd >> 16) % (2 * us + 1) - us : 0; };
  double t = 1e6;                              // the clock's time, microseconds
  double heardTicks = -1;                      // the transport: ticks played, or -1
  double tempo = 120;                          // what the transport plays at
  int64_t last = 0;
  auto tick = [&](double bpm, int scatter) {
    const double dt = 60e6 / bpm / 24;
    t += dt;
    if (heardTicks >= 0) heardTicks += tempo * 96 / 60e6 * dt;
    last = (int64_t)t + jitter(scatter);
    if (in.first() && heardTicks < 0) heardTicks = 0;
    const int milli = in.tick(last, heardTicks);
    if (in.first() && heardTicks < 0) heardTicks = 0;      // play starts on the first tick after Start
    if (milli) tempo = milli / 1000.0;
    return milli;
  };
  int got = 0;
  for (int i = 0; i < 96; i++) got = tick(127.3, 0);
  check("a steady clock: its tempo", abs(got - 127300) < 30, "%.3f bpm", got / 1000.0);
  for (int i = 0; i < 200; i++) got = tick(127.3, 1500);
  check("with 1.5 ms of scatter: within half a bpm", abs(in.measured() - 127300) < 500, "%.3f bpm", in.measured() / 1000.0);
  for (int i = 0; i < 120; i++) got = tick(90, 0);
  check("a new tempo is followed within five beats", abs(got - 90000) < 100, "%.3f bpm", got / 1000.0);
  // Start: the transport starts on the next tick and stays on the clock's place.
  in.start();
  double worst = 0;
  int song = 0;
  for (int i = 0; i < 24 * 64; i++) {
    tick(i < 24 * 32 ? 133 : 140, 1000);
    song++;
    if (i > 24 * 8) worst = fmax(worst, fabs((song - 1) * 4.0 - heardTicks));
  }
  check("started by the clock: the place stays within a 32nd of the clock's", in.following() && worst < 12, "worst %.2f ticks over 64 beats, a tempo change half way", worst);
  // The transport starts late (half a beat): caught up.
  in.start();
  heardTicks = -1;
  song = 0;
  for (int i = 0; i < 24 * 24; i++) {
    tick(120, 500);
    song++;
    if (i == 12) heardTicks = 0;               // (the tick above set it to 0 already; put it back half a beat late)
    if (i < 12) heardTicks = -1;
  }
  check("a transport that started late catches up", fabs((song - 1) * 4.0 - heardTicks) < 3, "%.2f ticks apart after 24 beats", (song - 1) * 4.0 - heardTicks);
  check("no tick for half a second: lost", !in.lost(last + 400000) && in.lost(last + 600000));
  in.stop();
  check("Stop lets go of the place", !in.following());

  // The engine at the clock's tempo: 133.333 bpm plays 133.333 beats a minute.
  eng.setClockTempo(133333);
  settle();
  eng.seqPlay(0, 0);
  const int64_t t0 = now();
  run(t0 + 44100 * 30);
  Engine::SeqClock c;
  eng.seqClock(c);
  const double beats = c.total / 4294967296.0 / 96, want = 133.333 / 60 * (now() - t0 - 32) / SR;
  check("the engine plays at the clock's tempo", fabs(beats - want) < 0.01 && fabs(eng.tempoNow() - 133.333f) < 0.001f, "%.4f beats, should be %.4f", beats, want);
  eng.setClockTempo(0);
  run(now() + 64);
  check("and at its own again when the clock goes", fabs(eng.tempoNow() - 120) < 0.001f);
  eng.seqStop();
}

// The displays' copy of the mix (Engine::setMixTap) does not follow the volume: lights with no sound.
static void mixTap() {
  printf("\nThe displays' copy of the mix\n");
  static int16_t tap[8192];
  eng.setMixTap(tap, 8192);
  int peaks[2];
  for (int k = 0; k < 2; k++) {
    reset();
    if (k) eng.setParam(0, P_volume, 0);
    run(now() + 4410);
    heard.clear();
    eng.tapMix(true);
    eng.noteOn(0, 57, 100);
    run(now() + 8192);
    eng.tapMix(false);
    eng.noteOff(0, 57);
    peaks[k] = 0;
    for (int16_t v : tap) if (abs(v) > peaks[k]) peaks[k] = abs(v);
    float out = 0;
    for (float v : heard) out = fmaxf(out, fabsf(v));
    if (k) check("volume 0 is silent", out == 0, "peak %.5f", out);
    else check("at the default volume it is as loud as the output", fabsf(out - peaks[0] / 32767.0f) < 0.1f * out, "%.3f and %.3f", out, peaks[0] / 32767.0f);
  }
  check("at volume 0 it still has the sound", peaks[0] > 300 && peaks[1] > peaks[0] / 2,   // the oscillators start elsewhere each time
        "%d and %d", peaks[0], peaks[1]);
}

int main(int argc, char **argv) {
  eng.init(SR);
  const char *only = argc > 1 ? argv[1] : "";
  if (!*only || !strcmp(only, "swing")) swing();
  if (!*only || !strcmp(only, "signature")) signature();
  if (!*only || !strcmp(only, "sync")) sync();
  if (!*only || !strcmp(only, "kit")) kit();
  if (!*only || !strcmp(only, "clock")) clockIn();
  if (!*only || !strcmp(only, "tap")) mixTap();
  printf("\n%s\n", failures ? "FAILED" : "all ok");
  return failures ? 1 : 0;
}
