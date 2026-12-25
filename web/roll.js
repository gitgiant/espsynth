// ---- piano roll and transport ----
// The board holds the patterns and plays them (src/engine/song.h); this page keeps a copy, shows the
// selected channel's notes in the selected pattern, and sends every change as a small edit
// (MSG_SEQ_EDIT: deletes and adds). Other pages' edits come back the same way.
//
// Mouse (as in FL Studio), with the Draw tool (the default): left click adds a note, drag moves it, drag its right end stretches it;
// right click or right drag deletes; Ctrl + drag selects with a box (Ctrl + click adds a note to the
// selection), then dragging a selected note moves them all; Alt while dragging turns snap off;
// wheel scrolls up and down, Shift + wheel sideways, Ctrl + wheel zooms; middle-drag up or down on the
// keys at the left zooms vertically (round the key clicked), and so does Alt + wheel away from a note. Alt + wheel
// on a note changes its velocity (Ctrl + Alt + wheel: fine pitch; the selection's, if the note is in it). Delete removes the
// selection, Ctrl + A selects the channel's notes, Escape clears the selection.
// Hearing and moving around (as in FL Studio): a note sounds when it is added, clicked or dragged to
// another key; clicking or dragging on the keys plays them; Alt + right-drag scrubs (the notes the
// pointer passes play, and the play marker follows). The ruler: a click puts the play marker there (while
// playing, play jumps there); dragging along it sets a loop region (Play loops it once it gets there);
// right click clears the region.
// Editing (as in FL Studio): Shift + drag on a note copies it (or the selection, if it is in it) and
// leaves the originals. Shift + drag on empty space paints, as the Paint tool (B) does: a note on every
// grid step the pointer passes (every note length, if that is longer), at the key under the pointer.
// The Slice tool (C): drag a line across notes to cut them where it crosses each one (snapped; Alt: not);
// a click cuts the note under the pointer. New notes take the length and velocity of the last note
// clicked or stretched. Double-click a note: its properties, typed (see "note properties" in roll_tools.js).
// Chord (list): a click, or paint, places the whole chord with the clicked key as its root.
// Touch: the Draw / Select / Erase buttons pick what one finger does; holding a finger still on a
// note for half a second deletes it; two fingers scroll and pinch to zoom.
// The lane under the notes shows each note's velocity, pan or fine pitch (the Lane list, or click or
// tap the lane's name) as a stem at its start: drag across it to set the notes the pointer passes
// (only the selected ones, if any are); right-drag puts them back to the default.
// Undo / Redo, Tools (quantize, swing, chop, arpeggiate, strum, randomize), copy, cut, paste and
// duplicate: see "tools" and "copy and paste" below, and the keys at the end of this file.
// Ghosts (button): other channels' notes, shown faintly in their channel's colour; double right-click one
// to go to its channel (FL). Mute tool: click or drag over notes to mute or unmute them (drawn grey, not
// played: NOTE_MUTED); Alt + M mutes the selection (all the channel's notes if none), Alt + Shift + M unmutes.
// Scale: a root and scale shade the rows outside it; Lock puts new, painted and dragged notes on it.
// Notes wide enough show their name; a note's brightness follows its velocity.
// Slide (button): new notes are slide notes, drawn hollow with a mark at the start; they bend the
// notes sounding on the channel (see NOTE_SLIDE in src/engine/song.h).
const TPQ = 96, PATTERNS = 16;
// The time signature (the global parameters Beats and Beat): BAR ticks to a bar, BEAT to one of its
// beats (a quarter note or an eighth). A pattern can be 64 bars, or as many as fit in 65535 ticks.
let BAR = 4 * TPQ, BEAT = TPQ, MAX_BARS = 64;
const SNAPS = [["Bar", BAR], ["1/2", 192], ["Beat", 96], ["1/8", 48], ["1/8 triplet", 32], ["1/16", 24], ["1/16 triplet", 16], ["1/32", 12], ["Off", 1]];
// patterns[p] = {len: ticks, notes: Map("ch,key,start" -> note)}; a note is {start, len, ch, key, vel, flags, pan, fine}.
const patterns = Array.from({length: PATTERNS}, () => ({len: BAR, notes: new Map()}));
const spot = n => n.ch + "," + n.key + "," + n.start;
let PAT = 0;                                   // the pattern shown (and the one the board plays)
let snap = 24, newLen = 24, newVel = 100, tool = "draw", slideMode = false;
const selected = new Set();                    // spots of selected notes (selected channel, shown pattern)

