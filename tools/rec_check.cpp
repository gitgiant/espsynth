// PC checks of recording (src/engine/rec.*) and the metronome: plays notes and knob moves into a
// Recorder at known samples while the engine renders, then looks at what ended up in the song.
// Built and run by tools/engine_check.py (section "record"); prints "  ok" / "  FAIL" lines.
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
#include "../src/engine/livefx.cpp"
#include "../src/engine/wav.cpp"
#include "../src/engine/rec.cpp"

static Engine eng;
static Recorder rec;
static int failures = 0;
static const double SR = 44100, BPM = 120, SPT = SR * 60 / BPM / Song::TPQ;   // samples per tick

static void check(const char *what, bool ok, const char *fmt = "", ...) {
  char detail[200] = "";
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(detail, sizeof(detail), fmt, ap);
  va_end(ap);
  printf("  %s  %s%s%s%s\n", ok ? "ok  " : "FAIL", what, *detail ? "  (" : "", detail, *detail ? ")" : "");
  if (!ok) failures++;
}

struct Log : Recorder::Out {
  struct N { int pattern; uint16_t group; int32_t exact8; SeqNote n; };
  std::vector<N> got;
  int notices = 0;
  void notes(int p, uint16_t g, int32_t e, const SeqNote *n, int c) override {
    for (int i = 0; i < c; i++) got.push_back({p, g, i ? INT32_MIN : e, n[i]});
  }
  void clips(const Song::ClipOp *, int) override {}
  void length(int) override {}
  void automation(int) override {}
  void notice(const char *t) override { printf("        notice: %s\n", t); notices++; }
} logOut;

// Renders until `sample` (whole blocks), polling the recorder after each; keeps the output.
static std::vector<float> heard;
static void run(int64_t sample) {
  int16_t buf[Engine::BLOCK * 2];
  while ((int64_t)eng.samplesRendered() < sample) {
    eng.render(buf, Engine::BLOCK);
    for (int i = 0; i < Engine::BLOCK; i++) heard.push_back(buf[2 * i] / 30000.0f);
    rec.poll(eng.samplesRendered());
  }
}
static int64_t now() { return eng.samplesRendered(); }

static void reset() {
  eng.seqStop();
  rec.arm(false);
  run(now() + 256);
  for (int p = 0; p < Song::PATTERNS; p++) { eng.song.clear(p); eng.song.setLength(p, 1); }
  const Song::List &l = eng.song.list();
  std::vector<Song::ClipOp> ops;
  for (int i = 0; i < l.count; i++) ops.push_back({0, l.clips[i]});
  if (!ops.empty()) eng.song.editList(ops.data(), (int)ops.size());
  static Song::Auto empty{};
  empty.len = Song::BAR;
  for (int i = 0; i < Song::AUTOS; i++) eng.song.setAuto(i, empty);
  logOut.got.clear();
}

// A note played from `on` to `off` (samples).
static void play(int ch, int key, int64_t on, int64_t off) {
  run(on);
  rec.noteOn(ch, key, 100, on);
  run(off);
  rec.noteOff(ch, key, off);
}

static const SeqNote *find(int pattern, int key, int start) {
  const Song::Buf &b = eng.song.get(pattern);
  for (int i = 0; i < b.count; i++) if (b.notes[i].key == key && b.notes[i].start == start) return &b.notes[i];
  return nullptr;
}

// Where play starts (the first sample after the count-in), once the play event has been taken.
static int64_t playStart() {
  Engine::SeqClock c;
  eng.seqClock(c);
  return (int64_t)c.sample + (int64_t)((c.countEnd - c.total) / c.inc) * Engine::BLOCK;
}

static double rmsAt(int64_t from, int64_t len) {
  double s = 0;
  for (int64_t i = from; i < from + len; i++) s += (double)heard[i] * heard[i];
  return sqrt(s / len);
}

