// roll_pointer.js: part of the piano roll, after roll_view.js (the page's scripts are joined in order: tools/build.py).
// ---- pointer ----
let drag = null;                               // what a press is doing (see onDown)
const pointers = new Map();                    // touch points, for two-finger scroll and zoom
let pinch = null, holdTimer = 0, previewKey = -1, previewCh = 0, lastAdded = null;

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
  previewKey = key; previewCh = CH;
  sendNoteOn(CH, key, 100);
}
function stopPreview() { if (previewKey >= 0) sendNoteOff(previewCh, previewKey); previewKey = -1; }

// Scrubbing (Alt + right-drag): the notes whose start the pointer passes play for their length (at
// most 0.4 s); the shown ones (the selected channel's, and the ghosts when they are shown).
const scrubOff = new Map();                    // "ch,key" -> the timer that lets it go
function scrubNote(n) {
  if (play.rec & 4) return;                    // not into a recording
  const k = n.ch + "," + n.key;
  if (scrubOff.has(k)) { clearTimeout(scrubOff.get(k)); sendNoteOff(n.ch, n.key); }
  sendNoteOn(n.ch, n.key, n.vel);
  const ms = Math.max(60, Math.min(400, n.len / TPQ * 60000 / bpm()));
  scrubOff.set(k, setTimeout(() => { scrubOff.delete(k); sendNoteOff(n.ch, n.key); }, ms));
}
function scrubSpan(a, b) {                     // a === b: the notes sounding at a; else those starting in (a, b]
  const lo = Math.min(a, b), hi = Math.max(a, b);
  for (const n of patterns[PAT].notes.values()) {
    if (n.ch !== CH && !ghosts || n.flags & 2) continue;   // muted notes stay quiet
    if (a === b ? n.start <= a && a < n.start + n.len : n.start > lo && n.start <= hi) scrubNote(n);
  }
}
function scrubTo(x) {
  const t = Math.max(0, Math.min(patterns[PAT].len, xTick(x)));
  scrubSpan(drag.tick, t);
  drag.tick = t;
  if (!play.on) startTick = pasteAt = Math.min(patterns[PAT].len - 1, snapTo(t, false));
  rollDraw();
}

// Alt + wheel on a note: velocity (or fine pitch with Ctrl), the selection's if the note is in it.
// The turns of one go (until the wheel rests 0.6 s) are one undo step.
let wheelStep = null;                          // {before: Map(spot -> note), timer}
function wheelNote(hit, dy, finePitch) {
  const d = -Math.sign(dy);
  if (!d) return;
  const notes = selected.has(spot(hit.n)) ? [...selected].map(s => patterns[PAT].notes.get(s)).filter(Boolean) : [hit.n];
  const what = finePitch ? "fine" : "vel";
  if (!wheelStep) wheelStep = {before: new Map()};
  for (const n of notes) if (!wheelStep.before.has(spot(n))) wheelStep.before.set(spot(n), n);
  edit(notes.map(n => ({add: 1, n: clampNote({...n, [what]: (n[what] || 0) + d * (finePitch ? 2 : 3)})})), false);
  if (lane !== what) { lane = what; $("lane").value = lane; }
  clearTimeout(wheelStep.timer);
  wheelStep.timer = setTimeout(endWheelStep, 600);
}
function endWheelStep() {
  const w = wheelStep;
  wheelStep = null;
  if (!w) return;
  clearTimeout(w.timer);
  const notes = patterns[PAT].notes, h = history[PAT];
  const step = [...w.before].map(([s, b]) => [b, notes.get(s) || null]).filter(([b, a]) => !sameNote(b, a));
  if (step.length) { h.undo.push(step); if (h.undo.length > UNDO_STEPS) h.undo.shift(); h.redo.length = 0; }
  showUndo();
}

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

// Paint (the Paint tool, or Shift + drag on empty space): one note (or chord) on every step the pointer
// passes, counted from where the drag began; going back over a step puts it at the new key.
function paintAt(x, y) {
  const step = Math.max(grid(), newLen), t = xTick(x), k = scaleKey(yKey(y));
  const i = Math.floor((t - drag.origin) / step), start = drag.origin + i * step;
  if (start < 0 || start > 65535 - 1 || k < 0 || k > 127) return;
  const had = drag.notes.get(i);
  if (had && had[0].key === k) return;
  drag.notes.set(i, chordAt(start, k, newLen));
  preview(k);
  drag.moved = true;
  drag.preview = {notes: [...drag.notes.values()].flat(), hides: new Set()};
  rollDraw();
}
// The notes a click at (start, key) places: the key, or the chord picked in Chord built on it.
const chordAt = (start, key, len) => [...new Set(chord.map(d => scaleKey(key + d)))].filter(k => k >= 0 && k <= 127)
  .map(k => ({start, len, ch: CH, key: k, vel: newVel, flags: slideMode ? 1 : 0, pan: 0, fine: 0}));
