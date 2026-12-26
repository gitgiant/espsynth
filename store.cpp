#include "store.h"
#include <LittleFS.h>
#include <algorithm>
#include <vector>
#include "audio.h"
#include "midimap.h"
#include "words.h"
#include "hits.h"
#include "web.h"
#include "terminal.h"
#include <atomic>
#include "src/engine/platform.h"
#include "board.h"
#if BOARD_PANEL
#include "panel_here.h"
#include <files/files.h>
static eink::Files &card() { return panelCard(); }
#else
static struct {   // no card
  bool ready() { return false; }
  bool has(const String &) { return false; }
  bool read(const String &, std::vector<uint8_t> &, size_t) { return false; }
  bool read(const String &, const StorePart &) { return false; }
  bool write(const String &, const uint8_t *, size_t) { return false; }
  bool remove(const String &) { return false; }
  bool list(const String &, const char *, std::vector<String> &) { return false; }
} noCard;
static auto &card() { return noCard; }
#endif

static const char *STATE_FILE = "/state.txt", *STATE_TMP = "/state.tmp", *PATCH_DIR = "/patches";
static const char *SONG_FILE = "/song.bin", *SONG_TMP = "/song.tmp", *SONG_DIR = "/songs";
static const size_t SONG_MAX = 512 * 1024;   // 16 full patterns are 328 KB
static const char SONG_MAGIC[8] = {'S', 'Y', 'N', 'S', 'O', 'N', 'G', '4'};   // the version is set when writing
static const size_t READ_MAX = 64 * 1024;    // a text file: with every setting of every channel changed, about 30 KB
static bool mounted = false;
static uint32_t savedChanges = 0, savedSong = 0, savedMap = 0;
static String currentSong;          // the name of the song last saved or loaded ("" after New)
static uint32_t cleanSong;          // songMark() as it was then
static int songVote;                // 1 up, -1 down
static bool voteWaits;              // it is not in the song's file yet
static uint32_t votes;              // counts the changes
static const char *NAME_FILE = "/song.txt", *NAME_TMP = "/song.txt.tmp";   // the name, the mark and the vote, over a restart
static String savedName;            // that file
static String songList;             // storeListSongs(), kept: reading the folder opens every song
static bool songListKnown, songListCard;   // songListCard: with the card's
static uint32_t songListAt;

static String patchPath(const String &name) { return String(PATCH_DIR) + "/" + name + ".txt"; }

// A patch file holds the channel's patch and its chain of effects: every mixer parameter
// but the strip's own level, pan, mute, solo and sends (and the wheel). The page's presets set the same
// ones (PATCH_IDS in web/app.js).
static bool inPatchFile(int i) {
  if (PARAM_INFO[i].scope == PS_PATCH) return true;
  return PARAM_INFO[i].scope == PS_MIXER && i != P_level && i != P_pan && i != P_mute && i != P_solo && i != P_send1 && i != P_send2 && i != P_modWheel && i != P_ensCh;
}

bool storeInPatch(int param) { return inPatchFile(param); }

bool storeNameOk(const String &name) {
  if (name.length() < 1 || name.length() > 24 || name[0] == ' ' || name[name.length() - 1] == ' ') return false;
  for (char c : name) if (!isalnum((unsigned char)c) && c != ' ' && c != '-' && c != '_') return false;
  return true;
}

// Adds a channel's "name=value" lines. With changedOnly, values still at their default are
// left out, which keeps the settings file small.
// forSong leaves out what belongs to this board rather than to a song (the Output box).
// The board's own settings, which a song neither saves nor changes: the volume (turned for the room), the outputs, the MIDI clock switches, the link to the other synth, and the displays ("dsp").
static bool boardsOwn(int id) {
  return id == P_volume || id == P_outSpeaker || id == P_outPhones || id == P_outBrowser || id == P_clockIn || id == P_clockOut || id == P_linkOn || id == P_ensOn || id == P_songNext ||
         strncmp(PARAM_INFO[id].name, "dsp", 3) == 0;
}
static void appendParams(String &text, int ch, ParamScope scope, bool changedOnly, bool forSong = false) {
  for (int i = 0; i < PARAM_COUNT; i++) {
    if (PARAM_INFO[i].scope != scope) continue;
    if (i == P_modWheel) continue;   // where the wheel was left is not a setting
    if (forSong && boardsOwn(i)) continue;
    if (changedOnly && engine.getParam(ch, i) == PARAM_INFO[i].def) continue;
    text += PARAM_INFO[i].name;
    text += '=';
    text += String(engine.getParam(ch, i), 5);
    text += '\n';
  }
}

// A channel's drum kit (Engine::KitPad), a line a pad: "kitN=slot,tune,level,decay,choke" with N
// and the slot counted from 1 (slot 0: no sound), then ",tone,snap,drive" for a drum of its own (slot 33 and on: drums.h). With changedOnly, pads as they come are left out.
static void appendKit(String &text, int ch, bool changedOnly) {
  for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
    const Engine::KitPad k = engine.kitPad(ch, pad), d = Engine::kitDefault(pad);
    if (changedOnly && k == d) continue;
    text += "kit" + String(pad + 1) + "=" + String(k.slot == 255 ? 0 : k.slot + 1) + "," + String(k.tune) + "," +
            String(k.level) + "," + String(k.decay) + "," + String(k.choke) +
            (k.slot >= Engine::SYNTH_PAD && k.slot != 255 ? "," + String(k.tone) + "," + String(k.snap) + "," + String(k.drive) : String()) + "\n";
  }
  for (int pad = 0; pad < Engine::KIT_PADS; pad++) if (*hitName(ch, pad)) text += "hit" + String(pad + 1) + "=" + hitName(ch, pad) + "\n";   // a sound from the card (hits.h)
}
static void kitDefaults(int ch) {
  for (int pad = 0; pad < Engine::KIT_PADS; pad++) engine.setKitPad(ch, pad, Engine::kitDefault(pad));
  hitsSet(ch, "", 0);
}
// What a channel sings (words.h): "words=...", its lines with | between them.
static void appendWords(String &text, int ch) {
  if (!wordsText(ch).length()) return;
  String line = wordsText(ch);
  line.replace("|", " ");
  line.replace("\n", "|");
  text += "words=" + line + "\n";
}
// The time signature the parameters ask for, made the song's (Song::BAR). Patterns keep their
// lengths in ticks: this is for settings that were just loaded, not for a change the user makes
// (web.cpp does that, and keeps each pattern's number of bars).
void storeSignature(int &beats, bool &eighths) {
  beats = (int)lroundf(paramReal(P_sigBeats, engine.getParam(0, P_sigBeats)));
  eighths = engine.getParam(0, P_sigUnit) >= 0.5f;
}
static void applySignature() {
  int beats;
  bool eighths;
  storeSignature(beats, eighths);
  if (Song::setBar(beats, eighths)) engine.song.editList(nullptr, 0);   // the song's end, in the new bars
}

