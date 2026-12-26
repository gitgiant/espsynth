// The synth engine. Plain C++ with no Arduino includes, so it also builds on a PC
// (see tools/render.cpp).
//
// Signal path: 8 channels share one pool of voices. A voice's sound comes from one of
// several sources, chosen by the patch's Mode: Analog (three oscillators, each can be stacked
// up to 4 times, detuned: unison; a sub oscillator, noise and ring modulation), FM (four
// sine operators that modulate each other's phase, each with its own envelope), Pluck
// (a short burst of noise going round a delay line: a plucked string), Wavetable (Analog,
// but the three oscillators play a wave that the Position knob morphs), a sample (sampler.cpp),
// or Formant, Modal or Granular (modes.cpp). It then goes
// into its own filter (with a filter envelope) and amp envelope, added to its channel's
// buffer. Two LFOs, two more envelopes, velocity and the mod wheel can each be sent to
// pitch, pulse width, cutoff and so on through 8 matrix slots. A channel's buffer then goes
// through its chain of effects (up to six of twelve, in any order; one of them sends to the shared
// reverb), and the mixer gives it a level, pan and mute/solo, then a master volume, limiter and
// soft clip.
//
// Threads: one control thread calls noteOn/noteOff/setParam/...; one audio thread calls
// render() and takeStats(). Nothing here blocks or allocates.
// A second audio thread is optional (setHelper): it renders voices at the same time as the
// first, from the same list, so whichever thread is free takes the next voice.
#pragma once
#include <atomic>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "../espeak/es_words.h"
#include "livefx.h"
#include "loopfind.h"
#include "params.h"
#include "song.h"
#include "wavetables.h"

class Engine {
 public:
  static const int BLOCK = 32;        // frames per render block; modulation updates once per block
  static const int NUM_VOICES = 24;
  static const int NUM_CHANNELS = 9;          // a song's 8, and the player's own
  static const int JAM = NUM_CHANNELS - 1;     // that one: its sound is the board's, not the song's, until the song has notes on it (store.cpp)
  static const int EXTRA_BYTES = 704;          // a voice's memory for the modes in modes.cpp, sampler.cpp, drums.cpp and sing.cpp (Voice::extra)
  // The mixer's strips: the channels, then the FX channels, which play no notes but what the channels
  // send them. setParam and getParam take a strip where they say channel.
  static const int BUSES = 2, MASTER = NUM_CHANNELS + BUSES, STRIPS = MASTER + 1;   // the mixer: channels, FX channels, master
  static_assert(STRIPS == Song::STRIPS, "song.h counts the strips too");
  // A strip's number in files, where the FX channels and the master are still 8, 9 and 10, as before JAM, which comes last.
  static int stripToFile(int s) { return s < JAM ? s : s == JAM ? MASTER : s - 1; }
  static int stripFromFile(int s) { return s < JAM || s > MASTER ? s : s == MASTER ? JAM : s + 1; }

  // Call once, before anything else. `wait` sleeps about a millisecond on the control thread
  // (see Song::init); leave it out when one thread both edits and renders.
  void init(float sampleRate, void (*wait)() = nullptr);

  // ---- control thread ----  (channel is 0..7; out-of-range channels and ids are ignored)
  void noteOn(int channel, uint8_t note, uint8_t velocity);
  void noteOff(int channel, uint8_t note);
  void noteSlide(int channel, uint8_t from, uint8_t to);   // a held key becomes another one: its note glides there, the rest stay
  void setSlideTime(float seconds) { slideTime.store(seconds, std::memory_order_relaxed); }   // of noteSlide
  void noteDrop(int channel, uint8_t note);    // two notes have slid onto one key: one of them ends
  void allNotesOff(int channel = -1);          // -1 = every channel
  void setBend(int channel, float semitones);
  void setParam(int channel, int id, float value);   // clamped; global parameters ignore the channel
  float getParam(int channel, int id) const;
  void touch() { changeCount.fetch_add(1, std::memory_order_relaxed); }   // something else that is saved with the settings has changed
  uint32_t changes() const { return changeCount.load(std::memory_order_relaxed); }  // counts setParam calls
  void setMuted(bool on) { muted.store(on, std::memory_order_relaxed); }   // fades the output out/in over 3 ms
  bool quiet() const { return isQuiet.load(std::memory_order_relaxed); }   // no voices and no effect tails

  // A second thread that helps with the voices and does the reverb (on the board: a task on the other core).
  // `wake` is called from the audio thread when there is work, and must make the second thread
  // call helperWork() soon; it may be late or not come at all, the audio thread then does the
  // work itself. Without setHelper everything runs on the audio thread.
  void setHelper(void (*wake)(void *), void *arg) { wakeArg = arg; wakeHelper = wake; }
  void helperWork();
  // Voice stealing by the clock: when blocks take longer than the "CPU limit" parameter allows,
  // the oldest voices are faded out until they fit. Off unless asked for, because a PC render
  // is not in real time.
  void setGovernor(bool on) { governor = on; }

  // The sequencer: plays a pattern of `song` in a loop (Pattern mode), or the playlist (Song mode,
  // which loops at the song's end), at the "Tempo" parameter. Notes start at
  // the beginning of the block they fall in (32 samples, 0.73 ms); the position is kept in exact
  // fractions of a tick, so nothing drifts however long it plays. Notes are cut at the pattern's
  // end. Stopping releases the notes it started (and only those). A note's fine pitch is played;
  // slide notes bend the notes already sounding (see NOTE_SLIDE in song.h).
  Song song;                                   // edited by the control thread (see song.h)
  void seqPlay(int pattern, int fromTick = 0); // starts, or moves to that pattern and tick if playing
  void seqPlaySong(uint32_t fromTick = 0);     // the same, in Song mode
  void seqStop();
  void seqPattern(int pattern);                // the pattern to play; while playing it switches at once, same position
  bool playing() const { return isPlaying.load(std::memory_order_relaxed); }

  LiveFx fx;                                   // effects while a key is held (livefx.h)