// ---- the board's messages ----
function readNote(d, o) {
  return {start: d.getUint16(o, true), len: d.getUint16(o + 2, true), ch: d.getUint8(o + 4), key: d.getUint8(o + 5),
          vel: d.getUint8(o + 6), flags: d.getUint8(o + 7), pan: d.getInt8(o + 8), fine: d.getInt8(o + 9)};
}
function writeNote(d, o, n) {
  d.setUint16(o, n.start, true); d.setUint16(o + 2, n.len, true); d.setUint8(o + 4, n.ch); d.setUint8(o + 5, n.key);
  d.setUint8(o + 6, n.vel); d.setUint8(o + 7, n.flags || 0); d.setInt8(o + 8, n.pan || 0); d.setInt8(o + 9, n.fine || 0);
}
function rollOnPattern(d) {                    // a pattern, in parts (on connect, or after a refused edit)
  const p = d.getUint8(1), flags = d.getUint8(4);
  if (p >= PATTERNS) return;
  const pat = patterns[p];
  pat.len = d.getUint16(2, true);
  if (flags & 1) { pat.notes.clear(); if (p === PAT) selected.clear(); }
  for (let o = 5; o + 10 <= d.byteLength; o += 10) { const n = readNote(d, o); pat.notes.set(spot(n), n); }
  if (p === PAT) { showBars(); rollDraw(); }
  if (p === PATTERNS - 1 && flags & 2 && !rollShown.done && isOpen("Roll")) rollShown();   // all have come: show where the notes are
}
function applyOps(p, ops) {                    // ops: [{add, n}], as the board applies them
  const notes = patterns[p].notes;
  for (const {add, n} of ops) {
    if (add) notes.set(spot(n), n);
    else { notes.delete(spot(n)); if (p === PAT) selected.delete(spot(n)); }
  }
}
function rollOnEdit(d) {                       // another page's edit
  const p = d.getUint8(1);
  if (p >= PATTERNS) return;
  const ops = [];
  for (let o = 2; o + 11 <= d.byteLength; o += 11) ops.push({add: d.getUint8(o), n: readNote(d, o + 1)});
  applyOps(p, ops);
  if (p === PAT) rollDraw();
}
// Notes the board recorded (already in its pattern). Each pass of the loop is one undo step: notes
// of the same group join the step on top.
function rollOnRecNotes(d) {
  const p = d.getUint8(1), group = d.getUint16(2, true);
  if (p >= PATTERNS) return;
  const notes = patterns[p].notes, h = history[p];
  let step = h.undo[h.undo.length - 1];
  if (!step || step.rec !== group) {
    step = [];
    step.rec = group;
    h.undo.push(step);
    if (h.undo.length > UNDO_STEPS) h.undo.shift();
  }
  h.redo.length = 0;
  for (let o = 8; o + 10 <= d.byteLength; o += 10) {
    const n = readNote(d, o);
    step.push([notes.get(spot(n)) || null, n]);
    notes.set(spot(n), n);
  }
  if (p === PAT) { showUndo(); rollDraw(); }
}
function rollOnLength(d) {
  const p = d.getUint8(1);
  if (p < PATTERNS) patterns[p].len = d.getUint8(2) * BAR;
  if (p === PAT) { showBars(); rollDraw(); }
}
// Where the sequencer is: sent with the meter (10 times a second); the page moves the line in between.
const play = {on: false, song: false, pattern: 0, tick: 0, at: 0, rec: 0, loop: null};   // song: Song mode (tick is then in the song); rec: recording flags; loop: {pat, from, to} (the loop region)
let patPickedAt = -1e9;                        // when this page last picked a pattern (the board's answer lags)
function rollOnPlayhead(d) {
  play.on = d.getUint8(1) === 1;
  play.pattern = d.getUint8(2);
  play.tick = d.getUint32(3, true) / 256;
  play.song = d.byteLength > 19 && d.getUint8(19) === 1;
  play.rec = d.byteLength > 20 ? d.getUint8(20) : 0;   // 1 Record is on, 2 counting in, 4 recording
  play.at = performance.now();
  const loop = d.byteLength >= 26 && d.getUint8(21) !== 255 ? {pat: d.getUint8(21), from: d.getUint16(22, true), to: d.getUint16(24, true)} : null;
  if (JSON.stringify(loop) !== JSON.stringify(play.loop)) { play.loop = loop; rollDraw(); }
  $("rec").classList.toggle("sel", (play.rec & 1) !== 0);
  $("rec").classList.toggle("count", (play.rec & 2) !== 0);
  $("play").textContent = play.on ? "Stop" : "Play";
  $("play").classList.toggle("sel", play.on);
  if (play.on && play.song !== songMode) setSongMode(play.song);   // another page started it
  if (play.pattern !== PAT && performance.now() - patPickedAt > 1000) showPattern(play.pattern);
  if (play.on && isOpen("Rack")) rackFollow();
  if (play.on && isOpen("Roll")) animate();
  if (play.on && isOpen("Playlist")) plAnimate();
}

