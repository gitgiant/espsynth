// The synth's page. PARAMS (the parameter table) is put in front of this file by
// tools/build.py, straight from src/engine/param_list.h. Messages mirror protocol.h.
// The page's script is this file, then the piano roll (roll.js, roll_tools.js, roll_view.js, roll_pointer.js), the playlist (playlist.js, playlist_view.js, auto.js), the Song tab (midifile.js, files.js), then start.js (the order is in tools/build.py).
const PROTOCOL = 11;
const MSG = {NOTE_ON:1, NOTE_OFF:2, PARAMS:3, BEND:4, PANIC:5, SCOPE:6, PATCH_SAVE:0x10, PATCH_LOAD:0x11, PATCH_DELETE:0x12, SONG_SAVE:0x13, SONG_LOAD:0x14, SONG_DELETE:0x15, SONG_NEW:0x16, AUTO:0x25,
             SEQ_EDIT:0x20, SEQ_LENGTH:0x21, TRANSPORT:0x22, PL_EDIT:0x23, PL_MUTE:0x24, RECORD:0x26, PING:0x27, PONG:0x93, REC_NOTES:0x94,
             HELLO:0x80, STATE:0x81, PATCH_LIST:0x82, NOTICE:0x83, PATTERN:0x84, PLAYLIST:0x85, SONG_LIST:0x86, SAMPLE_LIST:0x87, TABLE_LIST:0x88, METER:0x90, SCOPE_DATA:0x91, PLAYHEAD:0x92};
const CHANNELS = 8;
let CH = 0;                                    // the channel being played and edited
const ID = {};                                 // parameter name -> number
PARAMS.forEach((p, i) => ID[p.name] = i);
// A copy of the board's settings (the board is in charge): state[channel][parameter].
// Scope "P" = the channel's patch, "M" = its mixer strip, "G" = global (kept in channel 0's row).
const state = Array.from({length: CHANNELS}, () => PARAMS.map(p => p.def));
const rowOf = (ch, id) => PARAMS[id].scope === "G" ? 0 : ch;