  // Recording (see rec.h). seqCountIn: the next seqPlay or seqPlaySong first counts `bars` bars
  // with the metronome, playing nothing, then starts. The metronome clicks on every beat while
  // playing (higher on each bar), straight into the master output; a count-in always clicks.
  // setSongRecording: in Song mode the song does not loop at its end (a recording makes it longer).
  // setSongOnce: a song that ends stops, its last notes let go, and takeSongEnd says so once. Not while recording.
  // setAutoSkip: automations (a bit each) that play nothing (they are being recorded).
  void seqCountIn(int bars) { if (bars > 0 && bars < 256) push({EV_COUNT, (uint8_t)bars, 0, 0}); }
  void setMetronome(bool on) { metroOn.store(on, std::memory_order_relaxed); }
  void setSongRecording(bool on) { recSong.store(on, std::memory_order_relaxed); }
  void setSongOnce(bool on) { songOnce.store(on, std::memory_order_relaxed); }
  bool takeSongEnd() { return songEnded.exchange(false, std::memory_order_acq_rel); }
  void setAutoSkip(uint32_t mask) { autoSkip.store(mask, std::memory_order_relaxed); }
  // A loop region in one pattern (Pattern mode): play loops [from, to) of `pattern` instead of the
  // whole pattern (it plays on from wherever it is until it reaches `to`). to <= from clears it.
  // Cut to the pattern's length when used. Any thread.
  void setLoop(int pattern, int from, int to) {
    const bool on = pattern >= 0 && pattern < Song::PATTERNS && from >= 0 && to > from && to <= 65535;
    loopReg.store(on ? (uint64_t)pattern << 32 | (uint64_t)from << 16 | (uint64_t)to : 0, std::memory_order_relaxed);
  }
  bool loopRegion(int &pattern, int &from, int &to) const {
    const uint64_t r = loopReg.load(std::memory_order_relaxed);
    pattern = (int)(r >> 32); from = (int)(r >> 16 & 0xFFFF); to = (int)(r & 0xFFFF);
    return r != 0;
  }
  // Where the sequencer was at the start of the last block, for stamping played notes. Positions
  // are ticks in 32.32 fixed point. Any thread; written by the audio thread once a block.
  struct SeqClock {
    uint64_t sample;      // samples rendered before that block (samplesRendered)
    uint64_t pos;         // position in the pattern, or in Song mode in the song
    uint64_t inc;         // ticks a block
    uint64_t len;         // where the loop comes round (the pattern's length or loop region's end, or the song's end)
    uint64_t start;       // where it comes round to (0, or the loop region's start)
    uint64_t total;       // ticks since play started, the count-in included
    uint64_t countEnd;    // `total` where the count-in ends (0: no count-in)
    uint32_t loops;       // times the loop came round since play started
    uint64_t swing;       // Swing: ticks (32.32) the first sixteenth of each pair lasts; 0: straight (see swingMove)
    bool on, song;
    uint8_t pat;
  };
  void seqClock(SeqClock &c) const;
  // Swing: where the position `pos` (32.32 ticks) is after `real` more ticks of even time (which
  // may be negative). With swing the position runs slow through the first sixteenth of each pair
  // and fast through the second, so the notes of a pattern stay where they are written.
  static int64_t swingMove(int64_t pos, int64_t real, uint64_t swing) {
    if (!swing || !real) return pos + real;
    const double H = 24.0 * 4294967296.0, P = 2 * H, A = (double)swing, B = P - A;
    double k = floor(pos / P), ph = pos - k * P;
    const double r = k * P + (ph < H ? ph * A / H : A + (ph - H) * B / H) + real;
    k = floor(r / P); ph = r - k * P;
    return (int64_t)(k * P + (ph < A ? ph * H / A : H + (ph - A) * H / B));
  }
  // A tempo from outside (MIDI clock, see clockin.h) in 0.001 bpm, used in place of the Tempo
  // parameter while it is not 0. Any thread.
  void setClockTempo(int milliBpm) { clockMilli.store(milliBpm, std::memory_order_relaxed); }
  float tempoNow() const { return tempoMilli.load(std::memory_order_relaxed) * 0.001f; }   // the tempo in use, bpm

  // Drum kit mode: KIT_PADS keys from the patch's First key each play a drum of its own (drums.h) or a sample slot, with the
  // pad's own tuning, level, decay and choke group (a pad silences the pads of its group that are
  // still sounding: an open and a closed hat). Any thread may read; the control thread writes.
  static const int KIT_PADS = 16, SYNTH_PAD = 32;
  struct KitPad {
    uint8_t slot;         // the sample slot, 0..SAMPLE_SLOTS-1; SYNTH_PAD + a DRUM_... of drums.h; 255: nothing
    int8_t tune;          // semitones, -24..24
    uint8_t level;        // 0..100 %
    uint8_t decay;        // 0: the whole sample, the drum's usual; 1..127: fades out in 10 ms .. 4 s
    uint8_t choke;        // 0: none; 1..4: its group
    uint8_t tone = 50, snap = 50, drive = 0;   // 0..100 %, for a drum of its own: what the first two do is in drums.h
    bool operator==(const KitPad &o) const { return !memcmp(this, &o, sizeof o); }
  };
  static float kitSeconds(uint8_t decay);      // 1..127, to fade by 60 dB
  static KitPad kitDefault(int pad) { return {(uint8_t)pad, 0, 100, 0, 0}; }
  void setKitPad(int channel, int pad, KitPad k);
  KitPad kitPad(int channel, int pad) const;
  // A pad's hit: a drum sound of its own (from the SD card: hits.h), played in place of what its slot says, at the
  // loudness of the slot's drum. As setSample; at most HIT_SECONDS are kept, without the silence round it.
  static constexpr float HIT_SECONDS = 1.2f;
  void setHit(int channel, int pad, int16_t *data, uint32_t len, float rate);
  bool hasHit(int channel, int pad) const { return hits[channel][pad].load(std::memory_order_acquire) != nullptr; }

  // Ensemble (ensemble.h): channels that another synth plays. Their notes make no sound here; each is
  // given out by takeAway with the sample at which it is due. The sequencer runs these channels
  // `leadSamples` ahead, so that their notes can travel and still be on time (play then starts that
  // much later); a key played live is due at once.
  // The other synth hands them to playAway, with `at` in its own samples (one that is past: now).
  enum AwayType : uint8_t { AW_ON, AW_OFF, AW_MOVE, AW_DROP, AW_GLIDE, AW_LFO, AW_CUT, AW_ALL_OFF, AW_TYPES };
  struct Away {
    uint8_t type;         // AW_ON: key, vel, pitch. AW_MOVE: from key to key vel. AW_GLIDE (a slide note): to pitch in
                          // key + 256 vel blocks. AW_LFO: synced LFOs start. AW_CUT: the sequencer stopped or jumped,
                          // forget what it has still to start. AW_ALL_OFF: ch 255 = every channel
    uint8_t ch, key, vel;
    float pitch;
    bool seq;             // from the sequencer
    uint64_t at;
  };
  void setAway(uint8_t channels, int leadSamples);          // a bit each; any thread
  bool takeAway(Away &a);                                   // one thread
  void playAway(const Away &a);                             // one thread
  float bend(int channel) const { return 12.0f * log2f(bendRatio[channel].load(std::memory_order_relaxed)); }   // semitones