static void patternMode() {
  printf("Recording in Pattern mode\n");
  reset();
  rec.arm(true);
  eng.seqCountIn(Recorder::COUNT_IN_BARS);
  eng.seqPlay(0);
  run(now() + Engine::BLOCK);
  const int64_t t0 = playStart();
  const double beat = SPT * Song::TPQ;
  check("the count-in is a bar", fabs((t0 - (now() - Engine::BLOCK)) - 4 * beat) <= Engine::BLOCK, "%.1f beats", (t0 - (now() - Engine::BLOCK)) / beat);
  auto at = [&](double tick) { return t0 + (int64_t)llround(tick * SPT); };

  // Notes in the count-in: a quarter beat early goes at the start, earlier is not recorded.
  play(1, 50, at(-150), at(-120));
  play(1, 51, at(-10), at(40));
  // Raw timing, nothing quantized.
  const double ticks[] = {10.3, 100, 200.4, 300.25};
  for (int i = 0; i < 4; i++) play(1, 60 + i, at(ticks[i]), at(ticks[i] + 50));
  // Held over the loop's end.
  play(1, 70, at(350), at(384 + 40));
  // Overdub: two more passes.
  play(1, 72, at(384 + 120), at(384 + 160));
  play(1, 74, at(768 + 130), at(768 + 170));
  run(at(768 + 300));
  eng.seqStop();
  run(now() + 256);
  rec.arm(false);

  check("a note too early in the count-in is not recorded", !find(0, 50, 0) && eng.song.get(0).count == 9, "%d notes", eng.song.get(0).count);
  const SeqNote *early = find(0, 51, 0);
  check("a note just before the count-in ends goes at the start", early && early->len == 40, "len %d", early ? early->len : -1);
  double worst = 0;
  bool placed = true;
  for (auto &n : logOut.got) {
    for (int i = 0; i < 4; i++) {
      if (n.n.key != 60 + i) continue;
      worst = std::max(worst, fabs(n.exact8 / 256.0 - ticks[i]));
      placed = placed && n.n.start == (int)lround(ticks[i]) && n.n.len == 50;
    }
  }
  check("notes are stamped within 2 samples of where they were played", worst * SPT <= 2.0, "%.3f samples", worst * SPT);
  check("each lands on its nearest tick, length 50", placed);
  const SeqNote *a = find(0, 70, 350), *b = find(0, 70, 0);
  check("a note over the loop's end is cut there and goes on from the start", a && a->len == 34 && b && b->len == 40,
        "%d + %d", a ? a->len : -1, b ? b->len : -1);
  check("overdub: notes from the second and third pass are kept", find(0, 72, 120) && find(0, 74, 130));
  uint16_t g1 = 0, g2 = 0, g3 = 0;
  for (auto &n : logOut.got) {
    if (n.n.key == 60) g1 = n.group;
    if (n.n.key == 72) g2 = n.group;
    if (n.n.key == 74) g3 = n.group;
  }
  bool sameFirst = true;
  for (auto &n : logOut.got) if (n.n.key >= 51 && n.n.key <= 70) sameFirst = sameFirst && n.group == g1;
  check("each pass is a group of its own (one undo step each)", sameFirst && g1 != g2 && g2 != g3 && g1 != g3, "%d %d %d", g1, g2, g3);
}

static void metronome() {
  printf("Metronome\n");
  reset();
  eng.setParam(0, P_reverbSend, 0);
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) eng.setParam(ch, P_echoSend, 0);
  run(now() + 4410);
  rec.arm(true);
  eng.seqCountIn(1);
  eng.seqPlay(0);
  run(now() + Engine::BLOCK);
  const int64_t t0 = playStart();
  run(t0 + (int64_t)(SPT * 2 * Song::TPQ) + 4410);
  const double beat = SPT * Song::TPQ;
  bool clicks = true, quiet = true;
  for (int k = -4; k < 2; k++) {
    const int64_t b = t0 + (int64_t)llround(k * beat);
    const int64_t b0 = b - (b % Engine::BLOCK);           // a click starts with the block its beat falls in
    clicks = clicks && rmsAt(b0, 300) > 0.02;
    quiet = quiet && rmsAt(b0 + 4000, 4000) < 0.002;
  }
  check("a click on each beat of the count-in and while recording", clicks);
  check("nothing between the clicks", quiet);
  rec.arm(false);
  run(now() + 2 * (int64_t)beat);
  check("no clicks while playing without Record", rmsAt(now() - (int64_t)(1.5 * beat), (int64_t)(1.5 * beat)) < 0.001);
  eng.seqStop();
  run(now() + 256);
}

