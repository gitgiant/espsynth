// The □ Song tab: the song on its timeline, a pattern's notes and an automation's points. songview.h draws them, all the
// rest is here. Three desks of the panel's (eink/src/ui/ui.h). In each, the knob moves a frame along and its press
// changes how wide it is; pressed and turned it goes up and down; M1-M4 do what stands there. In the song they are the
// four rows: a tap puts a block into the frame or takes it out, held the knob changes which one it is, and its press
// opens it. □ again opens the tab's other settings, and once more goes home. tabs.inc includes this, after mixer.inc.

int nSongTab, nNotes, nLine, nSongMenu;
struct {
  uint32_t at = 0, first = 0; int bars = 4, top = 0;       // the song: the frame, the left edge, the first row
  int index = 0;                                           // the pattern or automation that is open
  uint32_t in = 0, inFirst = 0; int step = Song::TPQ / 4, len = Song::TPQ / 4;   // in there: the cursor, its width, a new note's length
  int32_t play = -1;                                       // where it plays, in ticks
  bool playsSong = false;
  bool entered = false;                                    // a note has been put in since all keys were up
  int lastParam = -1, lastStrip = 0;                       // the setting that was turned last
  SongLook was = {};
  String foot;
} ed;

bool songOpen() { return openId == nSongTab || openId == nNotes || openId == nLine; }
uint32_t songWidth() { return ed.bars * Song::BAR; }
uint32_t songInside() { return openId == nNotes ? engine.song.get(ed.index).len : max((int)engine.song.getAuto(ed.index).len, 1); }
String barOf(uint32_t tick) { return String(tick / Song::BAR + 1); }

// ---- what is on the tracks ----
int mainChannel(int pattern) {   // with the most notes, -1: none
  const Song::Buf &p = engine.song.get(pattern);
  int n[CHANNELS] = {}, best = -1;
  for (int i = 0; i < p.count; i++) if (p.notes[i].start < p.len && p.notes[i].ch < CHANNELS) n[p.notes[i].ch]++;
  for (int ch = 0; ch < CHANNELS; ch++) if (n[ch] && (best < 0 || n[ch] > n[best])) best = ch;
  return best;
}
int trackChannel(int track, int &others) {   // the same for all of a track's patterns; others: how many more channels play in it
  int n[CHANNELS] = {}, best = -1;
  uint32_t seen = 0;
  const Song::List &l = engine.song.list();
  for (int i = 0; i < l.count; i++) {
    const Clip &c = l.clips[i];
    if (c.track != track || c.kind != CLIP_PATTERN || seen >> c.index & 1) continue;
    seen |= 1u << c.index;
    const Song::Buf &p = engine.song.get(c.index);
    for (int k = 0; k < p.count; k++) if (p.notes[k].start < p.len && p.notes[k].ch < CHANNELS) n[p.notes[k].ch]++;
  }
  others = -1;
  for (int ch = 0; ch < CHANNELS; ch++) if (n[ch]) { others++; if (best < 0 || n[ch] > n[best]) best = ch; }
  return best;
}
String stripWord(int strip) { return strip < CHANNELS ? "Channel " + String(strip + 1) : stripName(strip); }
String autoWord(int param) { return param < PARAM_COUNT ? String(PARAM_INFO[param].label) : String("?"); }
void trackNames(int track, String &name, String &about) {
  int others;
  const int ch = trackChannel(track, others);
  if (ch >= 0) { name = soundName(ch); about = stripWord(ch) + (others > 0 ? " + " + String(others) : String()); return; }
  const Song::List &l = engine.song.list();
  int pattern = -1;
  for (int i = 0; i < l.count; i++) {
    const Clip &c = l.clips[i];
    if (c.track != track) continue;
    if (c.kind == CLIP_PATTERN) { pattern = c.index; continue; }
    const Song::Auto &a = engine.song.getAuto(c.index);
    name = autoWord(a.param);
    about = PARAM_INFO[a.param % PARAM_COUNT].scope == PS_GLOBAL ? String("All") : stripWord(a.ch);
    return;
  }
  name = pattern >= 0 ? "Pattern " + String(pattern + 1) : "Track " + String(track + 1);
  about = pattern >= 0 ? "no notes yet" : "empty";
}

