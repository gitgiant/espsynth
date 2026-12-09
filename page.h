// The synth's web page, served at http://synth.local/
#pragma once

const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<meta name="theme-color" content="#14161a">
<title>ESP32 Synth</title>
<style>
  :root { --bg:#14161a; --panel:#1d2026; --line:#2c3038; --text:#e8e6e1; --dim:#8b8f98; --accent:#f2a33a; }
  * { box-sizing:border-box; -webkit-tap-highlight-color:transparent; }
  html, body { margin:0; height:100%; background:var(--bg); color:var(--text);
    font:14px/1.3 system-ui, -apple-system, "Segoe UI", sans-serif; user-select:none; -webkit-user-select:none; }
  body { display:flex; flex-direction:column; }
  header { display:flex; align-items:center; gap:10px; padding:10px 12px; border-bottom:1px solid var(--line); }
  h1 { font-size:16px; margin:0; letter-spacing:.02em; }
  #dot { width:9px; height:9px; border-radius:50%; background:#c0453a; }
  #dot.on { background:#4cb36a; }
  .spacer { flex:1; }
  button { font:inherit; color:var(--text); background:var(--panel); border:1px solid var(--line);
    border-radius:8px; padding:7px 11px; cursor:pointer; }
  button:active { background:var(--line); }
  button.sel { background:var(--accent); color:#1a1307; border-color:var(--accent); font-weight:600; }
  #oct { min-width:56px; text-align:center; color:var(--dim); }
  main { flex:1; overflow-y:auto; padding:10px 12px; display:flex; flex-direction:column; gap:10px; }
  .row { display:flex; gap:6px; flex-wrap:wrap; align-items:center; }
  .row .label { color:var(--dim); width:56px; }
  .groups { display:grid; grid-template-columns:repeat(auto-fit, minmax(220px, 1fr)); gap:10px; }
  fieldset { border:1px solid var(--line); border-radius:10px; padding:6px 10px 8px; margin:0; background:var(--panel); }
  legend { color:var(--dim); font-size:12px; text-transform:uppercase; letter-spacing:.08em; padding:0 4px; }
  label { display:grid; grid-template-columns:72px 1fr; align-items:center; gap:8px; padding:3px 0; }
  input[type=range] { width:100%; accent-color:var(--accent); height:26px; }
  #keys { position:relative; height:34vh; min-height:150px; max-height:260px; touch-action:none;
    border-top:1px solid var(--line); background:#0c0d10; }
  .key { position:absolute; top:0; border-radius:0 0 6px 6px; }
  .white { height:100%; background:#f3f1ec; border:1px solid #0c0d10; }
  .black { height:60%; background:#25272c; border:1px solid #0c0d10; z-index:2; }
  .white.down { background:var(--accent); }
  .black.down { background:#b9772a; }
  #midiLed { width:9px; height:9px; border-radius:50%; background:var(--line); }
  #midiLed.hit { background:var(--accent); }
  #midiStatus { color:var(--dim); }
  #midiHelp { display:none; color:var(--dim); font-size:12px; background:var(--panel); border:1px solid var(--line);
    border-radius:10px; padding:8px 10px; }
  #midiHelp code { color:var(--text); user-select:text; -webkit-user-select:text; }
  select { font:inherit; color:var(--text); background:var(--panel); border:1px solid var(--line); border-radius:8px; padding:6px; }
  .key span { position:absolute; bottom:6px; width:100%; text-align:center; font-size:11px; color:#888; pointer-events:none; }
</style>
</head>
<body>
<header>
  <div id="dot" title="Connection"></div><h1>ESP32 Synth</h1>
  <div class="spacer"></div>
  <button id="octDown">&minus;</button><div id="oct">Oct 4</div><button id="octUp">+</button>
  <button id="panic" title="Stop all notes">Stop</button>
</header>
<main>
  <div class="row"><span class="label">Preset</span><span id="presets" class="row"></span></div>
  <div class="row"><span class="label">Wave</span><span id="waves" class="row"></span></div>
  <div class="row"><span class="label">MIDI</span><span id="midiLed"></span><button id="midiBtn">Connect MIDI</button>
    <select id="midiChan"><option value="-1">All channels</option></select><span id="midiStatus"></span></div>
  <div id="midiHelp"></div>
  <div class="groups" id="groups"></div>
</main>
<div id="keys"></div>
<script>
const KNOBS = {
  Envelope: [["attack","Attack"],["decay","Decay"],["sustain","Sustain"],["release","Release"]],
  Filter:   [["cutoff","Cutoff"],["resonance","Resonance"]],
  Tone:     [["detune","Detune"],["volume","Volume"]],
  Echo:     [["echoMix","Mix"],["echoTime","Time"],["echoFeedback","Feedback"]],
  Reverb:   [["reverbMix","Mix"],["reverbSize","Size"],["reverbDamp","Damping"]],
};
const WAVES = ["Sine","Triangle","Saw","Square"];
const PRESETS = {
  Pad:   {wave:2, attack:.7, decay:.6, sustain:.8, release:.75, cutoff:.5, resonance:.2, detune:.6, echoMix:.25, echoTime:.6, echoFeedback:.45, reverbMix:.5, reverbSize:.85, reverbDamp:.4},
  Bass:  {wave:3, attack:0, decay:.35, sustain:.5, release:.2, cutoff:.35, resonance:.55, detune:.15, echoMix:0, echoTime:.3, echoFeedback:.2, reverbMix:.08, reverbSize:.3, reverbDamp:.7},
  Lead:  {wave:2, attack:.05, decay:.4, sustain:.75, release:.35, cutoff:.75, resonance:.35, detune:.3, echoMix:.2, echoTime:.45, echoFeedback:.35, reverbMix:.25, reverbSize:.6, reverbDamp:.5},
  Pluck: {wave:1, attack:0, decay:.3, sustain:0, release:.35, cutoff:.6, resonance:.4, detune:.1, echoMix:.2, echoTime:.5, echoFeedback:.4, reverbMix:.35, reverbSize:.7, reverbDamp:.3},
  Organ: {wave:0, attack:.05, decay:.2, sustain:1, release:.15, cutoff:.9, resonance:0, detune:.4, echoMix:.1, echoTime:.35, echoFeedback:.2, reverbMix:.3, reverbSize:.65, reverbDamp:.5},
};
const state = {wave:2, volume:.6, attack:.15, decay:.4, sustain:.7, release:.45, cutoff:.65, resonance:.3,
               detune:.25, echoMix:.2, echoTime:.45, echoFeedback:.35, reverbMix:.25, reverbSize:.6, reverbDamp:.5};
let octave = 4;

// ---- connection ----
let ws, queue = [];
function send(m) { if (ws && ws.readyState === 1) ws.send(m); }
function connect() {
  ws = new WebSocket(`ws://${location.hostname || "192.168.4.1"}:81/`);
  ws.onopen = () => { document.getElementById("dot").classList.add("on"); sendAll(); };
  ws.onmessage = e => {             // knob turned on a USB MIDI controller
    const [cmd, k, v] = e.data.split(" ");
    if (cmd === "set" && sliders[k]) { state[k] = +v; sliders[k].value = v; }
  };
  ws.onclose = () => { document.getElementById("dot").classList.remove("on"); setTimeout(connect, 1000); };
}
function sendAll() {
  send("wave " + state.wave);
  for (const k in state) if (k !== "wave") send(`set ${k} ${state[k].toFixed(3)}`);
}

// ---- controls ----
const sliders = {};
const pending = new Set();
function flush() { for (const k of pending) send(`set ${k} ${state[k].toFixed(3)}`); pending.clear(); }
for (const [group, knobs] of Object.entries(KNOBS)) {
  const fs = document.createElement("fieldset");
  fs.innerHTML = `<legend>${group}</legend>`;
  for (const [id, name] of knobs) {
    const l = document.createElement("label");
    l.innerHTML = `<span>${name}</span><input type="range" min="0" max="1" step="0.001">`;
    const input = l.querySelector("input");
    input.value = state[id];
    input.oninput = () => { state[id] = +input.value; if (!pending.size) requestAnimationFrame(flush); pending.add(id); };
    sliders[id] = input;
    fs.appendChild(l);
  }
  document.getElementById("groups").appendChild(fs);
}
const waveButtons = WAVES.map((w, i) => {
  const b = document.createElement("button");
  b.textContent = w;
  b.onclick = () => setWave(i);
  document.getElementById("waves").appendChild(b);
  return b;
});
function setWave(i) { state.wave = i; waveButtons.forEach((b, j) => b.classList.toggle("sel", i === j)); send("wave " + i); }
setWave(state.wave);
const presetButtons = Object.keys(PRESETS).map(name => {
  const b = document.createElement("button");
  b.textContent = name;
  b.onclick = () => {
    const p = PRESETS[name];
    for (const k in p) if (k !== "wave") { state[k] = p[k]; sliders[k].value = p[k]; }
    setWave(p.wave); sendAll();
    presetButtons.forEach(x => x.classList.toggle("sel", x === b));
  };
  document.getElementById("presets").appendChild(b);
  return b;
});
document.getElementById("panic").onclick = () => { send("panic"); sustained.clear(); for (const k of Object.values(keyEls)) k.classList.remove("down"); };
function setOctave(o) { allOff(); octave = Math.max(1, Math.min(7, o)); document.getElementById("oct").textContent = "Oct " + octave; buildKeys(); }
document.getElementById("octDown").onclick = () => setOctave(octave - 1);
document.getElementById("octUp").onclick = () => setOctave(octave + 1);

// ---- keyboard ----
const keysEl = document.getElementById("keys");
let keyEls = {};
const held = new Map();       // source (pointer id or computer key) -> midi note
const noteCount = {};         // note -> how many sources hold it
function press(src, note, vel = 100) {
  if (held.get(src) === note) return;
  release(src);
  held.set(src, note);
  noteCount[note] = (noteCount[note] || 0) + 1;
  if (noteCount[note] === 1) { send(`on ${note} ${vel}`); keyEls[note]?.classList.add("down"); }
}
function release(src) {
  if (!held.has(src)) return;
  const note = held.get(src); held.delete(src);
  if (--noteCount[note] === 0) { send("off " + note); keyEls[note]?.classList.remove("down"); }
}
function allOff() { for (const src of [...held.keys()]) release(src); }
function buildKeys() {
  keysEl.innerHTML = ""; keyEls = {};
  const whites = Math.max(8, Math.min(22, Math.round(keysEl.clientWidth / 52)));
  const W = 100 / whites;
  const pattern = [0, 2, 4, 5, 7, 9, 11];
  const base = 12 * (octave + 1);  // C of the current octave
  for (let i = 0; i < whites; i++) {
    const note = base + 12 * Math.floor(i / 7) + pattern[i % 7];
    const k = document.createElement("div");
    k.className = "key white"; k.style.left = i * W + "%"; k.style.width = W + "%"; k.dataset.note = note;
    if (i % 7 === 0) k.innerHTML = `<span>C${octave + Math.floor(i / 7)}</span>`;
    keysEl.appendChild(k); keyEls[note] = k;
    if ([0, 1, 3, 4, 5].includes(i % 7) && i < whites - 1) {
      const b = document.createElement("div");
      b.className = "key black"; b.style.left = (i + 0.68) * W + "%"; b.style.width = W * 0.64 + "%";
      b.dataset.note = note + 1; keysEl.appendChild(b); keyEls[note + 1] = b;
    }
  }
}
function noteAt(x, y) { const el = document.elementFromPoint(x, y); return el && el.dataset.note ? +el.dataset.note : null; }
keysEl.addEventListener("pointerdown", e => { keysEl.setPointerCapture(e.pointerId); const n = noteAt(e.clientX, e.clientY); if (n !== null) press(e.pointerId, n); });
keysEl.addEventListener("pointermove", e => {
  if (!held.has(e.pointerId)) return;
  const n = noteAt(e.clientX, e.clientY);       // slide across keys
  if (n === null) release(e.pointerId); else press(e.pointerId, n);
});
for (const ev of ["pointerup", "pointercancel"]) keysEl.addEventListener(ev, e => release(e.pointerId));
keysEl.addEventListener("contextmenu", e => e.preventDefault());

// Computer keyboard: A W S E D F T G Y H U J K O L P ; '
const KEYMAP = "awsedftgyhujkolp;'";
addEventListener("keydown", e => {
  if (e.repeat || e.metaKey || e.ctrlKey) return;
  const i = KEYMAP.indexOf(e.key.toLowerCase());
  if (i >= 0) press("k" + e.key.toLowerCase(), 12 * (octave + 1) + i);
  else if (e.key === "z") setOctave(octave - 1);
  else if (e.key === "x") setOctave(octave + 1);
});
addEventListener("keyup", e => release("k" + e.key.toLowerCase()));
addEventListener("blur", allOff);
document.addEventListener("visibilitychange", () => { if (document.hidden) { allOff(); send("panic"); } });
addEventListener("resize", () => { allOff(); buildKeys(); });

// ---- MIDI in (Web MIDI: Chrome / Edge / Firefox; not Safari) ----
// Knobs on the controller: CC1 mod wheel and CC74 -> cutoff, CC71 resonance, CC7 volume,
// CC73 attack, CC72 release, CC91 reverb, CC94 echo. CC64 sustain pedal, pitch bend +/-2 semitones.
const CC_MAP = {1:"cutoff", 74:"cutoff", 71:"resonance", 7:"volume", 73:"attack", 72:"release", 91:"reverbMix", 94:"echoMix"};
const midiChan = document.getElementById("midiChan");
for (let c = 1; c <= 16; c++) midiChan.add(new Option("Channel " + c, c - 1));
const midiStatus = document.getElementById("midiStatus"), midiLed = document.getElementById("midiLed");
const midiHelp = document.getElementById("midiHelp");
let sustain = false;
const sustained = new Set();   // MIDI notes released while the pedal was down
let ledTimer;
function blink() { midiLed.classList.add("hit"); clearTimeout(ledTimer); ledTimer = setTimeout(() => midiLed.classList.remove("hit"), 80); }

function onMidi(e) {
  const [st, d1 = 0, d2 = 0] = e.data;
  const type = st & 0xf0, ch = st & 0x0f;
  if (type < 0x80 || type > 0xe0) return;                 // ignore clock / system messages
  if (+midiChan.value >= 0 && ch !== +midiChan.value) return;
  blink();
  if (type === 0x90 && d2 > 0) { sustained.delete(d1); press("m" + d1, d1, d2); }
  else if (type === 0x80 || type === 0x90) { if (sustain) sustained.add(d1); else release("m" + d1); }
  else if (type === 0xb0) {
    if (d1 === 64) {                                        // sustain pedal
      sustain = d2 >= 64;
      if (!sustain) { for (const n of sustained) release("m" + n); sustained.clear(); }
    } else if (d1 === 123 || d1 === 120) { allOff(); send("panic"); }
    else if (CC_MAP[d1]) {
      const k = CC_MAP[d1];
      state[k] = d2 / 127; sliders[k].value = state[k];
      if (!pending.size) requestAnimationFrame(flush); pending.add(k);
    }
  } else if (type === 0xe0) {                               // pitch bend
    send("bend " + ((((d2 << 7) | d1) - 8192) / 8192).toFixed(3));
  }
}

function listInputs(access) {
  const names = [];
  for (const input of access.inputs.values()) { input.onmidimessage = onMidi; names.push(input.name); }
  midiStatus.textContent = names.length ? names.join(", ") : "No MIDI device found. Plug one in.";
}

function midiBlockedHelp(reason) {
  const origin = location.origin;
  midiHelp.style.display = "block";
  midiHelp.innerHTML = reason + "<br><br>Browsers only allow MIDI on secure (https) pages. To allow it for this page in " +
    "<b>Chrome or Edge</b> (computer or Android): open <code>chrome://flags/#unsafely-treat-insecure-origin-as-secure</code>, " +
    "add <code>" + origin + "</code>, set it to Enabled, relaunch, then reload this page. " +
    "Safari on iPhone and iPad doesn't support web MIDI.";
}

document.getElementById("midiBtn").onclick = async () => {
  midiHelp.style.display = "none";
  if (!navigator.requestMIDIAccess) {
    return midiBlockedHelp(window.isSecureContext ? "This browser doesn't support web MIDI." : "MIDI is blocked on this page.");
  }
  try {
    const access = await navigator.requestMIDIAccess();
    listInputs(access);
    access.onstatechange = () => listInputs(access);
    document.getElementById("midiBtn").textContent = "MIDI on";
  } catch (err) {
    midiBlockedHelp("MIDI access was refused (" + err.name + ").");
  }
};
// Reconnect automatically if MIDI was allowed before.
navigator.permissions?.query({name: "midi"}).then(p => { if (p.state === "granted") document.getElementById("midiBtn").click(); }).catch(() => {});

buildKeys();
connect();
</script>
</body>
</html>
)HTML";