// Writes a whole file with the sound faded out, because a flash write stops the audio.
// It goes to a second file first, so a power cut cannot leave half a file behind.
static bool writeFile(const char *path, const char *tmpPath, const uint8_t *data, size_t len);
static bool readFile(const String &path, String &text);
static bool writeFile(const char *path, const char *tmpPath, const String &text) {
  return writeFile(path, tmpPath, (const uint8_t *)text.c_str(), text.length());
}
static bool writeFile(const char *path, const char *tmpPath, const uint8_t *data, size_t len) {
  if (!mounted) return false;
  const uint32_t t0 = millis();
  audioQuietBegin();
  File f = LittleFS.open(tmpPath, "w", true);
  bool ok = f && f.write(data, len) == len;
  if (f) f.close();
  if (ok) ok = LittleFS.rename(tmpPath, path);
  else LittleFS.remove(tmpPath);   // full: not left there, half
  const uint32_t late = audioQuietEnd();
  Serial.printf("%s: %u bytes %s in %u ms, %u late audio buffers (hidden by the fade)\n", path,
                (unsigned)len, ok ? "written" : "NOT written", (unsigned)(millis() - t0), (unsigned)late);
  return ok;
}

// Applies "name=value" lines to a channel. `scopes` is a bit per ParamScope that may be set.
// "[n]" lines switch the channel (state files and songs). A patch file sets only what inPatchFile allows.
// A channel's chain from the settings of before there were chains: the effects that were on, in the
// order they had then. Every channel used to send a little to the echo and the reverb: only a send
// that someone changed counts.
static void chainFromBefore(int ch) {
  static const uint8_t ONS[] = {P_drvOn, P_eqOn, P_cpOn, P_choOn}, SENDS[] = {P_echoSend, P_reverbSend}, SEND_ON[] = {P_echoOn, P_reverbOn};
  int slot = P_fx1;
  for (int i = 0; i < 4; i++) if (engine.getParam(ch, ONS[i]) >= 0.5f) engine.setParam(ch, slot++, 1 + i);
  for (int i = 0; i < 2; i++) {
    const float v = engine.getParam(ch, SENDS[i]);
    if (v < 1e-4f || fabsf(v - PARAM_INFO[SENDS[i]].def) < 1e-4f) continue;
    engine.setParam(ch, slot++, 5 + i);
    engine.setParam(ch, SEND_ON[i], 1);
  }
}
static void applyText(const String &text, int ch, uint8_t scopes, bool sections, bool patchFile = false) {
  const bool before = text.startsWith("synth settings 1") || text.startsWith("synth patch 1") || text.startsWith("synth patch 2");
  bool everyChannel = sections;   // the global lines, before the first [n]
  int at = 0;
  while (at < (int)text.length()) {
    int end = text.indexOf('\n', at);
    if (end < 0) end = text.length();
    String line = text.substring(at, end);
    at = end + 1;
    line.trim();
    if (sections && line.startsWith("[")) { ch = Engine::stripFromFile(line.substring(1).toInt() - 1); everyChannel = false; continue; }
    const int eq = line.indexOf('=');
    if (eq < 1) continue;
    const String name = line.substring(0, eq);
    if (name.startsWith("kit") && isdigit((unsigned char)name[3])) {   // a drum kit pad (appendKit)
      int v[8] = {0, 0, 100, 0, 0, 50, 50, 0};
      const int pad = name.substring(3).toInt() - 1;
      if ((scopes & (1 << PS_PATCH)) && ch >= 0 && ch < Engine::NUM_CHANNELS &&
          sscanf(line.c_str() + eq + 1, "%d,%d,%d,%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) >= 1)
        engine.setKitPad(ch, pad, {(uint8_t)(v[0] >= 1 && v[0] <= 255 ? v[0] - 1 : 255), (int8_t)constrain(v[1], -24, 24),
                                   (uint8_t)constrain(v[2], 0, 100), (uint8_t)constrain(v[3], 0, 127), (uint8_t)constrain(v[4], 0, 4),
                                   (uint8_t)constrain(v[5], 0, 100), (uint8_t)constrain(v[6], 0, 100), (uint8_t)constrain(v[7], 0, 100)});
      continue;
    }
    if (name.startsWith("hit") && isdigit((unsigned char)name[3])) {
      if ((scopes & (1 << PS_PATCH)) && ch >= 0) hitSet(ch, name.substring(3).toInt() - 1, line.c_str() + eq + 1, line.length() - eq - 1);
      continue;
    }
    if (name == "words") {
      String words = line.substring(eq + 1);
      words.replace("|", "\n");
      if ((scopes & (1 << PS_PATCH)) && !patchFile && ch >= 0 && ch < Engine::NUM_CHANNELS) wordsSet(ch, words);
      continue;
    }
    const float value = line.substring(eq + 1).toFloat();
    // Files from before the three-oscillator voice: one wave for both oscillators, and
    // "detune" (0 to 30 cents) for the second one.
    if (name == "wave" && (scopes & (1 << PS_PATCH))) { engine.setParam(ch, P_o1Wave, value); engine.setParam(ch, P_o2Wave, value); continue; }
    if (name == "detune" && (scopes & (1 << PS_PATCH))) { engine.setParam(ch, P_o2Fine, 0.5f + 0.3f * value); continue; }
    const int id = paramByName(name.c_str());
    if (id < 0 || !(scopes & (1 << PARAM_INFO[id].scope))) continue;
    if (patchFile && !inPatchFile(id)) continue;
    if (everyChannel && PARAM_INFO[id].scope != PS_GLOBAL)   // the echo's settings, once the same for all channels
      for (int c = 0; c < Engine::STRIPS; c++) engine.setParam(c, id, value);
    else engine.setParam(ch, id, value);
  }
  if (before)
    for (int c = 0; c < Engine::NUM_CHANNELS; c++) if (sections || c == ch) chainFromBefore(c);
}

bool storeReadText(const String &path, String &text) { return readFile(path, text); }
bool storeWriteText(const char *path, const char *tmpPath, const String &text) { return writeFile(path, tmpPath, text); }

static bool readFile(const String &path, String &text) {
  if (!mounted || !LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, "r");
  if (!f || f.size() > READ_MAX) return false;
  text = f.readString();
  f.close();
  return true;
}

// Whether the song plays Engine::JAM, the player's own channel: only then is its sound part of the song.
static bool songHasJam() {
  static uint32_t of = ~0u;
  static bool has;
  if (const uint32_t now = engine.song.changes(); now != of) {
    of = now;
    has = false;
    for (int p = 0; p < Song::PATTERNS && !has; p++) {
      const Song::Buf &b = engine.song.get(p);
      for (int i = 0; i < b.count && !has; i++) has = b.notes[i].ch == Engine::JAM;
    }
    for (int i = 0; i < Song::AUTOS && !has; i++) has = engine.song.getAuto(i).count && engine.song.getAuto(i).ch == Engine::JAM;
  }
  return has;
}

// The settings of the whole synth as text: global "name=value" lines, then "[n]" and each channel's
// patch and mixer lines. Values at their default are left out.
static String settingsText(bool forSong = false) {
  String text = "synth settings 2\n";   // 1: from before the chains (chainFromBefore)
  appendParams(text, 0, PS_GLOBAL, true, forSong);
  for (int ch = 0; ch < (forSong && !songHasJam() ? Engine::JAM : Engine::NUM_CHANNELS); ch++) {
    text += "[" + String(Engine::stripToFile(ch) + 1) + "]\n";
    appendParams(text, ch, PS_PATCH, true);
    appendKit(text, ch, true);
    appendWords(text, ch);
    appendParams(text, ch, PS_MIXER, true);
  }
  for (int bus = Engine::NUM_CHANNELS; bus < Engine::STRIPS; bus++) {   // the FX channels
    text += "[" + String(Engine::stripToFile(bus) + 1) + "]\n";
    appendParams(text, bus, PS_MIXER, true);
  }
  return text;
}

static bool saveState() {
  const uint32_t count = engine.changes();
  const bool ok = writeFile(STATE_FILE, STATE_TMP, settingsText());
  savedChanges = count;   // also when it failed: try again at the next change, not in a loop
  return ok;
}

// A song: "SYNSONG6", the number of patterns, then for each: uint16 length in ticks, uint16 note
// count, the notes (10 bytes each, as on the wire); then uint16 muted tracks, uint16 clip count, the
// clips (12 bytes each, as on the wire); then uint8 automation count and for each: channel, the
// parameter's name (uint8 length, then the name: ids change when parameters are added), uint16
// length, uint16 point count, the points (6 bytes each, as on the wire; 4, without their curves, before SYNSONG5); then uint32 length and the settings text
// (settingsText: tempo, every channel's patch and mixer); then, if it was voted for, "VOTE+" or "VOTE-". /song.bin is the same without the settings
// nor the vote ("SYNSONG5"; state.txt holds the settings). SYNSONG4 and 3 are those two before curves, "SYNSONG2" has no automations, "SYNSONG1" no playlist either.
static const char VOTE_MARK[] = "VOTE";
static void voteAdd(std::vector<uint8_t> &data, int vote) {
  if (!vote) return;
  data.insert(data.end(), VOTE_MARK, VOTE_MARK + 4);
  data.push_back(vote > 0 ? '+' : '-');
}
static void songBytes(std::vector<uint8_t> &data, bool settings) {
  data.assign(SONG_MAGIC, SONG_MAGIC + 8);
  data[7] = settings ? '6' : '5';
  data.push_back(Song::PATTERNS);
  for (int p = 0; p < Song::PATTERNS; p++) {
    const Song::Buf &b = engine.song.get(p);
    const uint8_t *head = (const uint8_t *)&b;   // len, count
    data.insert(data.end(), head, head + 4);
    const uint8_t *notes = (const uint8_t *)b.notes;
    data.insert(data.end(), notes, notes + b.count * sizeof(SeqNote));
  }
  const Song::List &l = engine.song.list();
  const uint16_t head[2] = {l.mute, l.count};
  data.insert(data.end(), (const uint8_t *)head, (const uint8_t *)head + 4);
  data.insert(data.end(), (const uint8_t *)l.clips, (const uint8_t *)(l.clips + l.count));
  data.push_back(Song::AUTOS);
  for (int i = 0; i < Song::AUTOS; i++) {
    const Song::Auto &a = engine.song.getAuto(i);
    // An empty one is written the same whatever it was set to, so equal songs give equal files.
    const char *name = a.count && a.param < PARAM_COUNT ? PARAM_INFO[a.param].name : "";
    const uint8_t n = strlen(name);
    data.push_back(a.count ? Engine::stripToFile(a.ch) : 0);
    data.push_back(n);
    data.insert(data.end(), name, name + n);
    const uint16_t h[2] = {a.count ? a.len : (uint16_t)Song::BAR, a.count};
    data.insert(data.end(), (const uint8_t *)h, (const uint8_t *)h + 4);
    data.insert(data.end(), (const uint8_t *)a.pts, (const uint8_t *)(a.pts + a.count));
  }
  if (!settings) return;
  const String text = settingsText(true);
  const uint32_t n = text.length();
  data.insert(data.end(), (const uint8_t *)&n, (const uint8_t *)&n + 4);
  data.insert(data.end(), (const uint8_t *)text.c_str(), (const uint8_t *)text.c_str() + n);
  voteAdd(data, songVote);
}

static uint32_t markOf(const std::vector<uint8_t> &data) {
  uint32_t h = 2166136261u;
  for (const uint8_t b : data) h = (h ^ b) * 16777619u;
  return h;
}
static uint32_t songBase;                    // markOf /song.bin
static bool songKept = true;                 // the last save of it worked

static bool saveSong() {
  std::vector<uint8_t> data;
  songBytes(data, false);
  const uint32_t count = engine.song.changes();
  const bool ok = writeFile(SONG_FILE, SONG_TMP, data.data(), data.size());
  savedSong = count;
  if (ok) songBase = markOf(data);
  return songKept = ok;
}

// Empties the patterns (1 bar each), the playlist and the automations.
static void songClear() {
  for (int p = 0; p < Song::PATTERNS; p++) { engine.song.clear(p); engine.song.setLength(p, 1); }
  const Song::List &l = engine.song.list();
  std::vector<Song::ClipOp> ops(l.count);
  for (int i = 0; i < l.count; i++) { ops[i].add = 0; ops[i].c = l.clips[i]; }
  engine.song.editList(ops.data(), ops.size());
  engine.song.setTrackMute(0);
  static auto &empty = engineBig<Song::Auto>();
  empty.ch = 0; empty.param = 0; empty.len = Song::BAR; empty.count = 0;
  for (int i = 0; i < Song::AUTOS; i++) if (engine.song.getAuto(i).count) engine.song.setAuto(i, empty);
}

struct Reader {
  const uint8_t *p; size_t n, at = 0; bool ok = true;
  bool get(void *dst, size_t k) {
    if (!ok || at + k > n) return ok = false;
    memcpy(dst, p + at, k);
    at += k;
    return true;
  }
};

// Reads a song (any of the versions above). With apply false it only checks that the whole file is
// there; with apply it replaces the song, and a SYNSONG4 or 6 file every setting too (parameters it does not
// mention go to their defaults).
static bool songParse(const uint8_t *data, size_t len, bool apply, SongInfo &info) {
  Reader r{data, len};
  char magic[8];
  uint8_t patterns = 0;
  if (!r.get(magic, 8) || memcmp(magic, SONG_MAGIC, 7) || magic[7] < '1' || magic[7] > '6' ||
      !r.get(&patterns, 1) || patterns > Song::PATTERNS) return false;
  const char ver = magic[7];
  info = SongInfo();
  if (apply) songClear();
  std::vector<Song::Op> ops;
  for (int p = 0; p < patterns; p++) {
    uint16_t head[2];
    if (!r.get(head, 4) || head[1] > Song::MAX_NOTES) return false;
    ops.resize(head[1]);
    for (auto &op : ops) { op.add = 1; r.get(&op.n, sizeof(SeqNote)); }
    if (!r.ok) return false;
    if (apply) { engine.song.setTicks(p, head[0]); engine.song.edit(p, ops.data(), ops.size()); }
    info.notes += head[1];
  }
  if (ver >= '2') {
    uint16_t head[2];
    if (!r.get(head, 4) || head[1] > Song::MAX_CLIPS) return false;
    std::vector<Song::ClipOp> clips(head[1]);
    for (auto &op : clips) { op.add = 1; r.get(&op.c, sizeof(Clip)); }
    if (!r.ok) return false;
    if (apply) { engine.song.setTrackMute(head[0]); engine.song.editList(clips.data(), clips.size()); }
    info.clips = head[1];
  }
  if (ver >= '3') {
    uint8_t count = 0;
    if (!r.get(&count, 1)) return false;
    static auto &a = engineBig<Song::Auto>();
    for (int i = 0; i < count; i++) {
      uint8_t ch = 0, n = 0;
      char name[64] = {0};
      uint16_t h[2];
      if (!r.get(&ch, 1) || !r.get(&n, 1) || n >= sizeof(name) || !r.get(name, n) || !r.get(h, 4) ||
          h[1] > Song::MAX_POINTS) return false;
      for (int k = 0; k < h[1]; k++) { a.pts[k] = {}; r.get(&a.pts[k], ver >= '5' ? sizeof(AutoPoint) : 4); }
      if (!r.ok) return false;
      const int id = paramByName(name);
      if (id < 0 || !h[1] || i >= Song::AUTOS) continue;   // empty, or a parameter that no longer exists
      a.ch = Engine::stripFromFile(ch); a.param = id; a.len = h[0]; a.count = h[1];
      if (apply ? engine.song.setAuto(i, a) : true) info.autos++;
    }
  }
  if (ver == '4' || ver == '6') {
    uint32_t n = 0;
    if (!r.get(&n, 4) || n > len - r.at) return false;
    info.settings = true;
    if (apply) {
      // A song does not choose where it is heard, nor what the displays show: the board's own stay.
      int keptId[32], kept = 0;
      float keptValue[32];
      for (int i = 0; i < PARAM_COUNT && kept < 32; i++)
        if (boardsOwn(i)) { keptId[kept] = i; keptValue[kept++] = engine.getParam(0, i); }
      const String text((const char *)data + r.at, n);
      const bool jam = text.indexOf(("\n[" + String(Engine::stripToFile(Engine::JAM) + 1) + "]\n").c_str()) >= 0;   // else the player's channel keeps its sound
      for (int ch = 0; ch < Engine::STRIPS; ch++)
        for (int i = 0; i < PARAM_COUNT && (jam || ch != Engine::JAM); i++)
          if ((PARAM_INFO[i].scope != PS_GLOBAL || ch == 0) && !boardsOwn(i)) engine.setParam(ch, i, PARAM_INFO[i].def);
      for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) if (jam || ch != Engine::JAM) { kitDefaults(ch); wordsSet(ch, ""); }
      applyText(text, 0, 0xFF, true);
      for (int k = 0; k < kept; k++) engine.setParam(0, keptId[k], keptValue[k]);
      applySignature();
    }
    r.at += n;
  }
  info.size = r.at;
  if (len - r.at >= 5 && !memcmp(data + r.at, VOTE_MARK, 4)) info.vote = data[r.at + 4] == '+' ? 1 : data[r.at + 4] == '-' ? -1 : 0;
  return true;
}

static bool readBytes(const String &path, std::vector<uint8_t> &data, size_t max) {
  if (!mounted || !LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, "r");
  if (!f || f.size() > max) return false;
  data.resize(f.size());
  const bool ok = f.read(data.data(), data.size()) == data.size();
  f.close();
  return ok;
}

bool storeBigRead(const String &path, std::vector<uint8_t> &data, size_t max) {
  if (mounted && LittleFS.exists(path)) {
    audioQuietBegin();                           // reading this much makes the audio late
    const bool ok = readBytes(path, data, max);
    audioQuietEnd();
    if (ok) return true;
  }
  return card().read(path, data, max);
}
bool storeBigWrite(const char *path, const uint8_t *data, size_t len) {
  const size_t had = mounted && LittleFS.exists(path) ? LittleFS.open(path, "r").size() : 0;
  if (mounted && LittleFS.usedBytes() - had + 2 * len + 128 * 1024 < LittleFS.totalBytes()) return writeFile(path, "/big.tmp", data, len);
  return card().write(path, data, len);
}

bool storeBigSend(const String &path, const StorePart &part) {
  if (!mounted || !LittleFS.exists(path)) return card().read(path, part);
  File f = LittleFS.open(path, "r");
  if (!f || f.isDirectory()) return false;
  std::vector<uint8_t> buffer(4096);             // little at a time, so the audio is not late
  const size_t size = f.size();
  for (size_t at = 0, n; at < size; at += n) {
    n = f.read(buffer.data(), min(buffer.size(), size - at));
    if (!n || n > size - at || !part(buffer.data(), n, size)) return false;
  }
  return true;
}
bool storeCardWrite(const char *path, const uint8_t *data, size_t len) {
  if (!card().write(path, data, len)) return storeBigWrite(path, data, len);
  if (mounted && LittleFS.exists(path)) { audioQuietBegin(); LittleFS.remove(path); audioQuietEnd(); }   // an older one, which would be read first
  return true;
}

static void listFiles(const String &dir, String &out) {
  File d = LittleFS.open(dir);
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    const String at = (dir == "/" ? "" : dir) + "/" + f.name();
    if (f.isDirectory()) listFiles(at, out);
    else out += String((unsigned)f.size()) + " " + at + "\n";
  }
}
String storeFiles() {
  if (!mounted) return "0 0 0\n";
  String out = String((unsigned)LittleFS.usedBytes()) + " " + String((unsigned)LittleFS.totalBytes()) + " " + (card().ready() ? "1" : "0") + "\n";
  listFiles("/", out);
  return out;
}

