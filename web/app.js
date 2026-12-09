// The synth's page. PARAMS (the parameter table) is put in front of this file by
// tools/build.py, straight from src/engine/param_list.h. Messages mirror protocol.h.
const PROTOCOL = 1;
const MSG = {NOTE_ON:1, NOTE_OFF:2, PARAMS:3, BEND:4, PANIC:5, HELLO:0x80, STATE:0x81, METER:0x90};
const CH = 0;                                  // the channel being played and edited
const ID = {};                                 // parameter name -> number
PARAMS.forEach((p, i) => ID[p.name] = i);
const state = PARAMS.map(p => p.def);          // a copy of the board's settings; the board is in charge

const PRESETS = {
  Pad:   {wave:2, attack:.7, decay:.6, sustain:.8, release:.75, cutoff:.5, resonance:.2, detune:.6, echoMix:.25, echoTime:.6, echoFeedback:.45, reverbMix:.5, reverbSize:.85, reverbDamp:.4},
  Bass:  {wave:3, attack:0, decay:.35, sustain:.5, release:.2, cutoff:.35, resonance:.55, detune:.15, echoMix:0, echoTime:.3, echoFeedback:.2, reverbMix:.08, reverbSize:.3, reverbDamp:.7},
  Lead:  {wave:2, attack:.05, decay:.4, sustain:.75, release:.35, cutoff:.75, resonance:.35, detune:.3, echoMix:.2, echoTime:.45, echoFeedback:.35, reverbMix:.25, reverbSize:.6, reverbDamp:.5},
  Pluck: {wave:1, attack:0, decay:.3, sustain:0, release:.35, cutoff:.6, resonance:.4, detune:.1, echoMix:.2, echoTime:.5, echoFeedback:.4, reverbMix:.35, reverbSize:.7, reverbDamp:.3},
  Organ: {wave:0, attack:.05, decay:.2, sustain:1, release:.15, cutoff:.9, resonance:0, detune:.4, echoMix:.1, echoTime:.35, echoFeedback:.2, reverbMix:.3, reverbSize:.65, reverbDamp:.5},
};
let octave = 4;
const $ = id => document.getElementById(id);

// ---- connection ----
let ws, outdated = false;
function send(bytes) { if (ws && ws.readyState === 1 && !outdated) ws.send(bytes); }
const sendNoteOn = (note, vel) => send(Uint8Array.of(MSG.NOTE_ON, CH, note, vel));
const sendNoteOff = note => send(Uint8Array.of(MSG.NOTE_OFF, CH, note));
const sendPanic = () => send(Uint8Array.of(MSG.PANIC));
function sendBend(x) {                         // -1..1 = -2..+2 semitones
  const d = new DataView(new ArrayBuffer(4));
  d.setUint8(0, MSG.BEND); d.setUint8(1, CH);
  d.setInt16(2, Math.max(-8192, Math.min(8191, Math.round(x * 8192))), true);
  send(d.buffer);
}
function sendParams(ids) {
  const d = new DataView(new ArrayBuffer(2 + 5 * ids.length));
  d.setUint8(0, MSG.PARAMS); d.setUint8(1, CH);
  ids.forEach((id, i) => { d.setUint8(2 + 5 * i, id); d.setFloat32(3 + 5 * i, state[id], true); });
  send(d.buffer);
}

