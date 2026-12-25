// ---- automation clips ----
// An automation moves one parameter of one channel along lines between points, straight or bent (the board's
// Song::Auto in src/engine/song.h); an automation clip on the playlist plays it as a pattern clip
// plays a pattern, repeating past its length. While the song plays the board moves the parameter
// and sends the new values to every page, so the knobs follow.
// "+ Automation" (playlist bar) makes a new one for the selected channel; Draw then puts it down.
// Clicking an automation clip opens it in the editor under the tracks: click adds a point, drag
// moves one (Alt: no snap), right click or a long press deletes one. The ring in the middle of a line bends it (drag up
// or down; double click: straight), and right click or a long press on it picks the line's shape. The editor's lists change the
// channel and the parameter, Bars its length. Not in the playlist's undo.
const AUTOS = 32, MAX_POINTS = 128;
const autos = Array.from({length: AUTOS}, () => ({ch: 0, param: ID.cutoff, len: 4 * BAR, pts: []}));
let autoSel = -1;                              // the automation in the editor (-1: closed)
let brushAuto = false;                         // Draw puts down autoSel instead of the picked pattern

function autoOnMsg(d) {                        // MSG_AUTO from the board
  const i = d.getUint8(1);
  if (i >= AUTOS) return;
  const pts = [];
  for (let o = 6; o + 6 <= d.byteLength; o += 6)
    pts.push({tick: d.getUint16(o, true), value: d.getUint16(o + 2, true) / 65535, tension: d.getInt8(o + 4), shape: d.getUint8(o + 5)});
  autos[i] = {ch: d.getUint8(2), param: d.getUint8(3), len: d.getUint16(4, true), pts};
  if (i === autoSel) autoShow();
  plDraw();
}

let autoSendTimer = 0;
function autoSend(i, now = false) {            // the whole automation; while dragging at most every 50 ms
  clearTimeout(autoSendTimer);
  const go = () => {
    const a = autos[i], d = new DataView(new ArrayBuffer(6 + 6 * a.pts.length));
    d.setUint8(0, MSG.AUTO); d.setUint8(1, i); d.setUint8(2, a.ch); d.setUint8(3, a.param); d.setUint16(4, a.len, true);
    a.pts.forEach((p, k) => {
      const o = 6 + 6 * k;
      d.setUint16(o, p.tick, true); d.setUint16(o + 2, Math.round(p.value * 65535), true);
      d.setInt8(o + 4, p.tension || 0); d.setUint8(o + 5, p.shape || 0);
    });
    send(d.buffer);
  };
  if (now) go(); else autoSendTimer = setTimeout(go, 50);
}

// How far the line is from one point to the next at t, both 0..1: Song::bend() in src/engine/song.cpp.
const SHAPE = {CURVE: 0, DOUBLE: 1, HOLD: 2, STAIRS: 3};
function autoBend(p, t) {
  const tension = p.tension || 0, k = tension * 0.06, part = x => Math.expm1(k * x) / Math.expm1(k);
  if (p.shape === SHAPE.HOLD) return t < 1 ? 0 : 1;
  if (p.shape === SHAPE.STAIRS) {
    const steps = 4 + Math.trunc(tension * (tension > 0 ? 12 : 2) / 100);
    return Math.min(1, Math.floor(t * steps) / (steps - 1));
  }
  if (!tension) return t;
  return p.shape !== SHAPE.DOUBLE ? part(t) : t < 0.5 ? part(2 * t) / 2 : 1 - part(2 * (1 - t)) / 2;
}
// The line from p to q as places to draw through, {tick, value}, without p itself.
function autoLine(p, q) {
  if (!p.shape && !p.tension) return [q];
  if (p.shape === SHAPE.HOLD) return [{tick: q.tick, value: p.value}, q];
  const out = [];
  if (p.shape === SHAPE.STAIRS) {
    let was = p.value;
    for (let i = 1; i < 256; i++) {
      const v = p.value + (q.value - p.value) * autoBend(p, i / 256), tick = p.tick + (q.tick - p.tick) * i / 256;
      if (v !== was) { out.push({tick, value: was}, {tick, value: v}); was = v; }
    }
  } else for (let i = 1; i < 24; i++) out.push({tick: p.tick + (q.tick - p.tick) * i / 24, value: p.value + (q.value - p.value) * autoBend(p, i / 24)});
  return [...out, q];
}
const autoTrace = pts => pts.flatMap((p, k) => k ? autoLine(pts[k - 1], p) : [p]);