static void loadSong() {
  std::vector<uint8_t> data;
  SongInfo info;
  if (!readBytes(SONG_FILE, data, SONG_MAX)) return;
  songBase = markOf(data);
  if (!songParse(data.data(), data.size(), false, info)) { Serial.println("song.bin is not a whole song file; left alone"); return; }
  { const HistoryOff off(history); songParse(data.data(), data.size(), true, info); }
  Serial.printf("Song loaded from flash: %d notes, %d clips, %d automations\n", info.notes, info.clips, info.autos);
}

// ---- named songs: /songs/<name>.sng, in flash or on the SD card ----
// New ones go to the card if there is one, because the flash is small. One that is in flash stays there, and plays without
// the card. The same name in both places: the one in flash is meant.

static String songPath(const String &name) { return String(SONG_DIR) + "/" + name + ".sng"; }

static bool songRead(const String &name, std::vector<uint8_t> &data) {
  if (!storeNameOk(name)) return false;
  const String path = songPath(name);
  if (mounted && LittleFS.exists(path)) return readBytes(path, data, SONG_MAX);
  if (card().read(path, data, SONG_MAX)) return true;
  if (songListCard) songListKnown = false;   // it may be the card that has gone
  return false;
}
// The card takes "Sun" and "sun" for one file: the second of them goes to flash.
static bool songTwin(const String &name) {
  const String list = storeListSongs();
  for (int at = 0, end; at < (int)list.length(); at = end + 1) {
    if ((end = list.indexOf('\n', at)) < 0) end = list.length();
    const String other = list.substring(at, end);
    if (other != name && !strcasecmp(other.c_str(), name.c_str())) return true;
  }
  return false;
}
static bool songWrite(const String &name, const uint8_t *data, size_t len) {
  const String path = songPath(name);
  const bool here = mounted && LittleFS.exists(path), twin = songTwin(name);
  songListKnown = false;
  if (here && writeFile(path.c_str(), "/songs.tmp", data, len)) return true;
  if (twin || !card().write(path, data, len)) return !here && writeFile(path.c_str(), "/songs.tmp", data, len);
  if (here) { audioQuietBegin(); LittleFS.remove(path); audioQuietEnd(); }   // it no longer fits in flash
  return true;
}