// ---- sending ----
function sendOps(p, ops) {                     // in messages of at most 200 changes (2.2 KB)
  for (let i = 0; i < ops.length; i += 200) {
    const part = ops.slice(i, i + 200);
    const d = new DataView(new ArrayBuffer(2 + 11 * part.length));
    d.setUint8(0, MSG.SEQ_EDIT); d.setUint8(1, p);
    part.forEach((op, j) => { d.setUint8(2 + 11 * j, op.add ? 1 : 0); writeNote(d, 3 + 11 * j, op.n); });
    send(d.buffer);
  }
}
// Undo and redo: each pattern keeps its own list of steps (this page's edits only). A step holds,
// for every spot an edit touched, the note there before and after (null: none), so it can be
// undone even if the edit replaced a note that was already in a spot.
const UNDO_STEPS = 200;
const history = Array.from({length: PATTERNS}, () => ({undo: [], redo: []}));
const sameNote = (a, b) => a === b || (a && b && ["start", "len", "ch", "key", "vel", "flags", "pan", "fine"].every(k => (a[k] || 0) === (b[k] || 0)));
function edit(ops, record = true, p = PAT) {
  if (!ops.length) return;
  const notes = patterns[p].notes, before = new Map();
  for (const {n} of ops) { const s = spot(n); if (!before.has(s)) before.set(s, notes.get(s) || null); }
  applyOps(p, ops);
  sendOps(p, ops);
  if (record) {
    const step = [...before].map(([s, b]) => [b, notes.get(s) || null]).filter(([b, a]) => !sameNote(b, a));
    const h = history[p];
    if (step.length) { h.undo.push(step); if (h.undo.length > UNDO_STEPS) h.undo.shift(); h.redo.length = 0; }
  }
  showUndo();
  rollDraw();
}
function undo(back = true) {                   // back: undo; otherwise redo
  endWheelStep();
  const h = history[PAT], step = (back ? h.undo : h.redo).pop();
  if (!step) return;
  const ops = step.map(([b, a]) => { const want = back ? b : a; return want ? {add: 1, n: want} : {add: 0, n: back ? a : b}; });
  edit(ops, false);
  send(new Uint8Array([MSG.UNDONE, 0, back ? 1 : 0]).buffer);
  (back ? h.redo : h.undo).push(step);
  selected.clear();                            // the notes the step brought back are selected
  for (const op of ops) if (op.add && op.n.ch === CH) selected.add(spot(op.n));
  showUndo();
}
function showUndo() { const h = history[PAT]; $("undo").disabled = !h.undo.length; $("redo").disabled = !h.redo.length; }
const clampNote = n => ({...n, start: Math.max(0, Math.min(65535, Math.round(n.start))), len: Math.max(1, Math.min(65535, Math.round(n.len))),
  key: Math.max(0, Math.min(127, n.key)), vel: Math.max(1, Math.min(127, Math.round(n.vel))),
  pan: Math.max(-100, Math.min(100, Math.round(n.pan || 0))), fine: Math.max(-100, Math.min(100, Math.round(n.fine || 0)))});
