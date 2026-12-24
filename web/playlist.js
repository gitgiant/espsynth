// ---- playlist ----
// The song: clips of patterns on 16 tracks (src/engine/song.h, Clip). The board holds the playlist and
// plays it in Song mode; this page keeps a copy and sends every change as a small edit (MSG_PL_EDIT),
// as the piano roll does with notes. A clip plays its pattern from an offset for its length, and a
// clip longer than its pattern repeats it.
//
// Mouse, with the Draw tool (as in FL Studio): left click on an empty spot puts the pattern picked in
// the header there (as long as the pattern), drag moves it; clicking a clip picks its pattern; drag a
// clip's right end to make it longer or shorter (longer repeats the pattern), its left end to trim the
// start; double-click a clip to open its pattern in the piano roll. Right click or right drag deletes.
// Ctrl + drag selects with a box, Ctrl + click adds a clip to the selection. Alt while dragging turns
// snap off. Wheel scrolls up and down, Shift + wheel sideways, Ctrl + wheel zooms. Click a track's
// name to mute it. Click the ruler to put where Song play starts.
// Touch: the Draw / Select / Erase buttons pick what one finger does; holding a finger still on a
// clip for half a second deletes it; two fingers scroll and pinch to zoom; a double tap opens a clip.
// Keys (on the Playlist tab): as in the piano roll: Ctrl + Z / Y, Ctrl + C / X / V / B, Ctrl + A,
// Delete, Escape, arrows (see the end of this file).
const TRACKS = 16, MAX_CLIPS = 512, MAX_SONG = 999 * 4 * TPQ;
const clips = new Map();                       // "track,start" -> clip {start, len, offset, track, kind, index, flags}
const cspot = c => c.track + "," + c.start;
let trackMute = 0;                             // a bit per muted track
let songMode = false, songStart = 0;           // the transport's mode; where Song play starts
let plTool = "draw", plSnap = BAR;
const plSel = new Set();                       // spots of selected clips

function readClip(d, o) {
  return {start: d.getUint32(o, true), len: d.getUint16(o + 4, true), offset: d.getUint16(o + 6, true),
          track: d.getUint8(o + 8), kind: d.getUint8(o + 9), index: d.getUint8(o + 10), flags: d.getUint8(o + 11)};
}
function writeClip(d, o, c) {
  d.setUint32(o, c.start, true); d.setUint16(o + 4, c.len, true); d.setUint16(o + 6, c.offset || 0, true);
  d.setUint8(o + 8, c.track); d.setUint8(o + 9, c.kind || 0); d.setUint8(o + 10, c.index); d.setUint8(o + 11, c.flags || 0);
}
// The song's length: the last clip's end, in whole bars.
function songEnd() {
  let e = 0;
  for (const c of clips.values()) e = Math.max(e, c.start + c.len);
  return Math.ceil(e / BAR) * BAR;
}

// ---- the board's messages ----
function plOnList(d) {                         // the playlist, in parts (on connect, or after a refused edit)
  if (d.getUint8(1) & 1) { clips.clear(); plSel.clear(); }
  trackMute = d.getUint16(2, true);
  for (let o = 4; o + 12 <= d.byteLength; o += 12) { const c = readClip(d, o); clips.set(cspot(c), c); }
  if (d.getUint8(1) & 2 && !plShown.done && isOpen("Playlist")) plShown(); else plDraw();
}
function plApply(ops) {
  for (const {add, c} of ops) {
    if (add) clips.set(cspot(c), c);
    else { clips.delete(cspot(c)); plSel.delete(cspot(c)); }
  }
}
function plOnEdit(d) {                         // another page's edit
  const ops = [];
  for (let o = 2; o + 13 <= d.byteLength; o += 13) ops.push({add: d.getUint8(o), c: readClip(d, o + 1)});
  plApply(ops);
  plDraw();
}
function plOnMute(d) { trackMute = d.getUint16(1, true); plDraw(); }

// ---- sending, and undo ----
function plSend(ops) {                         // in messages of at most 100 changes (1.3 KB)
  for (let i = 0; i < ops.length; i += 100) {
    const part = ops.slice(i, i + 100);
    const d = new DataView(new ArrayBuffer(2 + 13 * part.length));
    d.setUint8(0, MSG.PL_EDIT); d.setUint8(1, 0);
    part.forEach((op, j) => { d.setUint8(2 + 13 * j, op.add ? 1 : 0); writeClip(d, 3 + 13 * j, op.c); });
    send(d.buffer);
  }
}
// Undo works as in the piano roll: a step holds, for every spot an edit touched, the clip before and after.
const plHistory = {undo: [], redo: []};
const sameClip = (a, b) => a === b || (a && b && ["start", "len", "offset", "track", "kind", "index", "flags"].every(k => (a[k] || 0) === (b[k] || 0)));
function plEdit(ops, record = true) {
  if (!ops.length) return;
  const before = new Map();
  for (const {c} of ops) { const s = cspot(c); if (!before.has(s)) before.set(s, clips.get(s) || null); }
  plApply(ops);
  plSend(ops);
  if (record) {
    const step = [...before].map(([s, b]) => [b, clips.get(s) || null]).filter(([b, a]) => !sameClip(b, a));
    if (step.length) { plHistory.undo.push(step); if (plHistory.undo.length > UNDO_STEPS) plHistory.undo.shift(); plHistory.redo.length = 0; }
  }
  plShowUndo();
  plDraw();
}
function plUndo(back = true) {
  const step = (back ? plHistory.undo : plHistory.redo).pop();
  if (!step) return;
  const ops = step.map(([b, a]) => { const want = back ? b : a; return want ? {add: 1, c: want} : {add: 0, c: back ? a : b}; });
  plEdit(ops, false);
  send(new Uint8Array([MSG.UNDONE, 0, back ? 1 : 0]).buffer);
  (back ? plHistory.redo : plHistory.undo).push(step);
  plSel.clear();
  for (const op of ops) if (op.add) plSel.add(cspot(op.c));
  plShowUndo();
}
function plShowUndo() { $("plUndo").disabled = !plHistory.undo.length; $("plRedo").disabled = !plHistory.redo.length; }
const clampClip = c => ({...c, start: Math.max(0, Math.round(c.start)), len: Math.max(1, Math.min(65535, Math.round(c.len))),
  track: Math.max(0, Math.min(TRACKS - 1, c.track))});
