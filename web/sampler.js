// ---- the Sampler box (Mode: Sampler) ----
// The board keeps 16 sounds (samples.h); a channel's patch picks one by slot (smpSlot). The box shows
// the slot's sound as an outline with its Start, Loop from and End, and has Upload, Download and Clear.
// MSG_SAMPLE_LIST tells every page what is in the slots.
const samples = [];                            // by slot: {len, rate, bpm, beats, name} (bpm 0: not a loop), or undefined when empty
let sampleRoom = 0;                            // samples a new sound may have
const peaksOf = new Map();                     // "slot len name" -> Int8Array(1024): the outline, fetched once
const smpBox = patchBoxes["Sampler"];
const smpView = el("canvas", "smpView");
const smpInfo = el("div", "smpInfo");
const smpBar = el("div", "smpBar", `<button>Upload WAV…</button><button>Download</button><button>Clear</button><button title="Sets the song's tempo to the loop's, so that it plays as it was made">Song at its tempo</button><button title="Writes every slice as a note in the pattern, each in its place, so that you can move them about">Slices to notes</button>`);
smpBox.insertBefore(smpView, smpBox.children[2]);
smpBox.insertBefore(smpInfo, smpView);
smpBox.appendChild(smpBar);
const [smpUp, smpDown, smpClear, smpTempo, smpNotes] = smpBar.children;
const smpSelect = smpBox.querySelector("select");

function samplerOnList(d) {
  samples.length = 0;
  sampleRoom = d.getUint32(1, true);
  for (let o = 5; o + 13 <= d.byteLength;) {
    const slot = d.getUint8(o), len = d.getUint32(o + 1, true), rate = d.getUint32(o + 5, true), n = d.getUint8(o + 12);
    samples[slot] = {len, rate, bpm: d.getUint16(o + 9, true) / 100, beats: d.getUint8(o + 11), name: new TextDecoder().decode(new Uint8Array(d.buffer, o + 13, n))};
    o += 13 + n;
  }
  [...smpSelect.options].forEach((opt, i) => opt.textContent = `${i + 1}: ${samples[i] ? samples[i].name : "(empty)"}`);
  samplerDraw();
  cutsAsk();
  kitShow();
}

