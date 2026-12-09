// PC build of the synth engine: plays a short test phrase into a WAV file and times it.
// Lets most sound bugs be found without flashing the board.
//
//   python tools/build.py render          (needs a C++ compiler on the PC: g++, clang++ or zig)
//
// Usage: render [out.wav] [name=value ...]     e.g.  render out.wav o1Wave=3 cutoff=0.4
// The settings apply to every channel; the phrase plays on channels 1 and 2.
// note=60 plays that one note instead of the phrase (hold=0.5 seconds held, seconds=2 in all,
// vel=100; again=0.6 plays it a second time, that many seconds in). tools/preset_check.py uses
// this to measure the page's presets. The knobs get a quarter of a second to settle before the
// recording starts.
// helper=1 renders the voices on two threads, as the board does on its two cores.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include "../src/engine/engine.cpp"
#include "../src/engine/params.cpp"
#include "../src/engine/wavetables.cpp"

static Engine engine;
static std::atomic<bool> helperWanted{false}, helperStop{false};

static void writeWav(const char *path, const std::vector<int16_t> &pcm, int sr) {
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  const uint32_t bytes = pcm.size() * 2, rate = sr, byteRate = sr * 4, riff = 36 + bytes, fmtLen = 16;
  const uint16_t pcmFmt = 1, chans = 2, align = 4, bits = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
  fwrite(&fmtLen, 4, 1, f); fwrite(&pcmFmt, 2, 1, f); fwrite(&chans, 2, 1, f);
  fwrite(&rate, 4, 1, f); fwrite(&byteRate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
  fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
  fwrite(pcm.data(), 2, pcm.size(), f);
  fclose(f);
}

int main(int argc, char **argv) {
  const int SR = 44100, CHUNK = 64;
  const char *path = "out.wav";
  engine.init(SR);
  int oneNote = -1, vel = 100;
  float hold = 0.5f, seconds = 5.0f, again = 0;
  bool useHelper = false;
  for (int i = 1; i < argc; i++) {
    char name[32]; float value;
    if (sscanf(argv[i], "%31[^=]=%f", name, &value) == 2) {
      if (!strcmp(name, "note")) { oneNote = (int)value; if (seconds == 5.0f) seconds = 2.0f; continue; }
      if (!strcmp(name, "hold")) { hold = value; continue; }
      if (!strcmp(name, "seconds")) { seconds = value; continue; }
      if (!strcmp(name, "vel")) { vel = (int)value; continue; }
      if (!strcmp(name, "again")) { again = value; continue; }
      if (!strcmp(name, "helper")) { useHelper = value != 0; continue; }
      int id = paramByName(name);
      if (id < 0) { fprintf(stderr, "unknown parameter %s\n", name); return 1; }
      for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) engine.setParam(ch, id, value);
    } else path = argv[i];
  }

  // Test phrase: a rising arpeggio, then a held chord, then silence for the tails.
  struct Step { float at; int note; int vel; };   // vel 0 = note off, note -1 = all off
  const Step phrase[] = {
    {0.00f, 48, 110}, {0.25f, 48, 0}, {0.25f, 55, 90}, {0.50f, 55, 0}, {0.50f, 60, 100}, {0.75f, 60, 0},
    {0.75f, 64, 70},  {1.00f, 64, 0}, {1.00f, 48, 100}, {1.00f, 60, 100}, {1.00f, 64, 100}, {1.00f, 67, 100},
    {1.00f, 72, 100}, {2.50f, -1, 0},
  };
  const Step single[] = {{0.0f, oneNote, vel}, {hold, oneNote, 0}, {again, oneNote, vel}, {again + hold, oneNote, 0}};
  const Step *steps = oneNote >= 0 ? single : phrase;
  const size_t stepCount = oneNote >= 0 ? (again > 0 ? 4 : 2) : sizeof(phrase) / sizeof(phrase[0]);

  // The second audio thread. It spins while it waits, which is fine for a test.
  std::thread helper;
  if (useHelper) {
    helper = std::thread([] {
      while (!helperStop.load()) {
        if (helperWanted.exchange(false)) engine.helperWork(); else std::this_thread::yield();
      }
    });
    engine.setHelper([](void *) { helperWanted.store(true); }, nullptr);
  }

  std::vector<int16_t> pcm;
  int16_t out[CHUNK * 2];
  size_t next = 0;
  for (int frame = 0; frame < SR / 4; frame += CHUNK) engine.render(out, CHUNK);   // the knobs glide to their settings
  const auto t0 = std::chrono::steady_clock::now();
  for (int frame = 0; frame < seconds * SR; frame += CHUNK) {
    while (next < stepCount && steps[next].at * SR <= frame) {
      const Step &s = steps[next++];
      if (s.note < 0) engine.allNotesOff();
      else if (s.vel) engine.noteOn(s.at < 1.0f || oneNote >= 0 ? 0 : 1, s.note, s.vel);
      else engine.noteOff(0, s.note);
    }
    engine.render(out, CHUNK);
    pcm.insert(pcm.end(), out, out + CHUNK * 2);
  }
  const float took = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
  if (useHelper) { helperStop.store(true); helper.join(); }
  writeWav(path, pcm, SR);
  printf("%s: %.1f s of audio rendered in %.3f s (%.0fx real time on this PC)\n", path, seconds, took, seconds / took);
  if (useHelper) printf("second thread: %.1f%% of the voice work\n", 100.0f * engine.takeStats().helperShare);
  return 0;
}
