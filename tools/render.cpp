// PC build of the synth engine: plays a short test phrase into a WAV file and times it.
// Lets most sound bugs be found without flashing the board.
//
//   python tools/build.py render          (needs a C++ compiler on the PC: g++, clang++ or zig)
//
// Usage: render [out.wav] [name=value ...]     e.g.  render out.wav o1Wave=3 cutoff=0.4
// The settings apply to every channel (9.echoOn=1: to channel 9 only, which is the mixer's FX 1); the phrase plays on channels 1 and 2.
// note=60 plays that one note instead of the phrase (hold=0.5 seconds held, seconds=2 in all,
// vel=100; again=0.6 plays it a second time, that many seconds in). tools/preset_check.py uses
// this to measure the page's presets. The knobs get a quarter of a second to settle before the
// recording starts.
// helper=1 renders the voices on two threads, as the board does on its two cores.
// with=64 holds a second note along with note=, and slide=62 turns the first into that one at 0.5 s.
//
// The sequencer: pattern=FILE loads pattern 1 from a text file (a line "bars N", then a line
// "start length channel key velocity [flags [pan [fine]]]" per note, in ticks, 96 to a beat, channels
// from 1; flags 1 = a slide note, fine in cents) and plays
// it from the start instead of the phrase. bpm=137.5 sets the tempo. edit=FILE with edit_at=seconds
// changes the pattern while it plays: lines "+ start length channel key velocity" add a note,
// "- start channel key" delete one, "bars N" sets the length. stop_at=seconds stops the transport.
// At the end it prints the sequencer's figures ("seq: ...").
// Songs: in a pattern or edit file, "pattern N" makes the lines after it (notes, bars) go to pattern N
// (from 1); "clip track start length pattern [offset [muted]]" adds a playlist clip (tracks and patterns
// from 1, times in ticks), "-clip track start" deletes one, "mute MASK" mutes tracks. If the file has
// any clip, the song is played (Song mode) instead of pattern 1; song_from=TICK starts it there.
// Automation: "auto N channel param length" starts automation N (from 1; param by name, length in
// ticks) and "point tick value" lines after it add its points (value 0..1); "aclip track start length
// N [offset]" puts it on the playlist. watch=NAME (watch_ch=1) prints "watch pos8 target now" for that
// parameter after every 64 samples.
// The Sampler: sample=FILE.wav puts that WAV file in sample slot 1 (sample3=FILE in slot 3, and so on).
// hit1.3=FILE: a sound from the card for channel 1's pad 3.
// Drum kit: kit1=slot,tune,level,decay,choke,tone,snap,drive;... gives channel 1 its 16 pads (Engine::KitPad's numbers).
// Voice mode: words1=FILE.txt gives channel 1 its words (to words8), a phrase a line (built with WORDS and src/espeak,
// as song_render.py does); voice=FILE is the voice data.
// Imported wavetables: table1=FILE.wav (to table4) makes User 1 from a WAV file (see loadTable).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include "../src/engine/engine.cpp"
#include "../src/engine/voice.cpp"
#include "../src/engine/mix.cpp"
#include "../src/engine/seq.cpp"
#include "../src/engine/params.cpp"
#include "../src/engine/song.cpp"
#include "../src/engine/wavetables.cpp"
#include "../src/engine/sampler.cpp"
#include "../src/engine/drums.cpp"
#include "../src/engine/loopfind.cpp"
#include "../src/engine/modes.cpp"
#include "../src/engine/sing.cpp"
#include "../src/engine/livefx.cpp"
#include "../src/engine/wav.cpp"

static Engine engine;

static std::vector<char> readAll(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) { perror(path); exit(1); }
  std::vector<char> d;
  for (int c; (c = fgetc(f)) != EOF;) d.push_back((char)c);
  fclose(f);
  return d;
}
#ifdef WORDS
static std::vector<char> voiceData, wordText[Engine::NUM_CHANNELS];
static void giveWords() {
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {
    if (wordText[ch].empty()) continue;
    wordText[ch].push_back(0);
    EsWords w;
    const int why = es_words(voiceData.data(), (int)voiceData.size(), wordText[ch].data(), &w);
    if (why) { fprintf(stderr, "words: error %d\n", why); exit(1); }
    printf("words: channel %d, %d syllables\n", ch + 1, w.syllables);
    engine.setWords(ch, &w, es_sounds(voiceData.data(), (int)voiceData.size()));
    es_free(w.syllable); es_free(w.part); es_free(w.frame);
  }
}
#endif