// ---- edits of the playlist, as a page would send them ----
struct ClipEdits {
  uint8_t msg[2 + 40 * 13] = {MSG_PL_EDIT, 0};
  size_t n = 2;
  void op(bool add, const Clip &c) { if (n + 13 > sizeof msg) send(); msg[n] = add; memcpy(msg + n + 1, &c, 12); n += 13; }
  void send() { if (n > 2) webTerminalMessage(msg, n); n = 2; }
};
int clipLoop(const Clip &c) { return max(1, c.kind == CLIP_AUTO ? (int)engine.song.getAuto(c.index).len : (int)engine.song.get(c.index).len); }
int inFrame(int track, Clip *to, int most) {   // the blocks in the frame, how many
  const Song::List &l = engine.song.list();
  int n = 0;
  for (int i = 0; i < l.count && n < most; i++) {
    const Clip &c = l.clips[i];
    if (c.track == track && c.start < ed.at + songWidth() && c.start + c.len > ed.at) to[n++] = c;
  }
  return n;
}
const int IN_FRAME = 64;
// Takes what is in the frame out; blocks that reach further keep the rest.
void cutFrame(ClipEdits &e, const Clip *in, int n) {
  const uint32_t from = ed.at, to = from + songWidth();
  for (int i = 0; i < n; i++) {
    const Clip &c = in[i];
    Clip left = c, right = c;
    left.len = c.start < from ? from - c.start : 0;
    if (left.len) e.op(true, left);   // the same spot: takes its place
    else e.op(false, c);
    if (c.start + c.len <= to) continue;
    right.start = to;
    right.len = c.start + c.len - to;
    right.offset = (c.offset + (to - c.start)) % clipLoop(c);
    e.op(true, right);
  }
}
// The frame filled with a pattern or automation; joined to the block before it if that is the same and ends in step.
void fillFrame(ClipEdits &e, int track, int kind, int index) {
  const Song::List &l = engine.song.list();
  const uint32_t width = min(songWidth(), Song::MAX_SONG - ed.at);
  for (int i = 0; i < l.count; i++) {
    Clip c = l.clips[i];
    if (c.track != track || c.kind != kind || c.index != index || c.flags || c.start + c.len != ed.at) continue;
    if ((c.offset + c.len) % clipLoop(c) || c.len + width > 65535) continue;
    c.len += width;
    e.op(true, c);
    return;
  }
  e.op(true, Clip{ed.at, (uint16_t)width, 0, (uint8_t)track, (uint8_t)kind, (uint8_t)index, 0});
}
// What a tap puts in: the track's block before the frame, or the first after it. On an empty track the pattern that is
// chosen, if the song does not have it yet, else the first with notes that it does not have, else an empty one.
Clip nextFor(int track) {
  const Song::List &l = engine.song.list();
  Clip best = {};
  bool any = false;
  uint32_t used = 0;
  for (int i = 0; i < l.count; i++) {   // in the order of their starts
    const Clip &c = l.clips[i];
    if (c.kind == CLIP_PATTERN) used |= 1u << c.index;
    if (c.track == track && (!any || c.start < ed.at)) { best = c; any = true; }
  }
  if (any) return best;
  best.kind = CLIP_PATTERN;
  best.index = pattern;
  if (!(used >> pattern & 1)) return best;
  for (int notes = 1; notes >= 0; notes--)
    for (int p = 0; p < Song::PATTERNS; p++) if (!(used >> p & 1) && (engine.song.get(p).count > 0) == (notes > 0)) { best.index = p; return best; }
  return best;
}
void sayBlock(int kind, int index) {
  if (kind == CLIP_AUTO) { const Song::Auto &a = engine.song.getAuto(index); note(autoWord(a.param) + ", " + stripWord(a.ch)); return; }
  const int ch = mainChannel(index);
  note("Pattern " + String(index + 1) + ": " + (ch < 0 ? String("no notes yet") : soundName(ch)));
}
void songTap(int track) {
  Clip in[IN_FRAME];
  const int n = inFrame(track, in, IN_FRAME);
  ClipEdits e;
  if (n) { cutFrame(e, in, n); note("Taken out: bar " + barOf(ed.at) + (ed.bars > 1 ? " to " + barOf(ed.at + songWidth() - 1) : String())); }
  else { const Clip c = nextFor(track); fillFrame(e, track, c.kind, c.index); sayBlock(c.kind, c.index); }
  e.send();
}
void songChange(int track, int by) {   // the next pattern (or automation) in the frame
  Clip in[IN_FRAME];
  const int n = inFrame(track, in, IN_FRAME);
  Clip c = n ? in[0] : nextFor(track);
  if (n && c.kind == CLIP_PATTERN) c.index = ((c.index + by) % Song::PATTERNS + Song::PATTERNS) % Song::PATTERNS;
  else if (n) {
    int i = c.index;
    do i = (i + (by > 0 ? 1 : Song::AUTOS - 1)) % Song::AUTOS; while (i != c.index && !engine.song.getAuto(i).count);
    c.index = i;
  }
  ClipEdits e;
  if (n) { cutFrame(e, in, n); e.send(); }
  fillFrame(e, track, c.kind, c.index);
  e.send();
  sayBlock(c.kind, c.index);
}