// Starting points for a channel's patch. Anything not listed is the parameter's default.
// Knob positions are 0..1 (.5 is the middle of a two-way knob); choices count from 0.
// Matrix slot 1 is left alone: by default it makes the mod wheel add vibrato.
// The drums are tuned for the page's keys (C4 and up) and use slot 3 (velocity to volume) to
// be as loud as the rest. tools/preset_check.py measures them all.
const PRESETS = {
  Pad:     {o2Fine:.62, o3Oct:3, o3Level:.4, unison:1, uniDetune:.35, attack:.7, decay:.6, sustain:.8, release:.75,
            cutoff:.45, resonance:.2, filterEnv:.6, fAttack:.8, fDecay:.7, fSustain:.6, fRelease:.7,
            l2Rate:.25, m2Src:2, m2Dst:5, m2Amt:.53},
  Strings: {o1Wave:3, o2Wave:3, o2Fine:.58, attack:.6, decay:.6, sustain:.85, release:.65, cutoff:.6, resonance:.1,
            l2Rate:.4, m2Src:2, m2Dst:4, m2Amt:.8},
  Super:   {o2Fine:.5, o2Oct:3, o2Level:.6, unison:3, uniDetune:.5, attack:.1, decay:.5, sustain:.8, release:.5, cutoff:.7, resonance:.15},
  Bass:    {o1Wave:3, o2Wave:3, o2Fine:.53, sub:.6, attack:0, decay:.35, sustain:.5, release:.2,
            filterType:1, cutoff:.25, resonance:.45, filterEnv:.75, fDecay:.35, fSustain:.15, fRelease:.2},
  // Mono, legato with a short glide: notes played over each other slide (a 303-style line).
  Acid:    {o2Level:0, play:2, glide:.39, attack:0, decay:.35, sustain:.5, release:.15, filterType:1, cutoff:.3, resonance:.65,
            filterEnv:.8, fDecay:.35, fSustain:0, fRelease:.2},
  Lead:    {o2Fine:.56, attack:.05, decay:.4, sustain:.75, release:.35, cutoff:.6, resonance:.35, keyTrack:.5, filterEnv:.6, fDecay:.5},
  Sync:    {o1Level:0, o2Sync:1, o2Fine:.5, o2Semi:19/24, o3Level:.7, attack:.02, decay:.5, sustain:.8, release:.3, cutoff:.85, resonance:.1,
            e1Decay:.6, e1Sustain:.25, m2Src:3, m2Dst:2, m2Amt:.82},
  Pluck:   {o2Fine:.53, attack:0, decay:.3, sustain:0, release:.35, cutoff:.35, resonance:.4, keyTrack:.5,
            filterEnv:.8, fDecay:.3, fSustain:0, fRelease:.35},
  Organ:   {o1Wave:0, o2Wave:0, o2Fine:.5, o2Oct:3, o2Level:.6, o3Wave:0, o3Oct:4, o3Level:.3,
            attack:.05, decay:.2, sustain:1, release:.15, cutoff:.9, resonance:0},
  Bell:    {o1Wave:0, o2Wave:0, o1Level:.4, o2Level:0, o2Fine:.5, o2Oct:3, o2Semi:19/24, ring:1,
            attack:0, decay:.75, sustain:0, release:.75, cutoff:.9, resonance:0},
  Kick:    {o1Wave:0, o1Oct:0, o2Wave:0, o2Oct:0, o2Fine:.5, attack:0, decay:.52, sustain:0, release:.45, cutoff:1, resonance:0,
            e1Decay:.27, e1Release:.27, m2Src:3, m2Dst:1, m2Amt:.87, m3Src:5, m3Dst:7, m3Amt:1},
  Snare:   {o1Wave:1, o1Oct:1, o1Semi:.75, o2Level:0, noise:1, attack:0, decay:.42, sustain:0, release:.38,
            filterType:3, cutoff:.33, resonance:.1, e1Decay:.2, e1Release:.2, m2Src:3, m2Dst:1, m2Amt:.75, m3Src:5, m3Dst:7, m3Amt:1},
  // FM (mode 1): Ratio counts choices (0 is a half, then 1, 2, 3 ...); velocity makes them brighter.
  EPiano:  {mode:1, fmAlgo:4, f2Level:.32, f2Decay:.8, f2Sustain:.15,
            f3Level:.7, f3Decay:.7, f3Sustain:0, f4Ratio:14, f4Level:.35, f4Decay:.45, f4Sustain:0,
            attack:0, decay:1, sustain:0, release:.4, cutoff:1, resonance:0, m2Src:5, m2Dst:12, m2Amt:.85},
  Slap:    {mode:1, fmAlgo:0, f1Ratio:0, f2Ratio:0, f2Level:.5, f2Decay:.5, f2Sustain:.3, f3Level:.4, f3Decay:.35, f3Sustain:0,
            fmFeedback:.3, f4Level:.3, f4Decay:.3, f4Sustain:0,
            attack:0, decay:.6, sustain:.6, release:.2, cutoff:1, resonance:0, m2Src:5, m2Dst:12, m2Amt:.8},
  Chime:   {mode:1, fmAlgo:4, f1Decay:.95, f1Sustain:0, f2Ratio:3, f2Fine:.1667, f2Level:.45, f2Decay:.9, f2Sustain:0,
            f3Ratio:4, f3Level:.55, f3Decay:.8, f3Sustain:0, f4Ratio:11, f4Level:.35, f4Decay:.7, f4Sustain:0,
            attack:0, decay:1, sustain:0, release:.85, cutoff:1, resonance:0},
  // Pluck (mode 2): the string fades by itself, so the amp envelope only stops it when the key is let go.
  Guitar:  {mode:2, plDecay:.75, plDamp:.35, plTone:.6, o1Oct:1, attack:0, sustain:1, release:.3, cutoff:.85, resonance:0, keyTrack:.5},
  Harp:    {mode:2, plDecay:.85, plDamp:.12, plTone:.35, attack:0, sustain:1, release:.65, cutoff:.9, resonance:0},
  // Wavetable (mode 3): Table counts choices; something moves the Position.
  Sweep:   {mode:3, wtTable:3, wtPos:.1, o1Level:.7, o2Level:.6, o2Fine:.56, e1Decay:.7, e1Sustain:.2, m2Src:3, m2Dst:13, m2Amt:.9,
            attack:0, decay:.6, sustain:.7, release:.4, cutoff:.9, resonance:0},
  Vox:     {mode:3, wtTable:4, wtPos:.5, o2Level:.7, unison:1, uniDetune:.3, l2Rate:.3, m2Src:2, m2Dst:13, m2Amt:.75,
            attack:.6, decay:.6, sustain:.85, release:.65, cutoff:.85, resonance:0},
  Glass:   {mode:3, wtTable:6, wtPos:.2, o2Oct:3, o2Fine:.5, o2Level:.4, m2Src:5, m2Dst:13, m2Amt:.8,
            attack:0, decay:.8, sustain:0, release:.75, cutoff:1, resonance:0},
  Hat:     {o1Level:0, o2Level:0, noise:1, attack:0, decay:.25, sustain:0, release:.25, filterType:3, cutoff:.9, resonance:.3, m3Src:5, m3Dst:7, m3Amt:1},
};
let octave = 4;
const $ = id => document.getElementById(id);
const el = (tag, cls, html) => { const e = document.createElement(tag); if (cls) e.className = cls; if (html) e.innerHTML = html; return e; };