// Clips olds become news, as one edit; the new ones are selected. Refused (with a notice) if the
// playlist would overflow or a clip would end past bar 999.
function plReplace(olds, news, select = true) {
  news = news.map(clampClip);
  if (news.some(c => c.start + c.len > MAX_SONG)) { notice("A song ends at bar 999", true); return false; }
  const keep = new Set(news.map(cspot)), gone = olds.filter(c => !keep.has(cspot(c)));
  if (clips.size - gone.length + news.filter(c => !clips.has(cspot(c))).length > MAX_CLIPS) {
    notice(`The playlist holds at most ${MAX_CLIPS} clips`, true);
    return false;
  }
  plEdit(gone.map(c => ({add: 0, c})).concat(news.map(c => ({add: 1, c}))));
  if (select) { plSel.clear(); for (const c of news) plSel.add(cspot(c)); }
  plDraw();
  return true;
}
function setTrackMute(mask) {
  trackMute = mask;
  send(Uint8Array.of(MSG.PL_MUTE, mask & 255, mask >> 8));
  plDraw();
}

// ---- tool bar ----
const PL_SNAPS = [["Bar", BAR], ["Beat", TPQ], ["1/2 beat", 48], ["1/4 beat", 24], ["Off", 1]];
for (const [name, t] of PL_SNAPS) $("plSnap").add(new Option(name, t));
$("plSnap").value = plSnap;
$("plSnap").onchange = () => { plSnap = +$("plSnap").value; plDraw(); };
for (const b of $("plTools").children) b.onclick = () => {
  plTool = b.dataset.tool;
  for (const x of $("plTools").children) x.classList.toggle("sel", x === b);
};
$("plUndo").onclick = () => plUndo(true);
$("plRedo").onclick = () => plUndo(false);
$("plDelete").onclick = () => plDeleteSelected();
$("plClear").onclick = () => {
  if (clips.size && confirm(`Delete all ${clips.size} clips of the playlist?`)) plEdit([...clips.values()].map(c => ({add: 0, c})));
};
function plDeleteSelected() {
  plEdit([...plSel].map(s => clips.get(s)).filter(Boolean).map(c => ({add: 0, c})));
  plSel.clear();
  plDraw();
}

// ---- copy and paste (as in the piano roll: straight after what was copied, then on) ----
let plClip = null, plPasteAt = null;
const plChosen = () => [...plSel].map(s => clips.get(s)).filter(Boolean);
const plSpan = cs => Math.ceil(Math.max(...cs.map(c => c.start + c.len)) / BAR) * BAR;
function plCopy(cut = false) {
  const cs = plChosen();
  if (!cs.length) return notice("Select clips first (Ctrl + drag, or Ctrl + A)");
  const from = Math.floor(Math.min(...cs.map(c => c.start)) / BAR) * BAR;
  plClip = cs.map(c => ({...c, start: c.start - from}));
  plPasteAt = cut ? from : from + plSpan(plClip);
  if (cut) { plEdit(cs.map(c => ({add: 0, c}))); plSel.clear(); }
  notice(`${cut ? "Cut" : "Copied"} ${cs.length} clip${cs.length === 1 ? "" : "s"}`);
  plDraw();
}
function plPaste() {
  if (!plClip) return notice("Nothing copied yet");
  const at = plPasteAt ?? songStart;
  if (plReplace([], plClip.map(c => ({...c, start: c.start + at})))) {
    plPasteAt = at + plSpan(plClip);
    notice(`Pasted ${plClip.length} clip${plClip.length === 1 ? "" : "s"} at bar ${Math.floor(at / BAR) + 1}`);
  }
}
function plDuplicate() {
  const cs = plChosen();
  if (!cs.length) return notice("Select clips first (Ctrl + drag, or Ctrl + A)");
  const from = Math.floor(Math.min(...cs.map(c => c.start)) / BAR) * BAR;
  plReplace([], cs.map(c => ({...c, start: c.start + plSpan(cs) - from})));
}