// ---- opening ----
void songGo(int id) { say("{\"t\":\"go\",\"id\":" + String(id) + "}"); }
void songEdit(int kind, int index) {   // a pattern's notes, an automation's points
  ed.index = index;
  ed.in = ed.inFirst = 0;
  ed.entered = false;
  if (kind == CLIP_PATTERN) {
    const int ch = mainChannel(index);
    if (ch >= 0 && ch != cur) setChannel(ch);   // the keys play what is seen
    pattern = index;
    toSynth({MSG_TRANSPORT, 2, pattern, 0, 0});
    sendStatus();
  }
  const int id = kind == CLIP_PATTERN ? nNotes : nLine;
  say("{\"t\":\"v\",\"id\":" + String(id) + ",\"n\":" + quoted(kind == CLIP_PATTERN ? "Pattern " + String(index + 1) : autoWord(engine.song.getAuto(index).param)) + "}");
  songGo(id);
}
void songEnter(int track) {   // the block in the frame, which is put there if there is none
  Clip in[1];
  if (!inFrame(track, in, 1)) { songTap(track); if (!inFrame(track, in, 1)) return; }
  songEdit(in[0].kind, in[0].index);
}
// An automation for the setting that was turned last, in the frame on the first track with nothing in it.
String automateText() {
  if (ed.lastParam < 0) return "turn a setting first";
  return autoWord(ed.lastParam) + (PARAM_INFO[ed.lastParam].scope == PS_GLOBAL ? String() : ", " + stripWord(ed.lastStrip));
}
struct AutoMessage {   // the whole automation, as it goes to the synth
  uint8_t msg[6 + Song::MAX_POINTS * sizeof(AutoPoint)];
  int n = 0;
  AutoPoint pts[Song::MAX_POINTS];
  void send(int index, int ch, int param, int len) {
    msg[0] = MSG_AUTO; msg[1] = index; msg[2] = ch; msg[3] = param; msg[4] = len & 255; msg[5] = len >> 8;
    memcpy(msg + 6, pts, n * sizeof(AutoPoint));
    webTerminalMessage(msg, 6 + n * sizeof(AutoPoint));
  }
};
AutoMessage *autoMessage() { static AutoMessage *m; if (!m) m = (AutoMessage *)ps_malloc(sizeof(AutoMessage)); return m; }
// A setting's place on the line, 0..1, as the page has it: a choice is spread evenly.
float lineOf(int param, float v) { const ParamInfo &p = PARAM_INFO[param]; return p.curve == PC_ENUM ? v / max(1.0f, p.hi) : v; }
float unline(int param, float n) { const ParamInfo &p = PARAM_INFO[param]; return p.curve == PC_ENUM ? roundf(n * p.hi) : n; }
void songAutomate() {
  if (ed.lastParam < 0) { note("Turn a setting first"); return; }
  const Song::List &l = engine.song.list();
  int index = 0, track = 0;
  while (index < Song::AUTOS && engine.song.getAuto(index).count) index++;
  bool used[Song::TRACKS] = {};
  for (int i = 0; i < l.count; i++) used[l.clips[i].track] = true;
  while (track < Song::TRACKS && used[track]) track++;
  AutoMessage *m = autoMessage();
  if (index == Song::AUTOS || track == Song::TRACKS || !m) { note("No room for another automation"); return; }
  const int len = min((int)songWidth(), Song::maxBars() * Song::BAR), ch = PARAM_INFO[ed.lastParam].scope == PS_GLOBAL ? 0 : ed.lastStrip;
  const uint16_t v = lroundf(65535 * constrain(lineOf(ed.lastParam, engine.getParam(ch, ed.lastParam)), 0.0f, 1.0f));
  m->n = 2;
  m->pts[0] = {0, v, 0, 0};
  m->pts[1] = {(uint16_t)len, v, 0, 0};
  m->send(index, ch, ed.lastParam, len);
  ed.top = constrain(ed.top, max(0, track - 3), track);
  ClipEdits e;
  fillFrame(e, track, CLIP_AUTO, index);
  e.send();
  songEdit(CLIP_AUTO, index);
}
void songTurned(int strip, int param) {   // a setting was turned, here or on a page
  if (param >= PARAM_COUNT || param == P_volume) return;
  ed.lastParam = param;
  ed.lastStrip = strip;
}