// ---- connection ----
let ws, outdated = false;
function send(bytes) { if (ws && ws.readyState === 1 && !outdated) ws.send(bytes); }
// Notes carry when they were played, in the board's clock, so that a recording can take the Wi-Fi
// lag off. The page learns the board's clock by pinging it once a second: of the last 10 answers,
// the quickest round trip gives the offset (the board answered half way through it).
const clock = {pings: new Map(), seen: [], offset: null, n: 0};
function ping() {
  const id = ++clock.n >>> 0, d = new DataView(new ArrayBuffer(6));
  d.setUint8(0, MSG.PING); d.setUint32(2, id, true);
  clock.pings.set(id, performance.now());
  send(d.buffer);
}
function onPong(d) {
  const id = d.getUint32(1, true), t0 = clock.pings.get(id);
  if (t0 === undefined) return;
  clock.pings.delete(id);
  const rtt = performance.now() - t0;
  clock.seen.push({rtt, offset: d.getUint32(5, true) - (t0 + rtt / 2) * 1000});
  if (clock.seen.length > 10) clock.seen.shift();
  clock.offset = clock.seen.reduce((a, b) => b.rtt < a.rtt ? b : a).offset;
}
const boardTime = (ms = performance.now()) => clock.offset === null ? null : (((Math.round(ms * 1000 + clock.offset) % 2 ** 32) + 2 ** 32) % 2 ** 32);
function sendNote(bytes) {
  const t = boardTime(), d = new DataView(new ArrayBuffer(bytes.length + (t === null ? 0 : 4)));
  bytes.forEach((b, i) => d.setUint8(i, b));
  if (t !== null) d.setUint32(bytes.length, t, true);
  send(d.buffer);
}
const sendNoteOn = (ch, note, vel) => sendNote([MSG.NOTE_ON, ch, note, vel]);
const sendNoteOff = (ch, note) => sendNote([MSG.NOTE_OFF, ch, note]);
const sendPanic = () => send(Uint8Array.of(MSG.PANIC));
function sendBend(x) {                         // -1..1 = -2..+2 semitones
  const d = new DataView(new ArrayBuffer(4));
  d.setUint8(0, MSG.BEND); d.setUint8(1, CH);
  d.setInt16(2, Math.max(-8192, Math.min(8191, Math.round(x * 8192))), true);
  send(d.buffer);
}
function sendParams(ch, ids) {
  const d = new DataView(new ArrayBuffer(2 + 5 * ids.length));
  d.setUint8(0, MSG.PARAMS); d.setUint8(1, ch);
  ids.forEach((id, i) => { d.setUint8(2 + 5 * i, id); d.setFloat32(3 + 5 * i, state[rowOf(ch, id)][id], true); });
  send(d.buffer);
}
function sendPatch(type, name) { send(Uint8Array.of(type, CH, ...new TextEncoder().encode(name))); }
const textFrom = (d, at) => new TextDecoder().decode(new Uint8Array(d.buffer, at));