const autoUsed = i => autos[i].pts.length || [...clips.values()].some(c => c.kind === 1 && c.index === i);
const autoName = a => PARAMS[a.param].label + (PARAMS[a.param].scope === "G" ? "" : " " + stripName(a.ch));
const normOf = (p, v) => p.curve === "ENUM" ? v / Math.max(1, p.hi) : v;     // a parameter's value -> 0..1
const autoValue = (p, n) => p.curve === "ENUM" ? Math.round(n * p.hi) : n;    // 0..1 -> its value
function autoText(p, n) {
  const v = autoValue(p, n);
  return p.curve === "ENUM" ? (p.choices[v] ?? v) : valueText(p, v);
}

function autoNew() {
  const i = autos.findIndex((a, k) => !autoUsed(k));
  if (i < 0) { notice(`All ${AUTOS} automations are in use`, true); return; }
  const id = Number($("autoParam").value) || ID.cutoff, p = PARAMS[id];
  const v = normOf(p, state[rowOf(CH, id)][id]);
  autos[i] = {ch: CH, param: id, len: 4 * BAR, pts: [{tick: 0, value: v, tension: 0, shape: 0}, {tick: 4 * BAR, value: v, tension: 0, shape: 0}]};
  autoSend(i, true);
  autoOpen(i);
}

function autoOpen(i) {                         // shows it in the editor and makes it what Draw puts down
  autoSel = i;
  brushAuto = i >= 0;
  $("autoEd").hidden = i < 0;
  autoShow();
  plFit(); plDraw();
}

function autoShow() {
  if (autoSel < 0) return;
  const a = autos[autoSel];
  $("autoName").textContent = `Automation ${autoSel + 1}`;
  $("autoCh").value = a.ch;
  $("autoParam").value = a.param;
  $("autoBars").value = Math.max(1, Math.round(a.len / BAR));
  autoFit();
}

// ---- the editor ----
const aCanvas = $("autoCanvas"), actx = aCanvas.getContext("2d");
let AW = 0, AH = 0;
const A_PAD = 8;
function autoFit() {
  if (autoSel < 0) return;
  const r = $("autoWrap").getBoundingClientRect(), dpr = devicePixelRatio || 1;
  AW = r.width; AH = r.height;
  aCanvas.width = AW * dpr; aCanvas.height = AH * dpr;
  aCanvas.style.width = AW + "px"; aCanvas.style.height = AH + "px";
  actx.setTransform(dpr, 0, 0, dpr, 0, 0);
  autoPaint();
}
const aX = t => A_PAD + t / autos[autoSel].len * (AW - 2 * A_PAD);
const aT = x => (x - A_PAD) / (AW - 2 * A_PAD) * autos[autoSel].len;
const aY = v => A_PAD + (1 - v) * (AH - 2 * A_PAD);
const aV = y => Math.max(0, Math.min(1, 1 - (y - A_PAD) / (AH - 2 * A_PAD)));

function autoPaint() {
  if (autoSel < 0 || !AW) return;
  const g = actx, a = autos[autoSel];
  g.fillStyle = "#101216"; g.fillRect(0, 0, AW, AH);
  for (let t = 0; t <= a.len; t += BEAT) {     // beats, and brighter bars
    g.fillStyle = t % BAR ? "#1b1f26" : "#2c323c";
    g.fillRect(Math.round(aX(t)), 0, 1, AH);
  }
  if (!a.pts.length) return;
  g.beginPath();
  g.moveTo(aX(0), aY(a.pts[0].value));
  for (const p of autoTrace(a.pts)) g.lineTo(aX(p.tick), aY(p.value));
  g.lineTo(aX(a.len), aY(a.pts[a.pts.length - 1].value));
  g.strokeStyle = "hsl(150 60% 60%)"; g.lineWidth = 2; g.stroke();
  g.lineTo(aX(a.len), AH); g.lineTo(aX(0), AH); g.closePath();
  g.fillStyle = "hsla(150 60% 50% / .15)"; g.fill();
  g.fillStyle = "#fff";
  for (const p of a.pts) { g.beginPath(); g.arc(aX(p.tick), aY(p.value), 4, 0, 7); g.fill(); }
  g.strokeStyle = "#fff"; g.lineWidth = 1.5;
  a.pts.forEach((p, k) => {
    const h = bendAt(k);
    if (!h) return;
    g.beginPath(); g.arc(h.x, h.y, 4, 0, 7); g.fillStyle = "#101216"; g.fill(); g.stroke();
  });
  g.lineWidth = 1;
}
// The handle in the middle of the line from point k to the next: none where the line is flat or too short to hold one.
function bendAt(k) {
  const p = autos[autoSel].pts[k], q = autos[autoSel].pts[k + 1];
  if (!q || p.value === q.value || aX(q.tick) - aX(p.tick) < 26) return null;
  const part = p.shape === SHAPE.HOLD ? 0 : p.shape === SHAPE.STAIRS ? 0.5 : autoBend(p, 0.5);
  return {p, q, x: (aX(p.tick) + aX(q.tick)) / 2, y: aY(p.value + (q.value - p.value) * part)};
}
function bendNear(x, y) {
  for (let k = 0; k < autos[autoSel].pts.length; k++) { const h = bendAt(k); if (h && Math.hypot(h.x - x, h.y - y) < 12) return h; }
  return null;
}
const shapeMenu = el("div", "menu");
shapeMenu.hidden = true;
document.body.append(shapeMenu);
function shapePick(pt, x, y) {                 // the shapes to choose from, where it was clicked
  const i = autoSel;
  shapeMenu.replaceChildren(...["Curve", "Double curve", "Hold", "Stairs"].map((name, shape) => {
    const b = el("button", (pt.shape || 0) === shape ? "sel" : "", name);
    b.onclick = () => { shapeMenu.hidden = true; pt.shape = shape; autoSend(i, true); autoPaint(); plDraw(); };
    return b;
  }));
  shapeMenu.hidden = false;
  shapeMenu.style.left = Math.max(4, Math.min(x, innerWidth - shapeMenu.offsetWidth - 4)) + "px";
  shapeMenu.style.top = Math.max(4, Math.min(y, innerHeight - shapeMenu.offsetHeight - 4)) + "px";
}
addEventListener("pointerdown", e => { if (!shapeMenu.contains(e.target)) shapeMenu.hidden = true; }, true);
aCanvas.addEventListener("dblclick", e => {
  if (autoSel < 0) return;
  const r = aCanvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top, h = pointNear(x, y) < 0 && bendNear(x, y);
  if (h) { h.p.tension = 0; autoSend(autoSel, true); autoPaint(); plDraw(); }
});