function connect() {
  ws = new WebSocket(`ws://${location.hostname || "192.168.4.1"}:81/`);
  ws.binaryType = "arraybuffer";
  ws.onopen = () => $("dot").classList.add("on");
  ws.onmessage = e => {
    if (typeof e.data === "string") return;
    const d = new DataView(e.data);
    switch (d.getUint8(0)) {
      case MSG.HELLO:                          // the board's firmware must match this page
        outdated = d.getUint8(1) !== PROTOCOL || d.getUint8(2) !== PARAMS.length;
        if (outdated) showMeter("This page is older than the synth's firmware. Reload it.", true);
        break;
      case MSG.STATE:                          // the board's settings, sent when we connect
        if (outdated) break;
        for (let i = 0; i < PARAMS.length; i++) show(i, d.getFloat32(2 + 4 * i, true));
        selectPreset(null);
        break;
      case MSG.PARAMS:                         // changed on another page or a MIDI controller
        if (outdated) break;
        for (let o = 2; o + 5 <= d.byteLength; o += 5) if (d.getUint8(o) < PARAMS.length) show(d.getUint8(o), d.getFloat32(o + 1, true));
        selectPreset(null);
        break;
      case MSG.METER: onMeter(d); break;
    }
  };
  ws.onclose = () => { $("dot").classList.remove("on"); showMeter("Not connected"); setTimeout(connect, 1000); };
}

// ---- meter ----
function showMeter(text, warn = false) { $("meter").textContent = text; $("meter").classList.toggle("warn", warn); }
function onMeter(d) {
  if (outdated) return;
  const pct = o => d.getUint16(o, true) / 100;
  const cpu = pct(1), peak = pct(3), perVoice = pct(5), fx = pct(7);
  const voices = d.getUint8(9), maxVoices = d.getUint8(10), dropouts = d.getUint32(11, true);
  showMeter(`CPU ${cpu.toFixed(0)}% (peak ${peak.toFixed(0)}%) · ${voices}/${maxVoices} voices` +
    (voices ? ` · ${perVoice.toFixed(2)}% per voice` : "") +
    ` · effects ${fx.toFixed(1)}% · dropouts ${dropouts}`, peak >= 90);
}

// ---- controls, built from the parameter table ----
function realValue(p, v) { return p.curve === "EXP" ? p.lo * Math.pow(p.hi / p.lo, v) : p.lo + (p.hi - p.lo) * v; }
function valueText(p, v) {
  const x = realValue(p, v);
  if (p.unit === "s") return x < 1 ? Math.round(x * 1000) + " ms" : x.toFixed(2) + " s";
  if (p.unit === "Hz") return x < 1000 ? Math.round(x) + " Hz" : (x / 1000).toFixed(1) + " kHz";
  if (p.unit === "%") return Math.round(x) + "%";
  return x.toFixed(1) + " " + p.unit;
}
const widgets = [];                            // parameter number -> function that shows a value
function show(id, v) { state[id] = v; widgets[id](v); }

const pending = new Set();
function flush() { sendParams([...pending]); pending.clear(); }
function setParam(id, v) {                     // a change made here: show it, then tell the board
  show(id, v);
  if (!pending.size) requestAnimationFrame(flush);
  pending.add(id);
}

const groups = {};
PARAMS.forEach((p, id) => {
  let fs = groups[p.group];
  if (!fs) {
    fs = groups[p.group] = document.createElement("fieldset");
    fs.innerHTML = `<legend>${p.group}</legend>`;
    $("groups").appendChild(fs);
  }
  if (p.curve === "ENUM") {
    const row = document.createElement("div");
    row.className = "choice";
    row.innerHTML = `<span>${p.label}</span><span class="row"></span>`;
    const buttons = p.choices.map((name, i) => {
      const b = document.createElement("button");
      b.textContent = name;
      b.onclick = () => { setParam(id, i); selectPreset(null); };
      row.lastChild.appendChild(b);
      return b;
    });
    widgets[id] = v => buttons.forEach((b, i) => b.classList.toggle("sel", i === Math.round(v)));
    fs.appendChild(row);
  } else {
    const l = document.createElement("label");
    l.innerHTML = `<span>${p.label}</span><input type="range" min="0" max="1" step="0.001"><output></output>`;
    const input = l.querySelector("input"), out = l.querySelector("output");
    input.oninput = () => { setParam(id, +input.value); selectPreset(null); };
    widgets[id] = v => { if (+input.value !== v) input.value = v; out.textContent = valueText(p, v); };
    fs.appendChild(l);
  }
  widgets[id](state[id]);
});