// ---- inside a pattern ----
struct NoteEdits {
  uint8_t msg[2 + 40 * 11];
  size_t n = 2;
  NoteEdits() { msg[0] = MSG_SEQ_EDIT; msg[1] = ed.index; }
  void op(bool add, const SeqNote &s) { if (n + 11 > sizeof msg) send(); msg[n] = add; memcpy(msg + n + 1, &s, 10); n += 11; }
  void send() { if (n > 2) webTerminalMessage(msg, n); n = 2; }
};
int notesHere(SeqNote *to, int most) {   // of the channel, that start at the cursor
  const Song::Buf &p = engine.song.get(ed.index);
  int n = 0;
  for (int i = 0; i < p.count && n < most; i++)
    if (p.notes[i].ch == cur && p.notes[i].start >= ed.in && p.notes[i].start < ed.in + ed.step) to[n++] = p.notes[i];
  return n;
}
void notesDelete() {
  SeqNote s[32];
  const int n = notesHere(s, 32);
  NoteEdits e;
  for (int i = 0; i < n; i++) e.op(false, s[i]);
  e.send();
  note(!n ? String("No note here") : n == 1 ? String("Note deleted") : String(n) + " notes deleted");
}
void notesLonger(int by) {
  SeqNote s[32];
  const int n = notesHere(s, 32);
  NoteEdits e;
  ed.len = constrain((n ? (int)s[0].len : ed.len) + by * ed.step, 12, 4 * Song::BAR);   // the next note too
  for (int i = 0; i < n; i++) { s[i].len = constrain((int)s[i].len + by * ed.step, 12, (int)songInside()); e.op(true, s[i]); }
  e.send();
}
void notesMove(int by) {
  SeqNote s[32];
  const int n = notesHere(s, 32);
  NoteEdits e;
  for (int i = 0; i < n; i++) if (s[i].key + by < 0 || s[i].key + by > 127) return;
  for (int i = 0; i < n; i++) e.op(false, s[i]);
  for (int i = 0; i < n; i++) { s[i].key += by; e.op(true, s[i]); }
  e.send();
}
void notesPut(int key) {   // a key was played: its note at the cursor
  SeqNote s = {};
  s.start = ed.in; s.len = ed.len; s.ch = cur; s.key = key; s.vel = 100;
  NoteEdits e;
  e.op(true, s);
  e.send();
  ed.entered = true;
}
int songBars() { return max(1, (int)((songInside() + Song::BAR - 1) / Song::BAR)); }
void songSetBars(int bars) {
  bars = constrain(bars, 1, Song::maxBars());
  if (openId == nNotes) { uint8_t msg[3] = {MSG_SEQ_LENGTH, (uint8_t)ed.index, (uint8_t)bars}; webTerminalMessage(msg, 3); }
  else if (AutoMessage *m = autoMessage()) {
    const Song::Auto &a = engine.song.getAuto(ed.index);
    memcpy(m->pts, a.pts, (m->n = a.count) * sizeof(AutoPoint));
    m->send(ed.index, a.ch, a.param, bars * Song::BAR);
  }
}