static void knobs() {
  printf("Recording knob moves\n");
  reset();
  rec.arm(true);
  eng.seqPlay(0);
  run(now() + Engine::BLOCK);
  const int64_t t0 = now() - Engine::BLOCK;
  for (int i = 0; i <= 40; i++) {                   // a cutoff sweep over one pass
    const int64_t s = t0 + (int64_t)(i * 9.5 * SPT);
    run(s);
    rec.param(2, P_cutoff, i / 40.0f, s);
  }
  run(t0 + (int64_t)(400 * SPT));
  rec.arm(false);
  eng.seqStop();
  run(now() + 256);
  const Song::List &l = eng.song.list();
  int pc = -1, ac = -1;
  for (int i = 0; i < l.count; i++) {
    if (l.clips[i].kind == CLIP_PATTERN && l.clips[i].index == 0) pc = i;
    if (l.clips[i].kind == CLIP_AUTO) ac = i;
  }
  check("the pattern gets a clip, and the knob an automation clip under it", pc >= 0 && ac >= 0 &&
        l.clips[ac].start == l.clips[pc].start && l.clips[ac].len == 384 && l.clips[ac].track != l.clips[pc].track);
  if (ac < 0) return;
  const Song::Auto &a = eng.song.getAuto(l.clips[ac].index);
  bool rising = a.count > 10;
  for (int i = 1; i < a.count; i++) rising = rising && a.pts[i].value > a.pts[i - 1].value && a.pts[i].tick - a.pts[i - 1].tick >= 12;
  check("the automation is channel 3's cutoff, rising, points at least 12 ticks apart", a.ch == 2 && a.param == P_cutoff && rising, "%d points", a.count);
  // Played back, in Pattern mode and in Song mode.
  for (int song = 0; song < 2; song++) {
    eng.setParam(2, P_cutoff, 0.9f);
    if (song) eng.seqPlaySong(0); else eng.seqPlay(0);
    run(now() + Engine::BLOCK);
    const int64_t p0 = now() - Engine::BLOCK;
    double worst = 0;
    for (int tick : {50, 150, 250, 350}) {
      run(p0 + (int64_t)(tick * SPT));
      worst = std::max(worst, fabs(eng.getParam(2, P_cutoff) - tick / 9.5 / 40.0));
    }
    eng.seqStop();
    run(now() + 256);
    check(song ? "the sweep plays back in Song mode" : "the sweep plays back in Pattern mode", worst < 0.04, "%.3f off at worst", worst);
  }
}