// Reads a pattern or edit file (see the top of this file) and applies it. Returns whether it had clips.
static bool loadPattern(const char *path, bool isEdit) {
  FILE *f = fopen(path, "r");
  if (!f) { perror(path); exit(1); }
  std::vector<Song::Op> ops[Song::PATTERNS];
  std::vector<Song::ClipOp> clips;
  int pat = 0;
  bool hadClips = false;
  char line[128], pname[32];
  int autoN = -1;
  static Song::Auto au;
  while (fgets(line, sizeof line, f)) {
    int a, b, c, d, e, fl = 0, pan = 0, fine = 0, bars;
    char sign;
    SeqNote n{};
    Clip k{};
    if (sscanf(line, " pattern %d", &a) == 1) { pat = a - 1; continue; }
    if (sscanf(line, " bars %d", &bars) == 1) { engine.song.setLength(pat, bars); continue; }
    if (sscanf(line, " mute %d", &a) == 1) { engine.song.setTrackMute(a); continue; }
    if (sscanf(line, " clip %d %d %d %d %d %d", &a, &b, &c, &d, &e, &fl) >= 4) {
      if (sscanf(line, " clip %d %d %d %d %d", &a, &b, &c, &d, &e) < 5) e = 0;
      k = {(uint32_t)b, (uint16_t)c, (uint16_t)e, (uint8_t)(a - 1), CLIP_PATTERN, (uint8_t)(d - 1), (uint8_t)(fl ? CLIP_MUTED : 0)};
      clips.push_back({1, k});
      hadClips = true;
      continue;
    }
    if (sscanf(line, " auto %d %d %31s %d", &a, &b, pname, &c) == 4) {
      if (autoN >= 0) engine.song.setAuto(autoN, au);
      const int id = paramByName(pname);
      if (id < 0) { fprintf(stderr, "%s: unknown parameter %s\n", path, pname); exit(1); }
      autoN = a - 1; au.ch = (uint8_t)Engine::stripFromFile(b - 1); au.param = (uint8_t)id; au.len = (uint16_t)c; au.count = 0;
      continue;
    }
    float fv;
    d = e = 0;   // a point's tension and shape, if they are there
    if (sscanf(line, " point %d %f %d %d", &a, &fv, &d, &e) >= 2 && autoN >= 0 && au.count < Song::MAX_POINTS) {
      au.pts[au.count++] = {(uint16_t)a, (uint16_t)lroundf(fv * 65535), (int8_t)d, (uint8_t)e};
      continue;
    }
    if (sscanf(line, " aclip %d %d %d %d %d", &a, &b, &c, &d, &e) >= 4) {
      if (sscanf(line, " aclip %d %d %d %d %d", &a, &b, &c, &d, &e) < 5) e = 0;
      k = {(uint32_t)b, (uint16_t)c, (uint16_t)e, (uint8_t)(a - 1), CLIP_AUTO, (uint8_t)(d - 1), 0};
      clips.push_back({1, k});
      hadClips = true;
      continue;
    }
    if (sscanf(line, " -clip %d %d", &a, &b) == 2) {
      k.track = (uint8_t)(a - 1); k.start = (uint32_t)b;
      clips.push_back({0, k});
      continue;
    }
    if (isEdit && sscanf(line, " %c %d %d %d %d %d %d %d %d", &sign, &a, &b, &c, &d, &e, &fl, &pan, &fine) >= 6 && sign == '+') {
      n = {(uint16_t)a, (uint16_t)b, (uint8_t)(c - 1), (uint8_t)d, (uint8_t)e, (uint8_t)fl, (int8_t)pan, (int8_t)fine};
      ops[pat].push_back({1, n});
    } else if (isEdit && sscanf(line, " %c %d %d %d", &sign, &a, &c, &d) == 4 && sign == '-') {
      n.start = (uint16_t)a; n.ch = (uint8_t)(c - 1); n.key = (uint8_t)d;
      ops[pat].push_back({0, n});
    } else if (!isEdit && sscanf(line, " %d %d %d %d %d %d %d %d", &a, &b, &c, &d, &e, &fl, &pan, &fine) >= 5) {
      n = {(uint16_t)a, (uint16_t)b, (uint8_t)(c - 1), (uint8_t)d, (uint8_t)e, (uint8_t)fl, (int8_t)pan, (int8_t)fine};
      ops[pat].push_back({1, n});
    }
  }
  fclose(f);
  if (autoN >= 0 && !engine.song.setAuto(autoN, au)) { fprintf(stderr, "%s: bad automation\n", path); exit(1); }
  for (int p = 0; p < Song::PATTERNS; p++)
    if (!ops[p].empty() && !engine.song.edit(p, ops[p].data(), (int)ops[p].size())) { fprintf(stderr, "%s: too many notes\n", path); exit(1); }
  if (!clips.empty() && !engine.song.editList(clips.data(), (int)clips.size())) { fprintf(stderr, "%s: too many clips\n", path); exit(1); }
  return hadClips;
}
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

