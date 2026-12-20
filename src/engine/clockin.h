// Following a MIDI clock: works out the tempo from the clock's ticks (24 to a quarter note) and,
// when the clock also started the transport, nudges that tempo so the position heard stays on the
// clock's. Plain C++, no engine or Arduino includes, so the PC checks can run it (tools/sync_check.cpp).
//
// One thread calls everything.
#pragma once
#include <stdint.h>

class ClockIn {
 public:
  static const int PPQ = 24;                   // MIDI clock ticks to a quarter note
  static const int64_t LOST_US = 500000;       // no tick for this long: the clock has gone

  // Start or Continue arrived: the next tick is the song's first, and the ticks after it count on
  // from there.
  void start() { song = 0; locked = true; }
  void stop() { locked = false; }
  void reset() { n = 0; locked = false; smooth = 0; }
  // The clock started the transport and its place is still being followed.
  bool following() const { return locked; }
  // True on the tick after start(): the moment to start playing.
  bool first() const { return locked && song == 1; }
  bool lost(int64_t us) const { return n > 0 && us - stamps[(n - 1) % WINDOW] > LOST_US; }
  int measured() const { return (int)(smooth * 1000.0 + 0.5); }   // the clock's own tempo, 0.001 bpm (0: not known yet)

  // A tick that arrived at `us` (microseconds). `heard` is how far the transport has played at
  // that moment, in sequencer ticks (96 to a quarter note) since it started, or negative when it
  // is not playing. Returns the tempo to play at, in 0.001 bpm, or 0 while it is not known yet.
  int tick(int64_t us, double heard) {
    if (lost(us)) { n = 0; smooth = 0; }
    stamps[n % WINDOW] = us;
    n++;
    if (locked) song++;
    const int have = n < WINDOW ? n : WINDOW;
    if (have < 4) return 0;
    // The tempo: the average tick over the last two beats (a tick alone is a millisecond or two out).
    const int64_t span = us - stamps[n < WINDOW ? 0 : n % WINDOW];
    if (span <= 0) return 0;
    const double bpm = 60e6 * (have - 1) / ((double)span * PPQ);
    smooth = smooth > 0 && n > WINDOW ? smooth + (bpm - smooth) * 0.2 : bpm;
    double use = smooth;
    if (locked && heard >= 0 && song >= 1) {
      // Where the clock says the song is, against where it is heard: made up over two beats, by
      // playing up to a tenth faster or slower. Far apart (the user moved the transport): let go.
      const double err = (song - 1) * (96.0 / PPQ) - heard;
      if (err > 384 || err < -384) locked = false;
      else {
        double f = err / 192.0;
        f = f > 0.1 ? 0.1 : f < -0.1 ? -0.1 : f;
        use *= 1.0 + f;
      }
    }
    use = use < 20 ? 20 : use > 300 ? 300 : use;
    return (int)(use * 1000.0 + 0.5);
  }

 private:
  static const int WINDOW = 49;                // 48 intervals: two beats
  int64_t stamps[WINDOW] = {};
  int n = 0;                                   // ticks seen (stamps is a ring)
  int song = 0;                                // ticks since start(), this one included
  bool locked = false;
  double smooth = 0;
};