const presetButtons = {};
function selectPreset(name) { for (const k in presetButtons) presetButtons[k].classList.toggle("sel", k === name); }
for (const name in PRESETS) {
  const b = presetButtons[name] = document.createElement("button");
  b.textContent = name;
  b.onclick = () => {
    const ids = Object.keys(PRESETS[name]).filter(k => k in ID).map(k => { show(ID[k], PRESETS[name][k]); return ID[k]; });
    sendParams(ids);
    selectPreset(name);
  };
  $("presets").appendChild(b);
}
$("panic").onclick = () => { sendPanic(); sustained.clear(); for (const k of Object.values(keyEls)) k.classList.remove("down"); };
function setOctave(o) { allOff(); octave = Math.max(1, Math.min(7, o)); $("oct").textContent = "Oct " + octave; buildKeys(); }
$("octDown").onclick = () => setOctave(octave - 1);
$("octUp").onclick = () => setOctave(octave + 1);

// ---- keyboard ----
const keysEl = $("keys");
let keyEls = {};
const held = new Map();       // source (pointer id or computer key) -> midi note
const noteCount = {};         // note -> how many sources hold it
function press(src, note, vel = 100) {
  if (held.get(src) === note) return;
  release(src);
  held.set(src, note);
  noteCount[note] = (noteCount[note] || 0) + 1;
  if (noteCount[note] === 1) { sendNoteOn(note, vel); keyEls[note]?.classList.add("down"); }
}
function release(src) {
  if (!held.has(src)) return;
  const note = held.get(src); held.delete(src);
  if (--noteCount[note] === 0) { sendNoteOff(note); keyEls[note]?.classList.remove("down"); }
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
document.addEventListener("visibilitychange", () => { if (document.hidden) { allOff(); sendPanic(); } });
addEventListener("resize", () => { allOff(); buildKeys(); });

// ---- MIDI in (Web MIDI: Chrome / Edge / Firefox; not Safari) ----
// Knobs on the controller follow the parameter table (CC74 cutoff, CC71 resonance, CC7 volume,
// CC73 attack, CC72 release, CC91 reverb, CC94 echo), plus CC1 mod wheel -> cutoff.
// CC64 sustain pedal, pitch bend +/-2 semitones.
const CC_MAP = {1: ID.cutoff};
PARAMS.forEach((p, id) => { if (p.cc >= 0) CC_MAP[p.cc] = id; });
const midiChan = $("midiChan");
for (let c = 1; c <= 16; c++) midiChan.add(new Option("Channel " + c, c - 1));
const midiStatus = $("midiStatus"), midiLed = $("midiLed");
const midiHelp = $("midiHelp");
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
    } else if (d1 === 123 || d1 === 120) { allOff(); sendPanic(); }
    else if (d1 in CC_MAP) {
      const id = CC_MAP[d1], p = PARAMS[id];
      setParam(id, p.curve === "ENUM" ? Math.round(d2 / 127 * p.hi) : d2 / 127);
    }
  } else if (type === 0xe0) {                               // pitch bend
    sendBend((((d2 << 7) | d1) - 8192) / 8192);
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

$("midiBtn").onclick = async () => {
  midiHelp.style.display = "none";
  if (!navigator.requestMIDIAccess) {
    return midiBlockedHelp(window.isSecureContext ? "This browser doesn't support web MIDI." : "MIDI is blocked on this page.");
  }
  try {
    const access = await navigator.requestMIDIAccess();
    listInputs(access);
    access.onstatechange = () => listInputs(access);
    $("midiBtn").textContent = "MIDI on";
  } catch (err) {
    midiBlockedHelp("MIDI access was refused (" + err.name + ").");
  }
};
// Reconnect automatically if MIDI was allowed before.
navigator.permissions?.query({name: "midi"}).then(p => { if (p.state === "granted") $("midiBtn").click(); }).catch(() => {});

buildKeys();
connect();