function pointNear(x, y) {
  const a = autos[autoSel];
  let best = -1, bd = 12;
  a.pts.forEach((p, k) => { const d = Math.hypot(aX(p.tick) - x, aY(p.value) - y); if (d < bd) { bd = d; best = k; } });
  return best;
}

let adrag = null, aHold = 0;
aCanvas.addEventListener("contextmenu", e => e.preventDefault());
aCanvas.addEventListener("pointerdown", e => {
  if (autoSel < 0) return;
  const r = aCanvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top, a = autos[autoSel];
  let k = pointNear(x, y);
  const h = k < 0 && bendNear(x, y);
  if (h) {
    if (e.button === 2) { shapePick(h.p, e.clientX, e.clientY); return; }
    aCanvas.setPointerCapture(e.pointerId);
    adrag = {bend: h, was: h.p.tension || 0, x, y};
    clearTimeout(aHold);
    if (e.pointerType === "touch") aHold = setTimeout(() => { adrag = null; shapePick(h.p, e.clientX, e.clientY); }, 500);
    return;
  }
  if (e.button === 2) {
    if (k >= 0) { a.pts.splice(k, 1); autoSend(autoSel, true); autoPaint(); plDraw(); }
    return;
  }
  if (k < 0) {
    if (a.pts.length >= MAX_POINTS) { notice(`An automation holds at most ${MAX_POINTS} points`, true); return; }
    const snapT = e.altKey ? 1 : 24;
    const tick = Math.max(0, Math.min(a.len, Math.round(aT(x) / snapT) * snapT));
    a.pts.push({tick, value: aV(y), tension: 0, shape: 0});
    a.pts.sort((p, q) => p.tick - q.tick);
    k = a.pts.findIndex(p => p.tick === tick && p.value === aV(y));
  }
  aCanvas.setPointerCapture(e.pointerId);
  adrag = {pt: a.pts[k], x, y};
  clearTimeout(aHold);
  if (e.pointerType === "touch") aHold = setTimeout(() => {      // a long press deletes
    const i = a.pts.indexOf(adrag && adrag.pt);
    if (i >= 0) { a.pts.splice(i, 1); adrag = null; autoSend(autoSel, true); autoPaint(); plDraw(); }
  }, 500);
  autoSend(autoSel); autoPaint(); plDraw();
  autoInfo(adrag.pt);
});
aCanvas.addEventListener("pointermove", e => {
  const r = aCanvas.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top;
  if (!adrag) {
    if (autoSel >= 0) { const k = pointNear(x, y); autoInfo(k >= 0 ? autos[autoSel].pts[k] : null); }
    return;
  }
  if (Math.hypot(x - adrag.x, y - adrag.y) > 6) clearTimeout(aHold);
  if (adrag.bend) {                            // up is up: a rising curve bends up with less tension
    const {p, q} = adrag.bend, up = p.shape === SHAPE.DOUBLE || p.shape === SHAPE.STAIRS || q.value < p.value ? 1 : -1;
    if (p.shape === SHAPE.HOLD) return;
    p.tension = Math.max(-100, Math.min(100, Math.round(adrag.was + up * (adrag.y - y) * 1.5)));
    autoSend(autoSel); autoPaint(); plDraw();
    $("autoInfo").textContent = `Tension ${p.tension}`;
    return;
  }
  const a = autos[autoSel], snapT = e.altKey ? 1 : 24;
  adrag.pt.tick = Math.max(0, Math.min(a.len, Math.round(aT(x) / snapT) * snapT));
  adrag.pt.value = aV(y);
  a.pts.sort((p, q) => p.tick - q.tick);
  autoSend(autoSel); autoPaint(); plDraw();
  autoInfo(adrag.pt);
});
const autoUp = () => { clearTimeout(aHold); if (adrag) { adrag = null; autoSend(autoSel, true); } };
aCanvas.addEventListener("pointerup", autoUp);
aCanvas.addEventListener("pointercancel", autoUp);