// ---- the vote ----
int storeSongVote() { return songVote; }
bool storeSongSetVote(int vote) {
  if (!currentSong.length()) return false;
  if (vote == songVote) return true;
  songVote = vote;
  voteWaits = true;
  votes++;
  return true;
}
// Into the song's file, of which nothing else changes.
static bool voteSave() {
  if (!voteWaits) return true;
  voteWaits = false;   // also when it fails: not again and again
  std::vector<uint8_t> data;
  SongInfo info;
  bool ok = songRead(currentSong, data) && songParse(data.data(), data.size(), false, info);
  if (ok && info.vote != songVote) {
    data.resize(info.size);
    voteAdd(data, songVote);
    const bool known = songListKnown;
    ok = songWrite(currentSong, data.data(), data.size());
    if (ok) songListKnown = known;   // the same names: reading the folders takes long
  }
  if (!ok) terminalNote("The vote could not be saved");
  return ok;
}

// Moves a song from flash to the card. It leaves flash only once the card's copy has been read back and is the same.
const char *storeSongToCard(const String &name) {
  const String path = songPath(name);
  std::vector<uint8_t> data, there;
  if (!storeNameOk(name) || !mounted || !LittleFS.exists(path)) return "There is no such song in flash";
  if (!card().ready()) return "There is no SD card";
  audioQuietBegin();
  const bool got = readBytes(path, data, SONG_MAX);
  audioQuietEnd();
  if (!got) return "The song could not be read";
  if (songTwin(name)) return "Another song has that name but for its capitals";   // one file for the card
  if (card().has(path)) {
    if (!card().read(path, there, SONG_MAX) || there != data) return "Another song of that name is on the card";
  } else if (!card().write(path, data.data(), data.size()) || !card().read(path, there, SONG_MAX) || there != data) return "The card could not be written";
  audioQuietBegin();
  const bool gone = LittleFS.remove(path);
  audioQuietEnd();
  songListKnown = false;
  return gone ? nullptr : "It is on the card now, but still in flash too";
}

