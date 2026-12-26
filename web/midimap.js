// ---- MIDI mappings and MIDI learn ----
// One table for the whole synth, kept on the board (midimap.h there says what a mapping does; the
// rules here are the same, for Web MIDI). Right click a control (a long press on a touch screen)
// for its popup: it listens at once, and the first knob, fader, pad or key moved on the controller
// is mapped to it (pinned to the channel shown). Each mapping can be edited there: the control
// (CC or note, its number, its MIDI channel), the synth channel, the range (From above To inverts)
// and the curve. "Mappings" (by the MIDI button) lists them all. Mapped controls have a blue dot,
// which blinks when the controller moves them; a slider shows its mapped range as a band.
const MM_ANY = 255, MM_PLAYED = 255, MM_MAX = 128;
const ACTION_NAMES = ["Play / stop", "Record", "Previous preset", "Next preset", "Next channel", "Previous channel", "Channel (pick with a knob)"];
const CURVE_NAMES = ["Linear", "Log", "Exp"];
const LEARNABLE = PARAMS.map((p, id) => id).filter(id => !NOT_LEARNABLE.includes(PARAMS[id].name) && PARAMS[id].group !== "Spare");
const mmDefaults = () => PARAMS.flatMap((p, id) => p.cc < 0 ? [] :
  [{src: 0, num: p.cc, midiCh: MM_ANY, kind: 0, target: id, ch: MM_PLAYED, curve: 0, from: 0, to: p.curve === "ENUM" ? p.hi : 1}]);
let maps = mmDefaults();                       // until the board's arrive
const fullTo = (kind, target) => kind === 0 && PARAMS[target].curve === "ENUM" ? PARAMS[target].hi : 1;
const mmHasCh = m => m.kind === 0 ? PARAMS[m.target].scope !== "G" : m.target === 2 || m.target === 3;
const mmSrcText = m => (m.src ? "Note " + keyName(m.num) : "CC " + m.num) + (m.midiCh === MM_ANY ? "" : " ch " + (m.midiCh + 1));
const targetText = (kind, t) => kind ? ACTION_NAMES[t] : PARAMS[t].group + ": " + PARAMS[t].label;

// ---- the wire (protocol.h MSG_MIDI_MAP) ----
let mmSendTimer;
function mmSend() {
  clearTimeout(mmSendTimer);
  mmSendTimer = setTimeout(() => {
    const d = new DataView(new ArrayBuffer(2 + 16 * maps.length));
    d.setUint8(0, MSG.MIDI_MAP);
    maps.forEach((m, i) => {
      const o = 2 + 16 * i;
      [m.src, m.num, m.midiCh, m.kind, m.target, m.ch, m.curve, 0].forEach((b, k) => d.setUint8(o + k, b));
      d.setFloat32(o + 8, m.from, true); d.setFloat32(o + 12, m.to, true);
    });
    send(d.buffer);
  }, 150);
}
function mmOnMap(d) {
  maps = [];
  for (let o = 2; o + 16 <= d.byteLength; o += 16) {
    const b = k => d.getUint8(o + k);
    maps.push({src: b(0), num: b(1), midiCh: b(2), kind: b(3), target: b(4), ch: b(5), curve: b(6), from: d.getFloat32(o + 8, true), to: d.getFloat32(o + 12, true)});
  }
  mmBadges();
  if (!pop.el.hidden && !pop.el.contains(document.activeElement)) mmRender();
}
function mmOnHeard(d) {                        // the board heard a control: for learning, or a mapped one moved
  const [src, num, midiCh, , learning] = [1, 2, 3, 4, 5].map(k => d.getUint8(k));
  if (learning) mmHeard(src, num, midiCh); else mmFlash(src, num, midiCh);
}
const mmOnAction = d => mmAction(d.getUint8(1), d.getUint8(2), d.getUint8(3));