  uint64_t samplesRendered() const { return rendered; }   // audio thread (or once it is idle)

  // Samples for the Sampler mode (sampler.cpp): 16 slots, each a sound in 16-bit mono at its own
  // sample rate. setSample gives `data` (from engineBigAlloc, `len` samples) to the engine, which
  // frees it when the slot is replaced or emptied (data nullptr). Notes playing the old sound stop.
  // Control thread; it waits a block or two for the audio thread to let go of the old sound.
  static const int SAMPLE_SLOTS = 16;
  // A loop's tempo and length in beats are found here (loopfind.h); `said` is the tempo its name or file gives.
  struct Sample { int16_t *data; uint32_t len; float rate; LoopInfo loop; SoundHit *hits; int hitCount; float gain = 1, most = 1; };   // gain: a hit's, to an even loudness; most: so that its peak stays with the other drums'
  void setSample(int slot, int16_t *data, uint32_t len, float rate, float said = 0);
  const Sample *sample(int slot) const;
  // The slices a Sampler channel plays (control thread): at[0] = 0 to at[n] = the end, in samples; returns n, 0 if it
  // is not sliced. at: SLICES_MAX + 1. The first is on the root key. And the tempo the sound is taken to have, or 0.
  int slices(int channel, uint32_t *at) const;
  float sliceTempo(int channel) const;
  // Voice mode (sing.cpp): a channel's words, as es_words() makes them (copied); nullptr: none.
  // `sounds`: es_sounds(), which stays where it is. Control thread, waits like setSample. Each note sings the next syllable.
  struct Words;
  void setWords(int channel, const EsWords *w, const uint8_t *sounds);
  int syllables(int channel) const;
  // Imported wavetables: the Wavetable mode's tables User 1 to User 4 (`user` 0..3; see wavetables.h).
  // importTable builds one from `count` single cycles of `len` samples (2..4096) one after another;
  // clearTable empties it. Control thread; takes a moment (about 0.1 s on the board). A note
  // playing the table while it changes may click.
  void importTable(int user, const int16_t *cycles, int count, int len);
  void clearTable(int user);
  // A user table's frames (WT_FRAMES * WT_FRAME_LEN samples) and their gains (WT_FRAMES), to save and load.
  int16_t *tableData(int user) { return wtBuf + (WT_BUILT_IN + user) * WT_FRAMES * WT_FRAME_LEN; }
  float *tableGains(int user) { return wtGain + (WT_BUILT_IN + user) * WT_FRAMES; }
  // Parameters moved by automation clips since the last call: a bit per parameter id, in words of 32
  // (word `w` holds ids 32w..32w+31), for channel `ch` (globals on channel 0). For the pages' knobs.
  uint32_t takeAutoMarks(int ch, int w) { return autoMarks[ch][w].exchange(0, std::memory_order_relaxed); }
  static const int MARK_WORDS = (PARAM_COUNT + 31) / 32;
  float paramNow(int ch, int id) const { return cur[slot(ch, id)][id]; }   // where it has glided to (for tests)

  // A snapshot of the output (SCOPE_LEN mono samples), for tests and a scope display.
  // scopeStart() asks for one; scopeTake() returns it once it is complete, else nullptr.
  static const int SCOPE_LEN = 4096;
  void scopeStart() { int idle = 0; scopeState.compare_exchange_strong(idle, 1); }
  // For the displays: one channel's sound after its fader (mono, the mix's scale) copied into
  // `buf` (len a power of two) as it is rendered. tapChannel(-1) stops it; tapCount() is how many
  // samples were ever written (its low bits are the place).
  void setChannelTap(int16_t *buf, uint32_t len) { tapBuf = buf; tapMask = len - 1; }
  void tapChannel(int ch) { tapCh.store(ch, std::memory_order_relaxed); }
  // The same for the whole mix, before the master volume (at the level the default volume gives), so the
  // lights and screens still move with the volume at 0. Off costs nothing.
  void setMixTap(int16_t *buf, uint32_t len) { mixTapBuf = buf; mixTapMask = len - 1; }
  void tapMix(bool on) { mixTapOn.store(on, std::memory_order_release); }
  uint32_t mixTapCount() const { return mixTapWritten.load(std::memory_order_acquire); }
  uint32_t tapCount() const { return tapWritten.load(std::memory_order_acquire); }
  // For the displays: the notes that started (keys, the page, MIDI, the sequencer), newest last in a
  // ring of NOTE_RING. noteCount() is how many ever started; note(i) is the i-th (i < noteCount(),
  // and within NOTE_RING of it). Written by the audio thread only.
  struct NoteEvent { uint8_t ch, key, vel; };
  static const int NOTE_RING = 32;
  uint32_t noteCount() const { return noteWritten.load(std::memory_order_acquire); }
  NoteEvent note(uint32_t i) const { return noteRing[i & (NOTE_RING - 1)]; }
  // For the displays: each channel's loudest moment after its fader since the last call, 0..255
  // (square-root scale, as Stats::level). Apart from the meter's own figures. One reader.
  // The displays have 8 bars: JAM is in the last one.
  void channelPeaks(uint8_t *out) {
    for (int ch = NUM_CHANNELS - 1; ch >= 0; ch--) {
      const float x = sqrtf(dispPeak[ch].exchange(0, std::memory_order_relaxed)) * 255.0f;
      const uint8_t v = x > 255.0f ? 255 : (uint8_t)x;
      if (ch == JAM) out[JAM - 1] = v; else if (ch < JAM - 1 || v > out[ch]) out[ch] = v;
    }
  }
  // For the displays: one frame of a wavetable (table 0..WT_TABLES-1, frame 0..WT_FRAMES-1) at its
  // level with 32 harmonics, 512 samples; nullptr before init.
  const int16_t *wavetableFrame(int table, int frame) const {
    return wtBuf ? wtBuf + ((size_t)table * WT_FRAMES + frame) * WT_FRAME_LEN + WT_LEVEL_AT[5] : nullptr;
  }
  const int16_t *scopeTake() { int full = 2; return scopeState.compare_exchange_strong(full, 0) ? scopeBuf : nullptr; }

  // ---- audio thread ----
  // Fills `out` with interleaved stereo 16-bit frames. `frames` must be a multiple of BLOCK.
  void render(int16_t *out, int frames);