// ---- inside an automation ----
int pointHere(const Song::Auto &a) {   // the last step has the point at the very end too
  for (int i = 0; i < a.count; i++) if (a.pts[i].tick >= ed.in && (a.pts[i].tick < ed.in + ed.step || (a.pts[i].tick == a.len && ed.in + ed.step >= a.len))) return i;
  return -1;
}
void pointEdit(bool toggle, float by) {   // a point put in or taken out; or moved up and down, put in if there is none
  AutoMessage *m = autoMessage();
  const Song::Auto &a = engine.song.getAuto(ed.index);
  if (!m) return;
  memcpy(m->pts, a.pts, (m->n = a.count) * sizeof(AutoPoint));
  int i = pointHere(a);
  if (i >= 0 && toggle) {
    if (m->n < 2) { note("It keeps its last point"); return; }   // without any it is no automation
    memmove(m->pts + i, m->pts + i + 1, (--m->n - i) * sizeof(AutoPoint));
    note("Point deleted");
  } else {
    if (i < 0) {
      if (m->n == Song::MAX_POINTS) { note("No more points fit"); return; }
      i = m->n++;
      m->pts[i] = {(uint16_t)ed.in, (uint16_t)lroundf(65535 * Song::autoAt(a, ed.in)), 0, 0};
    }
    const int choices = PARAM_INFO[a.param].curve == PC_ENUM ? lroundf(PARAM_INFO[a.param].hi) : 0;
    if (choices && by) by = by > 0 ? 1.0f / choices : -1.0f / choices;
    m->pts[i].value = constrain((int)lroundf(m->pts[i].value + by * 65535), 0, 65535);
  }
  m->send(ed.index, a.ch, a.param, a.len);
}
// The line under the cursor, from its point to the next: more or less bent, or another shape.
void lineBend(int by, bool shape) {
  static const char *const NAMES[SHAPES] = {"Curve", "Double curve", "Hold", "Stairs"};
  AutoMessage *m = autoMessage();
  const Song::Auto &a = engine.song.getAuto(ed.index);
  if (!m || a.count < 2) return;
  memcpy(m->pts, a.pts, (m->n = a.count) * sizeof(AutoPoint));
  int i = 0;
  while (i < m->n - 2 && m->pts[i + 1].tick < ed.in + ed.step) i++;
  AutoPoint &p = m->pts[i];
  if (shape) p.shape = (p.shape + 1) % SHAPES;
  else p.tension = constrain(p.tension + 10 * by, -100, 100);
  note(String(NAMES[p.shape]) + (p.shape == SHAPE_HOLD ? String() : ", tension " + String(p.tension)));
  m->send(ed.index, a.ch, a.param, a.len);
}
String lineValue() {
  const Song::Auto &a = engine.song.getAuto(ed.index);
  const int i = pointHere(a);
  return a.param < PARAM_COUNT ? text(a.param, unline(a.param, i >= 0 ? a.pts[i].value / 65535.0f : Song::autoAt(a, ed.in))) : String();
}

