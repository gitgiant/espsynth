// windows.js: the page's windows, and the list down the side that opens them.
// Every section of index.html (view<Name>) sits in a window on the desk: drag its title bar to move it, an edge or a
// lower corner to size it (both snap to the desk's and the other windows' edges), double-click the title to fill the
// desk. Places are kept in this browser as parts of the desk, so they follow the browser's size. On a narrow screen
// one window shows at a time, picked at the bottom, with the keys under those that are played.
// `tab` is the window in front, which has the keyboard's shortcuts.
const WINDOWS = {Rack: "Channels", Synth: "Sound", Roll: "Pattern", Playlist: "Song", Mixer: "Mix", Live: "Live FX", Scale: "Scale, chords",
                 Song: "Load, save", Setup: "Setup", Claude: "Claude", Simulator: "Simulator", Keys: "Keys", Pins: "Pins"};
if (!SIMULATOR) delete WINDOWS.Simulator;      // this firmware was built without it
// The list has the e-ink's four tabs, with their symbols on the numpad, and under each what belongs to it.
const SYMBOLS = {Synth: "&#9675;", Mixer: "&#9651;", Playlist: "&#9633;", Setup: "&#10005;"};
const SIDE = ["Synth", "Keys", "Mixer", "Live", "Playlist", "Rack", "Roll", "Scale", "Song", "Setup", "Claude", ...SIMULATOR ? ["Simulator"] : []];
const SIDE_SUB = ["Keys", "Live", "Rack", "Roll", "Scale", "Song"];
const PHONE_TABS = {Synth: "Sound", Mixer: "Mix", Playlist: "Song", Setup: "Setup", More: "More"};
const PLAYED = ["Synth", "Scale"];             // on a phone the keys show under these
const FIRST_SIZE = {Rack: [.44, .45], Synth: [.72, .82], Roll: [.6, .6], Playlist: [.6, .5], Mixer: [.62, .55], Live: [.56, .6], Scale: [.62, .5],
                    Song: [.5, .5], Setup: [.72, .8], Claude: [.45, .6], Simulator: [.6, .92], Keys: [.7, .24], Pins: [.6, .85]};
// Arrange: where the windows go, as parts of the desk [left, top, width, height]; the rest close.
const LAYOUTS = {
  write: {Rack: [0, 0, .44, .45], Playlist: [.44, 0, .56, .45], Mixer: [.46, .45, .54, .55], Roll: [0, .45, .46, .55]},
  sound: {Synth: [0, 0, .66, .8], Rack: [.66, 0, .34, .45], Scale: [.66, .45, .34, .35], Keys: [0, .8, 1, .2]},
  mix: {Mixer: [0, .42, 1, .58], Playlist: [0, 0, .58, .42], Rack: [.58, 0, .42, .42]},
};
const desk = $("desk"), wins = {}, GAP = 6, SNAP = 9, MIN_W = 240, MIN_H = 110;
const phone = matchMedia("(max-width: 760px)");
let tab = "Rack", topZ = 1, pinsOn = false;

for (const [name, title] of Object.entries(WINDOWS)) {
  const w = el("div", "win"), bar = el("div", "winBar", `<b>${title}</b>`), view = $("view" + name);
  w.dataset.win = name;
  if (name === "Synth" || name === "Roll") {   // which channel it shows
    const pick = el("select", "winChan");
    pick.title = "The channel (keys 1 to 9)";
    for (let ch = 0; ch < CHANNELS; ch++) pick.add(new Option(stripName(ch), ch));
    pick.onchange = () => { selectChannel(+pick.value); pick.blur(); };
    bar.append(pick);
  }
  const fill = el("button", "", "&#9633;"), shut = el("button", "", "&#10005;");
  fill.title = "Fill the desk, or back"; shut.title = "Close";
  bar.append(el("div", "spacer"), fill, shut);
  w.append(bar, view, ...["e", "s", "w", "se", "sw"].map(side => { const h = el("i", "grip " + side); h.dataset.side = side; return h; }));
  desk.append(w);
  const b = el("button", SIDE_SUB.includes(name) ? "sub" : "", `<i>${SYMBOLS[name] || ""}</i>${title}`);
  b.id = "tab" + name;
  b.onclick = () => { if (!phone.matches && isOpen(name) && tab === name) closeWin(name); else openWin(name); };
  wins[name] = {name, w, view, button: b, open: false, full: false, at: null};
  shut.onclick = () => closeWin(name);
  fill.onclick = () => fillWin(name);
  bar.ondblclick = e => { if (!e.target.closest("button, select")) fillWin(name); };
  w.addEventListener("pointerdown", e => { if (!e.target.closest(".winBar button")) focusWin(name); }, true);
  winDrag(wins[name], bar);
}
$("tabs").append(...SIDE.map(name => wins[name].button));
const phoneBar = el("nav");
phoneBar.id = "phoneTabs";
for (const [name, title] of Object.entries(PHONE_TABS)) {
  const b = el("button", "", `<i>${SYMBOLS[name] || ""}</i>${title}`);
  b.dataset.win = name;
  b.onclick = () => { if (name === "More") document.body.classList.toggle("more"); else openWin(name); showFront(); };
  phoneBar.append(b);
}
document.body.append(phoneBar);