  struct Stats {
    float cpu;        // share of real time spent rendering, 0..1, averaged since the last call
    float peak;       // the slowest single block, same scale
    float perVoice;   // average cost of one sounding voice, same scale
    float effects;    // the audio thread's time outside voices (inserts, mixer, echo, limiter; the reverb when the second thread did not take it)
    float inserts;    // the insert effects' part of `effects`
    float second;     // work done by the second thread (voices and the reverb), same scale (cpu is the audio thread alone)
    float helperShare;   // the second thread's part of the voice work, 0..1
    uint8_t voices;   // voices sounding now
    uint8_t level[NUM_CHANNELS];   // each channel's loudest moment after its fader, 0..255
    // Sequencer, at the end of the last block.
    bool playing, songMode;
    uint8_t pattern;
    uint32_t pos8;        // position in the pattern (Song mode: the song), in 1/256 of a tick
    uint32_t playTicks;   // whole ticks played since play started (not wrapped by the loop)
    uint32_t playSamples; // samples rendered since play started
    uint32_t seqNotes;    // notes the sequencer has started since play started
    bool countIn;         // counting in (playing nothing yet)
  };
  Stats takeStats();

 private:
  static const int OSCS = 3, UNISON_MAX = 4, SLOTS = 8, FM_OPS = 4;
  static const int KS_LEN = 2048;              // longest string: 21.5 Hz at 44.1 kHz

  struct Voice {
    bool active = false, primed = false;        // primed: the ramps below have a starting point
    uint8_t ch = 0, note = 0;
    uint8_t stage = 0, fStage = 0, mStage[2] = {0, 0};   // envelope stages: amp, filter, mod 1 and 2
    uint32_t phase[OSCS][UNISON_MAX] = {};      // oscillator phases; the whole 32-bit range is one cycle
    uint32_t subPhase = 0, noise = 1, lfoPhase[2] = {0, 0};
    float inc = 0;                              // the note's cycles per sample, before bend and modulation
    // Pitch in semitones (69 = A4, with the note's fine pitch), and the glide towards pitchTo:
    // glideStep semitones a block for glideLeft more blocks. `note` stays the key that ends the voice.
    float pitch = 0, pitchTo = 0, glideStep = 0;
    int glideLeft = 0;
    float incNow[OSCS] = {};                    // each oscillator's cycles per sample when the last block ended
    float oscGain[OSCS] = {}, subGain = 0, noiseGain = 0, ringGain = 0;   // mix gains when the last block ended
    uint32_t widthNow[OSCS] = {};               // pulse widths when the last block ended
    float syncHold[UNISON_MAX] = {};            // synced oscillator 2: its output runs one sample late
    float level = 0, gain = 0;                  // amp envelope; the gain in use when the last block ended
    float vel = 1.0f, velRaw = 1.0f;            // loudness from velocity; velocity 0..1 for the matrix
    float fLevel = 0, mLevel[2] = {0, 0};       // filter and mod envelopes
    float lfoFade = 1, random = 0;              // LFO 1's fade-in, 0..1; the matrix's Random: one number a note, -1..1
    float bend = 0;                             // FM from 2 as the last block ended
    float lfoHeld[2] = {0, 0};                  // the "Random" LFO wave's current value
    float ic1 = 0, ic2 = 0, ic3 = 0, ic4 = 0;   // filter state (ic3/ic4: second stage of the 24 dB mode)
    float a1 = 0, a2 = 0, a3 = 0;               // filter coefficients at the end of the last block
    uint8_t mode = 0;                           // the patch's Mode when the note started
    // FM: each operator's phase, envelope, and its pitch and level when the last block ended.
    uint32_t fmPhase[FM_OPS] = {};
    uint8_t fmStage[FM_OPS] = {};
    float fmLevel[FM_OPS] = {}, fmInc[FM_OPS] = {}, fmGain[FM_OPS] = {};
    float fmOut1 = 0, fmOut2 = 0;               // operator 4's last two samples, for its feedback
    // Pluck: the string (a delay line of KS_LEN samples), where it is being written, how much of
    // the pick's noise is still to go in, and the state of the three small filters in its loop.
    float *ks = nullptr;
    int ksPos = 0, ksFill = 0;
    float ksIn1 = 0, ksOut1 = 0, ksPrev = 0, ksPick = 0, ksKeep = 0;
    float wtPos = 0;                            // Wavetable: the position when the last block ended, 0..7
    float ksMean = 0, ksTone = 1;               // the pick noise's average (left out), and the pick filter it was worked out for
    // Sampler: the sound the note started with (it stops if its slot changes). Where it is playing: SamplePlay.
    const Sample *smp = nullptr;
    uint8_t smpSlot = 0;
    float kitDecay = 1;                         // Drum kit: what is left of the level after a block
    uint8_t kitChoke = 0;                       // and the pad's choke group
    // Fold (foldBlock): what the block is ramping away from, the last sample before the fold, its steady part.
    float foldDrive = 1, foldWet = 0, foldSide = 0, foldLast = 0, foldDc = 0;
    void *extra = nullptr;                      // EXTRA_BYTES in PSRAM: a sample's, Formant's, Modal's or Granular's memory
    uint32_t started = 0;
  };
  struct Event { uint8_t type, ch, a, b; };
  enum { EV_ON, EV_OFF, EV_SLIDE, EV_DROP, EV_ALL_OFF, EV_PLAY, EV_STOP, EV_PATTERN, EV_PLAY_SONG, EV_COUNT };
  // EV_SLIDE: from a to b. EV_PLAY: ch = pattern, a + 256 b = tick. EV_PLAY_SONG: a + 256 b + 65536 ch = tick. EV_COUNT: ch = beats.