// The tempo and length in beats of a slot's sound: as Beats says on this channel, or as found. 0: it has none.
function sampleLoop(slot) {
  const s = samples[slot], beats = Number(PARAMS[ID.smpBeats].choices[Math.round(state[CH][ID.smpBeats])]) || 0;
  return !s ? [0, 0] : beats ? [beats * 60 * s.rate / s.len, beats] : [s.bpm, s.beats];
}
// Where the board cuts the sound for this channel (Slices): fractions of its length from 0 to 1; empty when it is not sliced.
let cuts = [], cutsTimer = 0;
function cutsAsk() {
  clearTimeout(cutsTimer);
  cutsTimer = setTimeout(async () => {
    const ch = CH, s = samples[slotNow()], on = s && Math.round(state[ch][ID.smpSlice]) > 0;
    const at = on ? await fetch(`/slices?ch=${ch + 1}`).then(r => r.ok ? r.text() : "").catch(() => "") : "";
    if (ch !== CH) return;
    cuts = at ? at.split(" ").map(n => n / s.len) : [];
    samplerDraw();
  }, 150);
}
const slotNow = () => Math.round(state[CH][ID.smpSlot]);
function samplerDraw() {
  const slot = slotNow(), s = samples[slot];
  smpDown.disabled = smpClear.disabled = !s;
  const [bpm, beats] = sampleLoop(slot);
  smpTempo.hidden = !bpm;
  smpTempo.textContent = `Song at ${+bpm.toFixed(1)} bpm`;
  smpNotes.hidden = cuts.length < 2;
  smpInfo.textContent = s ? `${cuts.length > 1 ? `${cuts.length - 1} slices, from the Root key up: click one to hear it  ·  ` : ""}${bpm ? `Loop, ${+beats.toFixed(2)} beats at ${+bpm.toFixed(1)} bpm  ·  ` : ""}${(s.len / s.rate).toFixed(2)} s at ${+(s.rate / 1000).toFixed(2)} kHz` +
    `  ·  room for ${(sampleRoom / 44100).toFixed(0)} s more` : `Slot ${slot + 1} is empty: upload a WAV file into it`;
  const w = smpView.clientWidth, h = smpView.clientHeight;
  if (!w) return;
  smpView.width = w * devicePixelRatio; smpView.height = h * devicePixelRatio;
  const g = smpView.getContext("2d");
  g.scale(devicePixelRatio, devicePixelRatio);
  g.clearRect(0, 0, w, h);
  if (!s) return;
  const key = `${slot} ${s.len} ${s.name}`, pk = peaksOf.get(key);
  if (!pk) {
    peaksOf.set(key, null);                    // asked for: draw again once it is here
    fetch(`/sample.peaks?slot=${slot + 1}`).then(r => r.ok ? r.arrayBuffer() : null)
      .then(b => { if (b) { peaksOf.set(key, new Int8Array(b)); samplerDraw(); } else peaksOf.delete(key); })
      .catch(() => peaksOf.delete(key));
    return;
  }
  const st = state[CH], a = st[ID.smpStart], b = Math.max(st[ID.smpEnd], a), kind = Math.round(st[ID.smpLoop]), loop = kind === 3 ? bpm > 0 : kind > 0;
  const css = getComputedStyle(document.body), accent = css.getPropertyValue("--accent") || "#4cf";
  g.fillStyle = "rgba(128,128,128,.12)";
  g.fillRect(a * w, 0, (b - a) * w, h);
  g.fillStyle = css.color;
  for (let x = 0; x < w; x++) {
    const i = Math.min(511, Math.floor(x / w * 512)), lo = pk[2 * i], hi = pk[2 * i + 1];
    const y0 = h / 2 - hi / 128 * h / 2, y1 = h / 2 - lo / 128 * h / 2;
    g.globalAlpha = x / w >= a && x / w <= b ? 0.9 : 0.3;
    g.fillRect(x, y0, 1, Math.max(1, y1 - y0));
  }
  g.globalAlpha = 1;
  if (cuts.length > 1) for (const x of cuts) { g.fillStyle = accent; g.fillRect(Math.min(w - 1, x * w), 0, 1, h); g.fillRect(Math.min(w - 4, x * w), 0, 4, 5); }
  else if (bpm) for (let i = 1, step = beats > 32 ? 4 : 1; i * step * 60 / bpm * s.rate < s.len; i++) {   // the beats, the bars stronger
    g.fillStyle = `rgba(128,128,128,${i * step % 4 ? .3 : .7})`;
    g.fillRect(i * step * 60 / bpm * s.rate / s.len * w, 0, 1, h);
  }
  const line = (at, color) => { g.fillStyle = color; g.fillRect(Math.min(w - 2, at * w), 0, 2, h); };
  if (cuts.length > 1) return;
  line(a, accent); line(b, accent);
  if (loop) line(a + (b - a) * st[ID.smpLoopAt], "#5ab4e8");
}
for (const id of [ID.smpSlot, ID.smpStart, ID.smpEnd, ID.smpLoop, ID.smpLoopAt, ID.smpBeats]) widgets[id].push({ch: null, show: () => samplerDraw()});
for (const id of [ID.mode, ID.smpSlot, ID.smpSlice, ID.smpDetail, ID.smpBeats]) widgets[id].push({ch: null, show: () => cutsAsk()});
let sliceOn = null;                            // [channel, key] of the slice that the pointer holds
smpView.onpointerdown = e => {
  const r = smpView.getBoundingClientRect(), i = cuts.findLastIndex(x => x <= (e.clientX - r.left) / r.width), p = PARAMS[ID.smpRoot];
  const key = Math.round(p.lo + (p.hi - p.lo) * state[CH][ID.smpRoot]) + i;
  if (i < 0 || i > cuts.length - 2 || key > 127) return;
  smpView.setPointerCapture(e.pointerId);
  sliceOn = [CH, key];
  sendNoteOn(CH, key, 100);
};
smpView.onpointerup = smpView.onpointercancel = () => { if (sliceOn) sendNoteOff(...sliceOn); sliceOn = null; };
smpNotes.onclick = async () => {
  const r = await fetch(`/slices.notes?ch=${CH + 1}&pattern=${PAT + 1}`, {method: "POST"}), said = await r.text();
  if (!r.ok) return notice(said, true);
  const n = parseInt(said) - 1;
  if (n !== PAT) { showPattern(n); transport(2, n); }
  notice(said.replace(/^\d+ /, ""));
};
new ResizeObserver(() => samplerDraw()).observe(smpView);

