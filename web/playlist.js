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
const TRACKS = 16, MAX_CLIPS = 512, MAX_SONG = 999 * BAR;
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
  plDraw();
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

// ---- view ----
const plCanvas = $("plCanvas"), pctx = plCanvas.getContext("2d");
const HEAD_W = 74;
const pv = {x: 0, ppt: 0.08, top: 0, rowH: 40};   // first tick shown, pixels per tick, first track, row height
let PW = 0, PH = 0;
function plFit() {
  const box = $("plWrap").getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
  PW = Math.max(100, Math.floor(box.width)); PH = Math.max(100, Math.floor(box.height));
  plCanvas.width = PW * dpr; plCanvas.height = PH * dpr;
  plCanvas.style.width = PW + "px"; plCanvas.style.height = PH + "px";
  pctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  pv.rowH = Math.max(matchMedia("(pointer: coarse)").matches ? 44 : 30, Math.min(56, Math.floor((PH - RULER_H) / 8)));
}
function plShown() {
  plFit();
  if (!plShown.done) { plShown.done = true; pv.ppt = Math.max(0.01, (PW - HEAD_W) / Math.max(16 * BAR, songEnd() + 2 * BAR)); }
  plDraw();
}
addEventListener("resize", () => { if (tab === "Playlist") { plFit(); plDraw(); } });
const pTickX = t => HEAD_W + (t - pv.x) * pv.ppt;
const pXTick = x => pv.x + (x - HEAD_W) / pv.ppt;
const trackY = t => RULER_H + (t - pv.top) * pv.rowH;
const yTrack = y => pv.top + Math.floor((y - RULER_H) / pv.rowH);
function plClamp() {
  pv.ppt = Math.max(0.004, Math.min(2, pv.ppt));
  pv.x = Math.max(0, Math.min(pv.x, MAX_SONG - (PW - HEAD_W) / pv.ppt / 2));
  const rows = Math.floor((PH - RULER_H) / pv.rowH);
  pv.top = Math.max(0, Math.min(pv.top, TRACKS - rows));
}
let plQueued = false;
function plDraw() {
  if (tab !== "Playlist" || plQueued) return;
  plQueued = true;
  requestAnimationFrame(() => { plQueued = false; plPaint(); });
}
let plAnimating = false;
function plAnimate() {
  if (plAnimating) return;
  plAnimating = true;
  const step = () => {
    if (!play.on || tab !== "Playlist") { plAnimating = false; plDraw(); return; }
    plPaint();
    requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}
const patHue = p => (p * 137) % 360;

function plPaint() {
  plClamp();
  const g = pctx, accent = css("--accent");
  g.fillStyle = "#101216"; g.fillRect(0, 0, PW, PH);
  const t0 = pv.top, t1 = Math.min(TRACKS - 1, pv.top + Math.ceil((PH - RULER_H) / pv.rowH));
  for (let t = t0; t <= t1; t++) {
    const y = trackY(t);
    g.fillStyle = trackMute >> t & 1 ? "#0c0d10" : t % 2 ? "#17191e" : "#1b1e24";
    g.fillRect(HEAD_W, y, PW - HEAD_W, pv.rowH);
  }
  // Past the song's end, then the grid: beats when there is room, bars.
  const end = songEnd(), endX = pTickX(end);
  if (endX < PW) { g.fillStyle = "rgba(0,0,0,.3)"; g.fillRect(Math.max(HEAD_W, endX), RULER_H, PW, PH); }
  const right = pXTick(PW);
  const step = TPQ * pv.ppt >= 8 ? TPQ : BAR * pv.ppt >= 6 ? BAR : 4 * BAR;
  for (let t = Math.floor(pv.x / step) * step; t <= right; t += step) {
    const x = Math.round(pTickX(t)) + 0.5;
    if (x < HEAD_W) continue;
    g.fillStyle = t % (4 * BAR) === 0 ? "#3a3f49" : t % BAR === 0 ? "#2c3038" : "#20232a";
    g.fillRect(x, RULER_H, 1, PH - RULER_H);
  }
  // Clips (a moving or stretching drag shows where they would go).
  const shown = pdrag && pdrag.moved ? pdrag.preview : null;
  for (const c of clips.values()) {
    if (shown && shown.hides.has(cspot(c))) continue;
    drawClip(c, plSel.has(cspot(c)));
  }
  if (shown) for (const c of shown.clips) drawClip(c, true);
  if (pdrag && pdrag.box) {
    const b = pdrag.box;
    g.strokeStyle = "#fff"; g.setLineDash([4, 3]);
    g.strokeRect(Math.min(b.x0, b.x1) + 0.5, Math.min(b.y0, b.y1) + 0.5, Math.abs(b.x1 - b.x0), Math.abs(b.y1 - b.y0));
    g.setLineDash([]);
  }
  // Ruler: bar numbers, where Song play starts, the song's end.
  g.fillStyle = "#1d2026"; g.fillRect(0, 0, PW, RULER_H);
  g.fillStyle = "#8b8f98"; g.font = "11px system-ui, sans-serif"; g.textBaseline = "middle";
  const every = BAR * pv.ppt < 28 ? Math.ceil(28 / (BAR * pv.ppt) / 4) * 4 : 1;
  for (let b = Math.floor(pv.x / BAR); b * BAR <= right; b++) {
    const x = pTickX(b * BAR);
    if (x < HEAD_W - 1) continue;
    g.fillRect(x, RULER_H - 6, 1, 6);
    if (b % every === 0) g.fillText(String(b + 1), x + 3, RULER_H / 2);
  }
  if (endX >= HEAD_W && endX <= PW) { g.fillStyle = "#8b8f98"; g.fillRect(endX - 1, 0, 2, RULER_H); }
  const sx = pTickX(songStart);
  if (sx >= HEAD_W) { g.fillStyle = accent; g.beginPath(); g.moveTo(sx - 5, 0); g.lineTo(sx + 5, 0); g.lineTo(sx, 8); g.fill(); }
  // Track names (a click mutes).
  for (let t = t0; t <= t1; t++) {
    const y = trackY(t), muted = trackMute >> t & 1;
    g.fillStyle = "#1d2026"; g.fillRect(0, y, HEAD_W - 1, pv.rowH - 1);
    g.fillStyle = muted ? "#555" : "#4cb36a";
    g.beginPath(); g.arc(11, y + pv.rowH / 2, 4, 0, 7); g.fill();
    g.fillStyle = muted ? "#666" : "#c9ccd2";
    g.fillText("Track " + (t + 1), 21, y + pv.rowH / 2);
  }
  g.fillStyle = "#1d2026"; g.fillRect(0, 0, HEAD_W, RULER_H);
  // Playhead (Song mode).
  if (play.on && play.song) {
    const x = Math.round(pTickX(playTick())) + 0.5;
    if (x >= HEAD_W) { g.fillStyle = "#fff"; g.fillRect(x, 0, 1, PH); }
  }
  $("plInfo").textContent = `${clips.size} clips · ${end / BAR} bars` + (plSel.size ? ` · ${plSel.size} selected` : "");
}
// A clip: its pattern's colour, its name, and the pattern's notes drawn small (repeating).
function drawClip(c, sel) {
  const g = pctx, x = pTickX(c.start), y = trackY(c.track), w = Math.max(3, c.len * pv.ppt - 1), h = pv.rowH - 2;
  if (x > PW || x + w < HEAD_W || y > PH || y + h < RULER_H) return;
  const hue = patHue(c.index), muted = c.flags & 1 || trackMute >> c.track & 1;
  g.save();
  g.beginPath(); g.rect(Math.max(x, HEAD_W), y + 1, Math.min(w, PW) - Math.max(0, HEAD_W - x), h); g.clip();
  g.globalAlpha = muted ? 0.35 : 1;
  g.fillStyle = `hsl(${hue} 35% 24%)`; g.fillRect(x, y + 1, w, h);
  g.fillStyle = `hsl(${hue} 45% 38%)`; g.fillRect(x, y + 1, w, 13);
  const pat = patterns[c.index];
  if (pat && pat.notes.size && h > 20) {
    let lo = 127, hi = 0;
    for (const n of pat.notes.values()) { lo = Math.min(lo, n.key); hi = Math.max(hi, n.key); }
    const top = y + 16, room = h - 18, kh = Math.max(1, Math.min(3, room / (hi - lo + 1)));
    g.fillStyle = `hsl(${hue} 70% 72%)`;
    const L = pat.len;
    for (let base = c.start - c.offset; base < c.start + c.len; base += L) {
      if (base + L <= c.start) continue;
      for (const n of pat.notes.values()) {
        const t = base + n.start;
        if (t < c.start || t >= c.start + c.len || n.flags & 1) continue;
        const nx = pTickX(t), nw = Math.max(1, Math.min(n.len, c.start + c.len - t, base + L - t) * pv.ppt);
        if (nx > PW) break;
        g.fillRect(nx, top + (hi - n.key) / Math.max(1, hi - lo) * (room - kh), nw, kh);
      }
    }
    // The pattern starts again here.
    g.fillStyle = "rgba(0,0,0,.35)";
    for (let t = c.start - c.offset + L; t < c.start + c.len; t += L) if (t > c.start) g.fillRect(pTickX(t), y + 14, 1, h - 13);
  }
  g.globalAlpha = 1;
  g.fillStyle = "#fff"; g.font = "11px system-ui, sans-serif"; g.textBaseline = "middle";
  g.fillText("Pattern " + (c.index + 1) + (c.flags & 1 ? " (muted)" : ""), Math.max(x, HEAD_W) + 4, y + 8);
  g.restore();
  g.strokeStyle = sel ? "#fff" : `hsl(${hue} 45% 50%)`;
  g.strokeRect(x + 0.5, y + 1.5, w - 1, h - 1);
}

// ---- pointer ----
let pdrag = null;
const ppointers = new Map();
let ppinch = null, pholdTimer = 0, lastTap = {t: 0, spot: ""};
function clipUnder(x, y) {                     // the clip under a point, and which end it is near
  const t = pXTick(x), tr = yTrack(y);
  let best = null;
  for (const c of clips.values()) {
    if (c.track !== tr || t < c.start || t >= c.start + c.len) continue;
    if (!best || c.start > best.start) best = c;
  }
  if (!best) return null;
  const x0 = pTickX(best.start), x1 = pTickX(best.start + best.len), grab = Math.min(10, (x1 - x0) / 4);
  return {c: best, edge: x >= x1 - grab ? "right" : x <= x0 + grab ? "left" : null};
}
const pSnapTo = (t, free) => free || plSnap <= 1 ? Math.round(t) : Math.round(t / plSnap) * plSnap;
function openClip(c) {
  showPattern(c.index);
  transport(2, c.index);
  selectTab("Roll");
}

plCanvas.addEventListener("contextmenu", e => e.preventDefault());
plCanvas.addEventListener("dblclick", e => {
  const r = plCanvas.getBoundingClientRect(), hit = clipUnder(e.clientX - r.left, e.clientY - r.top);
  if (hit) openClip(hit.c);
});
plCanvas.addEventListener("pointerdown", e => {
  plCanvas.setPointerCapture(e.pointerId);
  const r = plCanvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  if (e.pointerType === "touch") {
    ppointers.set(e.pointerId, {x, y});
    if (ppointers.size === 2) {
      clearTimeout(pholdTimer);
      pdrag = null;
      const [a, b] = [...ppointers.values()];
      ppinch = {dist: Math.abs(a.x - b.x) + 1, cy: (a.y + b.y) / 2, ppt: pv.ppt, top: pv.top, tick: pXTick((a.x + b.x) / 2)};
      plDraw();
      return;
    }
    if (ppointers.size > 2) return;
  }
  if (y < RULER_H) {                           // the ruler: where Song play starts; while playing, jump there
    songStart = Math.max(0, Math.floor(pXTick(x) / BAR) * BAR);
    plPasteAt = songStart;
    if (play.on && songMode) playSong(songStart);
    plDraw();
    return;
  }
  const tr = yTrack(y);
  if (tr < 0 || tr >= TRACKS) return;
  if (x < HEAD_W) { setTrackMute(trackMute ^ (1 << tr)); return; }
  const hit = clipUnder(x, y);
  const mode = e.button === 2 ? "erase" : e.ctrlKey || e.metaKey ? "select" : plTool;
  if (mode === "erase") { if (hit) plEdit([{add: 0, c: hit.c}]); pdrag = {kind: "erase"}; return; }
  if (e.pointerType === "touch" && hit) {
    // A double tap opens the clip; holding still deletes it.
    const now = performance.now();
    if (now - lastTap.t < 350 && lastTap.spot === cspot(hit.c)) { lastTap.t = 0; openClip(hit.c); return; }
    lastTap = {t: now, spot: cspot(hit.c)};
    pholdTimer = setTimeout(() => { if (pdrag && !pdrag.moved) { plEdit([{add: 0, c: hit.c}]); pdrag = null; } }, 500);
  }
  if (mode === "select" && !hit) {
    if (!e.shiftKey) plSel.clear();
    pdrag = {kind: "box", box: {x0: x, y0: y, x1: x, y1: y}};
    plDraw();
    return;
  }
  if (mode === "select" && hit && (e.ctrlKey || e.metaKey) && !hit.edge) {
    const s = cspot(hit.c);
    if (plSel.has(s)) plSel.delete(s); else plSel.add(s);
    plDraw();
    return;
  }
  let cs;
  if (hit) {
    cs = plSel.has(cspot(hit.c)) ? plChosen() : [hit.c];
    if (!plSel.has(cspot(hit.c))) plSel.clear();
    if (hit.c.index !== PAT) { patPickedAt = performance.now(); showPattern(hit.c.index); transport(2, PAT); }
  } else if (mode === "draw") {                // a new clip of the picked pattern, which the drag then moves
    const c = {start: Math.max(0, Math.floor(pXTick(x) / Math.max(1, plSnap)) * Math.max(1, plSnap)), len: patterns[PAT].len,
               offset: 0, track: tr, kind: 0, index: PAT, flags: 0};
    plSel.clear();
    if (!plReplace([], [c], false)) return;
    cs = [c];
  } else return;
  const lead = hit ? hit.c : cs[0];
  pdrag = {kind: hit && hit.edge ? hit.edge : "move", clips: cs, lead, x, y, grab: pXTick(x) - lead.start, moved: false};
});

plCanvas.addEventListener("pointermove", e => {
  const r = plCanvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  if (ppointers.has(e.pointerId)) ppointers.set(e.pointerId, {x, y});
  if (ppinch && ppointers.size >= 2) {
    const [a, b] = [...ppointers.values()];
    pv.ppt = ppinch.ppt * (Math.abs(a.x - b.x) + 1) / ppinch.dist;
    pv.x = ppinch.tick - ((a.x + b.x) / 2 - HEAD_W) / pv.ppt;
    pv.top = ppinch.top - Math.round(((a.y + b.y) / 2 - ppinch.cy) / pv.rowH);
    plDraw();
    return;
  }
  if (!pdrag) {
    if (e.pointerType !== "mouse") return;
    if (y >= RULER_H && x >= HEAD_W) {
      const hit = clipUnder(x, y);
      plCanvas.style.cursor = hit ? (hit.edge ? "ew-resize" : "move") : "crosshair";
    } else plCanvas.style.cursor = x < HEAD_W && y >= RULER_H ? "pointer" : "default";
    return;
  }
  if (pdrag.kind === "erase") { const hit = clipUnder(x, y); if (hit) plEdit([{add: 0, c: hit.c}]); return; }
  if (pdrag.kind === "box") {
    Object.assign(pdrag.box, {x1: x, y1: y});
    const b = pdrag.box, ta = pXTick(Math.min(b.x0, b.x1)), tb = pXTick(Math.max(b.x0, b.x1));
    const ra = yTrack(Math.min(b.y0, b.y1)), rb = yTrack(Math.max(b.y0, b.y1));
    if (!pdrag.base) pdrag.base = new Set(plSel);
    plSel.clear();
    for (const s of pdrag.base) plSel.add(s);
    for (const c of clips.values()) if (c.track >= ra && c.track <= rb && c.start < tb && c.start + c.len > ta) plSel.add(cspot(c));
    plDraw();
    return;
  }
  if (Math.abs(x - pdrag.x) + Math.abs(y - pdrag.y) > 3) { pdrag.moved = true; clearTimeout(pholdTimer); }
  if (!pdrag.moved) return;
  const lead = pdrag.lead, free = e.altKey;
  let out;
  if (pdrag.kind === "right") {                // the end follows the pointer; the others change by as much
    const end = Math.max(lead.start + 1, pSnapTo(pXTick(x), free));
    const d = end - (lead.start + lead.len);
    out = pdrag.clips.map(c => ({...c, len: Math.max(1, Math.min(65535, c.len + d))}));
  } else if (pdrag.kind === "left") {          // the start follows the pointer, the end stays; the pattern slides under it
    const st = Math.min(lead.start + lead.len - 1, pSnapTo(pXTick(x), free));
    let d = st - lead.start;
    d = Math.max(d, -Math.min(...pdrag.clips.map(c => c.start)));
    d = Math.min(d, Math.min(...pdrag.clips.map(c => c.len - 1)));
    out = pdrag.clips.map(c => {
      const L = patterns[c.index].len;
      return {...c, start: c.start + d, len: c.len - d, offset: (((c.offset + d) % L) + L) % L};
    });
  } else {
    const st = Math.max(0, pSnapTo(pXTick(x) - pdrag.grab, free));
    let dt = st - lead.start, dk = yTrack(y) - lead.track;
    dt = Math.max(dt, -Math.min(...pdrag.clips.map(c => c.start)));
    dk = Math.max(-Math.min(...pdrag.clips.map(c => c.track)), Math.min(TRACKS - 1 - Math.max(...pdrag.clips.map(c => c.track)), dk));
    out = pdrag.clips.map(c => ({...c, start: c.start + dt, track: c.track + dk}));
  }
  pdrag.preview = {clips: out, hides: new Set(pdrag.clips.map(cspot))};
  plDraw();
});

function plUp(e) {
  ppointers.delete(e.pointerId);
  clearTimeout(pholdTimer);
  if (ppinch) { if (ppointers.size < 2) ppinch = null; return; }
  const d = pdrag;
  pdrag = null;
  if (!d) return;
  if (d.moved && d.preview) plReplace(d.clips, d.preview.clips, d.clips.length > 1 || plSel.size > 0);
  plDraw();
}
plCanvas.addEventListener("pointerup", plUp);
plCanvas.addEventListener("pointercancel", plUp);
plCanvas.addEventListener("wheel", e => {
  e.preventDefault();
  const r = plCanvas.getBoundingClientRect(), x = e.clientX - r.left;
  const dy = e.deltaMode === 1 ? e.deltaY * 16 : e.deltaY;
  if (e.ctrlKey || e.metaKey) {
    const t = pXTick(x);
    pv.ppt = Math.max(0.004, Math.min(2, pv.ppt * Math.pow(1.0015, -dy)));
    pv.x = t - (x - HEAD_W) / pv.ppt;
  } else if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) {
    pv.x += (e.shiftKey ? dy : e.deltaX) / pv.ppt;
  } else {
    pv.top += Math.sign(dy);
  }
  plDraw();
}, {passive: false});

