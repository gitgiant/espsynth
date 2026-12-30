#include "playlists.h"
#include "store.h"
#include "audio.h"
#include "web.h"
#include "terminal.h"
#include <algorithm>
#include <vector>

static const char *FILE_NAME = "/playlists.txt", *FILE_TMP = "/playlists.tmp";   // "=chosen", then for each "[name]" and its songs
static const size_t MOST = 24, MOST_SONGS = 100;
struct List { String name; std::vector<String> songs; };
static std::vector<List> lists;
static String chosen;
static std::vector<String> played;       // Shuffle: since it began or went round
static bool running;                     // a playlist was started
static bool waiting;                     // a song has ended, its last sounds fade
static uint32_t endedAt;

static std::vector<String> lines(const String &text) {
  std::vector<String> out;
  for (int from = 0; from < (int)text.length();) {
    int end = text.indexOf('\n', from);
    if (end < 0) end = text.length();
    if (end > from) out.push_back(text.substring(from, end));
    from = end + 1;
  }
  return out;
}
static List *find(const String &name) {
  for (List &l : lists) if (l.name == name) return &l;
  return nullptr;
}
static std::vector<String> songsNow() { const List *l = find(chosen); return l ? l->songs : lines(storeListSongs()); }

static bool save() {
  String text = "=" + chosen + "\n";
  for (const List &l : lists) {
    text += "[" + l.name + "]\n";
    for (const String &s : l.songs) text += s + "\n";
  }
  return storeWriteText(FILE_NAME, FILE_TMP, text);
}

void playlistsStart() {
  String text;
  if (!storeReadText(FILE_NAME, text)) return;
  for (const String &s : lines(text)) {
    if (s[0] == '=') chosen = s.substring(1);
    else if (s[0] == '[') lists.push_back({s.substring(1, s.length() - 1), {}});
    else if (lists.size()) lists.back().songs.push_back(s);
  }
  if (!find(chosen)) chosen = "";
}

String playlistsNames() { String t; for (const List &l : lists) t += l.name + "\n"; return t; }
const String &playlistsChosen() { return chosen; }
String playlistsSongs() { String t; for (const String &s : songsNow()) t += s + "\n"; return t; }
int playlistsPlace(const String &song) {
  const std::vector<String> all = songsNow();
  const auto at = std::find(all.begin(), all.end(), song);
  return at == all.end() ? 0 : at - all.begin() + 1;
}
String playlistsText() {
  String t = chosen;
  for (const List &l : lists) {
    t += "\n" + l.name;
    for (const String &s : l.songs) t += "\t" + s;
  }
  return t;
}

static void skip(bool back, String &say);

bool playlistsEdit(const String &command, String &say) {
  const char what = command[0];
  const std::vector<String> in = lines(command.substring(1));
  const String name = in.size() ? in[0] : String();
  if (what == 'P') { playlistsPlay(); return true; }
  if (what == 'F' || what == 'B') { skip(what == 'B', say); return true; }
  if (what == 'E') { playlistsEnd(); say = "Playlist mode off"; return true; }
  List *l = find(name);
  if (what == 'C') {
    if (name.length() && !l) return false;
    chosen = name;
    say = "Playlist: " + (name.length() ? name : String("All songs"));
  } else if (what == 'N') {
    if (l || !storeNameOk(name)) { say = l ? "There is a playlist with that name" : "Names are 1 to 24 letters, digits, spaces, - or _"; return false; }
    if (lists.size() >= MOST) { say = "No room for another playlist"; return false; }
    lists.push_back({name, {}});
    chosen = name;
    say = "New playlist: " + name;
  } else if (!l) return false;
  else if (what == 'D') {
    lists.erase(lists.begin() + (l - lists.data()));
    if (chosen == name) chosen = "";
    say = "Deleted the playlist " + name;
  } else if (what == 'R') {
    if (in.size() < 2 || find(in[1]) || !storeNameOk(in[1])) { say = "That name is taken or can't be used"; return false; }
    l->name = in[1];
    if (chosen == name) chosen = in[1];
  } else if (what == 'S') {
    l->songs.clear();
    for (size_t i = 1; i < in.size() && l->songs.size() < MOST_SONGS; i++)
      if (storeNameOk(in[i]) && std::find(l->songs.begin(), l->songs.end(), in[i]) == l->songs.end()) l->songs.push_back(in[i]);
  } else return false;
  if (what != 'S') played.clear();
  if (!save()) say = "The playlists could not be saved";
  webPlaylistsChanged();
  return true;
}