// Upload a WAV file into a slot (the Sampler box's button, and each pad of the Drum kit box).
const uploadSample = (slot, smpUp) => pickFile(".wav,audio/wav,audio/x-wav", async f => {
  const n = nameFrom(f.name);
  if (samples[slot] && !confirm(`Slot ${slot + 1} holds "${samples[slot].name}". Put "${n}" there instead?`)) return;
  smpUp.disabled = true;
  notice(`Sending "${n}" to the synth… (the sound pauses while it is saved)`);
  try {
    await upload(`/sample?slot=${slot + 1}&name=${encodeURIComponent(n)}&file=${encodeURIComponent(f.name)}`, f);
    notice(`"${n}" is in slot ${slot + 1}`);
  } catch (e) { notice(e.message || "The upload failed", true); }
  smpUp.disabled = false;
});
smpUp.onclick = () => uploadSample(slotNow(), smpUp);
smpDown.onclick = () => { const s = samples[slotNow()]; if (s) download(`/sample.wav?slot=${slotNow() + 1}`, s.name + ".wav"); };
smpTempo.onclick = () => { const p = PARAMS[ID.tempo], [bpm] = sampleLoop(slotNow()); if (bpm) setParam(0, ID.tempo, (Math.min(p.hi, Math.max(p.lo, bpm)) - p.lo) / (p.hi - p.lo)); };
smpClear.onclick = async () => {
  const slot = slotNow(), s = samples[slot];
  if (!s || !confirm(`Remove "${s.name}" from slot ${slot + 1}? Every patch that plays slot ${slot + 1} goes silent.`)) return;
  const r = await fetch(`/sample.clear?slot=${slot + 1}`, {method: "POST"});
  if (!r.ok) notice(await r.text(), true);
};

// ---- imported wavetables (the Wavetable box) ----
// The Table list ends with User 1 to User 4, made from WAV files: one cycle, or cycles of 2048 samples
// (Serum-style). Import puts a file into the selected user table, or into the first empty one when a
// built-in table is selected, and selects it. MSG_TABLE_LIST names them.
const USER0 = PARAMS[ID.wtTable].choices.indexOf("User 1");
const tableNames = [];
const wtBox = patchBoxes["Wavetable"], wtSelect = wtBox.querySelector("select");
const wtBar = el("div", "smpBar", `<button>Import WAV…</button><button>Clear</button>`);
wtBox.appendChild(wtBar);
const [wtImport, wtClear] = wtBar.children;
function tablesOnList(d) {
  tableNames.length = 0;
  for (let o = 1; o + 2 <= d.byteLength;) {
    const n = d.getUint8(o + 1);
    tableNames[d.getUint8(o)] = new TextDecoder().decode(new Uint8Array(d.buffer, o + 2, n));
    o += 2 + n;
  }
  for (let u = 0; u < 4; u++) wtSelect.options[USER0 + u].textContent = `User ${u + 1}: ${tableNames[u] || "(empty)"}`;
  tablesShow();
}
const userNow = () => Math.round(state[CH][ID.wtTable]) - USER0;   // 0..3, or below 0 for a built-in table
function tablesShow() {
  const u = userNow();
  wtClear.disabled = !(u >= 0 && tableNames[u]);
  const into = u >= 0 ? u : Math.max(0, [0, 1, 2, 3].findIndex(i => !tableNames[i]));
  wtImport.textContent = `Import WAV into User ${into + 1}…`;
}
widgets[ID.wtTable].push({ch: null, show: () => tablesShow()});
wtImport.onclick = () => pickFile(".wav,audio/wav,audio/x-wav", async f => {
  const u = userNow() >= 0 ? userNow() : Math.max(0, [0, 1, 2, 3].findIndex(i => !tableNames[i])), n = nameFrom(f.name);
  if (tableNames[u] && !confirm(`User ${u + 1} holds "${tableNames[u]}". Put "${n}" there instead?`)) return;
  wtImport.disabled = true;
  try {
    await upload(`/table?n=${u + 1}&name=${encodeURIComponent(n)}`, f);
    setParam(CH, ID.wtTable, USER0 + u);
    notice(`"${n}" is now the table User ${u + 1}`);
  } catch (e) { notice(e.message || "The upload failed", true); }
  wtImport.disabled = false;
});
wtClear.onclick = async () => {
  const u = userNow();
  if (u < 0 || !tableNames[u] || !confirm(`Empty the table User ${u + 1} ("${tableNames[u]}")? Patches that use it go silent.`)) return;
  const r = await fetch(`/table.clear?n=${u + 1}`, {method: "POST"});
  if (!r.ok) notice(await r.text(), true);
};
