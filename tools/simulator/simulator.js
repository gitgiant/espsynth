// The simulator's page: runs the synth (synth.js, host.cpp), draws its panel, and turns what is done to the numpad on the
// page into the reports the real one sends. The synth's time is the sound's while Sound is on, and the clock's otherwise.
{
const $ = id => document.getElementById(id), RATE = 44100, W = 792, H = 272;
const ICONS = {circle: '<circle cx="12" cy="12" r="8"/>', triangle: '<path d="M12 4 21 19.5H3z"/>', square: '<path d="M4.5 4.5h15v15h-15z"/>', cross: '<path d="m5 5 14 14M19 5 5 19"/>'};
// The numpad: the key's name, its code in a report, the keys of a computer's keyboard for it, and where it sits (row, column, rows, columns).
const KEYS = [
  ["circle", 0x29, "Escape", 1, 2], ["triangle", 0x4C, "Delete", 1, 3], ["square", 0x2B, "Tab", 1, 4], ["cross", 0x2A, "Backspace", 1, 5],
  ["M1", 0x68, "F13 F1", 2, 1], ["Num", 0x53, "NumLock KeyN", 2, 2], ["/", 0x54, "NumpadDivide Slash", 2, 3], ["*", 0x55, "NumpadMultiply", 2, 4], ["-", 0x56, "NumpadSubtract Minus", 2, 5],
  ["M2", 0x69, "F14 F2", 3, 1], ["7", 0x5F, "Numpad7 Digit7", 3, 2], ["8", 0x60, "Numpad8 Digit8", 3, 3], ["9", 0x61, "Numpad9 Digit9", 3, 4], ["+", 0x57, "NumpadAdd Equal", 3, 5, 2],
  ["M3", 0x6A, "F15 F3", 4, 1], ["4", 0x5C, "Numpad4 Digit4", 4, 2], ["5", 0x5D, "Numpad5 Digit5", 4, 3], ["6", 0x5E, "Numpad6 Digit6", 4, 4],
  ["M4", 0x6B, "F16 F4", 5, 1], ["1", 0x59, "Numpad1 Digit1", 5, 2], ["2", 0x5A, "Numpad2 Digit2", 5, 3], ["3", 0x5B, "Numpad3 Digit3", 5, 4], ["Enter", 0x58, "NumpadEnter Enter", 5, 5, 2],
  ["M5", 0, "Space", 6, 1], ["0", 0x62, "Numpad0 Digit0", 6, 2, 1, 2], [".", 0x63, "NumpadDecimal Period", 6, 4],
];
const M5_TAP = 0x6C, M5_HELD = 0x6D, M5_HOLD = 300, KNOB = 0x6E, KNOB_UP = 0xE9, KNOB_DOWN = 0xEA, KNOB_PRESS = 0xE2;
let sayUntil = 0;
const say = text => { $("say").textContent = text; clearTimeout(sayUntil); if (text && synth) sayUntil = setTimeout(() => say(""), 8000); };
const keep = (name, value) => { try { if (value === undefined) return localStorage.getItem("sim." + name); localStorage.setItem("sim." + name, value); } catch (e) { return null; } };
let synth = null;

// ---- the numpad's reports ----
const reports = [];                            // one goes in every 256 frames, so that a quick tap has a length
const held = [];                               // codes, in the order they were pressed
const sendHeld = () => reports.push([0, 0, ...held.slice(0, 6), 0, 0, 0, 0, 0, 0].slice(0, 8));
const use = code => reports.push([code, 0], [0, 0]);
function code(c, down) {
  const at = held.indexOf(c);
  if (down === at >= 0) return;
  if (down) held.push(c); else held.splice(at, 1);
  sendHeld();
}
const pulse = c => { code(c, true); code(c, false); };

// ---- the keys ----
const pad = $("pad"), keys = {}, byCode = {};
for (const [name, c, codes, row, col, rows = 1, cols = 1] of KEYS) {
  const b = document.createElement("button"), k = keys[name] = {name, c, b, by: new Set(), kept: false, at: 0};
  b.className = "key" + (/^M|^\W$/.test(name) || ICONS[name] || name.length > 1 ? " side" : "") + (/^M|Num|Enter/.test(name) ? " word" : "");
  b.dataset.key = name;
  b.tabIndex = -1;
  b.style.gridArea = `${row} / ${col} / span ${rows} / span ${cols}`;
  if (ICONS[name]) { b.innerHTML = `<svg viewBox="0 0 24 24">${ICONS[name]}</svg>`; b.ariaLabel = name; } else b.textContent = name;
  for (const x of codes.split(" ")) byCode[x] = k;
  b.addEventListener("pointerdown", e => {
    if (e.button === 2 || e.shiftKey) { k.kept = !k.kept; b.classList.toggle("kept", k.kept); hold(k, "kept", k.kept); return; }
    if (e.button) return;
    b.setPointerCapture(e.pointerId);
    hold(k, e.pointerId, true);
  });
  for (const ev of ["pointerup", "pointercancel", "lostpointercapture"]) b.addEventListener(ev, e => hold(k, e.pointerId, false));
  pad.append(b);
}
// A key is down while anything holds it: a pointer, the keyboard, or that it was right-clicked.
function hold(k, who, on) {
  const was = k.by.size;
  if (on) k.by.add(who); else k.by.delete(who);
  if (!was === !k.by.size) return;
  wake();
  k.b.classList.toggle("down", on);
  if (k.name !== "M5") return code(k.c, on);
  if (on) k.timer = setTimeout(() => { k.timer = 0; code(M5_HELD, true); }, M5_HOLD);   // as the numpad's firmware does
  else if (k.timer) { clearTimeout(k.timer); k.timer = 0; pulse(M5_TAP); }
  else code(M5_HELD, false);
}
pad.addEventListener("mousedown", e => { e.preventDefault(); focus(); });   // the page has the keyboard, not the key that was clicked
pad.addEventListener("contextmenu", e => e.preventDefault());

// ---- the knob: turned, pressed, or both ----
const knob = document.createElement("div");
knob.id = "knob"; knob.className = "key"; knob.style.gridArea = "1 / 1";
pad.prepend(knob);
const CLICK = 15, HOLD_STILL = 260;            // degrees a click; ms until a still finger presses it
let turned = 0, knobBy = new Set(), knobTurned = false, knobKept = false, drag = null;
function turn(by) {
  wake();
  knobTurned = true;
  turned += by;
  knob.style.setProperty("--turn", turned * CLICK + "deg");
  for (let i = 0; i < Math.abs(by); i++) use(by > 0 ? KNOB_UP : KNOB_DOWN);
}
function knobHold(who, on) {
  const was = knobBy.size;
  if (on) knobBy.add(who); else knobBy.delete(who);
  if (!was === !knobBy.size) return;
  wake();
  knob.classList.toggle("down", on);
  if (on) knobTurned = false;
  code(KNOB, on);
  if (!on && !knobTurned) use(KNOB_PRESS);
}
knob.addEventListener("pointerdown", e => {
  if (e.button === 2 || e.shiftKey) { knobKept = !knobKept; knob.classList.toggle("kept", knobKept); knobHold("kept", knobKept); return; }
  if (e.button) return;
  knob.setPointerCapture(e.pointerId);
  const r = knob.getBoundingClientRect(), x = r.left + r.width / 2, y = r.top + r.height / 2, angle = p => Math.atan2(p.clientY - y, p.clientX - x) * 180 / Math.PI;
  drag = {id: e.pointerId, x: e.clientX, y: e.clientY, angle, last: angle(e), rest: 0, moved: false, timer: setTimeout(() => knobHold("drag", true), HOLD_STILL)};
});
knob.addEventListener("pointermove", e => {
  if (!drag || e.pointerId !== drag.id) return;
  if (!drag.moved && Math.hypot(e.clientX - drag.x, e.clientY - drag.y) < 7) return;
  if (!drag.moved) { drag.moved = true; clearTimeout(drag.timer); drag.last = drag.angle(e); }
  const now = drag.angle(e);
  drag.rest += ((now - drag.last + 540) % 360) - 180;
  drag.last = now;
  const by = Math.trunc(drag.rest / CLICK);
  if (by) { drag.rest -= by * CLICK; turn(by); }
});
for (const ev of ["pointerup", "pointercancel"]) knob.addEventListener(ev, e => {
  if (!drag || e.pointerId !== drag.id) return;
  clearTimeout(drag.timer);
  if (!drag.moved && ev === "pointerup") knobHold("drag", true);   // a tap
  knobHold("drag", false);
  drag = null;
});
let wheel = 0;
addEventListener("wheel", e => {
  if (!$("help").hidden || e.target.closest("header")) return;
  e.preventDefault();
  wheel += e.deltaMode ? e.deltaY * 40 : e.deltaY;
  const by = Math.trunc(wheel / 60);
  if (by) { wheel = 0; turn(Math.sign(by) * Math.min(3, Math.abs(by))); }
}, {passive: false});

// ---- a computer's keyboard ----
const KNOB_KEYS = {ArrowRight: 1, ArrowLeft: -1, AudioVolumeUp: 1, AudioVolumeDown: -1};
addEventListener("keydown", e => {
  if (e.ctrlKey || e.metaKey || e.altKey) return;
  if (!$("help").hidden) { if (e.code === "Escape") help(false); return; }
  if (e.target.closest("header") && /^(Tab|Enter|Space)$/.test(e.code)) return;   // the buttons at the top stay reachable
  const k = e.key === "*" ? keys["*"] : e.key === "+" ? keys["+"] : byCode[e.code];
  if (!k && !(e.code in KNOB_KEYS) && !/^(ArrowDown|F17|F18|F19|AudioVolumeMute)$/.test(e.code)) return;
  e.preventDefault();
  if (e.code in KNOB_KEYS) return turn(KNOB_KEYS[e.code]);
  if (e.repeat) return;
  if (e.code === "ArrowDown" || e.code === "F19") knobHold(e.code, true);
  else if (e.code === "F17" || e.code === "F18") { wake(); pulse(e.code === "F17" ? M5_TAP : M5_HELD); }
  else if (k) hold(k, e.code, true);
});
document.querySelector("header").addEventListener("click", e => { if (e.detail) document.activeElement?.blur(); });   // clicked, not picked with Tab: Space is M5 again
addEventListener("keyup", e => {
  if (e.code === "ArrowDown" || e.code === "F19") knobHold(e.code, false);
  for (const k of Object.values(keys)) hold(k, e.code, false);
});
addEventListener("blur", () => {               // no hung notes: what the keyboard and pointers hold is let go
  for (const k of Object.values(keys)) for (const who of [...k.by]) if (who !== "kept") hold(k, who, false);
  for (const who of [...knobBy]) if (who !== "kept") { knobTurned = true; knobHold(who, false); }
});

// ---- time and sound ----
const CHUNK = 256;
let out = 0, inReport = 0, audio = null, soundOn = keep("sound") !== "off", last = performance.now();
function run(frames, left, right) {            // as many frames as asked for; into left and right, at half the scale of a loud one
  for (let at = 0; at < frames; at += CHUNK) {
    const n = Math.min(CHUNK, frames - at), r = reports.shift();
    if (r) { synth.HEAPU8.set(r, inReport); synth._simReport(inReport, r.length); }
    synth._simRun(left ? out : 0, n);
    if (left) for (let i = 0, from = out >> 1, heap = synth.HEAP16; i < n; i++) { left[at + i] = heap[from + 2 * i] / 32768; right[at + i] = heap[from + 2 * i + 1] / 32768; }
  }
}
// The page of a synth on the home network is not a secure one, so there is no AudioWorklet (web/listen.js has it from there too).
function wake() {                              // from a key or a click, as browsers ask
  if (!soundOn || !synth) return;
  if (audio) { if (audio.state !== "running") audio.resume(); return; }
  const AC = window.AudioContext || window.webkitAudioContext;
  if (!AC) return;
  try { audio = new AC({sampleRate: RATE, latencyHint: "interactive"}); } catch (e) { return say("No sound in this browser"); }
  const node = audio.createScriptProcessor(1024, 1, 2);
  node.onaudioprocess = e => { if (soundOn) run(1024, e.outputBuffer.getChannelData(0), e.outputBuffer.getChannelData(1)); else for (const c of [0, 1]) e.outputBuffer.getChannelData(c).fill(0); last = performance.now(); };
  node.connect(audio.destination);
  audio.node = node;                           // or it is thrown away while it plays
  audio.resume();
}
const heard = () => soundOn && audio?.state === "running" && performance.now() - last < 250;
$("sound").onclick = () => {
  soundOn = !soundOn;
  keep("sound", soundOn ? "on" : "off");
  $("sound").ariaPressed = soundOn;
  last = performance.now();
  wake();
};
$("sound").ariaPressed = soundOn;

// ---- the panel ----
const g = $("screen").getContext("2d");
let image = g.createImageData(W, H), tall = false;   // tall: the panel stands, its left end up (Setup > Display > Upright)
const shown = new Uint8Array(W * H), old = new Uint8Array(W * H), next = new Uint8Array(W * H);
const INK = [38, 40, 43], PAPER = [226, 225, 218], FLASH = [[.12, 1], [.3, 0], [.48, 1], [.62, 2]];   // a full refresh: all black, all white, the picture inverted, then itself
const PIXEL = Array.from({length: 256}, (_, v) => INK.map((c, i) => c + (PAPER[i] - c) * v / 255));
const still = matchMedia("(prefers-reduced-motion: reduce)");
let pictures = 0, change = null;
function takePicture() {
  pictures = synth._simPictures();
  const at = synth._simPanel(), bits = synth.HEAPU8, top = W * H - 1;
  if (tall !== !!synth._simTall()) {
    tall = !tall;
    $("screen").width = tall ? H : W;
    $("screen").height = tall ? W : H;
    image = g.createImageData($("screen").width, $("screen").height);
    document.body.classList.toggle("tall", tall);
  }
  old.set(shown);
  for (let i = 0; i <= top; i++) next[tall ? i % W * H + H - 1 - (i / W | 0) : top - i] = bits[at + (i >> 3)] >> 7 - (i & 7) & 1 ? 255 : 0;   // it is mounted upside down
  change = {full: synth._simFull(), from: synth._simMillis() + Math.max(0, synth._simStartsIn())};
}
function drawPanel() {
  if (synth._simPictures() !== pictures) takePicture();
  if (!change) return;
  const t = real ? (synth._simMillis() - change.from) / (change.full ? 4200 : 430) : 1;
  if (t < 0) return;
  const step = change.full && !still.matches ? FLASH.find(([until]) => t < until)?.[1] : undefined;
  if (step !== undefined) for (let i = 0; i < shown.length; i++) shown[i] = step === 2 ? 255 - next[i] : 255 * (1 - step);
  else { const k = Math.min(1, t * 1.3); for (let i = 0; i < shown.length; i++) shown[i] = old[i] + (next[i] - old[i]) * k; }
  for (let i = 0; i < shown.length; i++) { const c = PIXEL[shown[i]]; image.data[4 * i] = c[0]; image.data[4 * i + 1] = c[1]; image.data[4 * i + 2] = c[2]; image.data[4 * i + 3] = 255; }
  g.putImageData(image, 0, 0);
  if (t >= 1) change = null;
}
let real = keep("real") !== "off";
$("real").ariaPressed = real;
$("real").onclick = () => { real = !real; keep("real", real ? "on" : "off"); $("real").ariaPressed = real; synth?._simInstant(!real); };

// ---- its files, kept in this browser ----
const db = new Promise(done => { try { const r = indexedDB.open("eink-synth", 1); r.onupgradeneeded = () => r.result.createObjectStore("files"); r.onsuccess = () => done(r.result); r.onerror = () => done(null); } catch (e) { done(null); } });
async function files(mode, what) {
  const d = await db;
  return d && new Promise(done => { const t = d.transaction("files", mode), r = what(t.objectStore("files")); t.oncomplete = () => done(r?.result); t.onerror = t.onabort = () => done(null); });
}
function allFiles(at = "data", to = {}) {
  for (const f of synth.FS.readdir(at)) if (f[0] !== ".") { const p = at + "/" + f; if (synth.FS.isDir(synth.FS.stat(p).mode)) allFiles(p, to); else to[p] = synth.FS.readFile(p); }
  return to;
}
let kept = 0, keptAt = 0;
function keepFiles() {
  const n = synth._simChanges();
  if (n === kept || performance.now() - keptAt < 1000) return;
  kept = n; keptAt = performance.now();
  files("readwrite", s => s.put(allFiles(), "all"));
}
const unpack = async text => new Uint8Array(await new Response(new Blob([Uint8Array.from(atob(text), c => c.charCodeAt(0))]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer());

// ---- songs and samples from outside ----
const NAME = text => text.replace(/\.\w+$/, "").replace(/[^A-Za-z0-9 _-]+/g, " ").trim().slice(0, 24) || "Song";
function give(bytes, use) { const p = synth._malloc(bytes.length); synth.HEAPU8.set(bytes, p); const r = use(p, bytes.length); synth._free(p); return r; }
const text = t => synth.stringToNewUTF8(t);
const putSong = (name, bytes) => give(bytes, (p, n) => synth._simSong(text(name), p, n));
const putSample = (slot, name, bytes) => give(bytes, (p, n) => synth.UTF8ToString(synth._simSample(slot, text(NAME(name)), text(name), p, n)));
$("open").onclick = () => $("file").click();
$("file").onchange = async () => {
  const f = $("file").files[0];
  $("file").value = "";
  if (!f || !synth) return;
  const bytes = new Uint8Array(await f.arrayBuffer());
  if (/\.wav$/i.test(f.name)) say(putSample(0, f.name, bytes) || `${NAME(f.name)} is in sample slot 1`);
  else say(putSong(NAME(f.name), bytes) ? `${NAME(f.name)} is open` : "That is not a song from this synth");
};
$("copy").onclick = async () => {
  try {
    say("Copying");
    const song = await fetch("/song.sng");
    if (!song.ok) throw 0;
    if (!putSong("From the synth", new Uint8Array(await song.arrayBuffer()))) return say("The synth and the simulator are of different versions");
    let samples = 0;
    for (let slot = 1; slot <= 16; slot++) {
      const wav = await fetch("/sample.wav?slot=" + slot);
      if (wav.ok) { const name = /filename="(.*)"/.exec(wav.headers.get("Content-Disposition"))?.[1] || "Sample"; if (!putSample(slot - 1, name, new Uint8Array(await wav.arrayBuffer()))) samples++; }
    }
    say(`The synth's song is open${samples ? `, with ${samples} sample${samples > 1 ? "s" : ""}` : ""}`);
  } catch (e) { say("The synth did not answer"); }
};
function help(on) { $("help").hidden = !on; $("helpOpen").ariaExpanded = on; $("helpOpen").textContent = on ? "Close help" : "Help"; }
$("helpOpen").onclick = () => help($("help").hidden);
$("wipe").onclick = async () => {
  if ($("wipe").dataset.sure) { kept = Infinity; keepFiles = () => {}; await files("readwrite", s => s.clear()); location.reload(); return; }
  $("wipe").dataset.sure = 1;
  $("wipe").textContent = "Delete its songs and settings? Press again";
};

(async () => {
  try {
    const [wasm, saved] = await Promise.all([unpack(SYNTH_WASM), files("readonly", s => s.get("all"))]);
    const m = await SynthModule({instantiateWasm: (imports, done) => { WebAssembly.instantiate(wasm, imports).then(r => done(r.instance, r.module), e => say("It does not run in this browser: " + e.message)); return {}; }});
    m.FS.mkdir("data");
    const put = (at, bytes) => { m.FS.mkdirTree(at.slice(0, at.lastIndexOf("/"))); m.FS.writeFile(at, bytes); };
    if (saved) for (const [at, bytes] of Object.entries(saved)) put(at, bytes);
    else for (const [name, song] of Object.entries(SONGS)) put(`data/songs/${name}.sng`, await unpack(song));
    m._simStart();
    out = m._malloc(4 * CHUNK); inReport = m._malloc(8);
    m._simInstant(1);
    m._simNumpad(1, 100);
    m._simRun(0, RATE * 3);                    // past its start, where nothing is to be seen
    m._simInstant(!real);
    synth = m;
    shown.fill(0);
    $("build").textContent = m.UTF8ToString(m._simBuild());
    $("copy").hidden = !/^\/simulator/.test(location.pathname) || location.protocol !== "http:";
    say("");
  } catch (e) { return say("It does not run in this browser: " + e.message); }
  last = performance.now();
  (function frame() {
    if (!heard()) {
      const now = performance.now(), ms = Math.min(100, now - last);
      run(Math.round(ms * RATE / 1000));
      last = now;
    }
    drawPanel();
    keepFiles();
    requestAnimationFrame(frame);
  })();
})();
globalThis.simulator = {get synth() { return synth; }, hold, keys, turn};   // for page_test.js
}