// Notes olds become news, as one edit (and one undo step); a note that keeps its spot is just replaced.
// The new notes are selected if select is true. Refused (with a notice) if the pattern would overflow.
const MAX_NOTES = 2048;
function replace(olds, news, select = true) {
  news = news.map(clampNote);
  const keep = new Set(news.map(spot)), gone = olds.filter(n => !keep.has(spot(n)));
  const notes = patterns[PAT].notes;
  if (notes.size - gone.length + news.filter(n => !notes.has(spot(n))).length > MAX_NOTES) {
    notice(`A pattern holds at most ${MAX_NOTES} notes`, true);
    return false;
  }
  edit(gone.map(n => ({add: 0, n})).concat(news.map(n => ({add: 1, n}))));
  if (select) { selected.clear(); for (const n of news) selected.add(spot(n)); }
  rollDraw();
  return true;
}
const bpm = () => Math.round(realValue(PARAMS[ID.tempo], state[0][ID.tempo]) * 100) / 100;
function transport(cmd, pattern = PAT, tick = 0) {
  send(Uint8Array.of(MSG.TRANSPORT, cmd, pattern, tick & 255, tick >> 8));
}
// The loop region (Pattern mode): Play loops [from, to) of the pattern once it gets there. to <= from clears it.
function sendLoop(from = 0, to = 0) {
  send(Uint8Array.of(MSG.TRANSPORT, 4, PAT, from & 255, from >> 8, to & 255, to >> 8));
  play.loop = to > from ? {pat: PAT, from, to} : null;
  rollDraw();
}
// Where the loop of pattern p runs: the pattern, or its loop region (cut to the pattern).
function loopOf(p) {
  const len = patterns[p].len, L = play.loop;
  if (L && L.pat === p && L.from < Math.min(L.to, len)) return [L.from, Math.min(L.to, len)];
  return [0, len];
}
function playSong(from) {
  send(Uint8Array.of(MSG.TRANSPORT, 3, PAT, from & 255, from >> 8 & 255, from >> 16 & 255, from >>> 24));
}
function transportToggle() {
  if (play.on) transport(0);
  else if (songMode) playSong(songStart);
  else transport(1, PAT, startTick);
}
$("play").onclick = transportToggle;
learnable($("play"), 1, [0]);
// Record (R): while it is on, Play counts in a bar with the metronome, then what is played (the keys
// here, MIDI on the board, knob moves) goes into the pattern; in Song mode into a new pattern on the
// playlist. The board does the recording (src/engine/rec.h).
function recordToggle() { send(Uint8Array.of(MSG.RECORD, 0, play.rec & 1 ? 0 : 1)); }
// Held while something plays, Record is on only until it is let go; the board tells that from a click.
let recordDown = false;
function recordHold(on) {
  if (on === recordDown) return;
  recordDown = on;
  send(Uint8Array.of(MSG.RECORD, 0, on ? 2 : 3));
}
$("rec").onpointerdown = e => { if (e.button) return; $("rec").setPointerCapture(e.pointerId); recordHold(true); };
for (const ev of ["pointerup", "pointercancel", "lostpointercapture"]) $("rec").addEventListener(ev, () => recordHold(false));
$("rec").onclick = e => { if (!e.detail) recordToggle(); };   // by keyboard
addEventListener("blur", () => recordHold(false));
learnable($("rec"), 1, [1]);
$("keep").onclick = () => send(Uint8Array.of(MSG.HISTORY, 0, 3));   // the board remembers what was played
// Pattern or Song: what Play plays.
function setSongMode(on) {
  songMode = on;
  [...$("mode").children].forEach((b, i) => b.classList.toggle("sel", !!i === !!on));
}
[...$("mode").children].forEach((b, i) => b.onclick = () => {   // while playing, play on in the other mode
  if (songMode === !!i) return;
  setSongMode(!!i);
  if (play.on) { if (songMode) playSong(songStart); else transport(1, PAT, startTick); }
});

// ---- header and tool bar ----
for (let p = 0; p < PATTERNS; p++) $("patSel").add(new Option("Pattern " + (p + 1), p));
function showPattern(p) {
  endWheelStep();
  if (p !== PAT) selected.clear();
  PAT = p;
  $("patSel").value = p;
  winNames();
  showBars();
  showUndo();
  rollDraw();
}
$("patSel").onchange = () => { patPickedAt = performance.now(); showPattern(+$("patSel").value); transport(2, PAT); };
// Tempo: a parameter like any other (global, so every page sees it), shown as whole bpm.
const tempoP = PARAMS[ID.tempo];
$("tempo").onchange = () => {
  const x = Math.max(tempoP.lo, Math.min(tempoP.hi, Math.round(+$("tempo").value) || 120));
  setParam(0, ID.tempo, (x - tempoP.lo) / (tempoP.hi - tempoP.lo));
};
$("tempo").addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter") e.target.blur(); });
widgets[ID.tempo].push({ch: 0, show: v => { if (document.activeElement !== $("tempo")) $("tempo").value = Math.round(realValue(tempoP, v)); }});
refresh(0, ID.tempo);
learnable($("tempo"), 0, [ID.tempo], 0, $("tempoBox"));