  // Rates are per block. `seen` is the four knob positions they were worked out from: an
  // envelope is only worked out again when one of its own knobs has moved (expf is slow).
  struct EnvCoefs { float attackStep, decayCoef, sustain, releaseCoef, seen[4]; };
  // What a channel's parameters work out to; recalculated only when one of them moves.
  struct ChanCoefs {
    uint8_t mode;
    uint8_t play;                              // PLAY_POLY, PLAY_MONO or PLAY_LEGATO
    int glideBlocks;                           // the Glide knob in blocks; 0 = off
    uint8_t wave[OSCS], sync, subWave, unison, filterType, lfoWave[2], lfoKey[2];
    uint8_t fmAlgo;
    EnvCoefs fmEnv[FM_OPS];
    float fmCoarse[FM_OPS], fmRatio[FM_OPS], fmLevel[FM_OPS], fmFeedback;
    uint8_t wtTable;
    float wtPos;                               // the Position knob in frames, 0..7
    float plDecay, plDamp, plTone, plGain;     // seconds to fade; loop damping 0..0.5; pick filter and its make-up gain
    uint8_t smpSlot, smpLoop, smpToEnd, smpFit, smpBeats;   // smpBeats: 0 = as found
    uint32_t smpRev;                           // counts up when a stepped parameter moves: SamplePlay is worked out again
    float smpFade;                             // seconds
    uint8_t smpSlice, smpKey;                  // SLICE_...; the root key: the first slice's
    float smpDetail;
    float fold, foldSide, voVowel, voShift;    // voShift in octaves
    uint8_t moMat;
    float moLoss, moDamp, moHard;              // moLoss: what the lowest partial loses a sample
    float grPos, grSpeed, grSize, grDensity, grSpray, grGain;   // seconds; grains at once
    uint8_t kitKey;                            // Drum kit: the first pad's key
    uint8_t lfoSync[2];                        // each LFO's Sync choice (0: its own rate)
    float smpStart, smpEnd, smpLoopAt;         // knob positions 0..1
    float smpRoot;                             // the root key's cycles per sample (as Voice::inc)
    float smpScale;                            // the sample's step at the root key, per Hz of its rate
    uint8_t cost;                              // what one voice of this channel costs (see OSC_BUDGET)
    uint8_t slots;                             // matrix slots in use
    struct { uint8_t src, dst; float amt; } slot[SLOTS];
    uint32_t lfoInc[2];                        // LFO phase step per block
    float lfoFade;                             // LFO 1's fade-in: what a block adds (1: no fade)
    float bend;                                // FM from 2: how far oscillator 2 pushes oscillator 1, in cycles
    float lfoRateSeen[2], plDecaySeen;         // the knob positions lfoInc and plDecay were worked out from
    EnvCoefs amp, filt, mod[2];
    float semis[OSCS];                         // octave + semitone knobs, in semitones
    float ratio[OSCS], level[OSCS], width[OSCS];
    float ring, sub, noise;
    float uniRatio[UNISON_MAX], uniGain;       // each stacked copy's detune; gain that keeps loudness level
    float cutIdx, envIdx, keyIdx;              // cutoff, envelope depth and key tracking as steps in gTab
    float res, k;                              // resonance 0..1 and the filter damping it gives
    float gainL, gainR, revSend, send[BUSES];  // mixer targets
    bool silent;                               // muted, or another channel is soloed
    // Insert effects (see insertBlock).
    struct {
      uint8_t order[6], n;                     // the chain: the effects (FX_...) that are switched on, first to last
      uint16_t on;                             // the same, a bit each (1 << FX_...)
      uint8_t cpKey;                           // whose level the compressor follows: 0 its own, or a channel from 1
      uint8_t fltType, trmPan, trmSync;
      float fA1, fA2, fA3, fK;                 // filter
      uint32_t phInc, flInc, trmInc;           // LFO steps per block
      float phMid, phSwing, phFb, phMix;       // phaser: its sweep in gTab steps
      float flSwing, flFb, flMix;
      float crStep, crInc, crMix;              // bitcrusher: the size of a step, and its rate against the engine's
      float limGain, limCeil, limRel, trmDepth;
      float echoFb, echoAmt, echoTimeSeen;
      int echoLen, echoFree;                   // the echo in samples: in use, and by its own Time
      float rateSeen[4];                       // knob positions phInc, flInc, trmInc and limRel were worked out from
      float drvPre, drvPost, drvK;             // gain into the clipper, gain after it, tone filter
      float lowG, lowK, highG, highK;          // shelves: gain - 1 and the filter coefficient
      float a1, a2, a3, m1;                    // the mid band
      float cpThr, cpSlope, cpAtk, cpRel, cpMakeup, cpSeen[2];
      uint32_t choInc;
      float choSwing, choMix, choRateSeen;
      float wet[FX_TYPES];                     // each effect's Mix (FX_MIX)
    } ins;
  };
  struct MixGains { float l = 0, r = 0, rev = 0, send[BUSES] = {}; };
  // A channel's insert effects: what the block is ramping away from, and what the effects remember.
  struct InsState {
    uint16_t was = 0;                          // the effects that ran in the last block
    int tail = 0;                              // blocks still to run once the channel has gone silent
    float wet[FX_TYPES] = {};                  // each effect's Mix at the end of the last block
    float drvPre = 0, drvPost = 0, drvK = 0, drvLp = 0;
    float lowG = 0, lowK = 0, lowS = 0, highG = 0, highK = 0, highS = 0;
    float a1 = 0, a2 = 0, a3 = 0, m1 = 0, ic1 = 0, ic2 = 0;
    float cpGr = 0, cpGain = 1;                // gain reduction (in octaves of level, 0 or less) and the gain in use
    uint32_t choPhase = 0;
    float choD1 = 0, choD2 = 0, choMix = 0;
    int choPos = 0;
    bool choDirty = false;                     // the chorus's delay line may hold old sound
    int16_t *cho = nullptr;
    float fA1 = 0, fA2 = 0, fA3 = 0, fK = 0, fIc1 = 0, fIc2 = 0;       // filter
    uint32_t phPhase = 0, flPhase = 0, trmPhase = 0;
    float phA = 0, phFb = 0, phMix = 0, phLast = 0, phZ[4] = {};       // phaser: allpass coefficient, feedback, mix, memories
    float flD = 0, flFb = 0, flMix = 0;                                // flanger
    int flPos = 0;
    bool flDirty = false;
    int16_t *fl = nullptr;
    float crHeld = 0, crPos = 1, crMix = 0;                            // bitcrusher
    float limGr = 1, trmGain = 1, pan = 0;                             // limiter; tremolo (pan: what it adds to the pan, -1..1)
    // Echo: `fill` is how much of its line holds sound from since it was switched on (the rest is old
    // and counts as silence), `quiet` the samples since something was last written to it.
    int echoPos = 0, fill = 0, quiet = 0;
    float echoFb = 0, echoAmt = 0;
    int16_t *echo = nullptr;
  };

  static const int SEQ_HELD = 64;
  struct SeqHeld { struct { uint8_t ch, key; uint64_t end; } note[SEQ_HELD]; int n; };   // notes the sequencer started, and when they end (seqPos ticks)