function connect() {
  ws = new WebSocket(`ws://${location.hostname || "192.168.4.1"}:81/`);
  ws.binaryType = "arraybuffer";
  ws.onopen = () => {
    $("dot").classList.add("on");
    clock.seen = []; clock.offset = null;
    for (let i = 0; i < 5; i++) setTimeout(ping, 100 * i);
  };
  ws.onmessage = e => {
    if (typeof e.data === "string") return;
    const d = new DataView(e.data);
    const type = d.getUint8(0);
    if (type === MSG.HELLO) {                  // the board's firmware must match this page
      outdated = d.getUint8(1) !== PROTOCOL || d.getUint8(2) !== PARAMS.length || d.getUint8(3) !== CHANNELS;
      if (outdated) showMeter("This page is older than the synth's firmware. Reload it.", true);
      else filesOnHello();
      return;
    }
    if (outdated) return;
    switch (type) {
      case MSG.STATE: {                        // one channel's settings: on connect, or after a patch load
        const ch = d.getUint8(1);
        if (ch >= CHANNELS) break;
        for (let i = 0; i < PARAMS.length; i++) show(ch, i, d.getFloat32(2 + 4 * i, true));
        if (ch === CH) selectPreset(null);
        break;
      }
      case MSG.PARAMS: {                       // changed on another page or a MIDI controller
        const ch = d.getUint8(1);
        if (ch >= CHANNELS) break;
        // A change made here and not sent yet wins (it is sent with the value then shown, so an
        // automation move that crossed it would otherwise be sent back to the board).
        for (let o = 2; o + 5 <= d.byteLength; o += 5)
          if (d.getUint8(o) < PARAMS.length && !pending.has(ch * 256 + d.getUint8(o))) show(ch, d.getUint8(o), d.getFloat32(o + 1, true));
        if (ch === CH) selectPreset(null);
        break;
      }
      case MSG.PATCH_LIST: showPatchList(d.byteLength > 1 ? textFrom(d, 1).split("\n") : []); break;
      case MSG.SONG_LIST: filesOnSongList(d); break;
      case MSG.SAMPLE_LIST: samplerOnList(d); break;
      case MSG.TABLE_LIST: tablesOnList(d); break;
      case MSG.NOTICE: notice(textFrom(d, 2), d.getUint8(1) === 1); break;
      case MSG.METER: onMeter(d); break;
      case MSG.PATTERN: rollOnPattern(d); break;
      case MSG.SEQ_EDIT: rollOnEdit(d); break;
      case MSG.SEQ_LENGTH: rollOnLength(d); break;
      case MSG.PLAYHEAD: rollOnPlayhead(d); break;
      case MSG.PLAYLIST: plOnList(d); break;
      case MSG.PL_EDIT: plOnEdit(d); break;
      case MSG.PL_MUTE: plOnMute(d); break;
      case MSG.AUTO: autoOnMsg(d); break;
      case MSG.PONG: onPong(d); break;
      case MSG.REC_NOTES: rollOnRecNotes(d); break;
    }
  };
  ws.onclose = () => { $("dot").classList.remove("on"); showMeter("Not connected"); setTimeout(connect, 1000); };
}

// ---- meter and notices ----
const levelBars = [];                          // channel -> elements whose height or opacity shows its level
function showMeter(text, warn = false) { $("meter").textContent = text; $("meter").classList.toggle("warn", warn); }
function onMeter(d) {
  const pct = o => d.getUint16(o, true) / 100;
  const cpu = pct(1), peak = pct(3), perVoice = pct(5), fx = pct(7);
  const voices = d.getUint8(9), maxVoices = d.getUint8(10), dropouts = d.getUint32(11, true);
  // After the channel levels: what the insert effects cost, and the second core's share of the work.
  const more = 15 + CHANNELS, inserts = pct(more), second = pct(more + 2);
  showMeter(`CPU ${cpu.toFixed(0)}% (peak ${peak.toFixed(0)}%)` + (second >= 0.5 ? ` + ${second.toFixed(0)}% on the second core` : "") +
    ` · ${voices}/${maxVoices} voices` + (voices ? ` · ${perVoice.toFixed(2)}% per voice` : "") +
    ` · mixer and effects ${fx.toFixed(1)}%` + (inserts >= 0.05 ? ` (inserts ${inserts.toFixed(1)}%)` : "") + ` · dropouts ${dropouts}`, peak >= 90);
  for (let ch = 0; ch < CHANNELS; ch++) {
    const level = Math.min(1, d.getUint8(15 + ch) / 255);
    for (const b of levelBars[ch] || []) {
      if (b.parentNode.className === "bar") b.style.height = level * 100 + "%"; else b.style.opacity = level ? .35 + .65 * level : 0;
    }
  }
}
let noticeTimer;
function notice(text, warn = false) {
  const n = $("notice");
  n.textContent = text; n.className = "on" + (warn ? " warn" : "");
  clearTimeout(noticeTimer); noticeTimer = setTimeout(() => n.className = "", warn ? 5000 : 2500);
}

