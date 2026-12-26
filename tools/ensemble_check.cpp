// PC checks of ensemble mode (src/engine/ensemble.h): two engines, the host's and the guest's, each with a clock of
// its own, and between them a network that loses, delays and doubles messages.
// Built and run by python3 tools/build.py enscheck; prints "  ok" / "  FAIL" lines.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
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
#include "../src/engine/ensemble.cpp"

static int failures = 0;
static void check(const char *what, bool ok, const char *fmt = "", ...) {
  char detail[200] = "";
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(detail, sizeof detail, fmt, ap);
  va_end(ap);
  printf("  %s  %s%s%s%s\n", ok ? "ok  " : "FAIL", what, *detail ? "  (" : "", detail, *detail ? ")" : "");
  if (!ok) failures++;
}

struct Start { int64_t us; uint8_t ch, key; };          // us: true time
struct Synth {
  Engine e;
  int64_t boot;                                         // its microseconds are the true ones plus this
  double rate;                                          // of its samples, against true time
  int64_t startUs;                                      // true time of its sample 0
  uint32_t seen = 0;
  std::vector<Start> starts;
  double loud = 0;
  int64_t trueOf(int64_t sample) const { return startUs + (int64_t)(sample * 1e6 / rate); }
  ensemble::Clock clock(int64_t t) const { return {t + boot, (int64_t)((t - startUs) * rate / 1e6), 44100}; }
  void renderTo(int64_t t) {                            // 12 ms ahead of what is heard, as on the board
    int16_t buf[Engine::BLOCK * 2];
    while (trueOf(e.samplesRendered()) < t + 12000) {
      const int64_t at = trueOf(e.samplesRendered());
      e.render(buf, Engine::BLOCK);
      for (int16_t x : buf) loud += abs(x);
      for (; seen != e.noteCount(); seen++) starts.push_back({at, e.note(seen).ch, e.note(seen).key});
    }
  }
  int held(int ch) { return (int)e.takeStats().voices; }
};
static Synth HS, GS;
static ensemble::Host host;
static ensemble::Guest guest;
struct Mail { int64_t at; bool toGuest; std::vector<uint8_t> m; };
static std::vector<Mail> net;
static int64_t T = 0;
static double lose = 0, doubled = 0;
static int delayTo = 2000, jitterTo = 3000, delayBack = 5000, jitterBack = 5000;
static bool cut = false;
static uint32_t bytes = 0;
static double rnd() { return rand() / (RAND_MAX + 1.0); }
static void post(bool toGuest, const uint8_t *m, size_t n) {
  bytes += n;
  for (int k = 0; k < (rnd() < doubled ? 2 : 1); k++)
    if (!cut && rnd() >= lose)
      net.push_back({T + (int64_t)(toGuest ? delayTo + rnd() * jitterTo : delayBack + rnd() * jitterBack), toGuest, {m, m + n}});
}
static void run(double seconds) {
  uint8_t m[ensemble::MOST];
  for (const int64_t end = T + (int64_t)(seconds * 1e6); T < end; T += 1000) {
    for (size_t i = 0; i < net.size();) {
      if (net[i].at > T) { i++; continue; }
      const Mail x = net[i];
      net.erase(net.begin() + i);
      if (x.toGuest) guest.hear(x.m.data(), x.m.size(), GS.clock(T));
      else host.hear(x.m.data(), x.m.size(), T + HS.boot, rand() | 1);
    }
    if (T % 5000 == 0) {
      host.work(T + HS.boot, HS.clock(T));
      if (const size_t n = host.send(m, T + HS.boot)) post(true, m, n);
      guest.work(T + GS.boot);
      if (const size_t n = guest.send(m, T + GS.boot)) post(false, m, n);
    }
    HS.renderTo(T);
    GS.renderTo(T);
  }
}
static void clear() { HS.starts.clear(); GS.starts.clear(); HS.loud = GS.loud = 0; }
static void notes(Engine &e, int pattern, std::vector<SeqNote> n) { std::vector<Song::Op> ops; for (auto &x : n) ops.push_back({true, x}); e.song.edit(pattern, ops.data(), (int)ops.size()); }

// The host's channel 1 and the guest's channel 2 have the same notes: how far apart they are heard.
static void compare(const char *what, int least, double most) {
  std::vector<int64_t> a, b;
  for (auto &s : HS.starts) if (s.ch == 0) a.push_back(s.us);
  for (auto &s : GS.starts) if (s.ch == 1) b.push_back(s.us);
  double worst = 0;
  size_t n = a.size() < b.size() ? a.size() : b.size();
  for (size_t i = 0; i < n; i++) worst = fmax(worst, fabs((double)(b[i] - a[i])) / 1000);
  check(what, a.size() == b.size() && (int)n >= least && worst <= most, "%d and %d notes, at most %.1f ms apart", (int)a.size(), (int)b.size(), worst);
}

