// roll_view.js: part of the piano roll, after roll_tools.js (the page's scripts are joined in order: tools/build.py).
// ---- view ----
const canvas = $("rollCanvas"), ctx = canvas.getContext("2d");
const KEYS_W = 46, RULER_H = 22;
const view = {x: 0, ppt: 0.5, top: 84, rowH: 14};   // first tick shown, pixels per tick, top key, row height
let LANE_H = 84;                               // the note lane at the bottom
let startTick = 0;                             // where Play starts (click the ruler)
let W = 0, H = 0;
const isBlack = k => [1, 3, 6, 8, 10].includes(k % 12);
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
new ResizeObserver(() => { if (isOpen("Roll")) { fit(); rollDraw(); } }).observe($("roll"));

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
  rackDraw();
  if (!isOpen("Roll") || drawQueued) return;
  drawQueued = true;
  requestAnimationFrame(() => { drawQueued = false; paint(); });
}
function playTick() {
  if (!play.on) return play.song ? songStart : startTick;
  const t = play.tick + (performance.now() - play.at) / 60000 * bpm() * TPQ;
  if (play.song) return t % (songEnd() || BAR);
  const [a, b] = loopOf(play.pattern);
  return t < b ? t : a + (t - b) % (b - a);
}
let animating = false;
function animate() {
  if (animating) return;
  animating = true;
  const step = () => {
    if (!play.on || !isOpen("Roll")) { animating = false; rollDraw(); return; }
    paint();
    requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}

function paint() {
  clampView();
  const pat = patterns[PAT], accent = css("--accent");
  ctx.fillStyle = ink.bg; ctx.fillRect(0, 0, W, H);
  const k0 = view.top, k1 = Math.max(0, view.top - Math.ceil((H - RULER_H) / view.rowH));
  // Rows: black keys darker, C rows marked.
  for (let k = k0; k >= k1; k--) {
    const y = keyY(k);
    ctx.fillStyle = scale ? (!inScale(k) ? ink.rowOut : (k - scaleRoot) % 12 === 0 ? ink.rowRoot : ink.rowIn) : isBlack(k) ? ink.rowBlack : ink.row;
    ctx.fillRect(KEYS_W, y, W - KEYS_W, view.rowH);
    if (k % 12 === 0) { ctx.fillStyle = ink.bar2; ctx.fillRect(KEYS_W, y + view.rowH - 1, W - KEYS_W, 1); }
  }
  // Past the pattern's end.
  const endX = tickX(pat.len);
  if (endX < W) { ctx.fillStyle = ink.past; ctx.fillRect(Math.max(KEYS_W, endX), RULER_H, W, H); }
  // Grid: the snap (when it is wide enough to see), beats, bars.
  const t0 = Math.max(0, Math.floor(view.x / TPQ) * TPQ), t1 = xTick(W);
  let fine = snap > 1 && snap * view.ppt >= 6 ? snap : BEAT * view.ppt >= 6 ? BEAT : BAR;
  if (BAR % fine) fine = BEAT * view.ppt >= 6 ? BEAT : BAR;   // a snap that does not fit the bar: its beats
  for (let t = Math.floor(t0 / fine) * fine; t <= t1; t += fine) {
    const x = Math.round(tickX(t)) + 0.5;
    if (x < KEYS_W) continue;
    ctx.fillStyle = t % BAR === 0 ? ink.bar : t % BEAT === 0 ? ink.beat : ink.line;
    ctx.fillRect(x, RULER_H, 1, H - RULER_H);
  }
  // Other channels' notes, faint (ghost notes), then the selected channel's.
  const mine = [];
  for (const n of pat.notes.values()) {
    if (n.ch !== CH) {
      if (!ghosts) continue;
      const x = tickX(n.start), y = keyY(n.key);
      if (x > W || x + n.len * view.ppt < KEYS_W || y > H || y < RULER_H - view.rowH) continue;
      ctx.fillStyle = n.flags & 2 ? ink.ghostMuted : ink.ghost || chColor(n.ch, 0.3);
      ctx.fillRect(x, y + 1, Math.max(2, n.len * view.ppt - 1), view.rowH - 2);
    } else mine.push(n);
  }
  const shown = drag && drag.moved ? drag.preview : null;
  const muting = drag && drag.kind === "mute" ? drag.changed : null;
  for (const n of mine) {
    if (shown && shown.hides.has(spot(n))) continue;
    drawNote(muting && muting.get(spot(n)) || n, selected.has(spot(n)), accent);
  }
  if (shown) for (const n of shown.notes) drawNote(n, true, accent);
  if (drag && drag.box) {
    const b = drag.box;
    ctx.strokeStyle = ink.mark; ctx.setLineDash([4, 3]);
    ctx.strokeRect(Math.min(b.x0, b.x1) + 0.5, Math.min(b.y0, b.y1) + 0.5, Math.abs(b.x1 - b.x0), Math.abs(b.y1 - b.y0));
    ctx.setLineDash([]);
  }
  if (drag && drag.kind === "slice" && drag.moved) {   // the slice line
    ctx.strokeStyle = ink.cut; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.moveTo(drag.x0, drag.y0); ctx.lineTo(drag.x1, drag.y1); ctx.stroke();
    ctx.lineWidth = 1;
  }
  // Ruler: bar numbers, and where Play starts.
  ctx.fillStyle = ink.head; ctx.fillRect(0, 0, W, RULER_H);
  ctx.fillStyle = ink.dim; ctx.font = "11px " + ink.font; ctx.textBaseline = "middle";
  const barStep = BAR * view.ppt < 28 ? Math.ceil(28 / (BAR * view.ppt)) : 1;
  for (let b = Math.floor(view.x / BAR); b * BAR <= t1; b++) {
    const x = tickX(b * BAR);
    if (x < KEYS_W - 1) continue;
    ctx.fillRect(x, RULER_H - 6, 1, 6);
    if (b % barStep === 0) ctx.fillText(String(b + 1), x + 3, RULER_H / 2);
  }
  // The loop region: a band on the ruler, and lines down the roll at its ends.
  const reg = drag && drag.kind === "ruler" && drag.moved ? drag.region : play.loop && play.loop.pat === PAT ? [play.loop.from, play.loop.to] : null;
  if (reg) {
    const ra = Math.max(KEYS_W, tickX(reg[0])), rb = Math.min(W, tickX(reg[1]));
    if (rb > ra) {
      ctx.fillStyle = ink.loop; ctx.fillRect(ra, 2, rb - ra, RULER_H - 4);
      ctx.fillStyle = ink.loopEdge;
      if (tickX(reg[0]) >= KEYS_W) ctx.fillRect(Math.round(ra), RULER_H, 1, H - RULER_H - LANE_H);
      if (tickX(reg[1]) <= W) ctx.fillRect(Math.round(rb) - 1, RULER_H, 1, H - RULER_H - LANE_H);
    }
  }
  // Scrubbing: a line where the pointer is.
  if (drag && drag.kind === "scrub") { ctx.fillStyle = ink.cut; ctx.fillRect(Math.round(tickX(drag.tick)), 0, 1, H - LANE_H); }
  const sx = tickX(startTick);
  if (sx >= KEYS_W) { ctx.fillStyle = accent; ctx.beginPath(); ctx.moveTo(sx - 5, 0); ctx.lineTo(sx + 5, 0); ctx.lineTo(sx, 8); ctx.fill(); }
  // Piano keys on the left (click one to hear it).
  ctx.fillStyle = ink.keyGap; ctx.fillRect(0, RULER_H, KEYS_W, H);
  for (let k = k0; k >= k1; k--) {
    const y = keyY(k);
    ctx.fillStyle = isBlack(k) ? ink.keyBlack : ink.keyWhite;
    ctx.fillRect(0, y, KEYS_W - 1, view.rowH - 1);
    if (k % 12 === 0 || view.rowH >= 16) {
      ctx.fillStyle = isBlack(k) ? ink.onBlack : ink.onWhite;
      ctx.fillText(keyName(k), 4, y + view.rowH / 2);
    }
  }
  ctx.fillStyle = ink.head; ctx.fillRect(0, 0, KEYS_W, RULER_H);
  paintLane(mine, accent);
  // Playhead.
  if (play.on && !play.song && play.pattern === PAT) {
    const x = Math.round(tickX(playTick())) + 0.5;
    if (x >= KEYS_W) { ctx.fillStyle = ink.mark; ctx.fillRect(x, 0, 1, H); }
  }
  $("rollInfo").textContent = `${channelName(CH)} · ${mine.length} notes` + (selected.size ? ` · ${selected.size} selected` : "");
}
// The lane: a stem per note of the selected channel, from the middle (pan, fine) or the bottom (velocity).
function paintLane(mine, accent) {
  const L = LANES[lane], top = H - LANE_H;
  const changed = drag && drag.kind === "lane" ? drag.changed : null;
  ctx.fillStyle = ink.lane; ctx.fillRect(0, top, W, LANE_H);
  ctx.fillStyle = ink.bar2; ctx.fillRect(0, top, W, 2);
  ctx.fillStyle = ink.head; ctx.fillRect(0, top + 2, KEYS_W - 1, LANE_H - 2);
  ctx.fillStyle = ink.dim; ctx.fillText(L.short, 6, top + 14);
  const base = Math.round(laneY(L.both ? 0 : L.lo)) + 0.5;
  if (L.both) { ctx.fillStyle = ink.beat; ctx.fillRect(KEYS_W, base - 0.5, W - KEYS_W, 1); }
  ctx.lineWidth = 2;
  for (const n0 of mine) {
    const n = changed && changed.has(spot(n0)) ? changed.get(spot(n0)) : n0;
    const x = Math.round(tickX(n.start)) + 1;
    if (x < KEYS_W || x > W) continue;
    const y = Math.round(laneY(n[lane] || 0));
    ctx.strokeStyle = ctx.fillStyle = selected.has(spot(n)) ? ink.mark : n.flags & 2 ? ink.muted : accent;
    ctx.beginPath(); ctx.moveTo(x, base); ctx.lineTo(x, y); ctx.stroke();
    ctx.fillRect(x - 3, y - 3, 7, 6);
  }
  ctx.lineWidth = 1;
  if (drag && drag.kind === "lane" && drag.hint) {
    ctx.fillStyle = ink.mark; ctx.textAlign = "right"; ctx.fillText(drag.hint, W - 8, top + 14); ctx.textAlign = "left";
  }
}
function drawNote(n, sel, accent) {
  const x = tickX(n.start), y = keyY(n.key), w = Math.max(3, n.len * view.ppt - 1);
  if (x > W || x + w < KEYS_W || y > H || y < RULER_H - view.rowH) return;
  const slide = n.flags & 1, muted = n.flags & 2;
  if (ink.flat) return drawFlatNote(n, x, y, w, sel, slide, muted);
  ctx.globalAlpha = muted ? 0.5 : (slide ? 0.2 : 0.3) + (slide ? 0.3 : 0.7) * n.vel / 127;   // brightness from velocity
  ctx.fillStyle = muted ? ink.muted : accent;
  ctx.fillRect(x, y + 1, w, view.rowH - 2);
  ctx.globalAlpha = 1;
  if (slide) {                                 // a slide note: hollow, with a wedge at its start
    const h = view.rowH - 4;
    ctx.fillStyle = ink.mark;
    ctx.beginPath(); ctx.moveTo(x + 2, y + 2 + h); ctx.lineTo(x + 2 + Math.min(h, w - 3), y + 2 + h / 2); ctx.lineTo(x + 2, y + 2); ctx.fill();
    ctx.strokeStyle = sel ? ink.mark : muted ? ink.muted : accent;
    ctx.strokeRect(x + 0.5, y + 1.5, w - 1, view.rowH - 3);
    if (n.start + n.len > patterns[PAT].len) { ctx.fillStyle = ink.over; ctx.fillRect(Math.max(x, tickX(patterns[PAT].len)), y + 1, w, view.rowH - 2); }
    return;
  }
  ctx.strokeStyle = sel ? ink.mark : ink.noteEdge;
  ctx.strokeRect(x + 0.5, y + 1.5, w - 1, view.rowH - 3);
  if (w >= 24 && view.rowH >= 10) {            // its name, if it fits
    ctx.save(); ctx.beginPath(); ctx.rect(x, y, w - 2, view.rowH); ctx.clip();
    ctx.fillStyle = muted ? ink.onMuted : ink.onNote; ctx.font = `${Math.min(11, view.rowH - 3)}px ${ink.font}`; ctx.textBaseline = "middle";
    ctx.fillText(keyName(n.key), Math.max(x, KEYS_W) + 3, y + view.rowH / 2 + 1);
    ctx.restore();
  }
  if (n.start + n.len > patterns[PAT].len) { ctx.fillStyle = ink.over; ctx.fillRect(Math.max(x, tickX(patterns[PAT].len)), y + 1, w, view.rowH - 2); }
}
// The same in black and white: full, or hollow for a slide note, dots when muted; a selected one is turned inside out.
function drawFlatNote(n, x, y, w, sel, slide, muted) {
  const h = view.rowH - 2, full = !sel && !slide && !muted;
  ctx.fillStyle = full ? ink.fg : ink.bg; ctx.fillRect(x, y + 1, w, h);
  if (muted) { ctx.fillStyle = ink.muted; ctx.fillRect(x, y + 1, w, h); }
  ctx.strokeStyle = full ? ink.bg : ink.fg; ctx.lineWidth = sel ? 2 : 1;
  ctx.strokeRect(x + (sel ? 1 : 0.5), y + (sel ? 2 : 1.5), w - (sel ? 2 : 1), h - (sel ? 2 : 1));
  ctx.lineWidth = 1;
  if (slide) { ctx.fillStyle = ink.fg; ctx.beginPath(); ctx.moveTo(x + 2, y + h); ctx.lineTo(x + 2 + Math.min(h - 2, w - 3), y + 1 + h / 2); ctx.lineTo(x + 2, y + 2); ctx.fill(); }
  else if (w >= 24 && view.rowH >= 10) {
    ctx.save(); ctx.beginPath(); ctx.rect(x, y, w - 2, view.rowH); ctx.clip();
    ctx.font = `bold ${Math.min(11, view.rowH - 3)}px ${ink.font}`; ctx.textBaseline = "middle";
    const name = keyName(n.key), at = Math.max(x, KEYS_W) + 3;
    if (muted) { ctx.fillStyle = ink.bg; ctx.fillRect(at - 1, y + 2, ctx.measureText(name).width + 2, h - 2); }
    ctx.fillStyle = full ? ink.bg : ink.fg; ctx.fillText(name, at, y + view.rowH / 2 + 1);
    ctx.restore();
  }
  if (n.start + n.len > patterns[PAT].len) { const from = Math.max(x, tickX(patterns[PAT].len)); ctx.fillStyle = ink.bg; ctx.fillRect(from, y + 2, x + w - from - 1, h - 2); ctx.fillStyle = ink.over; ctx.fillRect(from, y + 2, x + w - from - 1, h - 2); }
}