  void push(Event e);
  // A key goes down or up on a channel (from a page, MIDI or the sequencer). These follow the
  // channel's Play mode and Glide; startNote and releaseNote below do the voice work.
  void noteStart(int ch, uint8_t key, uint8_t velocity, float pitch);
  void noteEnd(int ch, int key);
  void noteMove(int ch, uint8_t from, uint8_t to);   // noteSlide's work
  void dropOne(int ch, uint8_t key);
  void slideTo(int ch, float pitch, int blocks);   // a slide note: bends the channel's held voices
  Voice *startNote(uint8_t ch, uint8_t note, uint8_t velocity, float pitch, Voice *v = nullptr);
  void glideTo(Voice &v, float pitch, int blocks);
  Voice *heldVoice(int ch);                    // the newest voice of the channel whose key is still down
  void releaseNote(int ch, int note);          // ch 255 and note 255: every channel / every note
  void seqBlock();
  // whose: the channels it plays: SEQ_HERE, SEQ_AWAY (another synth plays them) or SEQ_SUNG (words, whose consonants come before the beat)
  enum Whose : uint8_t { SEQ_HERE, SEQ_AWAY, SEQ_SUNG };
  Whose whose(int ch) const { return isAway(ch) ? SEQ_AWAY : sungNowMask >> ch & 1 ? SEQ_SUNG : SEQ_HERE; }
  SeqHeld &heldOf(Whose w) { return w == SEQ_AWAY ? aw->held : w == SEQ_SUNG ? aw->sung : seqHeld; }
  void seqRun(uint64_t from, uint64_t to, Whose who);
  void seqSung(uint64_t start, uint64_t len, bool once);
  void seqPart(const Song::Buf &b, int64_t start, int64_t offset, int64_t end, uint64_t from, uint64_t to, bool slides, Whose who);
  void seqRange(uint64_t &start, uint64_t &end) const;       // where the loop runs, in either mode
  void seqAhead(uint64_t start, uint64_t len);
  void seqRelease(SeqHeld &h);
  void seqAwayStart();
  void changeAway(uint8_t channels);
  void sendAway(uint8_t type, int ch, int key = 0, int vel = 0, float pitch = 0);
  void runAway(const Away &a);
  void awayBlock();
  bool isAway(int ch) const { return awayNow >> ch & 1; }
  void seqReleaseAll();
  void seqAuto(uint64_t pos);
  void seqAutoPattern(uint64_t pos);
  void metroSpan(uint64_t from, uint64_t to);
  uint64_t seqStep(uint64_t pos, uint64_t real) const;   // `pos` after `real` ticks of even time (Swing)
  void updateTempo();
  uint32_t lfoRate(const ChanCoefs &c, int l) const { return c.lfoSync[l] ? syncInc[c.lfoSync[l]] : c.lfoInc[l]; }
  void followParams();
  void updateChannel(int ch, bool steps);
  void renderVoice(Voice &v, float *out);
  void workVoices(float (*bufs)[BLOCK], uint32_t &usedMask, uint32_t &ticks);
  void effectBlock(int ch, InsState &s, uint8_t fx, bool first, float *x, const float *keys, float link);
  void mixedEffect(int ch, InsState &s, uint8_t fx, bool first, float *x, const float *keys, float link);
  void insertBlock(int ch, float *x, const float *keys);
  void masterBlock(float *left, float *right, const float *keys, bool revOn);
  float reverbSendOf(int ch) const;
  void masterReverb(float *left, float *right);
  bool chainBlock(int ch, bool fed, const float *keys);        // the chain with its tail; false when there is nothing to hear
  void mixStrip(int ch, float *left, float *right);
  int revBus = -1;                             // the strip that the reverb comes back on: the master, else the one FX channel that has it; -1: straight into the mix
  int echoLength(int ch) const;                // in samples, from its Sync or Time
  float gAt(float idx) const;
  void analogSource(Voice &v, const ChanCoefs &c, float base, const float *mod, float *tmp);
  void fmSource(Voice &v, const ChanCoefs &c, float base, const float *mod, float *tmp);
  void pluckSource(Voice &v, const ChanCoefs &c, float base, float *tmp);
  void samplerSource(Voice &v, const ChanCoefs &c, float base, float *tmp);
  void drumStart(Voice &v, const KitPad &k);   // drums.cpp
  void drumSource(Voice &v, float base, float *tmp);
  void sampleStart(Voice &v, const Sample *before);
  bool sliceStart(int ch, uint8_t key, uint8_t velocity, float fine);
  static int sampleSlices(int how, float detail, int beats, const Sample *s, uint32_t *at);
  void samplePlan(Voice &v, const ChanCoefs &c);
  bool sampleLoops(const Voice &v) const;
  static void bendRun(int wave, float *out, uint32_t &phase, uint32_t inc, int32_t dinc, float g, float dg, const int16_t *tab,
                      uint32_t width, int32_t dwidth, const float *by, float depth, float dDepth);
  void foldBlock(Voice &v, float fold, float offset, float *x);
  void formantBlock(Voice &v, const ChanCoefs &c, float base, const float *mod, float *x);
  void modalStrike(Voice &v, const ChanCoefs &c);
  void modalSource(Voice &v, const ChanCoefs &c, float base, float *tmp);
  void singStart(Voice &v);
  void singEnd(Voice &v);
  void singStop();
  bool singWaits(Voice &v);                    // a block passes; true: its syllable is not due yet
  bool singOver(const Voice &v) const;
  static uint8_t &singStage(Voice &v);         // its amp envelope's own stage: the consonants after the key is let go are not faded
  void singBlock(Voice &v, const ChanCoefs &c, float base, float *x);
  void wordsFrom(bool inSong, int pattern, uint32_t tick);
  void grainSource(Voice &v, const ChanCoefs &c, float base, const float *mod, float *tmp);
  float lfoStep(int wave, uint32_t &phase, uint32_t inc, float &held, uint32_t &random);
  float randomUnit() { rng = rng * 1664525u + 1013904223u; return (float)(int32_t)rng * (1.0f / 2147483648.0f); }
  void updateMixer();
  void updateGlobal();
  void renderBlock(float *left, float *right);
  void reverbBlock(float *x);
  static int slot(int ch, int id) { return PARAM_INFO[id].scope == PS_GLOBAL ? 0 : ch; }

  float sr = 44100, invSr = 1.0f / 44100;
  Voice voices[NUM_VOICES];
  uint32_t noteCounter = 0;
  // Mono and Legato: the keys held down on each channel, the last one on top. Letting go of the
  // top key goes back to the one under it.
  static const int MONO_KEYS = 8;
  struct MonoKey { uint8_t key; float pitch; };
  MonoKey monoKeys[NUM_CHANNELS][MONO_KEYS];
  int monoN[NUM_CHANNELS];
  float lastPitch[NUM_CHANNELS];               // each channel's last note, where a glide starts; -1: none yet
  float incA4 = 0;                             // A4 (440 Hz) in cycles per sample
  float kitScale = 0;                          // Drum kit: a sample's step per Hz of its rate, for a voice at middle C
  KitPad kit[NUM_CHANNELS][KIT_PADS];
  // Tempo: the Tempo parameter, or the clock's (setClockTempo). syncInc is an LFO's phase step a
  // block for each Sync choice; an echo's length follows its own Sync choice.
  std::atomic<float> slideTime{0.12f};
  std::atomic<int> clockMilli{0}, tempoMilli{120000};
  int clockSeen = 0, echoMilli = 0;
  uint32_t syncInc[16] = {};
  // Swing (seqStep): the first sixteenth of a pair lasts swingA ticks (32.32) of even time, 0 when
  // straight; the k's are the two halves' speeds and their inverses, in 2.30 fixed point.
  uint64_t swingA = 0;
  float swingOf = -1;                          // the Swing they were worked out for
  uint32_t swingK[4] = {};