// Keys (on the Playlist tab): Ctrl + Z undo, Ctrl + Y or Ctrl + Shift + Z redo, Ctrl + C copy, Ctrl + X
// cut, Ctrl + V paste (straight after what was copied, or where the ruler was clicked), Ctrl + B
// duplicate, Ctrl + A select all, Delete, Escape; arrow keys move the selection a snap step (a bar
// with Shift) or a track.
addEventListener("keydown", e => {
  if (tab !== "Playlist" || e.target.tagName === "INPUT") return;
  const ctrl = e.ctrlKey || e.metaKey, k = e.key.toLowerCase();
  if (ctrl && (k === "z" || k === "y")) { e.preventDefault(); plUndo(k === "z" && !e.shiftKey); }
  else if (ctrl && k === "c") { e.preventDefault(); plCopy(); }
  else if (ctrl && k === "x") { e.preventDefault(); plCopy(true); }
  else if (ctrl && k === "v") { e.preventDefault(); plPaste(); }
  else if (ctrl && k === "b") { e.preventDefault(); plDuplicate(); }
  else if (ctrl && k === "a") { e.preventDefault(); plSel.clear(); for (const c of clips.values()) plSel.add(cspot(c)); plDraw(); }
  else if (e.key === "Delete" || e.key === "Backspace") { e.preventDefault(); plDeleteSelected(); }
  else if (e.key === "Escape") { plSel.clear(); plDraw(); }
  else if (!ctrl && e.target.tagName !== "SELECT" && plSel.size && k.startsWith("arrow")) {
    e.preventDefault();
    const cs = plChosen();
    const step = e.shiftKey ? BAR : Math.max(TPQ, plSnap);
    let dt = {arrowleft: -step, arrowright: step}[k] || 0, dk = {arrowup: -1, arrowdown: 1}[k] || 0;
    dt = Math.max(dt, -Math.min(...cs.map(c => c.start)));
    dk = Math.max(-Math.min(...cs.map(c => c.track)), Math.min(TRACKS - 1 - Math.max(...cs.map(c => c.track)), dk));
    if (dt || dk) plReplace(cs, cs.map(c => ({...c, start: c.start + dt, track: c.track + dk})));
  }
});