// A number for what a song's file holds, to tell whether the open song has changed. Not in it: the volume, which is turned
// for the room, the wheel, and what an automation moves, which is left where it stopped.
static uint32_t songMark() {
  static uint32_t notes, of = ~0u;
  auto add = [](uint32_t h, const void *data, size_t n) { for (const uint8_t *p = (const uint8_t *)data; n--; p++) h = (h ^ *p) * 16777619u; return h; };
  static auto &moved = engineBig<bool[Engine::STRIPS][PARAM_COUNT]>();
  if (const uint32_t now = engine.song.changes(); now != of) {
    of = now;
    memset(moved, 0, sizeof moved);
    uint32_t h = 2166136261u;
    for (int p = 0; p < Song::PATTERNS; p++) {
      const Song::Buf &b = engine.song.get(p);
      h = add(add(h, &b, 4), b.notes, b.count * sizeof(SeqNote));
    }
    const Song::List &l = engine.song.list();
    h = add(add(h, &l.mute, 2), l.clips, l.count * sizeof(Clip));
    for (int i = 0; i < Song::AUTOS; i++) {
      const Song::Auto &a = engine.song.getAuto(i);
      if (!a.count || a.param >= PARAM_COUNT) continue;
      const uint16_t head[] = {(uint16_t)i, (uint16_t)Engine::stripToFile(a.ch), a.param, a.len, a.count};
      h = add(add(h, head, sizeof head), a.pts, a.count * sizeof(AutoPoint));
      if (a.ch < Engine::STRIPS) moved[PARAM_INFO[a.param].scope == PS_GLOBAL ? 0 : a.ch][a.param] = true;
    }
    notes = h;
  }
  uint32_t h = notes;
  const bool jam = songHasJam();
  const int channels = jam ? Engine::NUM_CHANNELS : Engine::JAM;
  for (int at = 0; at < Engine::STRIPS - !jam; at++)
    for (int i = 0, ch = Engine::stripFromFile(at); i < PARAM_COUNT; i++) {
      if ((PARAM_INFO[i].scope == PS_GLOBAL && ch) || boardsOwn(i) || i == P_modWheel || moved[ch][i]) continue;
      const float v = engine.getParam(ch, i);
      if (fabsf(v - PARAM_INFO[i].def) < 0.0005f) continue;   // so that a parameter that is new in the firmware changes nothing
      const int32_t is[] = {at, i, (int32_t)lroundf(v * 1000)};
      h = add(h, is, sizeof is);
    }
  for (int ch = 0; ch < channels; ch++) h = add(h, wordsText(ch).c_str(), wordsText(ch).length());
  for (int ch = 0; ch < channels; ch++)
    for (int pad = 0; pad < Engine::KIT_PADS; pad++) {
      const Engine::KitPad k = engine.kitPad(ch, pad);
      const int32_t is[] = {k.slot, (int32_t)lroundf(k.tune * 100), (int32_t)lroundf(k.level * 100), (int32_t)lroundf(k.decay * 100), k.choke};
      h = add(h, is, sizeof is);
      if (*hitName(ch, pad)) h = add(h, hitName(ch, pad), strlen(hitName(ch, pad)));
      if (k.slot >= Engine::SYNTH_PAD && k.slot != 255) { const int32_t own[] = {k.tone, k.snap, k.drive}; h = add(h, own, sizeof own); }
    }
  return h;
}

