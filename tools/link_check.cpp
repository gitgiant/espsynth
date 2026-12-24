// PC checks of the messages between the e-ink synth and the matrix synth (src/display/vizlink.h).
#include "../src/display/viz.cpp"
#include "../src/display/vizlink.cpp"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

static int bad;
static void check(const char *what, bool ok) { if (!ok) bad++, printf("FAIL %s\n", what); }

int main() {
  using namespace vizlink;
  uint8_t m[MOST + 8];

  Hello h;
  size_t n = packHello(m, {-1, true});
  check("hello", readHello(m, n, h) && h.source == -1 && h.grid);
  n = packHello(m, {7, false});
  check("hello, channel 8", readHello(m, n, h) && h.source == 7 && !h.grid);
  m[4] = 8;
  check("no channel 9", !readHello(m, n, h));

  // A real frame: a 1 kHz tone through the analyzer.
  static Analyzer an;
  static int16_t s[Analyzer::FFT_N];
  for (int i = 0; i < Analyzer::FFT_N; i++) s[i] = (int16_t)(20000 * sinf(2 * (float)M_PI * 1000 * i / 44100));
  static VizData d, r;
  an.update(d, s, 44100);
  d.notes[0] = {2, 60, 100}; d.noteN = 1;
  d.playing = true; d.beat = 7.99f; d.playStep = 31;
  d.chLevel[2] = 200;
  d.grid[3][5] = 77;
  int64_t t = 1000000;
  Receiver rx;
  check("nothing yet", !rx.fresh(t));
  n = packFrame(m, 65535, d, 120);
  printf("a frame is %d bytes\n", (int)n);
  check("frame taken", n <= MOST && rx.take(m, n, t) && rx.fresh(t));
  uint8_t g[MOST];
  check("grid taken", rx.take(g, packGrid(g, d), t));
  rx.read(r, t);
  float worst = 0, scope = 0;
  int top = 0, topR = 0;
  for (int i = 0; i < VizData::BANDS; i++) { worst = fmaxf(worst, fabsf(r.band[i] - d.band[i])); if (d.band[i] > d.band[top]) top = i; if (r.band[i] > r.band[topR]) topR = i; }
  for (int i = 0; i < VizData::SCOPE - 1; i++) scope = fmaxf(scope, abs(r.scope[i] - d.scope[i]));
  check("spectrum", worst < 0.003f && top == topR && d.band[top] > 0.5f);
  check("scope within 3%", scope < 1000);   // but the very last sample, which is the one before it again
  check("level, sound", fabsf(r.level - d.level) < 0.003f && r.sound == d.sound);
  check("note", r.noteN == 1 && r.notes[0].ch == 2 && r.notes[0].key == 60 && r.notes[0].vel == 100);
  check("levels, step, grid", r.chLevel[2] == 200 && r.playStep == 31 && r.grid[3][5] == 77 && r.playing);
  rx.read(r, t);
  check("a note comes once", r.noteN == 0 && r.chLevel[2] == 0);

  // The beat runs on between frames, 120 a minute, and never far when they stop.
  rx.read(r, t + 100000);
  check("beat runs on", fabsf(r.beat - 8.19f) < 0.001f);
  d.beat = 8.15f; d.noteN = 0;
  check("the count comes round", rx.take(m, packFrame(m, 0, d, 120), t + 100000) && rx.lost == 0);
  rx.read(r, t + 100000);
  check("beat never goes back a little", r.beat >= 8.189f);
  rx.read(r, t + 1900000);
  check("beat stops with the frames", r.beat < 8.7f);
  check("gone after 2 s", !rx.fresh(t + 2200000));

  // Lost, late and broken ones; notes from two frames between two reads; the other board starting again.
  t += 5000000;
  d.notes[0] = {0, 1, 1}; d.noteN = 1;
  rx.take(m, packFrame(m, 10, d, 120), t);
  rx.read(r, t);
  rx.take(m, packFrame(m, 13, d, 120), t);
  check("two lost", rx.lost == 2);
  check("late one refused", !rx.take(m, packFrame(m, 12, d, 120), t));
  check("same one refused", !rx.take(m, packFrame(m, 13, d, 120), t));
  rx.take(m, packFrame(m, 14, d, 120), t);
  rx.read(r, t);
  check("notes of both frames", r.noteN == 2);
  n = packFrame(m, 15, d, 120);
  check("short one refused", !rx.take(m, n - 1, t));
  m[2]++;
  check("other version refused", !rx.take(m, n, t));
  rx.take(m, packFrame(m, 5000, d, 120), t);
  check("starts again", rx.take(m, packFrame(m, 1, d, 120), t));
  srand(1);
  for (int k = 0; k < 200000; k++) {   // anything at all from the network
    n = packFrame(m, (uint16_t)rand(), d, 120);
    for (size_t i = 4; i < n; i++) m[i] = rand();
    rx.take(m, n, t);
    rx.read(r, t);
    if (r.noteN < 0 || r.noteN > VizData::NOTES || r.playStep < -1 || r.playStep >= VizData::GRID_W || !(r.beat >= 0)) { check("random bytes", false); break; }
    for (int i = 0; i < r.noteN; i++) if (r.notes[i].ch > 7 || r.notes[i].key > 127) { check("random notes", false); break; }
  }
  printf(bad ? "%d failed\n" : "link: all passed\n", bad);
  return bad != 0;
}
