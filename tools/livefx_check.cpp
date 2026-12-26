// Checks Live FX (src/engine/livefx.cpp) on the PC: python3 tools/build.py fxcheck
// The sound that goes in is noise that never repeats, so what comes out tells where in time it was taken from.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <chrono>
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

static const int SR = 44100, B = 32;
static const float SPT = SR * 60.0f / 120 / 96;   // samples to a tick at 120 bpm
static int failures;
static void check(const char *what, bool ok, double got = 0) {
  printf("  %s  %s  (%.4g)\n", ok ? "ok  " : "FAIL", what, got);
  if (!ok) failures++;
}
struct Bench {
  LiveFx &fx = *new LiveFx;
  std::vector<float> in, out;
  uint64_t loop = 0, pos = 0;                    // loop: a pattern's length
  uint64_t inc = (uint64_t)(B / SPT * 4294967296.0);
  enum { NOISE, SINE, LOUD } kind = NOISE;
  Bench(bool arm = true) { fx.begin(SR); fx.setQuantize(24); fx.arm(arm); }
  void run(float ticks) {
    for (int n = (int)lround(ticks * SPT / B); n-- > 0;) {
      float l[B], r[B];
      for (int i = 0; i < B; i++) {
        const size_t t = in.size();
        const float v = kind == SINE ? 0.5f * sinf(6.2831853f * 441 * t / SR) : (rand() / (float)RAND_MAX - 0.5f) * (kind == LOUD ? 6 : 1);
        in.push_back(l[i] = r[i] = v);
      }
      fx.clock(loop ? pos % loop : pos, pos, inc, true);
      if (fx.targetNow() != -2) fx.process(l, r);
      pos += inc;
      out.insert(out.end(), l, l + B);
    }
  }
  size_t at(float ticks) const { return (size_t)(ticks * SPT); }
  double level(float from, float to) const { double s = 0; size_t a = at(from), b = std::min(at(to), out.size()); for (size_t i = a; i < b; i++) s += out[i] * out[i]; return sqrt(s / (b - a)); }
  // How alike the output is, 400 samples from tick `a`, and the input from tick `b` (dir -1: backwards), the best within 100 samples (and
  // the 128 that a batch takes).
  double like(float a, float b, int dir = 1) const {
    double best = -1;
    for (int off = -230; off <= 230; off++) {
      double xy = 0, xx = 0, yy = 0;
      for (int i = 0; i < 400; i++) { const double x = out[at(a) + i], y = in[at(b) + off + dir * i]; xy += x * y; xx += x * x; yy += y * y; }
      best = std::max(best, xy / sqrt(xx * yy + 1e-12));
    }
    return best;
  }
  double jump(float from, float to) const { double m = 0; for (size_t i = at(from) + 1; i < std::min(at(to), out.size()); i++) m = std::max(m, (double)fabsf(out[i] - out[i - 1])); return m; }
};
#define BIT(f) (1u << LiveFx::f)