bool storeSongChanged() {
  static uint32_t at, song, params;
  static bool changed;
  static String of;
  if (!currentSong.length()) return false;
  const uint32_t now = millis(), s = engine.song.changes(), p = engine.changes();
  if (of == currentSong && ((s == song && p == params) || now - at < 1000 || (engine.playing() && s == song))) return changed;
  at = now; song = s; params = p; of = currentSong;
  return changed = songMark() != cleanSong;
}

bool storeSongSave(const String &name) {
  if (!storeNameOk(name)) return false;
  std::vector<uint8_t> data;
  const int vote = songVote;
  if (name != currentSong) { voteSave(); songVote = 0; }   // another song, which nobody has voted for
  songBytes(data, true);
  if (!songWrite(name, data.data(), data.size())) { songVote = vote; return false; }
  voteWaits = false;
  currentSong = name;
  cleanSong = songMark();
  return true;
}

bool storeSongLoad(const String &name, SongInfo &info) {
  std::vector<uint8_t> data;
  voteSave();
  if (!songRead(name, data) || !songParse(data.data(), data.size(), false, info)) return false;
  { const HistoryOff off(history); songParse(data.data(), data.size(), true, info); }
  currentSong = name;
  songVote = info.vote;
  cleanSong = songMark();
  return true;
}