  // Parameters: `target` is written by the control thread, `cur` follows it on the audio thread.
  // Global parameters live in channel 0's row.
  // (`target` is in PSRAM, made in init: it is read only while something changes.)
  std::atomic<float> (*target)[PARAM_COUNT] = nullptr;
  float cur[STRIPS][PARAM_COUNT];
  std::atomic<uint32_t> dirty{0};              // one bit per channel whose targets changed
  uint32_t moving = 0;                         // channels still gliding to their targets
  std::atomic<uint32_t> changeCount{0};
  std::atomic<uint32_t> autoMarks[STRIPS][(PARAM_COUNT + 31) / 32] = {};
  std::atomic<float> bendRatio[NUM_CHANNELS];
  std::atomic<bool> muted{false}, isQuiet{true}, isPlaying{false};
  float smoothK = 1;
  float cutBase = 0, cutSpan = 0;              // the cutoff knob's range as steps in gTab

  // Note events, control thread -> audio thread (single writer, single reader).
  static const uint32_t EVQ = 128;
  Event evq[EVQ];
  std::atomic<uint32_t> evHead{0}, evTail{0};

  ChanCoefs cc[STRIPS];
  MixGains mix[STRIPS];                        // mixer gains in use (they ramp to the targets)
  struct {
    float revFb, revDamp, vol, cpuLimit;
    float revAp, revOut, revShimmer;            // the reverb type's allpass gain, output trim and shimmer feedback
    int revPre;                                 // its pre-delay, in samples
  } g;
  float volNow = 0, muteNow = 1, limiterGain = 1, limiterRelease = 0;

  // Wave tables, 1024 samples plus one repeat of the first. Saw comes in 10 versions with
  // 1, 2, 4 ... 400 harmonics, so that no note has harmonics above half the sample rate.
  // Square is two saws half a cycle apart.
  static const int TAB = 1024, SAW_TABLES = 10;
  int16_t sineTab[TAB + 1];
  int16_t sawTab[SAW_TABLES][TAB + 1];

  // Filter coefficient g = tan(pi * f / sr) for f = 20 Hz * 2^(i/16), up to 0.45 * sr.
  static const int GT_MAX = 176;
  float gTab[GT_MAX];
  int gtN = 0;

  float chanBuf[STRIPS][BLOCK];
  InsState ins[STRIPS + 1];                     // the master's left side is ins[MASTER], its right side the one after it
  float mastL = 1, mastR = 1;                  // the master's auto-pan
  static const int CHO_LEN = 1024;             // a chorus delay line (23 ms at 44.1 kHz), a power of two
  int16_t *choBuf = nullptr;                   // every channel's chorus line, then every flanger line, allocated in init
  float choBase[2] = {0, 0};                   // the chorus's two delays at rest, in samples
  float toneBase = 0, toneSpan = 0, midBase = 0, midSpan = 0;   // knob ranges as steps in gTab, like cutBase
  float fltBase = 0, fltSpan = 0;
  float eqLowIdx = 0, eqHighIdx = 0;
  float ratioBase = 0, ratioSpan = 0;          // the compressor's Ratio knob as powers of two

  // The voices of one block, shared by the two audio threads. The audio thread lists them,
  // sets jobsLeft, and both threads take voices by counting it down; jobsDone counts the
  // finished ones. The helper adds its voices to buffers of its own, so that the two never
  // write to the same place; everything else the helper touches belongs to its voice.
  Voice *jobs[NUM_VOICES];
  std::atomic<int32_t> jobsLeft{0}, jobsDone{0};
  float helpBuf[NUM_CHANNELS][BLOCK];
  uint32_t helpUsed = 0, helpTicks = 0;   // written by the helper; read once it has finished
  void (*wakeHelper)(void *) = nullptr;
  void *wakeArg = nullptr;

  // Voice stealing by the clock (setGovernor).
  bool governor = false;
  int budgetNow = 0, budgetHold = 0, budgetWait = 0;
  float fxLoad = 0;                            // Live FX: ticks a block, evened out (it works on every 4th)
  int fxHold = 0;
  float loadAvg = 0, blockShare = 0;           // recent block time as a share of real time; 1 / a block's ticks
  // Each channel's own two LFOs. They never stop, and every voice whose LFO is set to
  // "Restart: Never" reads them, so a chord's vibrato moves together.
  uint32_t chanLfoPhase[NUM_CHANNELS][2];
  float chanLfo[NUM_CHANNELS][2], chanLfoHeld[NUM_CHANNELS][2];
  uint32_t rng = 12345;
  // The reverb runs one block behind the mixer, so that the second thread can work on it while
  // this one renders voices: revIn takes this block's sends, revWork holds the last block's,
  // which the reverb turns into its output in place. (Its pre-delay is a block shorter to make
  // up for it; a type without pre-delay comes 0.7 ms later, which a reverb does not show.)
  // revJob: 0 nothing to do, 1 waiting to be taken, 2 taken, 3 done. Whichever thread takes it
  // first does it (reverbJob); the audio thread takes it itself if the helper has not come.
  float revBuf[2][BLOCK] = {};
  float *revIn = revBuf[0], *revWork = revBuf[1];
  std::atomic<int> revJob{0};
  uint32_t revHelpTicks = 0;                   // written by the helper when it did the reverb; read once it is done
  float revPeak = 0;                           // the reverb's loudest output sample of the block
  // The reverb sleeps (costs nothing) once nothing was sent to it and its output stayed silent
  // for REV_SLEEP blocks: longer than anything takes to come through its delay lines.
  static const int REV_SLEEP = 600;
  int revQuiet = 0;
  bool revFed = false;                         // something was sent to the reverb in the block just mixed
  bool reverbJob(bool helper);