void playlistsSongGone(const String &song) {
  bool any = false;
  for (List &l : lists) {
    const auto at = std::find(l.songs.begin(), l.songs.end(), song);
    if (at != l.songs.end()) { l.songs.erase(at); any = true; }
  }
  if (any) { save(); webPlaylistsChanged(); }
}

// ---- playing ----
static int order() { return lroundf(engine.getParam(0, P_songNext)); }
enum { IN_ORDER, SHUFFLE, REPEAT };

// Work that a load would lose: changes to a saved song, or a song without a name that has notes.
static bool unsaved() {
  if (storeSongName().length()) return storeSongChanged();
  for (int p = 0; p < Song::PATTERNS; p++) if (engine.song.get(p).count) return true;
  return false;
}

static void heard(const String &song) {   // for Shuffle alone, each once: in order it would only grow
  if (order() != SHUFFLE) played.clear();
  else if (song.length() && std::find(played.begin(), played.end(), song) == played.end()) played.push_back(song);
}

static String after(const std::vector<String> &all, const String &now) {
  if (order() != SHUFFLE) {
    const auto at = std::find(all.begin(), all.end(), now);
    return at == all.end() || at + 1 == all.end() ? all.front() : *(at + 1);
  }
  std::vector<String> left;
  for (int round = 0; round < 2 && left.empty(); round++) {
    if (round) { played.clear(); heard(now); }
    for (const String &s : all) if (s != now && std::find(played.begin(), played.end(), s) == played.end()) left.push_back(s);
  }
  static uint32_t dice;
  dice = dice * 1664525 + 1013904223 + micros();   // when a song ends is chance enough
  return left.empty() ? all.front() : left[(dice >> 16) % left.size()];
}

// Shuffle: the one heard before; none, or in order: the one above it.
static String before(const std::vector<String> &all, const String &now) {
  played.erase(std::remove(played.begin(), played.end(), now), played.end());
  for (; order() == SHUFFLE && !played.empty(); played.pop_back())
    if (std::find(all.begin(), all.end(), played.back()) != all.end()) return played.back();
  const auto at = std::find(all.begin(), all.end(), now);
  return at == all.end() || at == all.begin() ? all.back() : *(at - 1);
}

// Loads and plays the song after `now`, or before it; one that is gone, or has nothing on its timeline, is passed over.
static void playAfter(String now, bool back = false) {
  const std::vector<String> all = songsNow();
  heard(now);
  for (size_t i = 0; i < all.size(); i++) {
    now = back ? before(all, now) : after(all, now);
    heard(now);
    int clips = engine.song.list().count;
    if (now != storeSongName() || unsaved()) {
      if (!webLoadSong(now, clips)) continue;
    }
    if (!clips) continue;
    engine.seqPlaySong(0);
    terminalNote(String(playlistsPlace(now)) + "/" + String(all.size()) + "  " + now);
    return;
  }
  terminalNote(all.empty() ? "No songs in this playlist" : "Nothing to play in this playlist");
}

bool playlistsHold() { const bool was = waiting; waiting = false; return was; }

bool playlistsRunning() { return running; }

void playlistsEnd() { running = waiting = false; }

void playlistsPlay() {
  running = true;
  waiting = false;
  played.clear();
  engine.seqStop();
  playAfter("");
}

// The next song or the one before, now; from any song, which starts the playlist there. What it would lose is asked about once.
static void skip(bool back, String &say) {
  static uint32_t asked;
  if (unsaved() && (!asked || millis() - asked > 5000)) { asked = millis() | 1; say = "Not saved. Again to skip"; return; }
  asked = 0;
  running = true;
  waiting = false;
  engine.seqStop();
  playAfter(storeSongName(), back);
}

void playlistsLoop() {
  static uint32_t at;
  const uint32_t now = millis();
  if (now - at >= 200) {
    at = now;
    engine.setSongOnce(running && order() != REPEAT && !unsaved());   // else it goes round without a gap
  }
  if (engine.takeSongEnd()) { waiting = true; endedAt = now; }
  if (!waiting) return;
  if (engine.playing()) { waiting = false; return; }       // the user was quicker
  if (!engine.quiet() && now - endedAt < 3000) return;
  waiting = false;
  if (unsaved()) { engine.seqPlaySong(0); terminalNote("Not saved, so it repeats"); return; }   // a sound was changed while it played
  playAfter(storeSongName());
}