// ---- the keys ----
void songStep(int by) {   // the knob, clockwise 1
  if (openId == nSongTab) {
    const uint32_t end = engine.song.list().end + 4 * songWidth();
    if (by > 0 && ed.at + songWidth() < min(end, +Song::MAX_SONG)) ed.at += songWidth();
    else if (by < 0) ed.at -= min(ed.at, songWidth());
    return;
  }
  const uint32_t len = songInside();
  if (by > 0 && ed.in + ed.step < len) ed.in += ed.step;
  else if (by < 0) ed.in -= min(ed.in, (uint32_t)ed.step);
}
void songWider() {   // pressed: 1, 2, 4, 8 bars; or quarters to 32nds
  if (openId == nSongTab) { ed.bars = ed.bars >= 8 ? 1 : ed.bars * 2; ed.at -= ed.at % songWidth(); return; }
  ed.step = ed.step <= Song::TPQ / 8 ? Song::TPQ : ed.step / 2;
  ed.in -= ed.in % ed.step;
  if (openId == nNotes) ed.len = ed.step;
}
void songPick(int i) {   // M1-M4
  if (openId == nSongTab) return songTap(ed.top + i);
  if (i == 3) { const int b = songBars(); return songSetBars(b >= 16 ? 1 : b >= 8 ? 16 : b >= 4 ? 8 : b >= 2 ? 4 : 2); }
  if (openId == nNotes) { if (i == 0) notesDelete(); else notesLonger(i == 1 ? -1 : 1); }
  else pointEdit(i == 0, i == 1 ? -0.05f : i == 2 ? 0.05f : 0);
}

int songShownBars() { return tall ? 2 : SongView::SHOWN_BARS; }
String songStepText() {
  static const char *const STEPS[] = {"1/4", "1/8", "1/16", "1/32"};
  int s = 0;
  while (s < 3 && Song::TPQ >> s > ed.step) s++;
  return "Bar " + barOf(ed.in) + ", " + String((ed.in % Song::BAR) / ed.step + 1) + " of " + STEPS[s];
}
String songHead() { return openId == nSongTab ? "Bar " + barOf(ed.at) + (ed.bars > 1 ? " to " + barOf(ed.at + songWidth() - 1) : String()) : songStepText(); }
String songHelp() {   // the left of the foot, "" in other tabs
  if (tall && songOpen()) return openId == nSongTab ? String("Num + knob: pattern") : openId == nNotes ? String("Keys put notes") : lineValue();
  if (openId == nSongTab) return "Bar " + barOf(ed.at) + (ed.bars > 1 ? " to " + barOf(ed.at + songWidth() - 1) : String()) + "   Num + knob: pattern";
  if (openId != nNotes && openId != nLine) return "";
  return songStepText() + "   " + (openId == nNotes ? String("Keys put notes") : lineValue());
}