// ---- controls, built from the parameter table ----
const NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const keyName = k => NAMES[k % 12] + (Math.floor(k / 12) - 1);   // MIDI key 60 is C4
function realValue(p, v) { return p.curve === "EXP" ? p.lo * Math.pow(p.hi / p.lo, v) : p.lo + (p.hi - p.lo) * v; }
function valueText(p, v) {
  const x = realValue(p, v);
  if (p.name === "glide" && v === 0) return "Off";      // the one knob whose bottom is Off (param_list.h)
  if (p.unit === "s") return x < 1 ? Math.round(x * 1000) + " ms" : x.toFixed(2) + " s";
  if (p.unit === "Hz") return x < 10 ? x.toFixed(2) + " Hz" : x < 1000 ? Math.round(x) + " Hz" : (x / 1000).toFixed(1) + " kHz";
  if (p.unit === "st") return (x > 0 ? "+" : "") + Math.round(x) + " st";
  if (p.unit === "key") return keyName(Math.round(x));
  if (p.unit === "%") return Math.round(x) + "%";
  if (p.unit === "x") return "x " + x.toFixed(3);
  if (p.unit === "dB") return (x > 0.05 ? "+" : "") + x.toFixed(1) + " dB";
  if (p.unit === ":1") return x.toFixed(x < 10 ? 1 : 0) + ":1";
  if (p.unit === "pan") return Math.abs(x) < 1 ? "C" : (x < 0 ? "L" : "R") + Math.round(Math.abs(x));
  return x.toFixed(1) + " " + p.unit;
}

// Every control on the page registers here. `ch` is the channel it shows, or null for the
// controls of the Synth tab, which show whichever channel is selected.
const widgets = PARAMS.map(() => []);
function refresh(ch, id) {
  const row = rowOf(ch, id);
  for (const w of widgets[id]) if (w.ch === null ? row === CH : w.ch === row) w.show(state[row][id]);
}
function show(ch, id, v) { state[rowOf(ch, id)][id] = v; refresh(ch, id); }

const pending = new Map();                     // changes waiting for the next animation frame
function flush() {
  const byChannel = {};
  for (const [ch, id] of pending.values()) (byChannel[ch] = byChannel[ch] || []).push(id);
  pending.clear();
  for (const ch in byChannel) sendParams(+ch, byChannel[ch]);
}
function setParam(ch, id, v) {                 // a change made here: show it, then tell the board
  show(ch, id, v);
  if (ch === CH && PARAMS[id].scope === "P") selectPreset(null);
  if (!pending.size) requestAnimationFrame(flush);
  pending.set(ch * 256 + id, [ch, id]);
}

// Wires a slider to a parameter. Double-click puts it back to its default.
function bindSlider(input, out, id, ch) {
  const p = PARAMS[id], at = () => ch === null ? CH : ch;
  input.min = 0; input.max = 1; input.step = p.unit === "st" || p.unit === "key" ? 1 / (p.hi - p.lo) : 0.001;   // whole semitones
  input.oninput = () => setParam(at(), id, +input.value);
  input.ondblclick = () => setParam(at(), id, p.def);
  widgets[id].push({ch, show: v => { if (+input.value !== v) input.value = v; if (out) out.textContent = valueText(p, v); input.title = p.label + " " + valueText(p, v); }});
}
// Wires an on/off button to a two-choice parameter.
function bindToggle(button, id, ch) {
  button.onclick = () => setParam(ch, id, state[ch][id] >= .5 ? 0 : 1);
  widgets[id].push({ch, show: v => button.classList.toggle("sel", v >= .5)});
}

// Wires a drop-down list to a parameter with choices.
function bindSelect(select, id, ch) {
  PARAMS[id].choices.forEach((name, i) => select.add(new Option(name, i)));
  select.onchange = () => setParam(ch === null ? CH : ch, id, +select.value);
  widgets[id].push({ch, show: v => { select.value = Math.round(v); }});
}

