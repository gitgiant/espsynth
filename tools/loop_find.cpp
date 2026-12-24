// What the Sampler makes of WAV files: for each, its length, the tempo in its name, and the loop found with
// and without the name's help.   g++ -O2 -std=c++17 tools/loop_find.cpp -o /tmp/loop_find && /tmp/loop_find FILE...
// Hits: --hits as the first argument lists where each file would be cut at its hits, and how strong each is.
// With no files as arguments it reads their paths from standard input, one a line. A summary comes last.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include "../src/engine/loopfind.cpp"
#include "../src/engine/wav.cpp"

static int files = 0, named = 0, found = 0, right = 0, octave = 0, wrong = 0, plain = 0, plainLoops = 0;
static int sliced = 0, single = 0, cuts = 0, near = 0;
static float perBeat = 0;

static bool hitsOnly = false;

static void one(const std::string &path) {
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) return;
  std::vector<uint8_t> file;
  static uint8_t buf[1 << 16];
  for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) file.insert(file.end(), buf, buf + n);
  fclose(f);
  WavInfo w;
  const char *why;
  if (!wavParse(file.data(), file.size(), file.size(), w, &why)) return;
  std::vector<int16_t> x(w.frames);
  if (hitsOnly) {
    static SoundHit h[HITS_MAX];
    const int n = hitsFind((wavDecode(file.data() + w.dataAt, w.frames, w, x.data()), x.data()), w.frames, w.rate, h);
    printf("%s:", path.c_str());
    for (int i = 0; i < n; i++) printf(" %.4f/%d", h[i].at / (float)w.rate, h[i].strength);
    printf("\n");
    return;
  }
  const float acid = wavTempo(file.data(), file.size());
  wavDecode(file.data() + w.dataAt, w.frames, w, x.data());
  const char *name = strrchr(path.c_str(), '/');
  name = name ? name + 1 : path.c_str();
  const float said = tempoSaid(path.c_str(), acid, w.frames / (float)w.rate);
  const LoopInfo a = loopFind(x.data(), w.frames, w.rate, said), b = loopFind(x.data(), w.frames, w.rate, 0);
  printf("%7.3f s  said %5.1f  in file %5.1f  loop %6.2f bpm %3.0f beats  by ear %6.2f bpm %3.0f beats  %s\n", w.frames / (float)w.rate, said, acid, a.bpm, a.beats, b.bpm, b.beats, name);
  files++;
  if (a.bpm > 0) {   // the slices at the hits: how many a beat, and how far from the sixteenths they are cut
    static SoundHit h[HITS_MAX];
    uint32_t at[SLICES_MAX + 1];
    const int n = slicesFind(h, hitsFind(x.data(), w.frames, w.rate, h), w.frames, w.rate, a, SLICE_HITS, 0.5f, at);
    const float step = w.rate * 15 / a.bpm;
    sliced++; perBeat += n / a.beats; single += n < 2;
    for (int i = 1; i < n; i++) { const float off = (at[i] / step - roundf(at[i] / step)) * step / w.rate * 1000; cuts++; near += off > -6 && off < 12; }
  }
  if (said > 0 && a.bpm > 0) {
    named++;
    if (b.bpm > 0) {
      found++;
      const float r = b.bpm / a.bpm;
      if (fabsf(r - 1) < 0.02f) right++;
      else if (fabsf(r - 2) < 0.04f || fabsf(r - 0.5f) < 0.01f) octave++;
      else wrong++;
    }
  } else if (said == 0) { plain++; if (b.bpm > 0) plainLoops++; }
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "--hits")) { hitsOnly = true; argc--; argv++; }
  for (int i = 1; i < argc; i++) one(argv[i]);
  if (argc < 2) for (std::string line; std::getline(std::cin, line);) one(line);
  if (!hitsOnly) printf("%d files. %d loops with a tempo in the name or file: by ear %d found, %d at that tempo, %d at half or double, %d wrong. %d without: %d taken for loops.\n",
         files, named, found, right, octave, wrong, plain, plainLoops);
  if (!hitsOnly && sliced) printf("Slices at the hits, of %d loops: %.1f a beat, %d%% of %d cuts at a sixteenth, %d loops with no cut.\n", sliced, perBeat / sliced, 100 * near / (cuts ? cuts : 1), cuts, single);
}