// ---- playing (Web MIDI here; the board does the same for its ports) ----
const mmWas = new WeakMap();                   // an action's CC: its last value
const mmShape = (c, x) => c === 1 ? 1 - (1 - x) * (1 - x) : c === 2 ? x * x : x;
function mmMidi(type, midiCh, d1, d2) {        // true: the mappings took it (do not play it)
  const cc = type === 0xb0, on = type === 0x90 && d2 > 0, off = type === 0x80 || (type === 0x90 && d2 === 0);
  if (!cc && !on && !off) return false;
  const src = cc ? 0 : 1;
  if (!off && pop.listening) { mmHeard(src, d1, midiCh); return true; }
  let took = false;
  for (const m of maps) {
    if (m.src !== src || m.num !== d1 || (m.midiCh !== MM_ANY && m.midiCh !== midiCh)) continue;
    took = true;
    if (!off) mmApply(m, on, d2);
  }
  if (took && !off) mmFlash(src, d1, midiCh);
  return took;
}
function mmApply(m, note, value) {
  if (m.kind === 1) {
    const pick = m.target === 6 && !note;
    if (!note && !pick) {                      // a CC button: when it rises past 64
      const was = mmWas.get(m) || 0;
      mmWas.set(m, value);
      if (!(was < 64 && value >= 64)) return;
    }
    mmAction(m.target === 6 && note ? 4 : m.target, m.ch, value);
    return;
  }
  const p = PARAMS[m.target], ch = p.scope === "G" ? 0 : m.ch === MM_PLAYED ? CH : m.ch;
  let v;
  if (note) v = mmToggled(m, state[rowOf(ch, m.target)][m.target]);
  else { v = m.from + (m.to - m.from) * mmShape(m.curve, value / 127); if (p.curve === "ENUM") v = Math.round(v); }
  setParam(ch, m.target, v);
}
function mmToggled(m, now) {                   // a note-on: choices step from From towards To and wrap; others flip
  if (PARAMS[m.target].curve === "ENUM") {
    const a = Math.round(m.from), b = Math.round(m.to), dir = b >= a ? 1 : -1, next = Math.round(now) + dir;
    return (dir > 0 ? next > b || next < a : next < b || next > a) ? a : next;
  }
  return Math.abs(now - m.to) < Math.abs(now - m.from) ? m.from : m.to;
}
function mmAction(a, ch, value) {              // ch: a synth channel, or 255 for the selected one
  if (a === 0) transportToggle();
  else if (a === 1) recordToggle();
  else if (a === 2 || a === 3) { if (ch < CHANNELS && ch !== CH) selectChannel(ch); stepPicker(a === 2 ? -1 : 1); }
  else if (a === 4 || a === 5) selectChannel((CH + (a === 4 ? 1 : CHANNELS - 1)) % CHANNELS);
  else if (a === 6) { const c = Math.min(CHANNELS - 1, value * CHANNELS >> 7); if (c !== CH) selectChannel(c); }
  else if (a === 7) { if (ch) setSongMode(true); selectChannel(value); }   // a song has opened: the player's own spot (web.cpp, webOwnSpot)
}