  static const int DELAY_MAX = 96000;          // 2 s at 48 kHz (a synced echo of a whole note at 120 bpm)
  int16_t *echoBuf = nullptr;                  // every channel's echo line, allocated in init (see engineBigAlloc)
  float *ksBuf = nullptr;                      // every voice's string, allocated in init
  uint8_t *extraBuf = nullptr;                 // every voice's `extra`
  int16_t *wtBuf = nullptr;                    // the wavetables (see wavetables.h), allocated and worked out in init
  float wtGain[WT_TABLES * WT_FRAMES];
  std::atomic<Sample *> smp[SAMPLE_SLOTS] = {};   // the Sampler's sounds (setSample)
  static const int HIT_SLOT = 64;                 // Voice::smpSlot from here on: the hit of a pad (setHit)
  std::atomic<Sample *> hits[NUM_CHANNELS][KIT_PADS] = {};
  const Sample *soundOf(const Voice &v) const { return (v.smpSlot < HIT_SLOT ? smp[v.smpSlot] : hits[v.ch][v.smpSlot - HIT_SLOT]).load(std::memory_order_acquire); }
  void swapSample(std::atomic<Sample *> &at, Sample *s);

  // The reverb (reverbBlock). Its delay lines live in PSRAM (internal RAM is for Wi-Fi); the
  // type scales their lengths, up to 2.3 times the Freeverb lengths.
  static const int COMB_MAX = 3720, AP_MAX = 1280;          // 1617 and 556 times 2.3, rounded up
  static const int PRE_MAX = 4096, SHIM_LEN = 4096, SHIM_GRAIN = 1764;   // pre-delay up to 90 ms; shimmer grains 40 ms
  float *combBuf[8] = {}, *apBuf[4] = {}, *preBuf = nullptr, *shimBuf = nullptr;
  float combStore[8];
  int combPos[8], apPos[4], combLen[8], apLen[4], prePos = 0, shimPos = 0, shimPhase = 0;
  float shimHpIn = 0, shimHpOut = 0, shimLp = 0, shimLp2 = 0;
  int revType = -1, revClear = 0;              // the type in use; delay lines still to clear after a change
  void setReverbType(int type);

  // Meter accumulators (audio thread only).
  uint32_t ticksTotal = 0, ticksVoices = 0, ticksPeak = 0, blocks = 0, voiceBlocks = 0;
  uint32_t ticksHelpFx = 0;                    // the reverb, when the helper did it
  uint32_t ticksWork = 0, ticksHelper = 0, ticksInserts = 0;   // voice work on both threads; the helper's part; inserts
  uint8_t voicesNow = 0;
  float chanPeak[NUM_CHANNELS];
  std::atomic<float> dispPeak[NUM_CHANNELS] = {};   // channelPeaks(): written here, taken by the display
  // The displays' channel tap (setChannelTap): one channel after its fader, mono, into a ring.
  int16_t *mixTapBuf = nullptr;
  uint32_t mixTapMask = 0;
  std::atomic<bool> mixTapOn{false};
  std::atomic<uint32_t> mixTapWritten{0};
  int16_t *tapBuf = nullptr;
  uint32_t tapMask = 0;
  std::atomic<uint32_t> tapWritten{0};
  std::atomic<int> tapCh{-1};
  NoteEvent noteRing[NOTE_RING] = {};
  std::atomic<uint32_t> noteWritten{0};

  // Sequencer state (audio thread). Positions are ticks in 32.32 fixed point.
  bool seqOn = false, seqSong = false;         // playing; in Song mode
  uint8_t seqPat = 0;
  uint64_t seqPos = 0, seqInc = 0;             // position in the pattern or song; step per block (from the tempo)
  uint64_t seqTotal = 0;                       // position since play started, not wrapped
  uint32_t seqSamples = 0, seqStarted = 0;
  int seqMilliBpm = 0;                         // the tempo seqInc was worked out for, in 0.001 bpm
  SeqHeld seqHeld = {};
  // Ensemble. The channels played elsewhere have a sequencer position of their own, awayLag ticks
  // (32.32) ahead of seqPos; seqWait holds the channels here back when play starts.
  static const uint32_t AWAY_RING = 256, AWAY_PEND = 128;
  struct AwayRooms { SeqHeld held, sung; Away out[AWAY_RING], in[AWAY_RING], pend[AWAY_PEND]; };
  AwayRooms *aw = nullptr;                     // in PSRAM
  std::atomic<uint32_t> awayWant{0};           // setAway: channels + 256 * blocks ahead
  uint8_t awayNow = 0;
  bool awaySeq = false;                        // what sendAway is given comes from the sequencer
  uint32_t awayLead = 0, seqWait = 0;          // blocks
  uint64_t awayPos = 0, awayLag = 0, awayAt = 0;   // awayAt: when what the sequencer sends is due
  int awayPendN = 0;
  std::atomic<uint32_t> awayOutHead{0}, awayOutTail{0}, awayInHead{0}, awayInTail{0};
  // Voice mode. The channels that sing have a sequencer position of their own too, SUNG_LEAD ahead of seqPos.
  std::atomic<Words *> words[NUM_CHANNELS] = {};
  std::atomic<uint32_t> wordStart[NUM_CHANNELS] = {};   // the syllable that play starts with
  uint32_t wordNext[NUM_CHANNELS] = {};        // the syllable after the last one sung, counted on through the repeats
  int64_t wordBeat[NUM_CHANNELS] = {};         // when that one was due, in samples
  uint16_t sungNowMask = 0;
  bool sungNow = false, sungOn = false;        // a note is being started ahead of its time; sungPos is in use
  int sungDue = 0;                             // blocks until that note's own time
  uint64_t sungPos = 0;
  uint32_t sungLead() const { return (uint32_t)(0.36f * sr) / BLOCK; }   // blocks
  uint32_t seqLoops = 0;                       // times the loop came round since play started
  uint32_t seqCount = 0;                       // blocks of count-in left
  uint8_t countNext = 0;                       // bars of count-in for the next play (EV_COUNT)
  uint64_t countEnd = 0;
  std::atomic<bool> metroOn{false}, recSong{false}, songOnce{false}, songEnded{false};
  std::atomic<uint64_t> loopReg{0};            // setLoop
  void seqBounds(uint64_t &start, uint64_t &end) const;   // Pattern mode: where the loop runs (32.32)
  std::atomic<uint32_t> autoSkip{0};
  // The metronome's click: a decaying sine (a two-pole oscillator), started by metroSpan.
  float clickAmp = 0, clickDecay = 0, clickY1 = 0, clickY2 = 0, clickK = 0;
  uint64_t rendered = 0;                       // samples rendered since init
  std::atomic<uint32_t> clockSeq{0};           // the clock: a sequence lock (odd while it is written)
  SeqClock clockPub{};

  std::atomic<int> scopeState{0};              // 0 idle, 1 filling, 2 complete
  int16_t *scopeBuf = nullptr;
  int scopeFill = 0;
};