// Slice: cuts the selected channel's notes where the line from (x0, y0) to (x1, y1) crosses their row
// (a click: the note under it, at the pointer), at the grid (free: to the tick).
function sliceLine(x0, y0, x1, y1, free) {
  const ya = Math.min(y0, y1), yb = Math.max(y0, y1), olds = [], news = [];
  const ka = yKey(yb), kb = yKey(ya);
  for (const n of patterns[PAT].notes.values()) {
    if (n.ch !== CH || n.key < ka || n.key > kb) continue;
    const yc = Math.max(ya, Math.min(yb, keyY(n.key) + view.rowH / 2));
    const x = yb - ya < 1 ? (x0 + x1) / 2 : x0 + (x1 - x0) * (yc - y0) / (y1 - y0);
    const t = free || snap <= 1 ? Math.round(xTick(x)) : Math.round(xTick(x) / snap) * snap;
    if (t <= n.start || t >= n.start + n.len) continue;
    olds.push(n);
    news.push({...n, len: t - n.start}, {...n, start: t, len: n.start + n.len - t});
  }
  if (olds.length) replace(olds, news, false);
}

// Ghost notes: another channel's note under a point (the latest starting), if ghosts are shown.
function ghostUnder(x, y) {
  if (!ghosts) return null;
  const t = xTick(x), k = yKey(y);
  let best = null;
  for (const n of patterns[PAT].notes.values())
    if (n.ch !== CH && n.key === k && t >= n.start && t < n.start + n.len && (!best || n.start > best.start)) best = n;
  return best;
}
let lastRight = null;                          // {ch, at}: the last right press on a ghost, for a double right-click
// The Mute tool: the first note pressed decides (muted: unmute, else mute); every note passed gets the same.
function muteAt(x, y) {
  const hit = noteUnder(x, y);
  if (!hit) return;
  if (drag.on === null) drag.on = !(hit.n.flags & 2);
  const s = spot(hit.n);
  if (!drag.changed.has(s)) { drag.changed.set(s, {...hit.n, flags: drag.on ? hit.n.flags | 2 : hit.n.flags & ~2}); rollDraw(); }
}

function eraseAt(x, y) {
  const hit = noteUnder(x, y);
  if (hit) edit([{add: 0, n: hit.n}]);
}