// ---- which controls are mapped: the dot, its tooltip, a slider's band ----
function mmFor(r, ch) {
  return maps.filter(m => m.kind === r.kind && r.targets.includes(m.target) &&
    (m.kind === 1 || PARAMS[m.target].scope === "G" || m.ch === MM_PLAYED || m.ch === ch));
}
function mmBadges() {
  const byHost = new Map();
  for (const r of learnEls) {
    const ms = mmFor(r, chOf(r));
    byHost.set(r.host, (byHost.get(r.host) || []).concat(ms));
    if (!r.band) continue;
    // A band for each knob mapped to part of the range (they overlap, so two show darker where they meet).
    const dir = r.band.closest(".fader") ? "to top" : "to right", c = "rgb(90 176 255 / .25)";
    r.band.style.background = ms.filter(m => m.kind === 0 && m.src === 0).map(m => [Math.min(m.from, m.to) * 100, Math.max(m.from, m.to) * 100])
      .filter(([lo, hi]) => lo > .1 || hi < 99.9)
      .map(([lo, hi]) => `linear-gradient(${dir}, transparent ${lo}%, ${c} ${lo}%, ${c} ${hi}%, transparent ${hi}%)`).join(", ");
  }
  for (const [host, ms] of byHost) {
    host.classList.toggle("mm", ms.length > 0);
    if (!("t0" in host.dataset)) host.dataset.t0 = host.title;
    const t0 = host.dataset.t0;
    host.title = ms.length ? (t0 ? t0 + "\n" : "") + "MIDI: " + [...new Set(ms.map(mmSrcText))].join(", ") : t0;
  }
}
const mmHitTimers = new WeakMap();
function mmFlash(src, num, midiCh) {
  blink();
  const ms = maps.filter(m => m.src === src && m.num === num && (m.midiCh === MM_ANY || m.midiCh === midiCh));
  for (const r of learnEls) {
    if (!mmFor(r, chOf(r)).some(m => ms.includes(m))) continue;
    r.host.classList.add("mmhit");
    clearTimeout(mmHitTimers.get(r.host));
    mmHitTimers.set(r.host, setTimeout(() => r.host.classList.remove("mmhit"), 150));
  }
}

// ---- the popup: one control's mappings (and learning), or the whole list ----
const pop = {el: el("div"), r: null, pin: 0, list: false, listening: false, fresh: null, x: 0, y: 0};
pop.el.id = "mmPop"; pop.el.hidden = true;
document.body.appendChild(pop.el);
pop.el.addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Escape") mmClose(); });
addEventListener("keydown", e => { if (e.key === "Escape" && !pop.el.hidden) mmClose(); });
document.addEventListener("pointerdown", e => { if (!pop.el.hidden && !pop.el.contains(e.target)) mmClose(); }, true);
document.addEventListener("visibilitychange", () => { if (document.hidden && pop.listening) mmListen(false); });

function learnOpen(r, x, y) {
  if (!pop.el.hidden && pop.r === r) return;
  if (r.kind === 0 && chOf(r) >= CHANNELS) { notice("MIDI learn is for the channels, not FX 1, FX 2 and the master"); return; }
  if (pop.listening) mmListen(false);
  Object.assign(pop, {r, pin: chOf(r), list: false, fresh: null, x, y});
  mmListen(true);
}
function mmListOpen() {
  if (pop.listening) mmListen(false);
  Object.assign(pop, {r: null, list: true, fresh: null, x: -1, y: -1});
  mmRender();
}
function mmClose() {
  if (pop.listening) mmListen(false);
  pop.el.hidden = true; pop.r = null;
}
function mmListen(on) {
  pop.listening = on;
  send(Uint8Array.of(MSG.MIDI_LEARN, 0, on ? 1 : 0));
  mmRender();
}
function mmHeard(src, num, midiCh) {           // learning: the first control moved is mapped
  if (!pop.listening || !pop.r) return;
  const r = pop.r, kind = r.kind;
  const target = kind === 1 && r.targets[0] === 6 && src === 1 ? 4 : r.targets[0];   // a pad steps through the channels
  const m = {src, num, midiCh, kind, target, ch: MM_PLAYED, curve: 0, from: 0, to: fullTo(kind, target)};
  if (mmHasCh(m)) m.ch = pop.pin;
  pop.fresh = maps.find(o => ["src", "num", "midiCh", "kind", "target", "ch"].every(k => o[k] === m[k]));
  if (!pop.fresh) {
    if (maps.length >= MM_MAX) { notice(`At most ${MM_MAX} MIDI mappings`, true); mmListen(false); return; }
    maps.push(pop.fresh = m);
    mmSend(); mmBadges();
  }
  mmFlash(src, num, midiCh);
  mmListen(false);
}
function mmFreeCc() {                          // for a mapping made by hand: a CC no mapping uses yet
  for (let n = 20; n < 120; n++) if (!maps.some(m => m.src === 0 && m.num === n)) return n;
  return 0;
}
function mmAdd(kind, target, ch) {
  if (maps.length >= MM_MAX) { notice(`At most ${MM_MAX} MIDI mappings`, true); return; }
  const m = {src: 0, num: mmFreeCc(), midiCh: MM_ANY, kind, target, ch: MM_PLAYED, curve: 0, from: 0, to: fullTo(kind, target)};
  if (mmHasCh(m)) m.ch = ch;
  maps.push(pop.fresh = m);
  if (pop.listening) pop.listening = false, send(Uint8Array.of(MSG.MIDI_LEARN, 0, 0));
  mmEdit(true);
}
function mmEdit(render = false) { mmSend(); mmBadges(); if (render) mmRender(); }