for (const [name, t] of SNAPS) $("snap").add(new Option(name, t));
$("snap").value = snap;
$("snap").onchange = () => { snap = +$("snap").value; if (snap > 1) newLen = snap; rollDraw(); };
function barChoices() {
  $("bars").length = 0;
  for (const b of [1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64]) if (b <= MAX_BARS) $("bars").add(new Option(b + (b === 1 ? " bar" : " bars"), b));
}
barChoices();
function showBars() {
  const bars = patterns[PAT].len / BAR;
  if (![...$("bars").options].some(o => +o.value === bars)) $("bars").add(new Option(bars + " bars", bars));
  $("bars").value = bars;
}
$("bars").onchange = () => {
  patterns[PAT].len = +$("bars").value * BAR;
  send(Uint8Array.of(MSG.SEQ_LENGTH, PAT, +$("bars").value));
  rollDraw();
};
function setTool(t) {
  tool = t;
  for (const x of $("tools").children) x.classList.toggle("sel", x.dataset.tool === t);
}
for (const b of $("tools").children) b.onclick = () => setTool(b.dataset.tool);
// Chord stamp: the keys above the root that a click places.
const CHORDS = [["No chord", [0]], ["Major", [0, 4, 7]], ["Minor", [0, 3, 7]], ["7", [0, 4, 7, 10]], ["Maj7", [0, 4, 7, 11]],
  ["Min7", [0, 3, 7, 10]], ["Sus2", [0, 2, 7]], ["Sus4", [0, 5, 7]], ["Dim", [0, 3, 6]], ["Aug", [0, 4, 8]],
  ["Add9", [0, 4, 7, 14]], ["Min9", [0, 3, 7, 10, 14]], ["Power", [0, 7, 12]], ["Octave", [0, 12]]];
let chord = CHORDS[0][1];
CHORDS.forEach(([name], i) => $("chord").add(new Option(name, i)));
$("chord").onchange = () => { chord = CHORDS[+$("chord").value][1]; };
$("slide").onclick = () => {
  slideMode = !slideMode;
  $("slide").classList.toggle("sel", slideMode);
  const notes = [...selected].map(s => patterns[PAT].notes.get(s)).filter(Boolean);
  if (notes.length) edit(notes.map(n => ({add: 1, n: {...n, flags: slideMode ? n.flags | 1 : n.flags & ~1}})));
};
// The note lane: what it shows, its range and default.
const LANES = {vel: {label: "Velocity", short: "Vel", lo: 1, hi: 127, def: 100},
               pan: {label: "Pan", short: "Pan", lo: -100, hi: 100, def: 0, both: true},
               fine: {label: "Fine pitch", short: "Fine", lo: -100, hi: 100, def: 0, both: true}};
let lane = "vel";
function laneText(v) {
  if (lane === "pan") return v === 0 ? "C" : (v < 0 ? "L" : "R") + Math.abs(v);
  if (lane === "fine") return (v > 0 ? "+" : "") + v + " ct";
  return String(v);
}
$("lane").onchange = () => { lane = $("lane").value; rollDraw(); };
$("rollClear").onclick = () => {
  const mine = [...patterns[PAT].notes.values()].filter(n => n.ch === CH);
  if (mine.length && confirm(`Delete the ${mine.length} notes of channel ${CH + 1} in pattern ${PAT + 1}?`)) edit(mine.map(n => ({add: 0, n})));
};
$("undo").onclick = () => undo(true);
$("redo").onclick = () => undo(false);
$("ghosts").onclick = () => { ghosts = !ghosts; $("ghosts").classList.toggle("sel", ghosts); rollDraw(); };
let ghosts = true;                             // other channels' notes shown faintly
// The scale: its rows are the light ones, and Lock keeps notes to it. With a numpad it is the numpad's, on the synth
// (k0.js), so the page, the numpad and the e-ink agree; without one it is this page's own, kept in the browser.
// The names are in the numpad's order (k0_names.h), their keys as in its firmware (engine.c, k0_scale_masks).
const K0_SCALES = ["Major", "Minor", "Harmonic minor", "Melodic minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian",
  "Major pentatonic", "Minor pentatonic", "Blues", "Whole tone", "Hirajoshi", "In", "Kumoi", "Phrygian dominant", "Double harmonic",
  "Bhairav", "Hungarian minor", "Chromatic"];
