// playlist_view.js: part of the playlist, after playlist.js (the page's scripts are joined in order: tools/build.py).
// ---- view ----
const plCanvas = $("plCanvas"), pctx = plCanvas.getContext("2d");
const HEAD_W = 96;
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
  autoFit();
  if (!plShown.done) { plShown.done = true; pv.ppt = Math.max(0.01, (PW - HEAD_W) / Math.max(16 * BAR, songEnd() + 2 * BAR)); }
  plDraw();
}
new ResizeObserver(() => { if (isOpen("Playlist")) { plFit(); plDraw(); } }).observe($("plWrap"));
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
  if (!isOpen("Playlist") || plQueued) return;
  plQueued = true;
  requestAnimationFrame(() => { plQueued = false; plPaint(); });
}
let plAnimating = false;
function plAnimate() {
  if (plAnimating) return;
  plAnimating = true;
  const step = () => {
    if (!play.on || !isOpen("Playlist")) { plAnimating = false; plDraw(); return; }
    plPaint();
    requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}
const patHue = p => (p * 137) % 360;

function plPaint() {
  plClamp();
  const g = pctx, accent = css("--accent");
  g.fillStyle = ink.bg; g.fillRect(0, 0, PW, PH);
  const t0 = pv.top, t1 = Math.min(TRACKS - 1, pv.top + Math.ceil((PH - RULER_H) / pv.rowH));
  for (let t = t0; t <= t1; t++) {
    const y = trackY(t);
    g.fillStyle = trackMute >> t & 1 ? ink.trackOff : t % 2 ? ink.trackOdd : ink.row;
    g.fillRect(HEAD_W, y, PW - HEAD_W, pv.rowH);
  }
  // Past the song's end, then the grid: beats when there is room, bars.
  const end = songEnd(), endX = pTickX(end);
  if (endX < PW) { g.fillStyle = ink.plPast; g.fillRect(Math.max(HEAD_W, endX), RULER_H, PW, PH); }
  const right = pXTick(PW);
  const step = BEAT * pv.ppt >= 8 ? BEAT : BAR * pv.ppt >= 6 ? BAR : 4 * BAR;
  for (let t = Math.floor(pv.x / step) * step; t <= right; t += step) {
    const x = Math.round(pTickX(t)) + 0.5;
    if (x < HEAD_W) continue;
    g.fillStyle = t % (4 * BAR) === 0 ? ink.bar : t % BAR === 0 ? ink.bar2 : ink.line;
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
    g.strokeStyle = ink.mark; g.setLineDash([4, 3]);
    g.strokeRect(Math.min(b.x0, b.x1) + 0.5, Math.min(b.y0, b.y1) + 0.5, Math.abs(b.x1 - b.x0), Math.abs(b.y1 - b.y0));
    g.setLineDash([]);
  }
  // Ruler: bar numbers, where Song play starts, the song's end.
  g.fillStyle = ink.head; g.fillRect(0, 0, PW, RULER_H);
  g.fillStyle = ink.dim; g.font = "11px " + ink.font; g.textBaseline = "middle";
  const every = BAR * pv.ppt < 28 ? Math.ceil(28 / (BAR * pv.ppt) / 4) * 4 : 1;
  for (let b = Math.floor(pv.x / BAR); b * BAR <= right; b++) {
    const x = pTickX(b * BAR);
    if (x < HEAD_W - 1) continue;
    g.fillRect(x, RULER_H - 6, 1, 6);
    if (b % every === 0) g.fillText(String(b + 1), x + 3, RULER_H / 2);
  }
  if (endX >= HEAD_W && endX <= PW) { g.fillStyle = ink.dim; g.fillRect(endX - 1, 0, 2, RULER_H); }
  const sx = pTickX(songStart);
  if (sx >= HEAD_W) { g.fillStyle = accent; g.beginPath(); g.moveTo(sx - 5, 0); g.lineTo(sx + 5, 0); g.lineTo(sx, 8); g.fill(); }
  // Track names (a click mutes).
  const names = trackNames();
  for (let t = t0; t <= t1; t++) {
    const y = trackY(t), muted = trackMute >> t & 1;
    g.fillStyle = ink.head; g.fillRect(0, y, HEAD_W - 1, pv.rowH - 1);
    g.fillStyle = muted ? ink.trackDotOff : ink.trackOn;
    g.beginPath(); g.arc(11, y + pv.rowH / 2, 4, 0, 7); g.fill();
    g.fillStyle = muted ? ink.trackTextOff : ink.trackText;
    g.fillText(names[t] || "Track " + (t + 1), 21, y + pv.rowH / 2, HEAD_W - 25);
  }
  g.fillStyle = ink.head; g.fillRect(0, 0, HEAD_W, RULER_H);
  // Playhead (Song mode).
  if (play.on && play.song) {
    const x = Math.round(pTickX(playTick())) + 0.5;
    if (x >= HEAD_W) { g.fillStyle = ink.mark; g.fillRect(x, 0, 1, PH); }
  }
  mapPaint(end);
  $("plInfo").textContent = `${clips.size} clips · ${end / BAR} bars` + (plSel.size ? ` · ${plSel.size} selected` : "");
}
// A track is called after the sound that has the most notes in its patterns, one of only automation after what it moves.
function trackNames() {
  const count = {}, moves = {};
  for (const c of clips.values()) {
    if (c.kind === 1) { moves[c.track] ??= PARAMS[autos[c.index].param].label; continue; }
    const per = count[c.track] ??= Array(CHANNELS).fill(0);
    for (const n of patterns[c.index].notes.values()) per[n.ch]++;
  }
  const names = moves;
  for (const t in count) { const most = Math.max(...count[t]); if (most) names[t] = soundName(count[t].indexOf(most)); }
  return names;
}
// The whole song, small, under the tracks, with a frame round what shows above. A click or drag goes there.
const plMap = $("plMap"), mctx = plMap.getContext("2d"), MAP_H = 30;
let mapPpt = 1;
function mapPaint(end) {
  const g = mctx, dpr = window.devicePixelRatio || 1, wide = Math.max(end, 16 * BAR), rows = Math.max(8, ...[...clips.values()].map(c => c.track + 1)), h = (MAP_H - 4) / rows;
  if (plMap.width !== Math.round(PW * dpr)) { plMap.width = Math.round(PW * dpr); plMap.height = MAP_H * dpr; plMap.style.width = PW + "px"; plMap.style.height = MAP_H + "px"; }
  mapPpt = PW / wide;
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.fillStyle = ink.bg; g.fillRect(0, 0, PW, MAP_H);
  for (const c of clips.values()) {
    g.fillStyle = ink.clipMap(c.kind === 1 ? 150 : patHue(c.index));
    g.fillRect(c.start * mapPpt, 2 + c.track * h, Math.max(1, c.len * mapPpt - 0.5), Math.max(1, h - 0.5));
  }
  if (play.on && play.song) { g.fillStyle = ink.mark; g.fillRect(playTick() * mapPpt, 0, 1, MAP_H); }
  const x = pv.x * mapPpt, w = Math.min(PW - x, (PW - HEAD_W) / pv.ppt * mapPpt);
  g.strokeStyle = css("--accent"); g.lineWidth = 1.5;
  g.strokeRect(x + 1, 1, Math.max(6, w - 2), MAP_H - 2);
}
const mapGo = e => { pv.x = (e.clientX - plMap.getBoundingClientRect().left) / mapPpt - (PW - HEAD_W) / pv.ppt / 2; plDraw(); };
plMap.addEventListener("pointerdown", e => { plMap.setPointerCapture(e.pointerId); mapGo(e); });
plMap.addEventListener("pointermove", e => { if (plMap.hasPointerCapture(e.pointerId)) mapGo(e); });

// A clip: its pattern's colour, its name, and the pattern's notes drawn small (repeating).
function drawClip(c, sel) {
  const g = pctx, x = pTickX(c.start), y = trackY(c.track), w = Math.max(3, c.len * pv.ppt - 1), h = pv.rowH - 2;
  if (x > PW || x + w < HEAD_W || y > PH || y + h < RULER_H) return;
  const hue = c.kind === 1 ? 150 : patHue(c.index), muted = c.flags & 1 || trackMute >> c.track & 1;
  g.save();
  g.beginPath(); g.rect(Math.max(x, HEAD_W), y + 1, Math.min(w, PW) - Math.max(0, HEAD_W - x), h); g.clip();
  g.globalAlpha = muted ? 0.35 : 1;
  let label = "Pattern " + (c.index + 1);
  if (c.kind === 1) label = drawAutoClip(g, c, x, y, w, h); else {
  g.fillStyle = ink.clip(hue); g.fillRect(x, y + 1, w, h);
  g.fillStyle = ink.clipHead(hue); g.fillRect(x, y + 1, w, 13);
  const pat = patterns[c.index];
  if (pat && pat.notes.size && h > 20) {
    let lo = 127, hi = 0;
    for (const n of pat.notes.values()) { lo = Math.min(lo, n.key); hi = Math.max(hi, n.key); }
    const top = y + 16, room = h - 18, kh = Math.max(1, Math.min(3, room / (hi - lo + 1)));
    g.fillStyle = ink.clipNotes(hue);
    const L = pat.len;
    for (let base = c.start - c.offset; base < c.start + c.len; base += L) {
      if (base + L <= c.start) continue;
      for (const n of pat.notes.values()) {
        const t = base + n.start;
        if (t < c.start || t >= c.start + c.len || n.flags & 3) continue;   // not slides, not muted notes
        const nx = pTickX(t), nw = Math.max(1, Math.min(n.len, c.start + c.len - t, base + L - t) * pv.ppt);
        if (nx > PW) break;
        g.fillRect(nx, top + (hi - n.key) / Math.max(1, hi - lo) * (room - kh), nw, kh);
      }
    }
    // The pattern starts again here.
    g.fillStyle = ink.again;
    for (let t = c.start - c.offset + L; t < c.start + c.len; t += L) if (t > c.start) g.fillRect(pTickX(t), y + 14, 1, h - 13);
  }
  }
  g.globalAlpha = 1;
  g.fillStyle = ink.mark; g.font = "11px " + ink.font; g.textBaseline = "middle";
  label += c.flags & 1 ? " (muted)" : "";
  if (ink.flat) {                              // the name on a full box, as dots show through the letters
    g.fillRect(Math.max(x, HEAD_W), y + 1, g.measureText(label).width + 9, 13);
    g.fillRect(x, y + 14, w, 1);
    g.fillStyle = ink.bg;
  }
  g.fillText(label, Math.max(x, HEAD_W) + 4, y + 8);
  g.restore();
  g.strokeStyle = sel ? ink.mark : ink.clipEdge(hue);
  const thick = ink.flat && sel ? 3 : 1;
  g.lineWidth = thick;
  g.strokeRect(x + thick / 2, y + 1 + thick / 2, w - thick, h - thick);
  g.lineWidth = 1;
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
  if (c.kind === 1) { autoOpen(c.index); return; }
  showPattern(c.index);
  transport(2, c.index);
  const per = Array(CHANNELS).fill(0);         // the pattern's own sound, if the picked one plays nothing in it
  for (const n of patterns[c.index].notes.values()) per[n.ch]++;
  if (!per[CH] && Math.max(...per)) selectChannel(per.indexOf(Math.max(...per)));
  rollShown.done = false;                      // shown from its start, its notes in the middle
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
    if (hit.c.kind === 1) { if (hit.c.index !== autoSel) autoOpen(hit.c.index); }
    else { brushAuto = false; if (hit.c.index !== PAT) { patPickedAt = performance.now(); showPattern(hit.c.index); transport(2, PAT); } }
  } else if (mode === "draw") {                // a new clip of the picked pattern, which the drag then moves
    const a = brushAuto && autoSel >= 0;       // the open automation, or the picked pattern
    const c = {start: Math.max(0, Math.floor(pXTick(x) / Math.max(1, plSnap)) * Math.max(1, plSnap)), len: a ? autos[autoSel].len : patterns[PAT].len,
               offset: 0, track: tr, kind: a ? 1 : 0, index: a ? autoSel : PAT, flags: 0};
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
      const L = c.kind === 1 ? autos[c.index].len : patterns[c.index].len;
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
    const step = e.shiftKey ? BAR : Math.max(BEAT, plSnap);
    let dt = {arrowleft: -step, arrowright: step}[k] || 0, dk = {arrowup: -1, arrowdown: 1}[k] || 0;
    dt = Math.max(dt, -Math.min(...cs.map(c => c.start)));
    dk = Math.max(-Math.min(...cs.map(c => c.track)), Math.min(TRACKS - 1 - Math.max(...cs.map(c => c.track)), dk));
    if (dt || dk) plReplace(cs, cs.map(c => ({...c, start: c.start + dt, track: c.track + dk})));
  }
});
