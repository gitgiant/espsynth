// ---- piano roll and transport ----
// The board holds the patterns and plays them (src/engine/song.h); this page keeps a copy, shows the
// selected channel's notes in the selected pattern, and sends every change as a small edit
// (MSG_SEQ_EDIT: deletes and adds). Other pages' edits come back the same way.
//
// Mouse (as in FL Studio), with the Draw tool (the default): left click adds a note, drag moves it, drag its right end stretches it;
// right click or right drag deletes; Ctrl + drag selects with a box (Ctrl + click adds a note to the
// selection), then dragging a selected note moves them all; Alt while dragging turns snap off;
// wheel scrolls up and down, Shift + wheel sideways, Ctrl + wheel zooms. Delete removes the
// selection, Ctrl + A selects the channel's notes, Escape clears the selection.
// Touch: the Draw / Select / Erase buttons pick what one finger does; holding a finger still on a
// note for half a second deletes it; two fingers scroll and pinch to zoom.
// The lane under the notes shows each note's velocity, pan or fine pitch (the Lane list, or click or
// tap the lane's name) as a stem at its start: drag across it to set the notes the pointer passes
// (only the selected ones, if any are); right-drag puts them back to the default.
// Undo / Redo, Tools (quantize, swing, chop, arpeggiate, strum, randomize), copy, cut, paste and
// duplicate: see "tools" and "copy and paste" below, and the keys at the end of this file.
// Ghosts (button): other channels' notes, shown faintly.
// Slide (button): new notes are slide notes, drawn hollow with a mark at the start; they bend the
// notes sounding on the channel (see NOTE_SLIDE in src/engine/song.h).
const TPQ = 96, BAR = 4 * TPQ, PATTERNS = 16, MAX_BARS = 64;
const SNAPS = [["Bar", BAR], ["1/2", 192], ["Beat", 96], ["1/8", 48], ["1/8 triplet", 32], ["1/16", 24], ["1/16 triplet", 16], ["1/32", 12], ["Off", 1]];
// patterns[p] = {len: ticks, notes: Map("ch,key,start" -> note)}; a note is {start, len, ch, key, vel, flags, pan, fine}.
const patterns = Array.from({length: PATTERNS}, () => ({len: BAR, notes: new Map()}));
const spot = n => n.ch + "," + n.key + "," + n.start;
let PAT = 0;                                   // the pattern shown (and the one the board plays)
let snap = 24, newLen = 24, tool = "draw", slideMode = false;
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
function rollOnLength(d) {
  const p = d.getUint8(1);
  if (p < PATTERNS) patterns[p].len = d.getUint8(2) * BAR;
  if (p === PAT) { showBars(); rollDraw(); }
}
// Where the sequencer is: sent with the meter (10 times a second); the page moves the line in between.
const play = {on: false, song: false, pattern: 0, tick: 0, at: 0};   // song: Song mode (tick is then in the song)
let patPickedAt = -1e9;                        // when this page last picked a pattern (the board's answer lags)
function rollOnPlayhead(d) {
  play.on = d.getUint8(1) === 1;
  play.pattern = d.getUint8(2);
  play.tick = d.getUint32(3, true) / 256;
  play.song = d.byteLength > 19 && d.getUint8(19) === 1;
  play.at = performance.now();
  $("play").textContent = play.on ? "Stop" : "Play";
  $("play").classList.toggle("sel", play.on);
  if (play.on && play.song !== songMode) setSongMode(play.song);   // another page started it
  if (play.pattern !== PAT && performance.now() - patPickedAt > 1000) showPattern(play.pattern);
  if (play.on && tab === "Roll") animate();
  if (play.on && tab === "Playlist") plAnimate();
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
function edit(ops, record = true) {
  if (!ops.length) return;
  const notes = patterns[PAT].notes, before = new Map();
  for (const {n} of ops) { const s = spot(n); if (!before.has(s)) before.set(s, notes.get(s) || null); }
  applyOps(PAT, ops);
  sendOps(PAT, ops);
  if (record) {
    const step = [...before].map(([s, b]) => [b, notes.get(s) || null]).filter(([b, a]) => !sameNote(b, a));
    const h = history[PAT];
    if (step.length) { h.undo.push(step); if (h.undo.length > UNDO_STEPS) h.undo.shift(); h.redo.length = 0; }
  }
  showUndo();
  rollDraw();
}
function undo(back = true) {                   // back: undo; otherwise redo
  const h = history[PAT], step = (back ? h.undo : h.redo).pop();
  if (!step) return;
  const ops = step.map(([b, a]) => { const want = back ? b : a; return want ? {add: 1, n: want} : {add: 0, n: back ? a : b}; });
  edit(ops, false);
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
function playSong(from) {
  send(Uint8Array.of(MSG.TRANSPORT, 3, PAT, from & 255, from >> 8 & 255, from >> 16 & 255, from >>> 24));
}
function transportToggle() {
  if (play.on) transport(0);
  else if (songMode) playSong(songStart);
  else transport(1, PAT, startTick);
}
$("play").onclick = transportToggle;
// Pattern or Song: what Play plays. Opening the piano roll or the playlist picks the one that goes
// with it (while stopped).
function setSongMode(on) {
  songMode = on;
  $("mode").textContent = on ? "Song" : "Pattern";
  $("mode").classList.toggle("sel", on);
}
$("mode").onclick = () => {                    // while playing, play on in the other mode
  setSongMode(!songMode);
  if (play.on) { if (songMode) playSong(songStart); else transport(1, PAT, startTick); }
};

// ---- header and tool bar ----
for (let p = 0; p < PATTERNS; p++) $("patSel").add(new Option("Pattern " + (p + 1), p));
function showPattern(p) {
  if (p !== PAT) selected.clear();
  PAT = p;
  $("patSel").value = p;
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

for (const [name, t] of SNAPS) $("snap").add(new Option(name, t));
$("snap").value = snap;
$("snap").onchange = () => { snap = +$("snap").value; if (snap > 1) newLen = snap; rollDraw(); };
for (const b of [1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64]) $("bars").add(new Option(b + (b === 1 ? " bar" : " bars"), b));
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
for (const b of $("tools").children) b.onclick = () => {
  tool = b.dataset.tool;
  for (const x of $("tools").children) x.classList.toggle("sel", x === b);
};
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

// ---- tools ----
// Each works on the selected notes, or on all of the channel's notes in the pattern when none are
// selected, and is one undo step. The grid is the Snap (1/16 when Snap is Off).
// run(notes, options, grid) returns the notes that replace them; it changes nothing itself.
const mineNotes = () => [...patterns[PAT].notes.values()].filter(n => n.ch === CH);
const chosen = () => selected.size ? [...selected].map(s => patterns[PAT].notes.get(s)).filter(Boolean) : mineNotes();
const grid = () => snap > 1 ? snap : 24;
function chords(notes) {                       // notes that start together (slide notes left out), in key order
  const by = new Map();
  for (const n of notes) if (!(n.flags & 1)) { if (!by.has(n.start)) by.set(n.start, []); by.get(n.start).push(n); }
  return [...by.values()].map(c => c.sort((a, b) => a.key - b.key));
}
const TOOLS = {
  Quantize: {help: "Moves note starts to the grid (Strength: how far), and their ends too if Ends is on",
    opts: [{k: "strength", label: "Strength", min: 0, max: 100, def: 100, unit: "%"}, {k: "ends", label: "Ends", list: ["Off", "On"], def: 0}],
    run(notes, o, g) {
      const pull = (t, s) => t + (Math.round(t / g) * g - t) * s / 100;
      return notes.map(n => {
        const start = Math.round(pull(n.start, o.strength));
        if (!o.ends) return {...n, start};
        const end = Math.round(pull(n.start + n.len, o.strength));
        return {...n, start, len: end > start ? end - start : g};
      });
    }},
  Swing: {help: "Moves every second grid step later. 50% is straight, 67% a triplet feel. Applying it again sets the new amount",
    opts: [{k: "amount", label: "Swing", min: 50, max: 70, def: 60, unit: "%"}],
    run(notes, o, g) {                         // a note up to 0.4 of a step after an odd step is on that step
      const shift = Math.round(g * (2 * o.amount / 100 - 1));
      return notes.map(n => {
        const i = Math.floor(n.start / g), r = n.start - i * g;
        return i % 2 === 1 && r <= Math.round(0.4 * g) ? {...n, start: i * g + shift} : n;
      });
    }},
  Chop: {help: "Cuts each note into notes one grid step long",
    opts: [],
    run(notes, o, g) {
      const out = [];
      for (const n of notes) {
        if (n.flags & 1 || n.len <= g) { out.push(n); continue; }
        for (let t = 0; t < n.len; t += g) out.push({...n, start: n.start + t, len: Math.min(g, n.len - t)});
      }
      return out;
    }},
  Arpeggiate: {help: "Plays each chord (notes that start together) one key at a time, a grid step each, for the chord's length",
    opts: [{k: "order", label: "Order", list: ["Up", "Down", "Up and down"], def: 0}, {k: "gate", label: "Gate", min: 10, max: 100, def: 90, unit: "%"}],
    run(notes, o, g) {
      const out = notes.filter(n => n.flags & 1);
      for (const c of chords(notes)) {
        if (c.length < 2) { out.push(...c); continue; }
        const up = c, down = [...c].reverse();
        const seq = o.order === 0 ? up : o.order === 1 ? down : up.concat(down.slice(1, -1));
        const start = c[0].start, end = start + Math.max(...c.map(n => n.len)), len = Math.max(1, Math.round(g * o.gate / 100));
        for (let t = start, i = 0; t < end; t += g, i++) out.push({...seq[i % seq.length], start: t, len: Math.min(len, end - t)});
      }
      return out;
    }},
  Strum: {help: "Starts the keys of each chord one after another (ends stay where they are)",
    opts: [{k: "time", label: "Ticks", min: 1, max: 48, def: 4, unit: ""}, {k: "dir", label: "From", list: ["Low", "High"], def: 0}],
    run(notes, o) {
      const out = notes.filter(n => n.flags & 1);
      for (const c of chords(notes)) {
        const order = o.dir ? [...c].reverse() : c;
        order.forEach((n, i) => { const d = Math.min(i * o.time, n.len - 1); out.push({...n, start: n.start + d, len: n.len - d}); });
      }
      return out;
    }},
  Randomize: {help: "Changes each note's velocity, start and fine pitch by a random amount up to the ones given",
    opts: [{k: "vel", label: "Velocity", min: 0, max: 64, def: 16, unit: "±"}, {k: "time", label: "Ticks", min: 0, max: 24, def: 0, unit: "±"},
           {k: "fine", label: "Cents", min: 0, max: 50, def: 0, unit: "±"}],
    run(notes, o) {
      const r = a => Math.round((Math.random() * 2 - 1) * a);
      return notes.map(n => ({...n, vel: n.vel + r(o.vel), start: Math.max(0, n.start + r(o.time)), fine: (n.fine || 0) + r(o.fine)}));
    }},
};
let toolName = "Quantize";
const toolOpts = {};
for (const [name, t] of Object.entries(TOOLS)) { toolOpts[name] = {}; for (const o of t.opts) toolOpts[name][o.k] = o.def; }
function runTool(name = toolName) {
  const olds = chosen();
  if (!olds.length) return notice("No notes to change on this channel");
  const had = selected.size > 0;
  if (replace(olds, TOOLS[name].run(olds, toolOpts[name], grid()), had) && !had) selected.clear();
}
function showTool() {
  for (const b of $("toolPick").children) b.classList.toggle("sel", b.textContent === toolName);
  const box = $("toolOpts"), t = TOOLS[toolName];
  box.innerHTML = "";
  for (const o of t.opts) {
    const lab = el("span", "label wide", o.label);
    let input;
    if (o.list) {
      input = document.createElement("select");
      o.list.forEach((x, i) => input.add(new Option(x, i)));
    } else {
      input = document.createElement("input");
      Object.assign(input, {type: "number", min: o.min, max: o.max, step: 1});
      input.addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter") runTool(); });
    }
    input.value = toolOpts[toolName][o.k];
    input.dataset.opt = o.k;
    input.onchange = () => { toolOpts[toolName][o.k] = Math.max(o.min ?? 0, Math.min(o.max ?? o.list.length - 1, Math.round(+input.value) || 0)); input.value = toolOpts[toolName][o.k]; };
    box.append(lab, input);
    if (o.unit) box.append(el("span", "unit", o.unit === "±" ? "±" : o.unit));
  }
  $("toolHelp").textContent = t.help;
}
for (const name in TOOLS) {
  const b = el("button", "", name);
  b.onclick = () => { toolName = name; showTool(); };
  $("toolPick").appendChild(b);
}
showTool();
$("toolApply").onclick = () => runTool();
$("toolsBtn").onclick = () => {
  $("toolPanel").hidden = !$("toolPanel").hidden;
  $("toolsBtn").classList.toggle("sel", !$("toolPanel").hidden);
  if (tab === "Roll") { fit(); rollDraw(); }
};

// ---- copy and paste ----
// The clipboard keeps notes apart from their channel and place (start counted from the beat the first
// one is in). Paste puts them on the selected channel at the paste point, selected, so they can be
// dragged from there: straight after the notes just copied (where they were, after a cut), or where
// the ruler was last clicked; each paste moves the point on past what it pasted, so pasting again
// lines up copies one after another. The clipboard is kept in this browser, so it also works across
// pages and reloads (the point is then the play marker).
let clip = null, pasteAt = null;
try { clip = JSON.parse(localStorage.getItem("rollClip")); } catch (e) {}
const clipSpan = () => Math.max(TPQ, Math.ceil(Math.max(...clip.map(n => n.start + n.len)) / TPQ) * TPQ);
function copy(cut = false) {
  const notes = chosen();
  if (!notes.length) return;
  const from = Math.floor(Math.min(...notes.map(n => n.start)) / TPQ) * TPQ;
  clip = notes.map(n => ({...n, start: n.start - from, ch: 0}));
  try { localStorage.setItem("rollClip", JSON.stringify(clip)); } catch (e) {}
  pasteAt = cut ? from : from + clipSpan();
  if (cut) { edit(notes.map(n => ({add: 0, n}))); selected.clear(); }
  notice(`${cut ? "Cut" : "Copied"} ${notes.length} note${notes.length === 1 ? "" : "s"}`);
  rollDraw();
}
const barBeat = t => `bar ${Math.floor(t / BAR) + 1}` + (t % BAR ? `, beat ${Math.floor(t % BAR / TPQ) + 1}` : "");
function paste(at = pasteAt ?? startTick) {
  if (!clip || !clip.length) return notice("Nothing copied yet");
  if (at + clipSpan() > 65535) return notice("No room after the pattern's end");
  if (replace([], clip.map(n => ({...n, start: n.start + at, ch: CH})))) {
    pasteAt = at + clipSpan();
    const past = at + clipSpan() > patterns[PAT].len ? " (past the pattern's end: make it longer with Bars to hear them)" : "";
    notice(`Pasted ${clip.length} note${clip.length === 1 ? "" : "s"} at ${barBeat(at)}${past}`);
  }
}
function duplicate() {                         // the chosen notes again, straight after themselves (in whole beats)
  const notes = chosen();
  if (!notes.length) return;
  const from = Math.floor(Math.min(...notes.map(n => n.start)) / TPQ) * TPQ;
  const to = Math.ceil(Math.max(...notes.map(n => n.start + n.len)) / TPQ) * TPQ;
  replace([], notes.map(n => ({...n, start: n.start + to - from})));
}
function nudge(dt, dk) {                       // moves the selection (arrow keys)
  const notes = [...selected].map(s => patterns[PAT].notes.get(s)).filter(Boolean);
  if (!notes.length) return;
  dt = Math.max(dt, -Math.min(...notes.map(n => n.start)));
  dk = Math.max(-Math.min(...notes.map(n => n.key)), Math.min(127 - Math.max(...notes.map(n => n.key)), dk));
  if (dt || dk) replace(notes, notes.map(n => ({...n, start: n.start + dt, key: n.key + dk})));
}
$("copy").onclick = () => copy();
$("cut").onclick = () => copy(true);
$("paste").onclick = () => paste();
$("dup").onclick = duplicate;

// ---- view ----
const canvas = $("rollCanvas"), ctx = canvas.getContext("2d");
const KEYS_W = 46, RULER_H = 22;
const view = {x: 0, ppt: 0.5, top: 84, rowH: 14};   // first tick shown, pixels per tick, top key, row height
let LANE_H = 84;                               // the note lane at the bottom
let startTick = 0;                             // where Play starts (click the ruler)
let W = 0, H = 0;
const isBlack = k => [1, 3, 6, 8, 10].includes(k % 12);
const NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const keyName = k => NAMES[k % 12] + (Math.floor(k / 12) - 1);
const css = name => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

function fit() {
  const box = $("roll").getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
  W = Math.max(100, Math.floor(box.width)); H = Math.max(100, Math.floor(box.height));
  canvas.width = W * dpr; canvas.height = H * dpr;
  canvas.style.width = W + "px"; canvas.style.height = H + "px";
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  if (matchMedia("(pointer: coarse)").matches) view.rowH = Math.max(view.rowH, 18);
  LANE_H = Math.max(60, Math.min(110, Math.round(H * 0.18)));
}
function rollShown() {
  fit();
  // First time: put the selected channel's notes (or C4) in the middle.
  if (!rollShown.done) {
    rollShown.done = true;
    const keys = [...patterns[PAT].notes.values()].filter(n => n.ch === CH).map(n => n.key);
    const mid = keys.length ? (Math.min(...keys) + Math.max(...keys)) / 2 : 60;
    view.top = Math.min(127, Math.round(mid + (H - RULER_H - LANE_H) / view.rowH / 2));
    view.ppt = Math.max(0.05, (W - KEYS_W) / patterns[PAT].len);
  }
  rollDraw();
}
addEventListener("resize", () => { if (tab === "Roll") { fit(); rollDraw(); } });

const tickX = t => KEYS_W + (t - view.x) * view.ppt;
const keyY = k => RULER_H + (view.top - k) * view.rowH;
const xTick = x => view.x + (x - KEYS_W) / view.ppt;
const yKey = y => view.top - Math.floor((y - RULER_H) / view.rowH);
const laneY = v => { const L = LANES[lane]; return H - LANE_H + 8 + (1 - (v - L.lo) / (L.hi - L.lo)) * (LANE_H - 16); };
const yLane = y => { const L = LANES[lane]; return Math.round(Math.max(L.lo, Math.min(L.hi, L.lo + (1 - (y - (H - LANE_H + 8)) / (LANE_H - 16)) * (L.hi - L.lo)))); };
function clampView() {
  const pat = patterns[PAT];
  view.ppt = Math.max(0.03, Math.min(8, view.ppt));
  view.x = Math.max(0, Math.min(view.x, Math.max(pat.len, 4 * BAR) - (W - KEYS_W) / view.ppt / 2));
  const rows = Math.floor((H - RULER_H - LANE_H) / view.rowH);
  view.top = Math.max(Math.min(127, rows - 1), Math.min(127, view.top));
}

let drawQueued = false;
function rollDraw() {
  if (tab !== "Roll" || drawQueued) return;
  drawQueued = true;
  requestAnimationFrame(() => { drawQueued = false; paint(); });
}
function playTick() {
  if (!play.on) return play.song ? songStart : startTick;
  const len = play.song ? songEnd() || BAR : patterns[play.pattern].len;
  return (play.tick + (performance.now() - play.at) / 60000 * bpm() * TPQ) % len;
}
let animating = false;
function animate() {
  if (animating) return;
  animating = true;
  const step = () => {
    if (!play.on || tab !== "Roll") { animating = false; rollDraw(); return; }
    paint();
    requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}

function paint() {
  clampView();
  const pat = patterns[PAT], accent = css("--accent");
  ctx.fillStyle = "#101216"; ctx.fillRect(0, 0, W, H);
  const k0 = view.top, k1 = Math.max(0, view.top - Math.ceil((H - RULER_H) / view.rowH));
  // Rows: black keys darker, C rows marked.
  for (let k = k0; k >= k1; k--) {
    const y = keyY(k);
    ctx.fillStyle = isBlack(k) ? "#15181d" : "#1b1e24";
    ctx.fillRect(KEYS_W, y, W - KEYS_W, view.rowH);
    if (k % 12 === 0) { ctx.fillStyle = "#2c3038"; ctx.fillRect(KEYS_W, y + view.rowH - 1, W - KEYS_W, 1); }
  }
  // Past the pattern's end.
  const endX = tickX(pat.len);
  if (endX < W) { ctx.fillStyle = "rgba(0,0,0,.45)"; ctx.fillRect(Math.max(KEYS_W, endX), RULER_H, W, H); }
  // Grid: the snap (when it is wide enough to see), beats, bars.
  const t0 = Math.max(0, Math.floor(view.x / TPQ) * TPQ), t1 = xTick(W);
  const fine = snap > 1 && snap * view.ppt >= 6 ? snap : TPQ * view.ppt >= 6 ? TPQ : BAR;
  for (let t = Math.floor(t0 / fine) * fine; t <= t1; t += fine) {
    const x = Math.round(tickX(t)) + 0.5;
    if (x < KEYS_W) continue;
    ctx.fillStyle = t % BAR === 0 ? "#3a3f49" : t % TPQ === 0 ? "#2a2e36" : "#20232a";
    ctx.fillRect(x, RULER_H, 1, H - RULER_H);
  }
  // Other channels' notes, faint (ghost notes), then the selected channel's.
  const mine = [];
  for (const n of pat.notes.values()) {
    if (n.ch !== CH) {
      if (!ghosts) continue;
      const x = tickX(n.start), y = keyY(n.key);
      if (x > W || x + n.len * view.ppt < KEYS_W || y > H || y < RULER_H - view.rowH) continue;
      ctx.fillStyle = "rgba(139,143,152,.22)";
      ctx.fillRect(x, y + 1, Math.max(2, n.len * view.ppt - 1), view.rowH - 2);
    } else mine.push(n);
  }
  const shown = drag && drag.moved ? drag.preview : null;
  for (const n of mine) {
    if (shown && shown.hides.has(spot(n))) continue;
    drawNote(n, selected.has(spot(n)), accent);
  }
  if (shown) for (const n of shown.notes) drawNote(n, true, accent);
  if (drag && drag.box) {
    const b = drag.box;
    ctx.strokeStyle = "#fff"; ctx.setLineDash([4, 3]);
    ctx.strokeRect(Math.min(b.x0, b.x1) + 0.5, Math.min(b.y0, b.y1) + 0.5, Math.abs(b.x1 - b.x0), Math.abs(b.y1 - b.y0));
    ctx.setLineDash([]);
  }
  // Ruler: bar numbers, and where Play starts.
  ctx.fillStyle = "#1d2026"; ctx.fillRect(0, 0, W, RULER_H);
  ctx.fillStyle = "#8b8f98"; ctx.font = "11px system-ui, sans-serif"; ctx.textBaseline = "middle";
  const barStep = BAR * view.ppt < 28 ? Math.ceil(28 / (BAR * view.ppt)) : 1;
  for (let b = Math.floor(view.x / BAR); b * BAR <= t1; b++) {
    const x = tickX(b * BAR);
    if (x < KEYS_W - 1) continue;
    ctx.fillRect(x, RULER_H - 6, 1, 6);
    if (b % barStep === 0) ctx.fillText(String(b + 1), x + 3, RULER_H / 2);
  }
  const sx = tickX(startTick);
  if (sx >= KEYS_W) { ctx.fillStyle = accent; ctx.beginPath(); ctx.moveTo(sx - 5, 0); ctx.lineTo(sx + 5, 0); ctx.lineTo(sx, 8); ctx.fill(); }
  // Piano keys on the left (click one to hear it).
  for (let k = k0; k >= k1; k--) {
    const y = keyY(k);
    ctx.fillStyle = isBlack(k) ? "#22252b" : "#d9d6cf";
    ctx.fillRect(0, y, KEYS_W - 1, view.rowH - 1);
    if (k % 12 === 0 || view.rowH >= 16) {
      ctx.fillStyle = isBlack(k) ? "#8b8f98" : "#3a3a3a";
      ctx.fillText(keyName(k), 4, y + view.rowH / 2);
    }
  }
  ctx.fillStyle = "#1d2026"; ctx.fillRect(0, 0, KEYS_W, RULER_H);
  paintLane(mine, accent);
  // Playhead.
  if (play.on && !play.song && play.pattern === PAT) {
    const x = Math.round(tickX(playTick())) + 0.5;
    if (x >= KEYS_W) { ctx.fillStyle = "#fff"; ctx.fillRect(x, 0, 1, H); }
  }
  $("rollInfo").textContent = `Channel ${CH + 1} · ${mine.length} notes` + (selected.size ? ` · ${selected.size} selected` : "");
}
// The lane: a stem per note of the selected channel, from the middle (pan, fine) or the bottom (velocity).
function paintLane(mine, accent) {
  const L = LANES[lane], top = H - LANE_H;
  const changed = drag && drag.kind === "lane" ? drag.changed : null;
  ctx.fillStyle = "#121418"; ctx.fillRect(0, top, W, LANE_H);
  ctx.fillStyle = "#2c3038"; ctx.fillRect(0, top, W, 2);
  ctx.fillStyle = "#1d2026"; ctx.fillRect(0, top + 2, KEYS_W - 1, LANE_H - 2);
  ctx.fillStyle = "#8b8f98"; ctx.fillText(L.short, 6, top + 14);
  const base = Math.round(laneY(L.both ? 0 : L.lo)) + 0.5;
  if (L.both) { ctx.fillStyle = "#2a2e36"; ctx.fillRect(KEYS_W, base - 0.5, W - KEYS_W, 1); }
  ctx.lineWidth = 2;
  for (const n0 of mine) {
    const n = changed && changed.has(spot(n0)) ? changed.get(spot(n0)) : n0;
    const x = Math.round(tickX(n.start)) + 1;
    if (x < KEYS_W || x > W) continue;
    const y = Math.round(laneY(n[lane] || 0));
    ctx.strokeStyle = ctx.fillStyle = selected.has(spot(n)) ? "#fff" : accent;
    ctx.beginPath(); ctx.moveTo(x, base); ctx.lineTo(x, y); ctx.stroke();
    ctx.fillRect(x - 3, y - 3, 7, 6);
  }
  ctx.lineWidth = 1;
  if (drag && drag.kind === "lane" && drag.hint) {
    ctx.fillStyle = "#fff"; ctx.textAlign = "right"; ctx.fillText(drag.hint, W - 8, top + 14); ctx.textAlign = "left";
  }
}
function drawNote(n, sel, accent) {
  const x = tickX(n.start), y = keyY(n.key), w = Math.max(3, n.len * view.ppt - 1);
  if (x > W || x + w < KEYS_W || y > H || y < RULER_H - view.rowH) return;
  const slide = n.flags & 1;
  ctx.globalAlpha = (slide ? 0.2 : 0.45) + (slide ? 0.3 : 0.55) * n.vel / 127;
  ctx.fillStyle = accent;
  ctx.fillRect(x, y + 1, w, view.rowH - 2);
  ctx.globalAlpha = 1;
  if (slide) {                                 // a slide note: hollow, with a wedge at its start
    const h = view.rowH - 4;
    ctx.fillStyle = "#fff";
    ctx.beginPath(); ctx.moveTo(x + 2, y + 2 + h); ctx.lineTo(x + 2 + Math.min(h, w - 3), y + 2 + h / 2); ctx.lineTo(x + 2, y + 2); ctx.fill();
    ctx.strokeStyle = sel ? "#fff" : accent;
    ctx.strokeRect(x + 0.5, y + 1.5, w - 1, view.rowH - 3);
    if (n.start + n.len > patterns[PAT].len) { ctx.fillStyle = "rgba(0,0,0,.4)"; ctx.fillRect(Math.max(x, tickX(patterns[PAT].len)), y + 1, w, view.rowH - 2); }
    return;
  }
  ctx.strokeStyle = sel ? "#fff" : "rgba(0,0,0,.5)";
  ctx.strokeRect(x + 0.5, y + 1.5, w - 1, view.rowH - 3);
  if (n.start + n.len > patterns[PAT].len) { ctx.fillStyle = "rgba(0,0,0,.4)"; ctx.fillRect(Math.max(x, tickX(patterns[PAT].len)), y + 1, w, view.rowH - 2); }
}

// ---- pointer ----
let drag = null;                               // what a press is doing (see onDown)
const pointers = new Map();                    // touch points, for two-finger scroll and zoom
let pinch = null, holdTimer = 0, previewKey = -1;

function noteUnder(x, y) {                        // the selected channel's note under a point, and whether it is its right end
  const t = xTick(x), k = yKey(y);
  let best = null;
  for (const n of patterns[PAT].notes.values()) {
    if (n.ch !== CH || n.key !== k || t < n.start || t >= n.start + n.len) continue;
    if (!best || n.start > best.start) best = n;   // the later of two overlapping notes is on top
  }
  if (!best) return null;
  const right = tickX(best.start + best.len);
  return {n: best, edge: x >= right - Math.min(8, (right - tickX(best.start)) / 3)};
}
const snapTo = (t, free) => free || snap <= 1 ? Math.round(t) : Math.floor(t / snap) * snap;
function preview(key) {
  stopPreview();
  previewKey = key;
  sendNoteOn(CH, key, 100);
}
function stopPreview() { if (previewKey >= 0) sendNoteOff(CH, previewKey); previewKey = -1; }

// The lane: sets the value at height y on the notes whose start is between xa and xb.
function laneAt(xa, xb, y) {
  const L = LANES[lane], v = drag.reset ? L.def : yLane(y);
  const lo = Math.min(xa, xb) - 4, hi = Math.max(xa, xb) + 4;
  for (const n of patterns[PAT].notes.values()) {
    if (n.ch !== CH || (selected.size && !selected.has(spot(n)))) continue;
    const nx = tickX(n.start);
    if (nx >= lo && nx <= hi) drag.changed.set(spot(n), {...n, [lane]: v});
  }
  drag.hint = `${L.label} ${laneText(v)}`;
  rollDraw();
}

function eraseAt(x, y) {
  const hit = noteUnder(x, y);
  if (hit) edit([{add: 0, n: hit.n}]);
}

canvas.addEventListener("contextmenu", e => e.preventDefault());
canvas.addEventListener("pointerdown", e => {
  canvas.setPointerCapture(e.pointerId);
  const r = canvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  if (e.pointerType === "touch") {
    pointers.set(e.pointerId, {x, y});
    if (pointers.size === 2) {               // a second finger: scroll and zoom; forget what the first one began
      clearTimeout(holdTimer);
      drag = null; stopPreview();
      const [a, b] = [...pointers.values()];
      pinch = {dist: Math.abs(a.x - b.x) + 1, cx: (a.x + b.x) / 2, cy: (a.y + b.y) / 2, ppt: view.ppt, x: view.x, top: view.top,
               tick: xTick((a.x + b.x) / 2)};
      rollDraw();
      return;
    }
    if (pointers.size > 2) return;
  }
  if (y < RULER_H) {                           // the ruler: where Play starts; while playing, jump there
    startTick = pasteAt = Math.max(0, Math.min(patterns[PAT].len - 1, Math.floor(xTick(x) / TPQ) * TPQ));
    if (play.on) transport(1, PAT, startTick);
    rollDraw();
    return;
  }
  if (y >= H - LANE_H) {                       // the lane: its name picks the next value to show; the rest sets values
    if (x < KEYS_W) { const k = Object.keys(LANES); lane = k[(k.indexOf(lane) + 1) % k.length]; $("lane").value = lane; rollDraw(); return; }
    drag = {kind: "lane", changed: new Map(), reset: e.button === 2, lastX: x};
    laneAt(x, x, y);
    return;
  }
  if (x < KEYS_W) { preview(yKey(y)); drag = {kind: "key"}; return; }
  const hit = noteUnder(x, y);
  const mode = e.button === 2 ? "erase" : e.ctrlKey || e.metaKey ? "select" : tool;
  if (mode === "erase") { eraseAt(x, y); drag = {kind: "erase"}; return; }
  if (e.pointerType === "touch" && hit) {      // holding still on a note deletes it
    holdTimer = setTimeout(() => { if (drag && !drag.moved) { stopPreview(); edit([{add: 0, n: hit.n}]); drag = null; } }, 500);
  }
  if (mode === "select" && !hit) {
    if (!e.shiftKey) selected.clear();
    drag = {kind: "box", box: {x0: x, y0: y, x1: x, y1: y}};
    rollDraw();
    return;
  }
  if (mode === "select" && hit && (e.ctrlKey || e.metaKey) && !hit.edge) {   // Ctrl + click: in or out of the selection
    const s = spot(hit.n);
    if (selected.has(s)) selected.delete(s); else selected.add(s);
    rollDraw();
    return;
  }
  let notes, added = false;
  if (hit) {
    notes = selected.has(spot(hit.n)) ? [...selected].map(s => patterns[PAT].notes.get(s)).filter(Boolean) : [hit.n];
    if (!selected.has(spot(hit.n))) selected.clear();
    if (hit.edge) newLen = hit.n.len;
  } else if (mode === "draw") {                // a new note, which the drag then moves
    const n = {start: Math.max(0, snapTo(xTick(x), e.altKey)), len: newLen, ch: CH, key: yKey(y), vel: 100, flags: slideMode ? 1 : 0, pan: 0, fine: 0};
    if (n.key < 0 || n.key > 127) return;
    selected.clear();
    edit([{add: 1, n}]);
    notes = [n]; added = true;
  } else return;
  const lead = hit ? hit.n : notes[0];
  preview(lead.key);
  drag = {kind: hit && hit.edge ? "stretch" : "move", notes, lead, x, y, grab: xTick(x) - lead.start, moved: false, added};
});

canvas.addEventListener("pointermove", e => {
  const r = canvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  if (pointers.has(e.pointerId)) pointers.set(e.pointerId, {x, y});
  if (pinch && pointers.size >= 2) {
    const [a, b] = [...pointers.values()];
    view.ppt = pinch.ppt * (Math.abs(a.x - b.x) + 1) / pinch.dist;
    const cx = (a.x + b.x) / 2, cy = (a.y + b.y) / 2;
    view.x = pinch.tick - (cx - KEYS_W) / view.ppt;
    view.top = pinch.top + Math.round((cy - pinch.cy) / view.rowH);
    rollDraw();
    return;
  }
  if (!drag) {                                 // the mouse cursor tells what a press would do
    if (e.pointerType === "mouse" && y >= H - LANE_H) canvas.style.cursor = x >= KEYS_W ? "ns-resize" : "pointer";
    else if (e.pointerType === "mouse" && y >= RULER_H && x >= KEYS_W) {
      const hit = noteUnder(x, y);
      canvas.style.cursor = hit ? (hit.edge ? "ew-resize" : "move") : "crosshair";
    } else canvas.style.cursor = "default";
    return;
  }
  if (drag.kind === "key") { const k = yKey(y); if (k !== previewKey && k >= 0 && k <= 127) preview(k); return; }
  if (drag.kind === "erase") { eraseAt(x, y); return; }
  if (drag.kind === "lane") { laneAt(drag.lastX, x, y); drag.lastX = x; return; }
  if (drag.kind === "box") {
    Object.assign(drag.box, {x1: x, y1: y});
    const b = drag.box, ta = xTick(Math.min(b.x0, b.x1)), tb = xTick(Math.max(b.x0, b.x1));
    const ka = yKey(Math.max(b.y0, b.y1)), kb = yKey(Math.min(b.y0, b.y1));
    if (!drag.base) drag.base = new Set(selected);
    selected.clear();
    for (const s of drag.base) selected.add(s);
    for (const n of patterns[PAT].notes.values())
      if (n.ch === CH && n.key >= ka && n.key <= kb && n.start < tb && n.start + n.len > ta) selected.add(spot(n));
    rollDraw();
    return;
  }
  if (Math.abs(x - drag.x) + Math.abs(y - drag.y) > 3) { drag.moved = true; clearTimeout(holdTimer); }
  if (!drag.moved) return;
  let notes;
  if (drag.kind === "stretch") {
    // The grabbed note's end goes to the pointer (snapped); the others change by the same amount.
    const end = Math.max(drag.lead.start + 1, e.altKey || snap <= 1 ? Math.round(xTick(x)) : Math.round(xTick(x) / snap) * snap);
    const d = end - (drag.lead.start + drag.lead.len);
    notes = drag.notes.map(n => ({...n, len: Math.max(1, Math.min(65535 - n.start, n.len + d))}));
    newLen = Math.max(1, drag.lead.len + d);
  } else {
    // The grabbed note's start follows the pointer (snapped); the rest keep their places around it.
    const start = Math.max(0, snapTo(xTick(x) - drag.grab + (snap > 1 && !e.altKey ? snap / 2 : 0), e.altKey));
    let dt = start - drag.lead.start, dk = yKey(y) - drag.lead.key;
    const minStart = Math.min(...drag.notes.map(n => n.start)), minKey = Math.min(...drag.notes.map(n => n.key)), maxKey = Math.max(...drag.notes.map(n => n.key));
    dt = Math.max(dt, -minStart);
    dk = Math.max(-minKey, Math.min(127 - maxKey, dk));
    notes = drag.notes.map(n => ({...n, start: Math.min(65535, n.start + dt), key: n.key + dk}));
    if (notes[drag.notes.indexOf(drag.lead)].key !== previewKey) preview(notes[drag.notes.indexOf(drag.lead)].key);
  }
  drag.preview = {notes, hides: new Set(drag.notes.map(spot))};
  rollDraw();
});

function onUp(e) {
  pointers.delete(e.pointerId);
  clearTimeout(holdTimer);
  if (pinch) { if (pointers.size < 2) pinch = null; return; }
  stopPreview();
  const d = drag;
  drag = null;
  if (!d) return;
  if (d.kind === "box") { rollDraw(); return; }
  if (d.kind === "lane") {                     // an add on a note's spot replaces it
    edit([...d.changed.values()].filter(n => n[lane] !== patterns[PAT].notes.get(spot(n))?.[lane]).map(n => ({add: 1, n})));
    rollDraw();
    return;
  }
  if ((d.kind === "move" || d.kind === "stretch") && d.moved && d.preview) {
    // One edit: the notes where they were go, the notes where they are now come.
    const ops = d.notes.map(n => ({add: 0, n})).concat(d.preview.notes.map(n => ({add: 1, n})));
    const keep = new Set(d.preview.notes.map(spot));
    const final = ops.filter(op => op.add || !keep.has(spot(op.n)));   // a note that stays in its spot is just replaced
    if (d.notes.length > 1 || selected.size) { selected.clear(); for (const n of d.preview.notes) selected.add(spot(n)); }
    edit(final);
  }
  rollDraw();
}
canvas.addEventListener("pointerup", onUp);
canvas.addEventListener("pointercancel", onUp);

canvas.addEventListener("wheel", e => {
  e.preventDefault();
  const r = canvas.getBoundingClientRect(), x = e.clientX - r.left;
  const dy = e.deltaMode === 1 ? e.deltaY * 16 : e.deltaY;
  if (e.ctrlKey || e.metaKey) {                // zoom round the pointer
    const t = xTick(x);
    view.ppt *= Math.pow(1.0015, -dy);
    view.ppt = Math.max(0.03, Math.min(8, view.ppt));
    view.x = t - (x - KEYS_W) / view.ppt;
  } else if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) {
    view.x += (e.shiftKey ? dy : e.deltaX) / view.ppt;
  } else {
    view.top += Math.round(-dy / view.rowH / 2) || -Math.sign(dy);
  }
  rollDraw();
}, {passive: false});

// Keys (on the Piano roll tab): Ctrl + Z undo, Ctrl + Y or Ctrl + Shift + Z redo, Ctrl + C copy,
// Ctrl + X cut, Ctrl + V paste (see "copy and paste"), Ctrl + B duplicate, Ctrl + Q quantize (with the
// Tools panel's settings), Ctrl + A select all, Delete, Escape; arrow keys move the selection a
// semitone or a grid step, with Shift an octave or a bar.
addEventListener("keydown", e => {
  if (tab !== "Roll" || e.target.tagName === "INPUT") return;
  const ctrl = e.ctrlKey || e.metaKey, k = e.key.toLowerCase();
  const arrow = {arrowup: [0, 1], arrowdown: [0, -1], arrowleft: [-1, 0], arrowright: [1, 0]}[k];
  if (ctrl && (k === "z" || k === "y")) { e.preventDefault(); undo(k === "z" && !e.shiftKey); }
  else if (ctrl && k === "c") { e.preventDefault(); copy(); }
  else if (ctrl && k === "x") { e.preventDefault(); copy(true); }
  else if (ctrl && k === "v") { e.preventDefault(); paste(); }
  else if (ctrl && k === "b") { e.preventDefault(); duplicate(); }
  else if (ctrl && k === "q") { e.preventDefault(); runTool("Quantize"); }
  else if (arrow && !ctrl && e.target.tagName !== "SELECT" && selected.size) {
    e.preventDefault();
    nudge(arrow[0] * (e.shiftKey ? BAR : grid()), arrow[1] * (e.shiftKey ? 12 : 1));
  }
  else if (e.key === "Delete" || e.key === "Backspace") {
    e.preventDefault();
    edit([...selected].map(s => patterns[PAT].notes.get(s)).filter(Boolean).map(n => ({add: 0, n})));
    selected.clear();
    rollDraw();
  } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "a") {
    e.preventDefault();
    selected.clear();
    for (const n of patterns[PAT].notes.values()) if (n.ch === CH) selected.add(spot(n));
    rollDraw();
  } else if (e.key === "Escape") {
    selected.clear();
    if (!$("toolPanel").hidden) $("toolsBtn").click();
    rollDraw();
  }
});