function autoInfo(p) {
  if (autoSel < 0) return;
  const a = autos[autoSel];
  $("autoInfo").textContent = p ? `${barBeat(p.tick)}: ${autoText(PARAMS[a.param], p.value)}` : `${a.pts.length} points`;
}

// ---- in the playlist: an automation clip shows its line ----
function drawAutoClip(g, c, x, y, w, h) {
  const a = autos[c.index];
  g.fillStyle = "hsl(150 30% 18%)"; g.fillRect(x, y + 1, w, h);
  g.fillStyle = "hsl(150 40% 30%)"; g.fillRect(x, y + 1, w, 13);
  if (a.pts.length && h > 20) {
    const top = y + 16, room = h - 19, L = a.len;
    g.beginPath();
    for (let base = c.start - c.offset; base < c.start + c.len; base += L) {
      if (base + L <= c.start) continue;
      const seg = [{tick: 0, value: a.pts[0].value}, ...autoTrace(a.pts), {tick: L, value: a.pts[a.pts.length - 1].value}];
      seg.forEach((p, k) => {
        const t = Math.max(c.start, Math.min(c.start + c.len, base + p.tick));
        const px = pTickX(t), py = top + (1 - p.value) * room;
        if (k === 0 && base <= c.start - c.offset) g.moveTo(px, py); else g.lineTo(px, py);
      });
    }
    g.strokeStyle = "hsl(150 60% 65%)"; g.lineWidth = 1.5; g.stroke(); g.lineWidth = 1;
    g.fillStyle = "rgba(0,0,0,.35)";
    for (let t = c.start - c.offset + L; t < c.start + c.len; t += L) if (t > c.start) g.fillRect(pTickX(t), y + 14, 1, h - 13);
  }
  return a.pts.length ? autoName(a) : `Automation ${c.index + 1} (empty)`;
}

// ---- the editor's bar ----
for (let ch = 0; ch < STRIPS; ch++) $("autoCh").add(new Option(ch < CHANNELS ? `Channel ${ch + 1}` : stripName(ch), ch));
{
  let group = null;
  PARAMS.forEach((p, i) => {
    if (p.name === "tempo" || p.name === "cpuLimit" || p.name === "modWheel" || p.group === "Output" || p.group === "Playlist" || p.group === "Spare") return;   // not worth automating (or would fight the transport)
    if (!group || group.label !== p.group) { group = document.createElement("optgroup"); group.label = p.group; $("autoParam").append(group); }
    group.append(new Option(p.label, i));
  });
  $("autoParam").value = ID.cutoff;
}
$("autoCh").onchange = () => { if (autoSel >= 0) { autos[autoSel].ch = Number($("autoCh").value); autoSend(autoSel, true); autoShow(); plDraw(); } };
$("autoParam").onchange = () => { if (autoSel >= 0) { autos[autoSel].param = Number($("autoParam").value); autoSend(autoSel, true); autoShow(); plDraw(); } };
$("autoBars").onchange = () => {
  if (autoSel < 0) return;
  const a = autos[autoSel], bars = Math.max(1, Math.min(MAX_BARS, Math.round(Number($("autoBars").value)) || 1));
  a.len = bars * BAR;
  a.pts = a.pts.filter(p => p.tick <= a.len);
  autoSend(autoSel, true); autoShow(); plDraw();
};
$("autoClear").onclick = () => { if (autoSel >= 0) { autos[autoSel].pts = []; autoSend(autoSel, true); autoPaint(); plDraw(); } };
$("autoClose").onclick = () => autoOpen(-1);
$("autoNew").onclick = autoNew;
new ResizeObserver(autoFit).observe($("autoWrap"));