// A labelled control inside a group box (one box per parameter group). A few choices
// become a row of buttons, many become a drop-down list.
function addControl(parent, boxes, id, ch) {
  const p = PARAMS[id];
  let fs = boxes[p.group];
  if (!fs) { fs = boxes[p.group] = el("fieldset", "", `<legend>${p.group}</legend>`); parent.appendChild(fs); }
  const added = fs.childElementCount;
  if (p.curve === "ENUM" && p.choices.join("").length > 20) {
    const row = el("div", "choice", `<span>${p.label}</span><select></select>`);
    bindSelect(row.lastChild, id, ch);
    fs.appendChild(row);
  } else if (p.curve === "ENUM") {
    const row = el("div", p.choices.join("").length > 10 ? "choice tall" : "choice", `<span>${p.label}</span><span class="seg"></span>`);
    const buttons = p.choices.map((name, i) => {
      const b = el("button", "", name);
      b.onclick = () => setParam(ch === null ? CH : ch, id, i);
      row.lastChild.appendChild(b);
      return b;
    });
    widgets[id].push({ch, show: v => buttons.forEach((b, i) => b.classList.toggle("sel", i === Math.round(v)))});
    fs.appendChild(row);
  } else {
    const l = el("label", "", `<span>${p.label}</span><input type="range"><output></output>`);
    bindSlider(l.querySelector("input"), l.querySelector("output"), id, ch);
    fs.appendChild(l);
  }
  fs.children[added].dataset.param = p.name;
}
// The Synth tab has a Patch page (presets, saved patches, MIDI; it is in index.html) and three
// pages of boxes. A group that is not listed lands on the first of those.
const PAGES = {
  "Oscillators": ["Voice", "Wavetable", "Oscillator 1", "Oscillator 2", "Oscillator 3", "Mix", "Unison", "FM", "Operator 1", "Operator 2",
                  "Operator 3", "Operator 4", "Pluck", "Sampler"],
  "Filter and amp": ["Filter", "Filter envelope", "Amp envelope"],
  "Modulation": ["LFO 1", "LFO 2", "Mod envelope 1", "Mod envelope 2", "Mod matrix"],
};
const pageEls = {Patch: $("pagePatch")}, pageButtons = {};
function selectPage(name) { for (const k in pageEls) { pageEls[k].hidden = k !== name; pageButtons[k].classList.toggle("sel", k === name); } }
for (const name of ["Patch", ...Object.keys(PAGES)]) {
  if (!pageEls[name]) $("pages").appendChild(pageEls[name] = el("div", "groups"));
  pageButtons[name] = el("button", "", name);
  pageButtons[name].onclick = () => selectPage(name);
  $("pageTabs").appendChild(pageButtons[name]);
}
const pageOf = group => pageEls[Object.keys(PAGES).find(k => PAGES[k].includes(group)) || Object.keys(PAGES)[0]];

// The matrix is a box of its own: one line per slot (source, destination, amount).
function addMatrix(parent) {
  const fs = el("fieldset", "matrix", "<legend>Mod matrix</legend>");
  for (let n = 1; ID["m" + n + "Src"] !== undefined; n++) {
    const row = el("div", "slot", `<select title="Source"></select><select title="Destination"></select><input type="range"><output></output>`);
    bindSelect(row.children[0], ID["m" + n + "Src"], null);
    bindSelect(row.children[1], ID["m" + n + "Dst"], null);
    bindSlider(row.children[2], row.children[3], ID["m" + n + "Amt"], null);
    fs.appendChild(row);
  }
  parent.appendChild(fs);
}

// A channel's insert effects are the mixer parameters outside the strip itself. Their boxes sit
// under the strips and show the selected channel.
const patchBoxes = {}, globalBoxes = {}, insertBoxes = {};
PARAMS.forEach((p, id) => {
  if (p.scope === "P" && p.group !== "Mod matrix") addControl(pageOf(p.group), patchBoxes, id, null);
  if (p.scope === "M" && p.group !== "Mixer") addControl($("inserts"), insertBoxes, id, null);
  if (p.scope === "G" && p.group !== "Transport") addControl($("globals"), globalBoxes, id, 0);   // the tempo is in the header
});
addMatrix(pageOf("Mod matrix"));

// The Oscillators page shows only the boxes that the patch's Mode uses, and in them only the
// controls that do something. A plucked string has no oscillators, but oscillator 1's Octave,
// Semitone and Fine tune it, so those three stay. Wavetable oscillators have no wave of their own.
const OSC_BOXES = ["Oscillator 1", "Oscillator 2", "Oscillator 3"];
const MODE_BOXES = [[...OSC_BOXES, "Mix", "Unison"], ["FM", "Operator 1", "Operator 2", "Operator 3", "Operator 4"],
                    ["Pluck", "Oscillator 1"], ["Wavetable", ...OSC_BOXES, "Mix", "Unison"], ["Sampler", "Oscillator 1"]];
const UNUSED = [[], [], ["o1Wave", "o1Width", "o1Level"], ["o1Wave", "o1Width", "o2Wave", "o2Width", "o2Sync", "o3Wave", "o3Width"],
                ["o1Wave", "o1Width", "o1Level"]];
function showMode(mode) {
  mode = Math.round(mode);
  for (const group of new Set(MODE_BOXES.flat())) patchBoxes[group].hidden = !MODE_BOXES[mode].includes(group);
  patchBoxes["Oscillator 1"].firstChild.textContent = mode === 2 || mode === 4 ? "Tuning" : "Oscillator 1";
  for (const group of OSC_BOXES)
    for (const row of patchBoxes[group].children) if (row.dataset.param) row.hidden = UNUSED[mode].includes(row.dataset.param);
}
patchBoxes["Voice"].after(patchBoxes["Sampler"]);
patchBoxes["Voice"].after(patchBoxes["Wavetable"]);     // the table comes before the oscillators that play it
widgets[ID.mode].push({ch: null, show: showMode});
selectPage("Patch");
bindSlider($("wheel"), $("wheelOut"), ID.modWheel, null);