function mmRender() {
  const e = pop.el, r = pop.r;
  e.innerHTML = "";
  e.classList.toggle("list", pop.list);
  const title = pop.list ? "MIDI mappings" :
    "MIDI learn: " + targetText(r.kind, r.targets[0]) + (r.kind === 0 && PARAMS[r.targets[0]].scope !== "G" ? `, channel ${pop.pin + 1}` : "");
  e.append(el("h3", "", title));
  const rows = pop.list ? maps : mmFor(r, pop.pin);
  if (!pop.list) {
    const s = el("div", "mmStatus" + (pop.listening ? " on" : ""));
    s.textContent = pop.listening ? "Move a knob, fader or pad on your MIDI controller…" :
      rows.length ? "" : "Not mapped.";
    if (s.textContent) e.append(s);
  } else if (!rows.length) e.append(el("div", "mmStatus", "No mappings. Right click a control (or hold it) to learn one."));
  for (const m of rows) e.append(mmRowEl(m));
  const b = el("div", "mmBtns"), btn = (text, on, t = "") => { const x = el("button", "", text); x.onclick = on; x.title = t; b.append(x); return x; };
  if (pop.list) {
    btn("+ Add", () => mmAdd(0, ID.cutoff, MM_PLAYED), "A mapping made by hand");
    btn("Reset to defaults", () => { if (confirm("Replace every MIDI mapping with the defaults?")) { maps = mmDefaults(); pop.fresh = null; mmEdit(true); } });
    btn("Clear all", () => { if (confirm("Remove every MIDI mapping?")) { maps = []; mmEdit(true); } });
  } else {
    btn(pop.listening ? "Stop listening" : rows.length ? "+ Learn another" : "Learn", () => mmListen(!pop.listening),
      "Map the next knob, fader or pad moved on the controller");
    btn("+ Add by hand", () => mmAdd(r.kind, r.targets[0], pop.pin));
  }
  b.append(el("div", "spacer"));
  btn("Close", mmClose).classList.add("sel");
  e.append(b);
  e.hidden = false;
  const w = e.offsetWidth, h = e.offsetHeight;
  const x = pop.x < 0 ? (innerWidth - w) / 2 : pop.x + 8, y = pop.y < 0 ? (innerHeight - h) / 3 : pop.y + 8;
  e.style.left = Math.max(8, Math.min(innerWidth - w - 8, x)) + "px";
  e.style.top = Math.max(8, Math.min(innerHeight - h - 8, y)) + "px";
}