bool storeSongDelete(const String &name) {
  if (!storeNameOk(name)) return false;
  bool ok;
  if (mounted && LittleFS.exists(songPath(name))) {
    audioQuietBegin();
    ok = LittleFS.remove(songPath(name));
    audioQuietEnd();
  } else ok = card().remove(songPath(name));
  songListKnown = false;
  if (ok && name == currentSong) { currentSong = ""; songVote = 0; voteWaits = false; }
  return ok;
}

void storeSongNew() { voteSave(); const HistoryOff off(history); songClear(); currentSong = ""; songVote = 0; }
const String &storeSongName() { return currentSong; }

bool storeSongFile(const String &name, std::vector<uint8_t> &data) {
  if (!name.length()) { songBytes(data, true); return true; }
  if (!songRead(name, data)) return false;
  SongInfo info;
  if (voteWaits && name == currentSong && songParse(data.data(), data.size(), false, info)) { data.resize(info.size); voteAdd(data, songVote); }
  return true;
}

bool storeSongPut(const String &name, const uint8_t *data, size_t len) {
  SongInfo info;
  return storeNameOk(name) && len <= SONG_MAX && songParse(data, len, false, info) && songWrite(name, data, len);
}

bool storePatchText(const String &name, String &text) { return storeNameOk(name) && readFile(patchPath(name), text); }

bool storePatchPut(const String &name, const String &text) {
  return storeNameOk(name) && text.startsWith("synth patch") && text.length() <= 16384 &&
         writeFile(patchPath(name).c_str(), "/patch.tmp", text);
}

// ---- the open song while it cannot be saved ----
// Writing flash stops the sound, so /song.bin waits for silence. Until then a change to the song is on the SD card within
// 10 s: /rescue.sav, "RESCUE1", songBase (it goes with that /song.bin and no other), cleanSong, the song's name (its length
// first), and the song with every setting. After a power cut it is opened, saved and removed. Nothing on a board without a card.
static const char *RESCUE_FILE = "/rescue.sav", *RESCUE_OLD = "/rescue.sav.old", RESCUE_MAGIC[8] = "RESCUE1";
static const uint32_t RESCUE_EVERY = 10000, RESCUE_AGAIN = 60000, RESCUE_STACK = 6144;
static struct { std::vector<uint8_t> data; std::atomic<bool> busy{false}; bool ok = false, there = false; uint32_t song = 0, at = 0; } rescue;

static void rescueWrite() {
  rescue.ok = card().write(RESCUE_FILE, rescue.data.data(), rescue.data.size());
  rescue.busy.store(false, std::memory_order_release);
}
#if BOARD_PANEL && defined(ESP_PLATFORM)
// In a task below everything else: the card takes a moment, and keys must not wait for it.
static bool rescueBegin() {
  static TaskHandle_t task;
  if (!task && xTaskCreatePinnedToCoreWithCaps([](void *) { for (;;) { ulTaskNotifyTake(pdTRUE, portMAX_DELAY); rescueWrite(); } }, "rescue", RESCUE_STACK, nullptr, 0, &task, 0, MALLOC_CAP_SPIRAM) != pdPASS) return false;
  xTaskNotifyGive(task);
  return true;
}
#else
static bool rescueBegin() { rescueWrite(); return true; }
#endif

static void rescueLoop(uint32_t now, uint32_t song) {
  static bool wrote;
  if (!BOARD_PANEL || rescue.busy.load(std::memory_order_acquire)) return;
  if (wrote) { wrote = false; rescue.there |= rescue.ok; rescue.data = {}; }
  if (song == savedSong && !voteWaits) {
    if (rescue.there && songKept) { card().remove(RESCUE_FILE); rescue.there = false; }
    rescue.at = now;
    rescue.song = song + votes;
    rescue.ok = true;
    return;
  }
  if (song + votes == rescue.song && rescue.ok) return;
  if (now - rescue.at < (rescue.ok ? RESCUE_EVERY : RESCUE_AGAIN)) return;
  rescue.at = now;
  rescue.song = song + votes;
  std::vector<uint8_t> bytes;
  songBytes(bytes, true);
  const uint32_t head[] = {songBase, cleanSong};
  rescue.data.assign(RESCUE_MAGIC, RESCUE_MAGIC + 8);
  rescue.data.insert(rescue.data.end(), (const uint8_t *)head, (const uint8_t *)head + 8);
  rescue.data.push_back(currentSong.length());
  rescue.data.insert(rescue.data.end(), currentSong.c_str(), currentSong.c_str() + currentSong.length());
  rescue.data.insert(rescue.data.end(), bytes.begin(), bytes.end());
  rescue.busy.store(true, std::memory_order_relaxed);
  wrote = rescueBegin();
  if (!wrote) { rescue.ok = false; rescue.busy.store(false, std::memory_order_relaxed); }
}

static bool rescueOpen(const char *path) {
  std::vector<uint8_t> data;
  uint32_t head[2];
  if (!card().read(path, data, SONG_MAX + 64) || data.size() < 17 || memcmp(data.data(), RESCUE_MAGIC, 8)) return false;
  memcpy(head, data.data() + 8, 8);
  const size_t name = data[16], at = 17 + name;
  SongInfo info;
  if (head[0] != songBase || name > 24 || at >= data.size() || !songParse(data.data() + at, data.size() - at, false, info)) return false;
  { const HistoryOff off(history); songParse(data.data() + at, data.size() - at, true, info); }
  currentSong = "";
  currentSong.concat((const char *)data.data() + 17, name);
  cleanSong = head[1];
  songVote = info.vote;
  voteWaits = currentSong.length() > 0;   // it may not be in the song's own file yet
  Serial.printf("The open song was not saved before the power went: %d notes from the card\n", info.notes);
  return true;
}
static bool rescueLoad() {
  if (!BOARD_PANEL) return false;
  return rescue.there = rescueOpen(RESCUE_FILE) || rescueOpen(RESCUE_OLD);
}

