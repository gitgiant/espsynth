// ---- the Drum synth box (Mode: Drum synth) ----
// Twelve drums on one channel (src/engine/drums.cpp): a pad for each, which plays it and shows what was changed of
// it, on top of the channel's Kit, Tune, Decay and Snap. Not parameters, so kept and sent here (MSG_DRUMS).
const DRUMS = 12;
const DRUM_NAMES = ["Kick", "Rim", "Snare", "Clap", "Cowbell", "Low tom", "Closed hat", "Mid tom", "Shaker", "High tom", "Open hat", "Cymbal"];
const DRUM_FIELDS = ["kit", "tune", "decay", "tone", "snap", "level"];
const drumDefault = () => ({kit: 0, tune: 0, decay: 0, tone: 0, snap: 0, level: 100});
const drumSame = (a, b) => DRUM_FIELDS.every(f => a[f] === b[f]);
const drumSets = Array.from({length: CHANNELS}, () => Array.from({length: DRUMS}, drumDefault));
const DRUM_KITS = PARAMS[ID.drumKit].choices, drumMode = PARAMS[ID.mode].choices.indexOf("Drum synth");
const drumBox = patchBoxes["Drum synth"], drumPads = el("div", "drumPads"), drumOne = el("div", "drumOne");
let drumAt = 0;
drumBox.append(drumPads, drumOne);
const drumButtons = DRUM_NAMES.map((name, i) => {
  const b = drumPads.appendChild(el("button", "", name));
  let held = -1;
  b.addEventListener("pointerdown", e => { e.preventDefault(); drumAt = i; drumShow(); if (held < 0) sendNoteOn(held = CH, 36 + i, 110); });
  for (const ev of ["pointerup", "pointerleave", "pointercancel"]) b.addEventListener(ev, () => { if (held >= 0) sendNoteOff(held, 36 + i); held = -1; });
  return b;
});
drumOne.innerHTML = `<b></b><label><span>From</span><select title="This drum out of another kit"></select></label>` +
  [["tune", "Tune", -24, 24], ["decay", "Decay", -100, 100], ["tone", "Tone", -100, 100], ["snap", "Snap", -100, 100], ["level", "Level", 0, 200]].map(([f, name, lo, hi]) =>
    `<label><span>${name}</span><input type="range" data-f="${f}" min="${lo}" max="${hi}" step="1"><output></output></label>`).join("") + `<button>As the kit has it</button>`;
const drumFrom = drumOne.querySelector("select"), drumSliders = [...drumOne.querySelectorAll("input")];
drumFrom.append(new Option("The channel's kit", 0), ...DRUM_KITS.map((k, i) => new Option(k, i + 1)));
const drumText = (f, v) => f === "tune" ? `${v > 0 ? "+" : ""}${v} st` : f === "level" ? v + "%" : `${v > 0 ? "+" : ""}${v}%`;
const drumEdit = (f, v) => { drumSets[CH][drumAt][f] = v; drumShow(); drumSend(CH); };
drumFrom.onchange = () => drumEdit("kit", +drumFrom.value);
for (const s of drumSliders) {
  s.oninput = () => s.nextSibling.textContent = drumText(s.dataset.f, +s.value);
  s.onchange = () => drumEdit(s.dataset.f, +s.value);
}
drumOne.lastChild.onclick = () => { drumSets[CH][drumAt] = drumDefault(); drumShow(); drumSend(CH); };

function drumShow() {
  const d = drumSets[CH][drumAt];
  drumButtons.forEach((b, i) => { b.classList.toggle("on", i === drumAt); b.classList.toggle("own", !drumSame(drumSets[CH][i], drumDefault())); });
  drumOne.firstChild.textContent = DRUM_NAMES[drumAt];
  drumFrom.value = d.kit;
  for (const s of drumSliders) { s.value = d[s.dataset.f]; s.nextSibling.textContent = drumText(s.dataset.f, d[s.dataset.f]); }
  drumOne.lastChild.disabled = drumSame(d, drumDefault());
}
function drumSend(ch) { send(Uint8Array.of(MSG.DRUMS, ch, ...drumSets[ch].flatMap(d => DRUM_FIELDS.map(f => d[f] & 255)))); }
function drumsPut(ch, set) {                   // all twelve; without a set: as the kit has them
  const to = set || Array.from({length: DRUMS}, drumDefault);
  if (to.every((d, i) => drumSame(d, drumSets[ch][i]))) return;
  drumSets[ch] = to.map(d => ({...d}));
  drumSend(ch);
  if (ch === CH) drumShow();
}
function drumsOnMessage(d) {
  const ch = d.getUint8(1);
  if (ch >= CHANNELS || d.byteLength < 2 + DRUMS * 6) return;
  for (let i = 0; i < DRUMS; i++) {
    const o = 2 + i * 6;
    drumSets[ch][i] = {kit: d.getUint8(o), tune: d.getInt8(o + 1), decay: d.getInt8(o + 2), tone: d.getInt8(o + 3), snap: d.getInt8(o + 4), level: d.getUint8(o + 5)};
  }
  if (ch === CH) drumShow();
}
widgets[ID.mode].push({ch: null, show: drumShow});   // also when another channel is picked
drumShow();