canvas.addEventListener("contextmenu", e => e.preventDefault());
canvas.addEventListener("mousedown", e => { if (e.button === 1) e.preventDefault(); });   // no autoscroll on a middle press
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
  if (y < RULER_H) {                           // the ruler: a click puts the play marker there, a drag sets the loop region
    if (x < KEYS_W) return;
    if (e.button === 2) { sendLoop(); return; }
    drag = {kind: "ruler", x0: x, moved: false, region: null};
    return;
  }
  if (e.button === 2 && e.altKey && x >= KEYS_W && y < H - LANE_H) {   // Alt + right-drag: scrub
    drag = {kind: "scrub", tick: xTick(x)};
    scrubTo(x);
    return;
  }
  if (e.button === 1 && x < KEYS_W && y >= RULER_H && y < H - LANE_H) {   // middle-drag on the keys: vertical zoom
    drag = {kind: "vzoom", y0: y, rowH: view.rowH, key: view.top - (y - RULER_H) / view.rowH};
    return;
  }
  if (e.button === 1) return;
  if (y >= H - LANE_H) {                       // the lane: its name picks the next value to show; the rest sets values
    if (x < KEYS_W) { const k = Object.keys(LANES); lane = k[(k.indexOf(lane) + 1) % k.length]; $("lane").value = lane; rollDraw(); return; }
    drag = {kind: "lane", changed: new Map(), reset: e.button === 2, lastX: x};
    laneAt(x, x, y);
    return;
  }
  if (x < KEYS_W) { preview(yKey(y)); drag = {kind: "key"}; return; }
  const hit = noteUnder(x, y);
  if (e.button === 2 && !hit) {                // double right-click on a ghost note: go to its channel (FL)
    const g = ghostUnder(x, y), now = performance.now();
    if (g && lastRight && lastRight.ch === g.ch && now - lastRight.at < 450) { lastRight = null; selectChannel(g.ch); return; }
    lastRight = g ? {ch: g.ch, at: now} : null;
  }
  const mode = e.button === 2 ? "erase" : e.ctrlKey || e.metaKey ? "select" : tool;
  if (mode === "erase") { eraseAt(x, y); drag = {kind: "erase"}; return; }
  if (mode === "mute") { drag = {kind: "mute", changed: new Map(), on: null}; muteAt(x, y); return; }
  if (mode === "slice") { drag = {kind: "slice", x0: x, y0: y, x1: x, y1: y, moved: false}; return; }
  if (!hit && (mode === "paint" || mode === "draw" && e.shiftKey)) {
    selected.clear();
    const t = xTick(x);
    drag = {kind: "paint", notes: new Map(), origin: Math.max(0, snapTo(t, e.altKey)), moved: false};
    paintAt(x, y);
    return;
  }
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
    newLen = hit.n.len; newVel = hit.n.vel;    // new notes take the last touched note's length and velocity
  } else if (mode === "draw" || mode === "paint") {   // a new note (or chord), which the drag then moves
    const key = yKey(y);
    if (key < 0 || key > 127) return;
    notes = chordAt(Math.max(0, snapTo(xTick(x), e.altKey)), key, newLen);
    if (patterns[PAT].notes.size + notes.length > MAX_NOTES) return notice(`A pattern holds at most ${MAX_NOTES} notes`, true);
    selected.clear();
    edit(notes.map(n => ({add: 1, n})));
    if (notes.length > 1) for (const n of notes) selected.add(spot(n));
    added = {s: spot(notes[0]), at: performance.now()};
    lastAdded = added;
  } else return;
  const lead = hit ? hit.n : notes[0];
  preview(lead.key);
  const clone = !!hit && !hit.edge && e.shiftKey;   // Shift + drag on a note: copies, the originals stay
  drag = {kind: hit && hit.edge ? "stretch" : "move", notes, lead, x, y, grab: xTick(x) - lead.start, moved: false, added, clone};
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
      canvas.style.cursor = tool === "slice" ? "crosshair" : tool === "mute" ? (hit ? "pointer" : "default") : hit ? (hit.edge ? "ew-resize" : e.shiftKey ? "copy" : "move") : "crosshair";
    } else canvas.style.cursor = "default";
    return;
  }
  if (drag.kind === "ruler") {
    if (Math.abs(x - drag.x0) > 4) drag.moved = true;
    if (drag.moved) {
      const g = snap > 1 ? snap : 1, len = patterns[PAT].len;
      const a = Math.max(0, Math.min(len - g, Math.floor(xTick(Math.min(drag.x0, x)) / g) * g));
      drag.region = [a, Math.min(len, Math.max(a + g, Math.ceil(xTick(Math.max(drag.x0, x)) / g) * g))];
      rollDraw();
    }
    return;
  }
  if (drag.kind === "scrub") { scrubTo(x); return; }
  if (drag.kind === "vzoom") {
    view.rowH = Math.round(Math.max(6, Math.min(40, drag.rowH * Math.exp((drag.y0 - y) / 120))));
    view.top = Math.round(drag.key + (drag.y0 - RULER_H) / view.rowH);
    rollDraw();
    return;
  }
  if (drag.kind === "key") { const k = yKey(y); if (k !== previewKey && k >= 0 && k <= 127) preview(k); return; }
  if (drag.kind === "erase") { eraseAt(x, y); return; }
  if (drag.kind === "mute") { muteAt(x, y); return; }
  if (drag.kind === "paint") { paintAt(x, y); return; }
  if (drag.kind === "slice") {
    Object.assign(drag, {x1: x, y1: y});
    if (Math.abs(x - drag.x0) + Math.abs(y - drag.y0) > 3) drag.moved = true;
    rollDraw();
    return;
  }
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
    let dt = start - drag.lead.start, dk = scaleKey(yKey(y)) - drag.lead.key;   // with Lock, the grabbed note lands on the scale
    const minStart = Math.min(...drag.notes.map(n => n.start)), minKey = Math.min(...drag.notes.map(n => n.key)), maxKey = Math.max(...drag.notes.map(n => n.key));
    dt = Math.max(dt, -minStart);
    dk = Math.max(-minKey, Math.min(127 - maxKey, dk));
    notes = drag.notes.map(n => ({...n, start: Math.min(65535, n.start + dt), key: n.key + dk}));
    if (notes[drag.notes.indexOf(drag.lead)].key !== previewKey) preview(notes[drag.notes.indexOf(drag.lead)].key);
  }
  drag.preview = {notes, hides: drag.clone ? new Set() : new Set(drag.notes.map(spot))};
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
  if (d.kind === "box" || d.kind === "scrub" || d.kind === "vzoom") { rollDraw(); return; }
  if (d.kind === "ruler") {
    if (d.moved && d.region) sendLoop(d.region[0], d.region[1]);
    else {                                     // a click: where Play starts; while playing, jump there
      startTick = pasteAt = Math.max(0, Math.min(patterns[PAT].len - 1, Math.floor(xTick(d.x0) / TPQ) * TPQ));
      if (play.on) transport(1, PAT, startTick);
    }
    rollDraw();
    return;
  }
  if (d.kind === "lane") {                     // an add on a note's spot replaces it
    edit([...d.changed.values()].filter(n => n[lane] !== patterns[PAT].notes.get(spot(n))?.[lane]).map(n => ({add: 1, n})));
    rollDraw();
    return;
  }
  if (d.kind === "mute") {                     // one edit, one undo step
    if (d.changed.size) edit([...d.changed.values()].map(n => ({add: 1, n})));
    rollDraw();
    return;
  }
  if (d.kind === "paint") {                    // one edit, one undo step
    if (d.preview) replace([], d.preview.notes, false);
    rollDraw();
    return;
  }
  if (d.kind === "slice") {
    if (d.moved) sliceLine(d.x0, d.y0, d.x1, d.y1, e.altKey);
    else { const hit = noteUnder(d.x0, d.y0); if (hit) sliceLine(d.x0, keyY(hit.n.key) + view.rowH / 2, d.x0, keyY(hit.n.key) + view.rowH / 2, e.altKey); }
    rollDraw();
    return;
  }
  if (d.kind === "move" && d.clone) {          // the copies, selected; the originals stay
    if (d.moved && d.preview) {
      const orig = new Set(d.notes.map(spot));
      const copies = d.preview.notes.filter(n => !orig.has(spot(n)));
      if (copies.length) replace([], copies);
    }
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
  if (e.altKey && !e.shiftKey) {               // Alt + wheel on a note: its velocity (Ctrl: fine pitch)
    const hit = noteUnder(x, e.clientY - r.top);
    if (hit) { wheelNote(hit, dy, e.ctrlKey || e.metaKey); return; }
    const y = e.clientY - r.top, k = view.top - (y - RULER_H) / view.rowH;   // elsewhere: vertical zoom round the key under the pointer
    const h = Math.round(view.rowH * Math.pow(1.0015, -dy));
    view.rowH = Math.max(6, Math.min(40, h !== view.rowH ? h : view.rowH - Math.sign(dy)));   // a small turn still moves it
    view.top = Math.round(k + (y - RULER_H) / view.rowH);
    rollDraw();
    return;
  }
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

// Double-click a note: its properties box (not the note the first click of the double-click added).
canvas.addEventListener("dblclick", e => {
  const r = canvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  if (y < RULER_H || y >= H - LANE_H || x < KEYS_W) return;
  const hit = noteUnder(x, y);
  if (!hit || lastAdded && lastAdded.s === spot(hit.n) && performance.now() - lastAdded.at < 800) return;
  openNoteBox(hit.n);
});

// Keys (on the Piano roll tab): B the Paint tool, C the Slice tool (again: back to Draw), Alt + M mute the selection (Alt + Shift + M unmute; no
// selection: the channel's notes; FL's Mute tool key T plays a note here, so the Mute tool is the button), Ctrl + Z undo, Ctrl + Y or Ctrl + Shift + Z redo, Ctrl + C copy,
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
  else if (e.altKey && !ctrl && e.code === "KeyM") { e.preventDefault(); setMuted(chosen(), !e.shiftKey); }   // Alt + M mute, Alt + Shift + M unmute (FL)
  else if (!ctrl && !e.altKey && (k === "b" || k === "c")) { const t = k === "b" ? "paint" : "slice"; setTool(tool === t ? "draw" : t); }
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