void storeStart() {
  mounted = LittleFS.begin(true);   // true: format the partition the first time
  if (!mounted) { Serial.println("LittleFS did not mount: nothing can be saved"); midimapLoad(); return; }
  LittleFS.mkdir(PATCH_DIR);
  LittleFS.mkdir(SONG_DIR);
  String text;
  if (readFile(STATE_FILE, text)) {
    applyText(text, 0, 0xFF, true);
    Serial.println("Settings loaded from flash");
  }
  applySignature();
  loadSong();
  if (readFile(NAME_FILE, text)) {
    const int line = text.indexOf('\n');
    savedName = text;
    if (line > 0 && storeNameOk(text.substring(0, line))) { currentSong = text.substring(0, line); cleanSong = strtoul(text.c_str() + line + 1, nullptr, 10); }
    if (const int next = text.indexOf('\n', line + 1); next > 0 && currentSong.length()) songVote = constrain(text.substring(next + 1).toInt(), -1, 1);
  }
  midimapLoad();
  savedChanges = engine.changes();
  savedMap = midimapChanges();
  savedSong = engine.song.changes();
  if (rescueLoad()) { savedSong--; savedChanges--; }   // to be saved now
  Serial.printf("LittleFS: %u KB used of %u KB\n", (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024));
}

// Saves the settings and the patterns once they have been left alone for 3 s and the synth has
// been silent (and stopped) for 3 s, so the write never interrupts playing.
static volatile bool held;
void storeHold(bool on) {
  static bool unsaved;
  if (on && !held) unsaved = engine.changes() != savedChanges;
  if (held && !on && !unsaved) savedChanges = engine.changes();   // they are again as they were saved
  held = on;
}
void storeLoop() {
  static uint32_t seenChanges = 0, seenSong = 0, seenMap = 0, seenVotes = 0, lastChange = 0, lastSound = 0;
  const uint32_t now = millis(), count = engine.changes(), song = engine.song.changes(), map = midimapChanges();
  if (count != seenChanges || song != seenSong || map != seenMap || votes != seenVotes) { seenVotes = votes; seenChanges = count; seenSong = song; seenMap = map; lastChange = now; }
  if (!engine.quiet() || engine.playing()) lastSound = now;
  if (mounted) rescueLoop(now, song);
  if (!mounted || now - lastChange <= 3000 || now - lastSound <= 3000) return;
  if (count != savedChanges && !held) saveState();
  if (song != savedSong) saveSong();
  voteSave();
  if (const String name = currentSong + "\n" + String(cleanSong) + "\n" + String(songVote); name != savedName) { savedName = name; writeFile(NAME_FILE, NAME_TMP, name); }
  if (map != savedMap) { midimapSave(); savedMap = map; }   // not tried again and again when the flash is full
}

bool storeSavePatch(int ch, const String &name) {
  if (!storeNameOk(name)) return false;
  String text = "synth patch 3\n";   // 3: with the chain of effects (2: fixed effects and sends, 1: neither)
  appendParams(text, ch, PS_PATCH, false);
  appendKit(text, ch, false);
  for (int i = 0; i < PARAM_COUNT; i++) {
    if (PARAM_INFO[i].scope != PS_MIXER || !inPatchFile(i)) continue;
    text += PARAM_INFO[i].name;
    text += '=';
    text += String(engine.getParam(ch, i), 5);
    text += '\n';
  }
  return writeFile(patchPath(name).c_str(), "/patch.tmp", text);
}

bool storeLoadPatch(int ch, const String &name) {
  String text;
  if (!storeNameOk(name) || !readFile(patchPath(name), text)) return false;
  // Parameters the file does not mention (added after it was saved, or the effects of a file from
  // before patches had them) go to their defaults.
  for (int i = 0; i < PARAM_COUNT; i++)
    if (inPatchFile(i)) engine.setParam(ch, i, PARAM_INFO[i].def);
  kitDefaults(ch);
  applyText(text, ch, (1 << PS_PATCH) | (1 << PS_MIXER), false, true);
  return true;
}

bool storeDeletePatch(const String &name) {
  if (!mounted || !storeNameOk(name) || !LittleFS.exists(patchPath(name))) return false;
  audioQuietBegin();
  const bool ok = LittleFS.remove(patchPath(name));
  audioQuietEnd();
  return ok;
}

static String listDir(const char *dir, const char *ext, std::vector<String> names = {}) {   // names: more of them, from the card
  const int e = strlen(ext);
  if (mounted) {
    File d = LittleFS.open(dir);
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
      String n = f.name();
      if (n.endsWith(ext)) names.push_back(n.substring(0, n.length() - e));
    }
  }
  std::sort(names.begin(), names.end(), [](const String &a, const String &b) { return a.compareTo(b) < 0; });
  names.erase(std::unique(names.begin(), names.end()), names.end());
  String out;
  for (auto &n : names) { if (out.length()) out += '\n'; out += n; }
  return out;
}

String storeListPatches() { return listDir(PATCH_DIR, ".txt"); }
String storeListSongs() {
  if (!songListCard && millis() - songListAt > 30000 && card().ready()) songListKnown = false;   // a card was put in
  if (!songListKnown) {
    std::vector<String> names;
    songListCard = card().list(SONG_DIR, ".sng", names);
    songListAt = millis();
    songList = listDir(SONG_DIR, ".sng", names);
    songListKnown = mounted;
  }
  return songList;
}