int main() {
  puts("Nothing held");
  { Bench b; b.run(200); double d = 0; for (size_t i = 0; i < b.in.size(); i++) d = std::max(d, (double)fabsf(b.in[i] - b.out[i])); check("the sound is untouched", d == 0, d); }
  { Bench b(false); b.run(50); check("not armed: asleep", b.fx.targetNow() == -2); }

  puts("On the beat");
  { Bench b; b.run(106); b.fx.hold(BIT(DROP)); b.run(12); check("pressed 10 ticks after a line: waits", b.level(108, 116) > 0.2, b.level(108, 116));
    b.run(24); check("starts on the next line", b.level(122, 140) < 1e-3, b.level(122, 140));
    b.run(12); b.fx.hold(0); b.run(60); check("let go: stops on the next line", b.level(156, 166) < 1e-3 && b.level(171, 200) > 0.2, b.level(171, 200)); }
  { Bench b; b.run(99); b.fx.hold(BIT(DROP)); b.run(20); check("pressed 3 ticks late: at once", b.level(101, 117) < 1e-3, b.level(101, 117)); }
  { Bench b; b.run(106); b.fx.hold(BIT(DROP)); b.run(1); b.fx.hold(0); b.run(80); check("a quick tap plays one step", b.level(122, 142) < 1e-3 && b.level(147, 180) > 0.2, b.level(122, 142)); }
  { Bench b; b.fx.setQuantize(0); b.run(106); b.fx.hold(BIT(DROP)); b.run(10); check("quantize off: at once", b.level(108, 115) < 1e-3, b.level(108, 115)); }

  puts("From memory");
  { Bench b; b.fx.set(LiveFx::REPEAT, 3, 100); b.run(189); b.fx.hold(BIT(REPEAT)); b.run(200);
    check("repeat 1/8: the second time is the first", b.like(192 + 48 + 10, 192 + 10) > 0.99, b.like(250, 202));
    check("and the fourth", b.like(192 + 144 + 20, 192 + 20) > 0.99, b.like(356, 212)); }
  { Bench b; b.fx.set(LiveFx::REPEAT, 3, 100); b.run(195); b.fx.hold(BIT(REPEAT)); b.run(100); check("pressed late: still from the line", b.like(192 + 48 + 5, 192 + 5) > 0.99, b.like(245, 197)); }
  { Bench b; b.run(190); b.fx.hold(BIT(REVERSE)); b.run(200); check("reverse 1/4: the beat before, backwards", b.like(202, 182, -1) > 0.98, b.like(202, 182, -1));
    check("and the next", b.like(192 + 96 + 30, 192 + 96 - 30, -1) > 0.98, b.like(318, 258, -1)); }
  { Bench b; b.kind = Bench::SINE; b.run(190); b.fx.hold(BIT(HALF)); b.run(180); int z = 0; for (size_t i = b.at(210); i < b.at(270); i++) z += b.out[i - 1] < 0 && b.out[i] >= 0;
    const double hz = z / (60 * SPT / SR); check("half speed: an octave down", fabs(hz - 220.5) < 8, hz); check("no clicks", b.jump(100, 360) < 0.05, b.jump(100, 360)); }
  { Bench b; b.kind = Bench::SINE; b.run(190); b.fx.hold(BIT(TAPE)); b.run(140); check("tape stop: silent after its beat", b.level(292, 320) < 1e-3, b.level(292, 320));
    b.fx.hold(0); b.run(60); check("and back", b.level(342, 380) > 0.3, b.level(342, 380)); check("no clicks", b.jump(100, 380) < 0.05, b.jump(100, 380)); }
  { Bench b; b.run(190); b.fx.hold(BIT(REPEAT) | BIT(REVERSE)); b.run(200); check("repeat and reverse: the eighth before, backwards", b.like(260, 172, -1) > 0.98, b.like(260, 172, -1)); }
  { Bench b(false); b.run(190); b.fx.hold(BIT(REVERSE)); b.run(100); b.fx.hold(0); b.run(60); check("not armed before: silence, not old sound", b.level(196, 212) < 1e-3, b.level(196, 212)); check("asleep again", b.fx.targetNow() == -2); }

  puts("Tone and level");
  for (int up = 0; up < 2; up++) { Bench b; b.kind = Bench::SINE; b.run(96); b.fx.hold(up ? BIT(UP) : BIT(DOWN)); b.run(200); int z = 0; for (size_t i = b.at(120); i < b.at(280); i++) z += b.out[i - 1] < 0 && b.out[i] >= 0;
    const double hz = z / (160 * SPT / SR); check(up ? "pitch up: an octave" : "pitch down: an octave", fabs(hz / (up ? 882 : 220.5) - 1) < 0.05, hz); }
  { Bench b; b.run(96); b.fx.hold(BIT(FILTER)); b.run(200); check("filter: darker", b.level(200, 290) < 0.2 * b.level(10, 90), b.level(200, 290)); b.fx.hold(0); b.run(100); check("and back", b.like(380, 380) > 0.999, b.like(380, 380)); }
  { Bench b; b.kind = Bench::SINE; b.fx.set(LiveFx::CHOP, 4, 100); b.run(96); b.fx.hold(BIT(CHOP)); b.run(96); check("chop 1/16: the first half sounds", b.level(121, 130) > 0.3, b.level(121, 130)); check("the second half does not", b.level(134, 143) < 1e-3, b.level(134, 143)); check("no clicks", b.jump(90, 190) < 0.06, b.jump(90, 190)); }
  { Bench b; b.fx.setDj(-60, 20); b.run(300); check("DJ filter stays", b.level(200, 290) < 0.1, b.level(200, 290)); b.fx.setDj(0, 20); b.run(300); check("and off", b.like(550, 550) > 0.999, b.like(550, 550)); }

  { Bench a, b; a.kind = b.kind = Bench::SINE; b.loop = 384ull << 32; for (Bench *x : {&a, &b}) { x->fx.set(LiveFx::PHASER, 0, 100); x->run(96); x->fx.hold(BIT(PHASER)); x->run(1500); }
    double d = 0; for (size_t i = 0; i < a.out.size(); i++) d = std::max(d, (double)fabsf(a.out[i] - b.out[i])); check("a sweep of 4 bars goes on over a pattern of one", d < 0.01, d); }

  puts("What rings on");
  { Bench b; b.run(96); b.fx.hold(BIT(ECHO)); b.run(24); b.fx.hold(0); b.run(72); check("echo 1/8 dotted", b.out.size() && b.level(172, 188) > 0.3, b.level(172, 188)); }
  for (int fx : {LiveFx::ECHO, LiveFx::REVERB}) {
    Bench b(false); b.kind = Bench::LOUD; b.fx.set(fx, 10, 100); b.fx.hold(1u << fx); b.run(4000);
    const double top = b.level(3000, 4000);
    b.fx.hold(0); b.run(24); const size_t from = b.out.size();
    double peak = 0;
    for (int i = 0; i < 400 && b.fx.targetNow() != -2; i++) b.run(96);
    for (size_t i = from; i < b.out.size(); i++) peak = std::max(peak, (double)fabsf(b.out[i]));
    check(fx == LiveFx::ECHO ? "echo at its most, long and loud: stays bounded" : "reverb at its most: stays bounded", top < 12 && peak < 60, top);
    check("and falls asleep", b.fx.targetNow() == -2, b.out.size() / (double)SR);
  }

  puts("Everything at once");
  { srand(3); Bench b; b.kind = Bench::SINE; bool finite = true; double top = 0;
    for (int i = 0; i < 1500; i++) {
      for (int fx = 0; fx < LiveFx::COUNT; fx++) if (rand() % 4 == 0) b.fx.set(fx, rand() % (LiveFx::INFO[fx].most + 1), rand() % 101);
      b.fx.hold(rand() & rand() & 0xFFFF); b.fx.setDj(rand() % 3 ? 0 : rand() % 201 - 100, rand() % 101);
      static const int Q[] = {0, 12, 24, 48, 96, 384}; b.fx.setQuantize(Q[rand() % 6]);
      if (rand() % 20 == 0) b.fx.setTarget(rand() % 9 - 1);
      if (rand() % 50 == 0) b.pos = 0;
      if (rand() % 50 == 0) b.inc = (uint64_t)(B / SPT * 4294967296.0 * (0.33 + rand() % 100 * 0.02));
      b.run(rand() % 60 + 1);
    }
    for (float v : b.out) { finite &= std::isfinite(v); top = std::max(top, (double)fabsf(v)); }
    check("1500 random presses: finite and bounded", finite && top < 40, top); }
  { Bench b; b.run(96); b.fx.hold(0xFFFF); const auto t0 = std::chrono::steady_clock::now(); b.run(9600);
    printf("  all 16 at once: %.2f%% of real time on this PC\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (9600 * SPT / SR) * 100); }

  { Bench b; b.run(96); b.fx.hold(BIT(CHOP) | BIT(REVERB)); b.run(48); b.fx.hold(BIT(CHOP) | BIT(REVERB) | BIT(CRUSH)); b.run(48); b.fx.ease(); b.run(48);
    check("too much: the newest goes, the others stay", b.fx.running() == (BIT(CHOP) | BIT(REVERB)), b.fx.running());
    b.fx.hold(BIT(CHOP) | BIT(REVERB)); b.run(48); b.fx.hold(BIT(CHOP) | BIT(REVERB) | BIT(CRUSH)); b.run(48);
    check("pressed again, it is back", b.fx.running() >> LiveFx::CRUSH & 1, b.fx.running()); }

  puts("In the engine");
  { static Engine e; e.init(SR); e.fx.begin(SR); e.fx.setQuantize(0); int16_t o[64 * 2];
    auto level = [&](int chunks) { double s = 0; for (int i = 0; i < chunks; i++) { e.render(o, 64); for (int k = 0; k < 128; k++) s += (double)o[k] * o[k]; } return sqrt(s / chunks / 128); };
    e.noteOn(0, 60, 100); level(300);
    e.fx.hold(BIT(DROP)); level(100); check("drop on the mix, the reverb too", level(100) < 1, level(1));
    e.fx.hold(0); level(100); check("and back", level(200) > 300, level(200));
    e.fx.setTarget(0); e.fx.hold(BIT(DROP)); level(100); check("on channel 1", level(100) < 1, level(1));
    e.noteOn(1, 67, 100); level(100); check("the other plays on", level(200) > 300, level(200)); }
  printf(failures ? "%d FAILED\n" : "all good\n", failures);
  return failures != 0;
}