// ---- channels and the mixer ----
const chanButtons = [], strips = [];
const chHue = ch => [210, 25, 130, 285, 50, 335, 170, 95][ch];   // each channel's colour (its button, its ghost notes)
const chColor = (ch, a = 1) => `hsl(${chHue(ch)} 65% 62% / ${a})`;
for (let ch = 0; ch < CHANNELS; ch++) {
  const b = el("button", "", `${ch + 1}<i></i>`);
  b.onclick = () => selectChannel(ch);
  b.style.boxShadow = `inset 0 3px 0 ${chColor(ch)}`;
  $("chans").appendChild(b); chanButtons.push(b);

  const s = el("div", "strip",
    `<button class="name">${ch + 1}<i></i></button>` +
    `<div class="fader"><div class="bar"><i></i></div><input type="range" class="level"></div><output class="levelOut"></output>` +
    `<div class="cap"><span>Pan</span><output class="panOut"></output></div><input type="range" class="small pan">` +
    `<div class="ms"><button class="m" title="Mute">M</button><button class="s" title="Solo">S</button></div>` +
    `<div class="cap"><span>Echo</span></div><input type="range" class="small echo">` +
    `<div class="cap"><span>Reverb</span></div><input type="range" class="small rev">`);
  const q = c => s.querySelector(c);
  q(".name").onclick = () => selectChannel(ch);
  bindSlider(q(".level"), q(".levelOut"), ID.level, ch);
  bindSlider(q(".pan"), q(".panOut"), ID.pan, ch);
  bindSlider(q(".echo"), null, ID.echoSend, ch);
  bindSlider(q(".rev"), null, ID.reverbSend, ch);
  bindToggle(q(".m"), ID.mute, ch);
  bindToggle(q(".s"), ID.solo, ch);
  $("strips").appendChild(s); strips.push(s);
  levelBars[ch] = [q(".bar i"), b.querySelector("i"), q(".name i")];
}
function selectChannel(ch) {
  allOff();
  CH = ch;
  chanButtons.forEach((b, i) => b.classList.toggle("sel", i === ch));
  strips.forEach((s, i) => s.classList.toggle("cur", i === ch));
  $("insertsTitle").textContent = `Channel ${ch + 1} effects (drive, then EQ, compressor, chorus)`;
  PARAMS.forEach((p, id) => { if (p.scope !== "G") refresh(ch, id); });
  selectPreset(null);
  rollDraw();
}
// Tabs: Synth, Piano roll, Playlist, Mixer, Song. The piano roll and the playlist take the keyboard's place
// on the screen; opening one of them while stopped makes Play play its pattern or the song.
const TABS = ["Synth", "Roll", "Playlist", "Mixer", "Song"];
let tab = "Synth";
function selectTab(name) {
  tab = name;
  for (const t of TABS) { $("view" + t).hidden = t !== name; $("tab" + t).classList.toggle("sel", t === name); }
  document.body.classList.toggle("rolling", name === "Roll" || name === "Playlist");
  if ((name === "Roll" || name === "Playlist") && !play.on) setSongMode(name === "Playlist");
  if (name === "Roll") rollShown(); else if (name === "Playlist") plShown(); else { allOff(); buildKeys(); }
}
for (const t of TABS) $("tab" + t).onclick = () => selectTab(t);
for (let ch = 0; ch < CHANNELS; ch++) PARAMS.forEach((p, id) => refresh(ch, id));