// Reads a WAV file into a sample slot (0..15).
static bool loadSample(int slot, const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) { fprintf(stderr, "cannot open %s\n", path); return false; }
  std::vector<uint8_t> file;
  uint8_t buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) file.insert(file.end(), buf, buf + n);
  fclose(f);
  WavInfo w;
  const char *why = "";
  if (!wavParse(file.data(), file.size(), file.size(), w, &why)) { fprintf(stderr, "%s: %s\n", path, why); return false; }
  int16_t *data = (int16_t *)engineBigAlloc(w.frames * 2);
  wavDecode(file.data() + w.dataAt, w.frames, w, data);
  engine.setSample(slot, data, w.frames, (float)w.rate);
  return true;
}

// Reads a WAV file into an imported wavetable (0..3): one cycle (up to 4096 samples), or cycles of 2048.
static bool loadTable(int user, const char *path) {
  if (!loadSample(Engine::SAMPLE_SLOTS - 1, path)) return false;   // read it as a sample, then take it from there
  const Engine::Sample *s = engine.sample(Engine::SAMPLE_SLOTS - 1);
  const int len = s->len % 2048 == 0 ? 2048 : (int)s->len, count = (int)s->len / len;
  if (len > 4096) { fprintf(stderr, "%s: not one cycle, or cycles of 2048 samples\n", path); return false; }
  engine.importTable(user, s->data, count, len);
  engine.setSample(Engine::SAMPLE_SLOTS - 1, nullptr, 0, 0);
  return true;
}

