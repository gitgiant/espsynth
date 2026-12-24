#include "slices.h"
#include <WebServer.h>
#include "audio.h"
#include "src/engine/platform.h"
#include "protocol.h"
#include "web.h"

String slicesToNotes(int ch, int &pattern, bool &ok) {
  static auto &at = engineBig<uint32_t[SLICES_MAX + 1]>();   // (not in internal RAM)
  ok = false;
  const int n = engine.slices(ch, at);
  const Engine::Sample *s = engine.sample((int)engine.getParam(ch, P_smpSlot));
  if (!n || !s) return "No slices: set Cut first";
  auto has = [ch](int p) { const Song::Buf &b = engine.song.get(p); for (int i = 0; i < b.count; i++) if (b.notes[i].ch == ch) return true; return false; };
  int to = pattern;
  if (has(to)) for (to = 0; to < Song::PATTERNS && engine.song.get(to).count; to++) {}
  if (to == Song::PATTERNS) return "No empty pattern is left";

  // Ticks per sample of the sound: by its own tempo, in half or double time if that is nearer to the song's; else as long as it is.
  const ParamInfo &t = PARAM_INFO[P_tempo];
  const float song = t.lo + (t.hi - t.lo) * engine.getParam(0, P_tempo);
  float bpm = engine.sliceTempo(ch);
  double each = (bpm > 0 ? bpm : song) * Song::TPQ / (60.0 * s->rate);
  if (bpm > 0) {
    while (song > bpm * 1.42f) { bpm *= 2; each *= 2; }
    while (song < bpm * 0.705f) { bpm /= 2; each /= 2; }
  }
  const int whole = max(1L, lround(at[n] * each)), bar = Song::BAR;
  const Song::Buf &b = engine.song.get(to);
  int bars = min((whole + bar - 1 - bar / 50) / bar, Song::maxBars());   // (a hair over a bar is a bar)
  if (bars < 1) bars = 1;
  const int had = b.count;                 // (b is another list after each edit)
  if (had) bars = max(bars, (b.len + bar - 1) / bar);
  uint8_t length[3] = {MSG_SEQ_LENGTH, (uint8_t)to, (uint8_t)bars};
  webTerminalMessage(length, sizeof length);

  uint8_t msg[2 + 40 * 11] = {MSG_SEQ_EDIT, (uint8_t)to};
  size_t size = 2;
  const ParamInfo &r = PARAM_INFO[P_smpRoot];
  const int root = lroundf(r.lo + (r.hi - r.lo) * engine.getParam(ch, P_smpRoot)), end = bars * bar;
  int notes = 0;
  for (int from = 0; from < end && had + notes < Song::MAX_NOTES; from += whole) {
    if (from && from + whole > end + bar / 50 && bpm <= 0) break;       // without a tempo: only once, or as often as it fits
    for (int i = 0; i < n && had + notes < Song::MAX_NOTES; i++) {
      const int a = from + lround(at[i] * each), z = min(from + (int)lround(at[i + 1] * each), end);
      if (a >= end || root + i > 127) break;
      SeqNote k = {};
      k.start = a; k.len = max(z - a, 1); k.ch = ch; k.key = root + i; k.vel = 100;
      if (size + 11 > sizeof msg) { webTerminalMessage(msg, size); size = 2; }
      msg[size] = 1;
      memcpy(msg + size + 1, &k, 10);
      size += 11;
      notes++;
    }
  }
  if (size > 2) webTerminalMessage(msg, size);
  pattern = to;
  ok = true;
  return String(n) + " slices, now pattern " + String(to + 1);
}

void slicesStart(WebServer &http) {
  static WebServer &h = http;
  static auto channel = [] { return constrain((int)h.arg("ch").toInt() - 1, 0, Engine::NUM_CHANNELS - 1); };
  // The cuts, in samples of the sound, and its end; nothing if it is not sliced.
  http.on("/slices", HTTP_GET, [] {
    static auto &at = engineBig<uint32_t[SLICES_MAX + 1]>();   // (not in internal RAM)
    const int n = engine.slices(channel(), at);
    String out;
    if (n) for (int i = 0; i <= n; i++) out += (i ? " " : "") + String(at[i]);
    h.send(200, "text/plain", out);
  });
  http.on("/slices.notes", HTTP_POST, [] {
    int pattern = constrain((int)h.arg("pattern").toInt() - 1, 0, Song::PATTERNS - 1);
    bool ok;
    const String said = slicesToNotes(channel(), pattern, ok);
    h.send(ok ? 200 : 409, "text/plain", ok ? String(pattern + 1) + " " + said : said);
  });
}