function mmSelect(options, value, on, title = "") {
  const s = document.createElement("select");
  for (const [text, v] of options) s.add(new Option(text, v));
  s.value = value; s.title = title;
  s.onchange = () => on(s.value);
  return s;
}
function mmTargetSelect(m) {
  const s = document.createElement("select");
  let group = null;
  for (const id of LEARNABLE) {
    const p = PARAMS[id];
    if (!group || group.label !== p.group) { group = document.createElement("optgroup"); group.label = p.group; s.append(group); }
    group.append(new Option(p.label, "p" + id));
  }
  group = document.createElement("optgroup"); group.label = "Actions"; s.append(group);
  ACTION_NAMES.forEach((name, i) => group.append(new Option(name, "a" + i)));
  s.value = (m.kind ? "a" : "p") + m.target;
  s.title = "What it moves or does";
  s.onchange = () => {
    m.kind = s.value[0] === "a" ? 1 : 0; m.target = +s.value.slice(1);
    m.from = 0; m.to = fullTo(m.kind, m.target);
    if (!mmHasCh(m)) m.ch = MM_PLAYED;
    mmEdit(true);
  };
  return s;
}
function mmRowEl(m) {
  const row = el("div", "mmRow" + (m === pop.fresh ? " fresh" : "")), l1 = el("div", "mmLine");
  l1.append(mmSelect([["CC", 0], ["Note", 1]], m.src, v => { m.src = +v; mmEdit(true); }, "Listen to a controller (knob, fader, button) or a note (pad, key)"));
  const num = document.createElement("input"), name = el("span", "mmDim", m.src ? keyName(m.num) : "");
  Object.assign(num, {type: "number", min: 0, max: 127, value: m.num, className: "mmNum", title: m.src ? "Note number (60 is C4)" : "Controller number"});
  num.onchange = () => { m.num = Math.max(0, Math.min(127, Math.round(+num.value) || 0)); num.value = m.num; name.textContent = m.src ? keyName(m.num) : ""; mmEdit(); };
  l1.append(num, name);
  l1.append(mmSelect([["Any MIDI channel", MM_ANY], ...Array.from({length: 16}, (_, i) => ["MIDI ch " + (i + 1), i])], m.midiCh,
    v => { m.midiCh = +v; mmEdit(); }, "The MIDI channel the controller sends on"));
  if (pop.list) l1.append(mmTargetSelect(m));
  if (mmHasCh(m)) l1.append(mmSelect([["Played channel", MM_PLAYED], ...Array.from({length: CHANNELS}, (_, i) => [channelName(i), i])], m.ch,
    v => { m.ch = +v; mmEdit(true); }, "The synth channel it moves. Played: the channel the controller plays (its MIDI channel on the synth's USB port; the selected channel with MIDI in this browser)"));
  const x = el("button", "mmX mmDel", "✕"); x.title = "Remove this mapping";
  x.onclick = () => { maps.splice(maps.indexOf(m), 1); mmEdit(true); };
  l1.append(x);
  row.append(l1);
  if (m.kind !== 0) return row;
  const p = PARAMS[m.target], l2 = el("div", "mmLine");
  const end = key => {
    if (p.curve === "ENUM") return mmSelect(p.choices.map((c, i) => [c, i]), Math.round(m[key]), v => { m[key] = +v; mmEdit(); });
    const w = el("span", "mmRange"), i = document.createElement("input"), o = el("output", "", valueText(p, m[key]));
    Object.assign(i, {type: "range", min: 0, max: 1, step: 0.001, value: m[key]});
    i.oninput = () => { m[key] = +i.value; o.textContent = valueText(p, m[key]); mmEdit(); };
    w.append(i, o);
    return w;
  };
  l2.append(el("span", "mmDim", m.src ? "Toggles" : "From"), end("from"), el("span", "mmDim", m.src ? "and" : "to"), end("to"));
  const inv = el("button", "mmX", "⇄"); inv.title = "Swap From and To (turns the knob round)";
  inv.onclick = () => { [m.from, m.to] = [m.to, m.from]; mmEdit(true); };
  l2.append(inv);
  if (m.src === 0) l2.append(mmSelect(CURVE_NAMES.map((c, i) => [c, i]), m.curve, v => { m.curve = +v; mmEdit(); },
    "How the knob's travel spreads over the range: Log moves quickly at first, Exp slowly"));
  row.append(l2);
  return row;
}
$("mmList").onclick = mmListOpen;