int main(int argc, char **argv) {
  const int SR = 44100, CHUNK = 64;
  const char *path = "out.wav";
  engine.init(SR);
  int oneNote = -1, vel = 100, with = -1, slide = -1;
  float hold = 0.5f, seconds = 5.0f, again = 0;
  bool useHelper = false;
  const char *patternFile = nullptr, *editFile = nullptr;
  float editAt = -1, stopAt = -1;
  int songFrom = 0, watchId = -1, watchCh = 0;
  bool songMode = false;
  for (int i = 1; i < argc; i++) {
    char name[32]; float value;
    if (!strncmp(argv[i], "pattern=", 8)) { patternFile = argv[i] + 8; continue; }
    if (!strncmp(argv[i], "edit=", 5)) { editFile = argv[i] + 5; continue; }
    if (!strncmp(argv[i], "table", 5) && argv[i][5] >= '1' && argv[i][5] <= '4' && argv[i][6] == '=') {   // tableN=FILE
      if (!loadTable(argv[i][5] - '1', argv[i] + 7)) return 1;
      continue;
    }
    if (int ch = 0, at = 0; sscanf(argv[i], "kit%d=%n", &ch, &at) == 1 && at) {   // kitN=slot,tune,level,decay,choke,tone,snap,drive;...
      const char *p = argv[i] + at;
      for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
        int v[8] = {255, 0, 100, 0, 0, 50, 50, 0};
        if (*p) sscanf(p, "%d,%d,%d,%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
        engine.setKitPad(ch - 1, pad, {(uint8_t)v[0], (int8_t)v[1], (uint8_t)v[2], (uint8_t)v[3], (uint8_t)v[4], (uint8_t)v[5], (uint8_t)v[6], (uint8_t)v[7]});
        p = strchr(p, ';') ? strchr(p, ';') + 1 : "";
      }
      continue;
    }
    if (int ch = 0, pad = 0, at = 0; sscanf(argv[i], "hit%d.%d=%n", &ch, &pad, &at) == 2 && at) {   // hitCHANNEL.PAD=FILE: a sound from the card
      WavInfo w; const char *why = "cannot be read";
      const std::vector<char> file = readAll(argv[i] + at);
      if (file.empty() || !wavParse((const uint8_t *)file.data(), file.size(), file.size(), w, &why)) { fprintf(stderr, "%s: %s\n", argv[i] + at, why); return 1; }
      int16_t *data = (int16_t *)engineBigAlloc(2 * w.frames);
      wavDecode((const uint8_t *)file.data() + w.dataAt, w.frames, w, data);
      engine.setHit(ch - 1, pad - 1, data, w.frames, (float)w.rate);
      continue;
    }
    if (!strncmp(argv[i], "sample", 6) && strchr(argv[i], '=')) {     // sample=FILE or sampleN=FILE
      const int slot = argv[i][6] == '=' ? 1 : atoi(argv[i] + 6);
      if (slot < 1 || slot > Engine::SAMPLE_SLOTS) { fprintf(stderr, "no sample slot %d\n", slot); return 1; }
      if (!loadSample(slot - 1, strchr(argv[i], '=') + 1)) return 1;
      continue;
    }
#ifdef WORDS
    if (!strncmp(argv[i], "voice=", 6)) { voiceData = readAll(argv[i] + 6); continue; }
    if (!strncmp(argv[i], "words", 5) && argv[i][5] >= '1' && argv[i][5] <= '8' && argv[i][6] == '=') { wordText[argv[i][5] - '1'] = readAll(argv[i] + 7); continue; }
#endif
    if (!strncmp(argv[i], "watch=", 6)) {
      watchId = paramByName(argv[i] + 6);
      if (watchId < 0) { fprintf(stderr, "unknown parameter %s\n", argv[i] + 6); return 1; }
      continue;
    }
    if (sscanf(argv[i], "%31[^=]=%f", name, &value) == 2) {
      if (!strcmp(name, "note")) { oneNote = (int)value; if (seconds == 5.0f) seconds = 2.0f; continue; }
      if (!strcmp(name, "hold")) { hold = value; continue; }
      if (!strcmp(name, "seconds")) { seconds = value; continue; }
      if (!strcmp(name, "vel")) { vel = (int)value; continue; }
      if (!strcmp(name, "with")) { with = (int)value; continue; }
      if (!strcmp(name, "slide")) { slide = (int)value; continue; }
      if (!strcmp(name, "again")) { again = value; continue; }
      if (!strcmp(name, "helper")) { useHelper = value != 0; continue; }
      if (!strcmp(name, "edit_at")) { editAt = value; continue; }
      if (!strcmp(name, "stop_at")) { stopAt = value; continue; }
      if (!strcmp(name, "song_from")) { songFrom = (int)value; continue; }
      if (!strcmp(name, "watch_ch")) { watchCh = (int)value - 1; continue; }
      if (!strcmp(name, "bpm")) {
        const ParamInfo &t = PARAM_INFO[P_tempo];
        engine.setParam(0, P_tempo, (value - t.lo) / (t.hi - t.lo));
        continue;
      }
      const char *dot = strchr(name, '.');
      const int strip = dot ? atoi(name) - 1 : -1, id = paramByName(dot ? dot + 1 : name);
      if (id < 0) { fprintf(stderr, "unknown parameter %s\n", name); return 1; }
      if (strip >= 0) engine.setParam(Engine::stripFromFile(strip), id, value);
      else for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) engine.setParam(ch, id, value);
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
  size_t stepCount = oneNote >= 0 ? (again > 0 ? 4 : 2) : sizeof(phrase) / sizeof(phrase[0]);
  if (with >= 0) engine.noteOn(0, with, vel);
  if (patternFile) { songMode = loadPattern(patternFile, false); stepCount = 0; }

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

#ifdef WORDS
  giveWords();
#endif
  std::vector<int16_t> pcm;
  int16_t out[CHUNK * 2];
  size_t next = 0;
  for (int frame = 0; frame < SR / 4; frame += CHUNK) engine.render(out, CHUNK);   // the knobs glide to their settings
  const auto t0 = std::chrono::steady_clock::now();
  if (patternFile) { if (songMode) engine.seqPlaySong(songFrom); else engine.seqPlay(0); }
  for (int frame = 0; frame < seconds * SR; frame += CHUNK) {
    if (editFile && editAt >= 0 && frame >= editAt * SR) { loadPattern(editFile, true); editAt = -1; }
    if (stopAt >= 0 && frame >= stopAt * SR) { engine.seqStop(); stopAt = -1; }
    while (next < stepCount && steps[next].at * SR <= frame) {
      const Step &s = steps[next++];
      if (s.note < 0) engine.allNotesOff();
      else if (s.vel) engine.noteOn(s.at < 1.0f || oneNote >= 0 ? 0 : 1, s.note, s.vel);
      else { engine.noteOff(0, oneNote >= 0 ? oneNote : s.note); if (with >= 0) engine.noteOff(0, with); }
    }
    if (slide >= 0 && frame >= SR / 2) { engine.noteSlide(0, oneNote, slide); oneNote = slide; slide = -1; }
    engine.render(out, CHUNK);
    pcm.insert(pcm.end(), out, out + CHUNK * 2);
    if (watchId >= 0) printf("watch %u %.6f %.6f\n", (unsigned)engine.takeStats().pos8, engine.getParam(watchCh, watchId), engine.paramNow(watchCh, watchId));
  }
  const float took = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
  if (useHelper) { helperStop.store(true); helper.join(); }
  writeWav(path, pcm, SR);
  printf("%s: %.1f s of audio rendered in %.3f s (%.0fx real time on this PC)\n", path, seconds, took, seconds / took);
  const Engine::Stats st = engine.takeStats();
  if (useHelper) printf("second thread: %.1f%% of the voice work\n", 100.0f * st.helperShare);
  if (patternFile) printf("seq: playing=%d notes=%u ticks=%u samples=%u pos8=%u\n", st.playing, (unsigned)st.seqNotes,
                          (unsigned)st.playTicks, (unsigned)st.playSamples, (unsigned)st.pos8);
  return 0;
}