static void songMode() {
  printf("Recording in Song mode\n");
  reset();
  Song::Op op{1, {0, 96, 0, 40, 100, 0, 0, 0}};
  eng.song.edit(0, &op, 1);
  Song::ClipOp c{1, {0, (uint16_t)(2 * Song::BAR), 0, 0, CLIP_PATTERN, 0, 0}};
  eng.song.editList(&c, 1);
  rec.arm(true);
  eng.seqCountIn(1);
  eng.seqPlaySong(Song::BAR);
  run(now() + Engine::BLOCK);
  const int64_t t0 = playStart();
  auto at = [&](double songTick) { return t0 + (int64_t)llround((songTick - Song::BAR) * SPT); };
  play(0, 60, at(Song::BAR + 50), at(Song::BAR + 100));
  play(0, 62, at(2 * Song::BAR + 10), at(2 * Song::BAR + 60));
  play(0, 64, at(3 * Song::BAR + 100), at(3 * Song::BAR + 150));   // past the song's old end
  run(at(4 * Song::BAR + 200));
  eng.seqStop();
  run(now() + 256);
  rec.arm(false);
  const Song::List &l = eng.song.list();
  int k = -1;
  for (int i = 0; i < l.count; i++) if (l.clips[i].kind == CLIP_PATTERN && l.clips[i].index == 1) k = i;
  check("the take gets the first empty pattern and a clip on the first track free from its bar on",
        k >= 0 && l.clips[k].start == Song::BAR && l.clips[k].track == 1, "track %d start %u", k >= 0 ? l.clips[k].track : -1, k >= 0 ? l.clips[k].start : 0);
  check("the clip is cut to the bars with notes (3)", k >= 0 && l.clips[k].len == 3 * Song::BAR && eng.song.get(1).len == 3 * Song::BAR,
        "%d ticks", k >= 0 ? l.clips[k].len : -1);
  check("the notes are in it, the song did not loop at its old end", eng.song.get(1).count == 3 && find(1, 60, 50) && find(1, 62, Song::BAR + 10) && find(1, 64, 2 * Song::BAR + 100));
  // A take with nothing in it leaves nothing behind.
  const int before = eng.song.list().count;
  rec.arm(true);
  eng.seqPlaySong(0);
  run(now() + (int64_t)(500 * SPT));
  eng.seqStop();
  run(now() + 256);
  rec.arm(false);
  check("an empty take leaves no clip", eng.song.list().count == before, "%d clips, %d before", eng.song.list().count, before);
}

// A loop region (setLoop): play goes on from where it starts until the region's end, then loops
// the region; a recording in it overdubs the region, a note held over its end goes on from its start.
static void loopRegion() {
  printf("Loop region\n");
  reset();
  Song::Op ops[2] = {{1, {96, 24, 0, 60, 100, 0, 0, 0}}, {1, {288, 24, 0, 64, 100, 0, 0, 0}}};
  eng.song.edit(0, ops, 2);
  eng.setLoop(0, 96, 192);
  rec.arm(true);
  eng.seqPlay(0);
  run(now() + Engine::BLOCK);
  const int64_t t0 = playStart();
  auto at = [&](double tick) { return t0 + (int64_t)llround(tick * SPT); };
  bool inside = true;
  for (int i = 0; i < 40; i++) {
    run(at(200 + i * 10));
    Engine::SeqClock c;
    eng.seqClock(c);
    inside = inside && c.pos >= (96ull << 32) && c.pos < (192ull << 32) && c.start == (96ull << 32) && c.len == (192ull << 32);
  }
  check("after reaching the region's end, play stays in the region", inside);
  run(at(620));
  // 0..620: the note at 96 starts at 96, 192, ..., 576 (6 times); the one at 288 never.
  const uint32_t started = eng.takeStats().seqNotes;
  check("the region's note plays every time round, the rest never", started == 6, "%u notes started", started);
  play(1, 70, at(650), at(680));               // region positions 170 .. 104 (over the end)
  play(1, 72, at(784), at(804));               // position 112
  run(at(900));
  eng.seqStop();
  run(now() + 256);
  rec.arm(false);
  const SeqNote *a = find(0, 70, 170), *b = find(0, 70, 96), *c = find(0, 72, 112);
  check("a note held over the region's end is cut there and goes on from its start", a && a->len == 22 && b && b->len == 8,
        "%d + %d", a ? a->len : -1, b ? b->len : -1);
  check("a note later in the loop lands in the region", c && c->len == 20, "%d", c ? (int)c->len : -1);
  eng.setLoop(0, 0, 0);
  int p, f, t;
  check("a region can be cleared", !eng.loopRegion(p, f, t));
}

int main() {
  eng.init(SR);
  rec.init(&eng, &logOut);
  const ParamInfo &t = PARAM_INFO[P_tempo];
  eng.setParam(0, P_tempo, (BPM - t.lo) / (t.hi - t.lo));
  run(4410);
  metronome();
  patternMode();
  knobs();
  songMode();
  loopRegion();
  printf(failures ? "\n%d recording checks FAILED\n" : "\nAll recording checks passed.\n", failures);
  return failures ? 1 : 0;
}
