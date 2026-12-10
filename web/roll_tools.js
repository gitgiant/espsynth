// roll_tools.js: part of the piano roll, after roll.js (the page's scripts are joined in order: tools/build.py).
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
  Humanize: {help: "Loosens the notes: each start and velocity moved by a small random amount (Randomize with gentle settings)",
    opts: [{k: "time", label: "Ticks", min: 0, max: 24, def: 3, unit: "±"}, {k: "vel", label: "Velocity", min: 0, max: 64, def: 10, unit: "±"}],
    run: (notes, o) => randomize(notes, {...o, fine: 0})},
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
    run: (notes, o) => randomize(notes, o)},
};
function randomize(notes, o) {
  const r = a => Math.round((Math.random() * 2 - 1) * a);
  return notes.map(n => ({...n, vel: n.vel + r(o.vel), start: Math.max(0, n.start + r(o.time)), fine: (n.fine || 0) + r(o.fine)}));
}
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

// ---- note properties ----
// Double-clicking a note opens a box with its start and length (FL's bar:step:tick, a step being a
// 1/16 of 24 ticks), key (a name or a number), velocity, pan, fine pitch and slide, typed. OK (Enter)
// replaces the note, as one undo step; Cancel (Escape) leaves it.
const STEP = 24;
const fmtStart = t => `${Math.floor(t / BAR) + 1}:${Math.floor(t % BAR / STEP) + 1}:${t % STEP}`;
const fmtLen = t => `${Math.floor(t / BAR)}:${Math.floor(t % BAR / STEP)}:${t % STEP}`;
function parseTime(s, base) {                  // "bar:step:tick" (base 1: counted from 1), any part left out is 0 / 1
  const p = s.trim().split(/[:.]/).map(x => x.trim() === "" ? base : +x);
  if (!p.length || p.length > 3 || p.some(x => !Number.isInteger(x))) return NaN;
  while (p.length < 3) p.push(p.length === 2 ? 0 : base);
  return (p[0] - base) * BAR + (p[1] - base) * STEP + p[2];
}
function parseKey(s) {
  s = s.trim();
  if (/^-?\d+$/.test(s)) return +s;
  const m = /^([a-g])(#|b)?(-?\d+)$/i.exec(s);
  if (!m) return NaN;
  return NAMES.indexOf(m[1].toUpperCase()) + (m[2] === "#" ? 1 : m[2] === "b" ? -1 : 0) + 12 * (+m[3] + 1);
}
let boxNote = null;
function openNoteBox(n) {
  boxNote = n;
  stopPreview();
  $("noteBoxWhat").textContent = ` ${keyName(n.key)} at ${barBeat(n.start)}, channel ${n.ch + 1}`;
  $("nbStart").value = fmtStart(n.start); $("nbLen").value = fmtLen(n.len); $("nbKey").value = keyName(n.key);
  $("nbVel").value = n.vel; $("nbPan").value = n.pan || 0; $("nbFine").value = n.fine || 0; $("nbSlide").checked = !!(n.flags & 1); $("nbMute").checked = !!(n.flags & 2);
  $("nbErr").textContent = "";
  $("noteBox").hidden = false;
  $("nbStart").focus(); $("nbStart").select();
}
function closeNoteBox() { $("noteBox").hidden = true; boxNote = null; }
function noteBoxOk() {
  const n = boxNote;
  if (!n) return;
  const start = parseTime($("nbStart").value, 1), len = parseTime($("nbLen").value, 0), key = parseKey($("nbKey").value);
  const vel = Math.round(+$("nbVel").value), pan = Math.round(+$("nbPan").value), fine = Math.round(+$("nbFine").value);
  const bad = !(start >= 0 && start <= 65535) ? "Start" : !(len >= 1 && len <= 65535) ? "Length" : !(key >= 0 && key <= 127) ? "Key"
    : !(vel >= 1 && vel <= 127) ? "Velocity" : !(pan >= -100 && pan <= 100) ? "Pan" : !(fine >= -100 && fine <= 100) ? "Fine pitch" : "";
  if (bad) { $("nbErr").textContent = `${bad}?`; return; }
  const now = patterns[PAT].notes.get(spot(n));
  if (!now) { closeNoteBox(); return notice("That note is gone (changed elsewhere)"); }
  replace([now], [{...now, start, len, key, vel, pan, fine, flags: now.flags & ~3 | ($("nbSlide").checked ? 1 : 0) | ($("nbMute").checked ? 2 : 0)}]);
  closeNoteBox();
}
$("nbOk").onclick = noteBoxOk;
$("nbCancel").onclick = closeNoteBox;
$("noteBox").addEventListener("keydown", e => {
  e.stopPropagation();
  if (e.key === "Enter") { e.preventDefault(); noteBoxOk(); }
  else if (e.key === "Escape") closeNoteBox();
});

$("copy").onclick = () => copy();
$("cut").onclick = () => copy(true);
$("paste").onclick = () => paste();
$("dup").onclick = duplicate;