const SCALE_KEYS = [[0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10], [0, 2, 3, 5, 7, 8, 11], [0, 2, 3, 5, 7, 9, 11], [0, 2, 3, 5, 7, 9, 10],
  [0, 1, 3, 5, 7, 8, 10], [0, 2, 4, 6, 7, 9, 11], [0, 2, 4, 5, 7, 9, 10], [0, 1, 3, 5, 6, 8, 10], [0, 2, 4, 7, 9], [0, 3, 5, 7, 10],
  [0, 3, 5, 6, 7, 10], [0, 2, 4, 6, 8, 10], [0, 2, 3, 7, 8], [0, 1, 5, 7, 8], [0, 2, 3, 7, 9], [0, 1, 4, 5, 7, 8, 10], [0, 1, 4, 5, 7, 8, 11],
  [0, 1, 4, 5, 7, 8, 11], [0, 2, 3, 6, 7, 8, 11], null];
let scaleRoot = 0, scaleAt = K0_SCALES.length - 1, scale = null, scaleLock = false;
const inScale = k => !scale || scale.includes(((k - scaleRoot) % 12 + 12) % 12);
function scaleKey(k) {                         // with Lock: the nearest key in the scale (the lower of two as near)
  if (!scale || !scaleLock) return k;
  for (let d = 0; d < 12; d++) for (const c of [k - d, k + d]) if (c >= 0 && c <= 127 && inScale(c)) return c;
  return k;
}
function setScale(root, at) {                  // at: in K0_SCALES; one of the numpad's own custom scales shades nothing
  if (root === scaleRoot && at === scaleAt) return;
  scaleRoot = root; scaleAt = at; scale = SCALE_KEYS[at] || null;
  showScale();
}
function showScale() {
  $("scaleRoot").value = scaleRoot; $("scale").value = scaleAt;
  $("scaleLock").classList.toggle("sel", scaleLock && !!scale); $("scaleLock").disabled = !scale;
  try { localStorage.setItem("scale", JSON.stringify([scaleRoot, scaleAt, scaleLock])); } catch (e) {}
  rollDraw();
}
NAMES.forEach((n, i) => $("scaleRoot").add(new Option(n, i)));
K0_SCALES.forEach((name, i) => $("scale").add(new Option(name, i)));
$("scaleRoot").onchange = () => { if (!k0Put("root", +$("scaleRoot").value)) setScale(+$("scaleRoot").value, scaleAt); };
$("scale").onchange = () => { if (!k0Put("scale", +$("scale").value)) setScale(scaleRoot, +$("scale").value); };
$("scaleLock").onclick = () => { scaleLock = !scaleLock; showScale(); };
try { const [r, s, l] = JSON.parse(localStorage.getItem("scale")) || []; if (s in SCALE_KEYS) { scaleRoot = r | 0; scaleAt = s; scale = SCALE_KEYS[s]; scaleLock = !!l; } } catch (e) {}
// Mute or unmute notes: one undo step.
function setMuted(notes, on) {
  const ch = notes.filter(n => !!(n.flags & 2) !== on);
  if (ch.length) edit(ch.map(n => ({add: 1, n: {...n, flags: on ? n.flags | 2 : n.flags & ~2}})));
  rollDraw();
}

// The time signature changed (here, on another page, or with a song): bars are that long from now
// on. Patterns keep their number of bars, as on the board, which then says each one's length.
function applySignature() {
  const beats = Math.round(realValue(PARAMS[ID.sigBeats], state[0][ID.sigBeats])), beat = state[0][ID.sigUnit] >= .5 ? TPQ / 2 : TPQ;
  if (beats * beat === BAR && beat === BEAT) return;
  const old = BAR, oldBeat = BEAT;
  BAR = beats * beat; BEAT = beat; MAX_BARS = Math.min(64, Math.floor(65535 / BAR));
  for (const p of patterns) p.len = Math.max(1, Math.min(MAX_BARS, Math.round(p.len / old))) * BAR;
  // The Snap lists' Bar and Beat follow.
  for (const [id, get, set] of [["snap", () => snap, v => snap = v], ["plSnap", () => plSnap, v => plSnap = v]]) {
    const now = get();
    for (const o of $(id).options) if (o.text === "Bar") o.value = BAR; else if (o.text === "Beat") o.value = BEAT;
    if (now === old) set(BAR); else if (now === oldBeat) set(BEAT);
    $(id).value = get();
  }
  barChoices();
  showBars();
  rollDraw();
  plDraw();
  if (autoSel >= 0) autoShow();
}
widgets[ID.sigBeats].push({ch: 0, show: applySignature});
widgets[ID.sigUnit].push({ch: 0, show: applySignature});