function isOpen(name) { return phone.matches ? tab === name && !document.hidden : wins[name].open; }
const clampTo = (v, lo, hi) => Math.max(lo, Math.min(Math.max(lo, hi), v));
function placeWin(o) {                         // from parts of the desk to pixels
  const W = desk.clientWidth, H = desk.clientHeight;
  if (!W || !o.at) return;
  if (phone.matches) { o.w.style.cssText = ""; return; }
  const [x, y, w, h] = o.full ? [0, 0, 1, 1] : o.at;
  const pw = Math.min(W, Math.max(MIN_W, w * W)), ph = Math.min(H, Math.max(MIN_H, h * H));
  Object.assign(o.w.style, {left: clampTo(x * W, 0, W - pw) + GAP / 2 + "px", top: clampTo(y * H, 0, H - ph) + GAP / 2 + "px", width: pw - GAP + "px", height: ph - GAP + "px"});
}
const placeAll = () => Object.values(wins).forEach(placeWin);
function showFront() {
  document.body.classList.toggle("phone", phone.matches);
  for (const o of Object.values(wins)) {
    o.w.hidden = phone.matches ? o.name !== tab && !(o.name === "Keys" && PLAYED.includes(tab)) : !o.open;
    o.w.classList.toggle("front", o.name === tab);
    o.w.classList.toggle("full", o.full);
    o.button.classList.toggle("open", !phone.matches && o.open);
    o.button.classList.toggle("sel", phone.matches && o.name === tab);
  }
  const more = document.body.classList.contains("more");
  for (const b of phoneBar.children) b.classList.toggle("sel", b.dataset.win === "More" ? more || !(tab in PHONE_TABS) : !more && b.dataset.win === tab);
  if (winsReady) liveShown();
  if (pinsOn !== isOpen("Pins")) pinsShown(pinsOn = !pinsOn);
}
var winsReady = false;                         // from start.js on (var: showNames asks before this file has run)
function keepWins() {
  if (!winsReady || phone.matches) return;
  try { localStorage.setItem("windows", JSON.stringify(Object.values(wins).filter(o => o.at).map(o => [o.name, o.open, o.full, +o.w.style.zIndex, ...o.at.map(v => +v.toFixed(4))]))); } catch (e) {}
}
function focusWin(name) {
  if (tab === name && wins[name].w.classList.contains("front")) return;
  tab = name;
  wins[name].w.style.zIndex = ++topZ;
  showFront();
  keepWins();
}
function shown(name) { if (name === "Roll") rollShown(); else if (name === "Playlist") plShown(); else if (name === "Rack") rackDraw(); else if (name === "Simulator") simulatorOn(true); }
// The simulated synth (tools/simulator) runs while its window is open. Its address changes with it, so that the browser keeps it.
function simulatorOn(on) { const at = on ? "/simulator?v=" + SIMULATOR : "about:blank", f = $("simFrame"); if (f.getAttribute("src") !== at) f.src = at; }
function openWin(name) {
  const o = wins[name];
  document.body.classList.remove("more");
  if (!o.at) {                                 // the first time: a little further down and right than the last one
    const [w, h] = FIRST_SIZE[name], n = Object.keys(WINDOWS).indexOf(name) % 5;
    o.at = [Math.min(1 - w, .04 + n * .04), Math.min(1 - h, .03 + n * .04), w, h];
  }
  o.open = true;
  tab = "";
  focusWin(name);
  placeWin(o);
  shown(name);
}
function closeWin(name) {
  const o = wins[name];
  o.open = o.full = false;
  if (name === "Keys") allOff();
  if (name === "Simulator") simulatorOn(false);
  const next = Object.values(wins).filter(x => x.open).sort((a, b) => b.w.style.zIndex - a.w.style.zIndex)[0];
  if (tab === name) tab = next ? next.name : "";
  showFront();
  keepWins();
}
function fillWin(name) {
  const o = wins[name];
  o.full = !o.full;
  placeWin(o);
  showFront();
  keepWins();
}
const selectTab = openWin;                     // what the test scripts call it
function arrange(how) {
  const open = Object.values(wins).filter(o => o.open);
  let to = LAYOUTS[how];
  if (how === "tile") {                        // rows of about as many windows as there are rows
    const cols = Math.ceil(Math.sqrt(open.length)), rows = Math.ceil(open.length / (cols || 1));
    to = Object.fromEntries(open.map((o, i) => {
      const row = Math.floor(i / cols), n = row === rows - 1 ? open.length - cols * row : cols;
      return [o.name, [(i % cols) / n, row / rows, 1 / n, 1 / rows]];
    }));
  }
  for (const o of Object.values(wins)) { o.open = o.name in to; o.full = false; if (o.open) o.at = [...to[o.name]]; }
  tab = Object.keys(to).at(-1) || "";
  placeAll();
  showFront();
  for (const name in to) shown(name);
  keepWins();
}
$("arrange").onchange = () => { const how = $("arrange").value; $("arrange").value = ""; $("arrange").blur(); if (how) arrange(how); };