void songShow(bool anyway = false) {
  if (!songOpen() && !anyway) return;
  static SongLook l;
  memset(&l, 0, sizeof l);
  l.edits = engine.song.changes();
  l.play = -1;
  l.bars = songShownBars();
  const bool inSong = openId == nSongTab;
  auto put = [](char (&to)[20], const String &s) { snprintf(to, sizeof to, "%s", s.c_str()); };
  if (inSong) {
    const uint32_t shown = SongView::BARS * Song::BAR, four = 4 * Song::BAR;
    ed.at -= ed.at % songWidth();   // the time signature may have changed
    if (ed.at < ed.first || ed.first % four) ed.first = ed.at / four * four;
    if (ed.at + songWidth() > ed.first + shown) ed.first = (ed.at + songWidth() - shown + four - 1) / four * four;
    l.screen = SongLook::SONG;
    l.top = ed.top; l.first = ed.first; l.at = ed.at; l.width = songWidth();
    for (int r = 0; r < 4; r++) { String name, about; trackNames(ed.top + r, name, about); put(l.name[r], name); put(l.about[r], about); }
  } else {
    const uint32_t len = songInside(), shown = songShownBars() * Song::BAR;
    if (ed.in >= len) ed.in = (len - 1) / ed.step * ed.step;
    ed.inFirst = ed.in / shown * shown;
    l.screen = openId == nNotes ? SongLook::NOTES : SongLook::LINE;
    l.index = ed.index; l.ch = cur; l.first = ed.inFirst; l.at = ed.in; l.width = ed.step;
    put(l.name[0], openId == nNotes ? "Delete" : "Point");
    put(l.name[1], openId == nNotes ? "Shorter" : "Lower");
    put(l.name[2], openId == nNotes ? "Longer" : "Higher");
    put(l.name[3], String(songBars()) + (songBars() == 1 ? " bar" : " bars"));
  }
  if (playing && ed.play >= 0 && (inSong ? ed.playsSong : openId == nNotes && !ed.playsSong && pattern == ed.index)) {
    const int each = engine.getParam(0, P_tempo) && Song::BAR >= 2 * Song::TPQ ? Song::BAR / (inSong ? 1 : 2) : Song::BAR;   // the panel can't follow each beat
    l.play = ed.play / each * each;
  }
  if (memcmp(&l, &ed.was, sizeof l) || anyway) { ed.was = l; panelSong(l); }
  if (footNow() != barWas) sendBar();
}

void songKey(const char *json) {
  if (jsonIs(json, "k", "pick")) songPick(jsonInt(json, "i", 0) & 3);
  else if (jsonIs(json, "k", "up")) songStep(-1);
  else if (jsonIs(json, "k", "down")) songStep(1);
  else if (jsonIs(json, "k", "ok")) songWider();
  songShow();
}
void songOpened(int id) {
  if (id != nSongTab && id != nNotes && id != nLine) return;
  openId = id;
  songShow(true);
}
// M5 in the tab: the song from the frame, or the pattern that is open.
bool songPlays() {
  if (openId == nNotes) { songMode = false; toSynth({MSG_TRANSPORT, 1, (uint8_t)ed.index, 0, 0}); return true; }
  if (openId != nSongTab && openId != nLine) return false;
  const uint32_t t = ed.at < engine.song.list().end ? ed.at : 0;
  songMode = true;
  toSynth({MSG_TRANSPORT, 3, pattern, (uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16), (uint8_t)(t >> 24)});
  return true;
}
// What was played on the numpad, for a pattern that is open and does not play: a note or a chord a step.
void songHeard() {
  for (int k; (k = blepadHeard()) >= 0;) {
    if (openId != nNotes || playing) { ed.entered = false; continue; }
    if (k < 128) notesPut(k);
    else if (ed.entered) {   // all keys are up again
      ed.entered = false;
      ed.in += max(ed.step, ed.len / ed.step * ed.step);
      if (ed.in >= songInside()) ed.in = 0;
    }
    songShow();
  }
}

void sendSong() {   // for sendTree(): the tab, and what is in it; its other settings are tabs.inc's
  nSongTab = node(0, ",\"k\":\"d\",\"n\":\"□ Song\"");
  nNotes = node(nSongTab, ",\"k\":\"d\",\"n\":\"Pattern\"");
  nLine = node(nSongTab, ",\"k\":\"d\",\"n\":\"Automation\"");
  for (int id : {nSongTab, nNotes, nLine}) say("{\"t\":\"pic\",\"id\":" + String(id) + ",\"n\":1," + (tall ? "\"y\":72,\"h\":681}" : "\"y\":34,\"h\":204}"));
  nSongMenu = menuNode(nSongTab, "Song setup");
}