int main() {
  srand(3);
  HS.boot = 5000000; HS.rate = 44100 * 1.00002; HS.startUs = 0;
  GS.boot = 4294960000ll; GS.rate = 44100 * 0.99998; GS.startUs = 300;   // its 32-bit microseconds come round right away
  HS.e.init(44100); GS.e.init(44100);
  host.init(HS.e); guest.init(GS.e, 77);
  std::vector<SeqNote> p;
  for (int i = 0; i < 16; i++) for (int ch = 0; ch < 2; ch++) p.push_back({(uint16_t)(i * 24), 20, (uint8_t)ch, (uint8_t)(48 + i), 100, 0, 0, 0});
  notes(HS.e, 0, p);

  printf("Joining\n");
  GS.e.setParam(1, P_cutoff, 0.123f);
  GS.e.setParam(0, P_volume, 0.9f);
  HS.e.setParam(1, P_cutoff, 0.777f);
  HS.e.setParam(0, P_volume, 0.4f);
  HS.e.setParam(1, P_ensCh, 1);
  run(1);
  check("off: nothing is sent", bytes == 0);
  host.on(true, 1); guest.on(true);
  run(2);
  check("the guest is there and has channel 2", host.guest() && guest.host() && host.channels() == 2, "channels %d", host.channels());
  bool same = true;
  for (int id = 0; id < PARAM_COUNT; id++)
    if (ensemble::shared(id) && PARAM_INFO[id].scope != PS_GLOBAL) same &= GS.e.getParam(1, id) == HS.e.getParam(1, id);
  check("its channel sounds as the host's", same && GS.e.getParam(1, P_cutoff) == 0.777f && fabsf(GS.e.getParam(0, P_volume) - 0.4f) < 1e-6);
  check("its own switches stay", GS.e.getParam(0, P_linkOn) == 1);
  check("silent so far", HS.loud == 0 && GS.loud == 0);

  printf("Playing\n");
  clear();
  HS.e.seqPlay(0);
  run(8.2);
  compare("a pattern, in time", 64, 6);
  bool split = true;
  for (auto &s : GS.starts) split &= s.ch == 1;
  check("the guest plays only its channel", split && GS.loud > 0);
  HS.e.setParam(0, P_mute, 1);
  run(0.5); HS.loud = 0; run(1);
  check("the host does not sound it", HS.loud < 1000 * 44, "%.0f", HS.loud);
  HS.e.setParam(0, P_mute, 0);
  bytes = 0; run(1);
  printf("        %u bytes a second\n", bytes);

  printf("A bad network: 10%% lost, up to 15 ms late, some twice, answers up to 300 ms late\n");
  lose = 0.1; doubled = 0.05; jitterTo = 15000; delayBack = 50000; jitterBack = 250000;
  HS.e.seqStop(); run(1); clear();
  guest.late = 0;
  HS.e.seqPlay(0);
  run(20.2);
  compare("a pattern", 150, 25);
  check("hardly any late", guest.late <= 3, "%u of %d", guest.late, (int)GS.starts.size());
  HS.e.seqStop();
  run(2);
  check("nothing hangs", GS.e.takeStats().voices == 0 && GS.e.quiet());
  lose = doubled = 0; jitterTo = 3000; delayBack = 5000; jitterBack = 5000;

  printf("Tempo, swing, loops\n");
  HS.e.setParam(0, P_swing, 0.6f);
  clear(); HS.e.seqPlay(0); run(4);
  HS.e.setParam(0, P_tempo, 0.7f); run(3);
  HS.e.setParam(0, P_tempo, 0.2f); run(3);
  HS.e.seqStop(); run(1);
  compare("through jumps of the tempo, with swing (what was sent before one is off by up to the lead)", 60, 50);
  HS.e.seqPlay(0); run(2); HS.e.setParam(0, P_tempo, 0.7f); run(0.3); HS.starts.clear(); GS.starts.clear(); run(3);
  compare("in time again after a jump", 30, 6);
  HS.e.seqStop(); run(1);
  HS.e.setParam(0, P_swing, 0); HS.e.setParam(0, P_tempo, PARAM_INFO[P_tempo].def);
  run(0.5); clear(); HS.e.seqPlay(0); run(1.97);           // one has gone round, the other not yet
  HS.e.setLoop(0, 96, 192); run(2.1);
  HS.e.setLoop(0, 0, 0); run(1.43); HS.e.setLoop(0, 0, 96); run(2);
  const size_t nh = HS.starts.size(), ng = GS.starts.size();
  std::vector<Start> h1;
  for (auto &s : HS.starts) if (s.ch == 0) h1.push_back(s);
  int near = 0;
  for (size_t i = 0; i < 8; i++) near += llabs(h1[h1.size() - 1 - i].us - GS.starts[ng - 1 - i].us) < 6000 && h1[h1.size() - 1 - i].key == GS.starts[ng - 1 - i].key;
  check("together again after loop changes", near == 8, "%d of 8; %d and %d", near, (int)nh, (int)ng);
  HS.e.setLoop(0, 0, 0); HS.e.seqStop(); run(1);
  clear(); HS.e.seqCountIn(1); HS.e.seqPlay(0); run(4.2);
  compare("after a count-in", 16, 6);
  HS.e.seqStop(); run(1);

  printf("Keys and settings\n");
  clear();
  HS.e.noteOn(1, 60, 100); HS.e.setBend(1, 1); run(0.3);
  check("a key played live", GS.starts.size() == 1 && GS.starts[0].key == 60 && GS.starts[0].us - HS.starts[0].us < 20000,
        "%.1f ms after", GS.starts.empty() ? -1 : (GS.starts[0].us - HS.starts[0].us) / 1000.0);
  check("the wheel", fabsf(GS.e.bend(1) - 1) < 0.01f);
  HS.e.noteOff(1, 60); HS.e.setBend(1, 0); run(2);
  check("and it ends", GS.e.takeStats().voices == 0 && GS.e.quiet());
  HS.e.setParam(2, P_solo, 1); run(0.2);
  check("a solo here is a mute there", GS.e.getParam(1, P_mute) == 1);
  HS.e.setParam(2, P_solo, 0);
  HS.e.setParam(1, P_mode, MODE_KIT); run(0.3);
  check("a drum kit comes back to the host", host.channels() == 0);
  HS.e.setParam(1, P_mode, MODE_FM); run(0.5);
  check("another sound goes again", host.channels() == 2 && GS.e.getParam(1, P_mode) == MODE_FM);
  HS.e.setParam(3, P_ensCh, 1); HS.e.setParam(3, P_cutoff, 0.31f); run(0.5);
  check("a second channel", host.channels() == 10 && GS.e.getParam(3, P_cutoff) == 0.31f);
  HS.e.seqPlay(0); run(1); HS.e.setParam(3, P_ensCh, 0); HS.e.setParam(1, P_ensCh, 0); run(0.5); clear(); run(1);
  bool both = false;
  for (auto &s : HS.starts) both |= s.ch == 1;
  check("taken back while playing", host.channels() == 0 && GS.starts.empty() && both);
  HS.e.setParam(1, P_ensCh, 1); run(1);

  printf("Parting\n");
  cut = true; run(3);
  check("the network goes: each on its own", !host.guest() && !guest.host() && host.channels() == 0);
  check("the guest has its own sound back", GS.e.getParam(1, P_cutoff) == 0.123f && GS.e.getParam(0, P_volume) == 0.9f);
  run(1); GS.loud = 0; run(0.5);
  check("and is silent", GS.loud == 0);
  cut = false; run(3);
  check("the network comes back", host.guest() && guest.host() && host.channels() == 2);
  guest.on(false); run(0.3);
  check("the guest switched off: at once", !host.guest() && GS.e.getParam(1, P_cutoff) == 0.123f);
  guest.on(true); run(2.5);
  check("and on", host.channels() == 2);
  host.on(false, 0); run(0.3);
  check("the host switched off: at once", !guest.host() && host.channels() == 0);
  host.on(true, 0); run(2.5);
  check("and on", host.channels() == 2);
  host = ensemble::Host(); host.init(HS.e); host.on(true, 0); run(3.5);
  check("the host started again", host.guest() && guest.host() && host.channels() == 2);

  printf("Anything at all from the network\n");
  uint8_t m[ensemble::MOST];
  for (int k = 0; k < 200000; k++) {
    size_t n = rand() % 200;
    for (size_t i = 0; i < n; i++) m[i] = rand();
    m[0] = 'E'; m[1] = 'N'; m[2] = 1; m[3] = 1 + rand() % 3;
    if (rnd() < 0.5) { n = 20 + 12 * (rand() % 8); const uint32_t c = (n - 20) / 12, z = 0; m[3] = 2; memcpy(m + 16, &c, 4); if (rnd() < 0.5) memcpy(m + 12, &z, 4); }
    guest.hear(m, n, GS.clock(T));
    host.hear(m, n, T + HS.boot, 5);
    if (k % 500 == 0) GS.renderTo(T += 1000);
  }
  check("no crash", true);
  printf(failures ? "\n%d FAILED\n" : "\nall ok\n", failures);
  return failures != 0;
}