// Moving and sizing, with the edges of the desk and of the open windows to snap to.
function winDrag(o, bar) {
  let from = null;
  const start = e => {
    if (e.button || phone.matches || o.full || e.target.closest("button, select")) return;
    const W = desk.clientWidth, H = desk.clientHeight, [x, y, w, h] = o.at, others = Object.values(wins).filter(p => p !== o && p.open && !p.full);
    const lines = (a, b, size) => [0, size, ...others.flatMap(p => [p.at[a] * size, (p.at[a] + p.at[b]) * size])];
    from = {px: e.clientX, py: e.clientY, side: e.target.dataset.side || "", W, H, l: x * W, t: y * H, r: (x + w) * W, b: (y + h) * H, xs: lines(0, 2, W), ys: lines(1, 3, H)};
    e.target.setPointerCapture(e.pointerId);
    e.preventDefault();
    document.activeElement?.blur?.();
  };
  const near = (v, lines, free) => { const to = lines.find(q => Math.abs(q - v) < SNAP); return free || to === undefined ? v : to; };
  const move = e => {
    if (!from) return;
    const {side, W, H, xs, ys} = from, dx = e.clientX - from.px, dy = e.clientY - from.py, free = e.altKey;
    let {l, t, r, b} = from;
    if (!side) {
      const w = r - l, h = b - t;
      l += dx; t += dy;
      const l1 = near(l, xs, free), r1 = near(l + w, xs, free), t1 = near(t, ys, free), b1 = near(t + h, ys, free);
      l = clampTo(l1 !== l ? l1 : r1 - w, 0, W - w); t = clampTo(t1 !== t ? t1 : b1 - h, 0, H - h);
      r = l + w; b = t + h;
    } else {
      if (side.includes("e")) r = clampTo(near(r + dx, xs, free), l + MIN_W, W);
      if (side.includes("w")) l = clampTo(near(l + dx, xs, free), 0, r - MIN_W);
      if (side.includes("s")) b = clampTo(near(b + dy, ys, free), t + MIN_H, H);
    }
    o.at = [l / W, t / H, (r - l) / W, (b - t) / H];
    placeWin(o);
  };
  const end = () => { if (from) { from = null; keepWins(); } };
  for (const grab of [bar, ...o.w.querySelectorAll(".grip")]) {
    grab.addEventListener("pointerdown", start);
    grab.addEventListener("pointermove", move);
    for (const ev of ["pointerup", "pointercancel"]) grab.addEventListener(ev, end);
  }
}

function winNames() {                          // the channel's sound in the title bars
  if (!winsReady) return;
  for (const name of ["Synth", "Roll"]) {
    const pick = wins[name].w.querySelector(".winChan");
    [...pick.options].forEach((o, ch) => { o.textContent = `${ch + 1} ${soundName(ch)}`; });
    pick.value = CH;
  }
  wins.Roll.w.querySelector("b").textContent = "Pattern " + (PAT + 1);
}
function winsStart() {
  let kept = null;
  try { kept = JSON.parse(localStorage.getItem("windows")); } catch (e) {}
  if (phone.matches) tab = "Synth";
  if (Array.isArray(kept) && kept.length) {
    for (const [name, open, full, z, ...at] of kept) {
      if (!wins[name] || at.length !== 4 || !at.every(Number.isFinite)) continue;
      Object.assign(wins[name], {open, full, at});
      wins[name].w.style.zIndex = z;
      if (open && z >= topZ) { topZ = z; if (!phone.matches) tab = name; }
    }
  } else if (!phone.matches) arrange("write");
  winsReady = true;
  winNames();
  placeAll();
  showFront();
  for (const name in wins) if (isOpen(name)) shown(name);
}
new ResizeObserver(placeAll).observe(desk);
phone.addEventListener("change", () => {
  if (phone.matches && !tab) tab = "Synth";
  if (!phone.matches && !Object.values(wins).some(o => o.open)) arrange("write");
  placeAll();
  showFront();
  for (const name in wins) if (isOpen(name)) shown(name);
});