// ---- presets and saved patches ----
const presetButtons = {};
function selectPreset(name) { for (const k in presetButtons) presetButtons[k].classList.toggle("sel", k === name); }
for (const name in PRESETS) {
  const b = presetButtons[name] = el("button", "", name);
  b.onclick = () => {
    const ids = [];
    PARAMS.forEach((p, id) => { if (p.scope === "P") { show(CH, id, name in PRESETS && p.name in PRESETS[name] ? PRESETS[name][p.name] : p.def); ids.push(id); } });
    sendParams(CH, ids);
    selectPreset(name);
  };
  $("presets").appendChild(b);
}
function showPatchList(names) {
  const list = $("patchList"), was = list.value;
  list.innerHTML = "";
  if (!names.length) list.add(new Option("(none saved)", ""));
  for (const n of names) list.add(new Option(n, n));
  if (names.includes(was)) list.value = was;
  $("patchLoad").disabled = $("patchDelete").disabled = !names.length;
  if (typeof filesShowPatches === "function") filesShowPatches(names);
}
showPatchList([]);
$("patchList").onchange = () => { $("patchName").value = $("patchList").value; };
$("patchLoad").onclick = () => { if ($("patchList").value) sendPatch(MSG.PATCH_LOAD, $("patchList").value); };
$("patchDelete").onclick = () => { const n = $("patchList").value; if (n && confirm(`Delete the patch "${n}"?`)) sendPatch(MSG.PATCH_DELETE, n); };
$("patchSave").onclick = () => {
  const n = $("patchName").value.trim();
  if (!/^[A-Za-z0-9 _-]{1,24}$/.test(n)) return notice("Patch names are 1 to 24 letters, digits, spaces, - or _", true);
  sendPatch(MSG.PATCH_SAVE, n);
};
// Typing a patch name must not play notes.
$("patchName").addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter") $("patchSave").click(); });
$("patchName").addEventListener("keyup", e => e.stopPropagation());

$("panic").onclick = () => { sendPanic(); held.clear(); for (const k in noteCount) delete noteCount[k]; sustained.clear(); for (const k of Object.values(keyEls)) k.classList.remove("down"); };
function setOctave(o) { allOff(); octave = Math.max(1, Math.min(7, o)); $("oct").textContent = "Oct " + octave; buildKeys(); }
$("octDown").onclick = () => setOctave(octave - 1);
$("octUp").onclick = () => setOctave(octave + 1);

// ---- keyboard ----
const keysEl = $("keys");
let keyEls = {};
const held = new Map();       // source (pointer id or computer key) -> midi note (always on channel CH)
const noteCount = {};         // note -> how many sources hold it
function press(src, note, vel = 100) {
  if (held.get(src) === note) return;
  release(src);
  held.set(src, note);
  noteCount[note] = (noteCount[note] || 0) + 1;
  if (noteCount[note] === 1) { sendNoteOn(CH, note, vel); keyEls[note]?.classList.add("down"); }
}
function release(src) {
  if (!held.has(src)) return;
  const note = held.get(src); held.delete(src);
  if (--noteCount[note] === 0) { sendNoteOff(CH, note); keyEls[note]?.classList.remove("down"); }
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

// Computer keyboard: A W S E D F T G Y H U J K O L P ; ' play notes, Z / X change octave,
// 1-8 pick the channel, R turns Record on and off.
const KEYMAP = "awsedftgyhujkolp;'";
addEventListener("keydown", e => {
  if (e.repeat || e.metaKey || e.ctrlKey || e.altKey || e.target.tagName === "INPUT") return;
  const key = e.key.toLowerCase(), i = KEYMAP.indexOf(key);
  if (i >= 0) press("k" + key, 12 * (octave + 1) + i);
  else if (key === "z") setOctave(octave - 1);
  else if (key === "x") setOctave(octave + 1);
  else if (key >= "1" && key <= "8") selectChannel(+key - 1);
  else if (key === "r") recordToggle();
});
setInterval(ping, 1000);
addEventListener("keyup", e => release("k" + e.key.toLowerCase()));
// Space starts and stops the sequencer (not while a button has the focus: Space would press it too).
addEventListener("keydown", e => {
  if (e.key !== " " || e.repeat || e.target.tagName === "INPUT" || e.target.tagName === "SELECT") return;
  e.preventDefault();
  transportToggle();
});
addEventListener("blur", allOff);
document.addEventListener("visibilitychange", () => { if (document.hidden) allOff(); });
addEventListener("resize", () => { allOff(); buildKeys(); });

// ---- MIDI in (Web MIDI: Chrome / Edge / Firefox; not Safari) ----
// A controller plugged into this device plays the selected channel. Its knobs follow the
// parameter table (CC1 mod wheel, CC74 cutoff, CC71 resonance, CC7 level, CC10 pan, CC73 attack,
// CC72 release, CC91 reverb send, CC94 echo send). CC64 sustain pedal, pitch bend +/-2 semitones.
const CC_MAP = {};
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
    } else if (d1 === 123 || d1 === 120) { $("panic").click(); }
    else if (d1 in CC_MAP) {
      const id = CC_MAP[d1], p = PARAMS[id];
      setParam(CH, id, p.curve === "ENUM" ? Math.round(d2 / 127 * p.hi) : d2 / 127);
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

