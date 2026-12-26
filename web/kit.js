// ---- the Drum kit box (Mode: Drum kit) ----
// A channel in Drum kit mode has 16 pads on 16 keys from the patch's First key. A pad plays a drum of its own
// (src/engine/drums.h) or one of the board's sample slots, with a tuning, a level, a decay and a choke group; a drum
// has a Drive and two settings that go with its kind (protocol.h MSG_KIT; the pads are not parameters, so they are
// kept and sent here). A row a pad; its button plays it.
const KIT_PADS = 16;
const DRUMS = [["Kick", "Sweep", "Click"], ["Snare", "Noise", "Snap"], ["Clap", "Bright", "Spread"], ["Hat", "Bright", "Noise"], ["Cymbal", "Bright", "Noise"],
               ["Tom", "Sweep", "Skin"], ["Rim", "Bright", "Click"], ["Cowbell", "Bright", "Click"], ["Shaker", "Bright", "Soft"], ["Clave", "Bright", "Click"]];   // name, what tone and snap are
const SYNTH_PAD = 32, KIT_PUT = ["slot", "tune", "level", "decay", "choke", "tone", "snap", "drive"];
const KIT_CARD = "Retro Drums/", kitHitText = hit => hit.startsWith(KIT_CARD) ? hit.slice(KIT_CARD.length) : "/" + hit;
const kitOwn = k => k.slot >= SYNTH_PAD && k.slot < 255 && !k.hit;
const kitDefault = pad => ({slot: pad, tune: 0, level: 100, decay: 0, choke: 0, tone: 50, snap: 50, drive: 0, hit: ""});
// A kit as text, for presets, songs and Claude: "1 Kick 0 100 0.4 0 60 50 10, 2 #3, 3 -": pad, what it plays (a drum, # and a
// sample slot, or - for nothing), then as many as needed of tune, level, decay in seconds (0: its own), choke, tone, snap,
// drive; and last, after @, a sound from the SD card to play in its place, by its machine's folder and file ("1 Kick 0 100 @Roland TR-808/808 Kick 01";
// after @/ any WAV file under /samples): then only tune, level, decay (0: the whole sound) and choke count, and without the card the drum
// plays. Pads that are not named stay as they are in `pads`. Throws what is wrong. tools/build.py reads the same (kit_pads).
function kitRead(text, pads) {
  const to = pads.map(k => ({...k}));
  for (const part of text.split(",").map(s => s.trim()).filter(Boolean)) {
    const [own, file = ""] = part.split(/\s*@/), [pad, sound = "", ...rest] = own.split(/\s+/), hit = file && (file[0] === "/" ? file.slice(1) : KIT_CARD + file), bad = why => { throw `pad "${part}": ${why}`; };
    if (!(pad >= 1 && pad <= KIT_PADS)) bad(`pads are 1 to ${KIT_PADS}`);
    const drum = DRUMS.findIndex(d => d[0].toLowerCase() === sound.toLowerCase());
    const slot = sound === "-" ? 255 : /^#\d+$/.test(sound) ? sound.slice(1) - 1 : drum < 0 ? bad(`there is no drum "${sound}"`) : SYNTH_PAD + drum;
    if (slot < SYNTH_PAD && !(slot >= 0 && slot < 16)) bad("sample slots are #1 to #16");
    if (hit.length > 71 || hit.includes("..") || /\.wav$/i.test(hit)) bad("after @ comes a file's name without .wav, at most 71 letters");
    if (rest.length > 7 || rest.some(x => !isFinite(x))) bad("after the sound come up to 7 numbers");
    const [tune = 0, level = 100, decay = 0, choke = 0, tone = 50, snap = 50, drive = 0] = rest.map(Number), within = (x, lo, hi) => Math.max(lo, Math.min(hi, Math.round(x)));
    to[pad - 1] = {slot, tune: within(tune, -24, 24), level: within(level, 0, 100), decay: decay ? within(1 + 126 * Math.log(Math.max(decay, .01) / .01) / Math.log(400), 1, 127) : 0,
                   choke: within(choke, 0, 4), tone: within(tone, 0, 100), snap: within(snap, 0, 100), drive: within(drive, 0, 100), hit};
  }
  return to;
}
const kitSeconds = d => 0.01 * Math.pow(400, (d - 1) / 126), kitDefaults = () => Array.from({length: KIT_PADS}, (_, pad) => kitDefault(pad));
const kitSame = (a, b) => a.every((k, i) => [...KIT_PUT, "hit"].every(f => k[f] === b[i][f]));
const kitText = pads => pads.map((k, i) => `${i + 1} ${k.slot > 254 ? "-" : k.slot >= SYNTH_PAD ? DRUMS[k.slot - SYNTH_PAD][0] : "#" + (k.slot + 1)} ${k.tune} ${k.level} ${k.decay ? +kitSeconds(k.decay).toPrecision(2) : 0} ${k.choke}` + (k.slot >= SYNTH_PAD && k.slot < 255 ? ` ${k.tone} ${k.snap} ${k.drive}` : "") + (k.hit ? " @" + kitHitText(k.hit) : "")).join(", ");
function kitPut(ch, pads) { kits[ch] = pads; if (ch === CH) kitShow(); kitSend(ch); }
const kits = Array.from({length: CHANNELS}, kitDefaults);
const kitBox = patchBoxes["Drum kit"];
kitBox.classList.add("kit");
const kitList = el("div", "kitPads");
kitBox.appendChild(kitList);
kitList.appendChild(el("div", "kitRow kitHead", "<span>Pad</span><span>Sound</span><span>Tune</span><span>Level</span><span>Decay</span><span></span><span></span><span></span><span>Choke</span><span></span>"));
const kitDecayText = (d, own) => d ? (t => t < 1 ? Math.round(t * 1000) + " ms" : t.toFixed(1) + " s")(kitSeconds(d)) : own ? "Usual" : "Whole";
const kitRows = [];
for (let pad = 0; pad < KIT_PADS; pad++) {
  const row = el("div", "kitRow", `<button class="kitPlay" title="Play this pad"></button><select title="What this pad plays: a drum, or a sample slot"></select>` +
    `<input type="number" min="-24" max="24" step="1" title="Tune, in semitones">` +
    `<label><input type="range" min="0" max="100" step="1" title="Level"><output></output></label>` +
    `<label><input type="range" min="0" max="127" step="1" title="Decay: far left is the drum's own, or the whole sample"><output></output></label>` +
    [0, 1, 2].map(() => `<label><input type="range" min="0" max="100" step="1"><output></output></label>`).join("") +
    `<select title="Choke group: a pad silences the pads of its group that are still sounding (an open and a closed hat)"></select>` +
    `<button title="Put a WAV file in this pad's slot">WAV…</button>`);
  const [play, slot, tune, levelBox, decayBox, toneBox, snapBox, driveBox, choke, up] = row.children, level = levelBox.firstChild, decay = decayBox.firstChild;
  const own = [toneBox, snapBox, driveBox], [tone, snap, drive] = own.map(b => b.firstChild);
  slot.add(new Option("(none)", 255));
  const drums = el("optgroup"), slots = el("optgroup");
  drums.label = "Drums"; slots.label = "Samples";
  DRUMS.forEach(([name], i) => drums.appendChild(new Option(name, SYNTH_PAD + i)));
  for (let i = 0; i < 16; i++) slots.appendChild(new Option(i + 1, i));
  const card = new Option("", "card");             // the pad's sound from the SD card, shown when it has one
  slot.append(card, drums, slots);
  ["–", 1, 2, 3, 4].forEach((name, i) => choke.add(new Option(name, i)));
  const key = () => Math.round(realValue(PARAMS[ID.kitKey], state[CH][ID.kitKey])) + pad;
  let held = -1, heldCh = 0;
  const down = e => { e.preventDefault(); if (held < 0 && key() < 128) sendNoteOn(heldCh = CH, held = key(), 100); };
  const upNote = () => { if (held >= 0) sendNoteOff(heldCh, held); held = -1; };
  play.addEventListener("pointerdown", down);
  for (const ev of ["pointerup", "pointerleave", "pointercancel"]) play.addEventListener(ev, upNote);
  const edit = () => {
    const k = kits[CH][pad];
    if (slot.value !== "card") { k.slot = +slot.value; k.hit = ""; }
    k.tune = Math.max(-24, Math.min(24, Math.round(+tune.value) || 0));
    k.level = +level.value; k.decay = +decay.value; k.choke = +choke.value; k.tone = +tone.value; k.snap = +snap.value; k.drive = +drive.value;
    kitShow();
    kitSend();
  };
  for (const c of [slot, tune, level, decay, tone, snap, drive, choke]) c.onchange = edit;
  level.oninput = () => levelBox.lastChild.textContent = level.value + "%";
  decay.oninput = () => decayBox.lastChild.textContent = kitDecayText(+decay.value, kitOwn(kits[CH][pad]));
  for (const b of own) b.firstChild.oninput = () => b.lastChild.textContent = `${b.title} ${b.firstChild.value}%`;
  tune.addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter") tune.blur(); });
  up.onclick = () => { const k = kits[CH][pad]; if (k.slot < 16) uploadSample(k.slot, up); else notice("Pick a slot for this pad first", true); };
  kitRows.push({row, play, slot, tune, level, levelOut: levelBox.lastChild, decay, decayOut: decayBox.lastChild, own, up, slots, card, choke, key});
  kitList.appendChild(row);
}

function kitShow() {
  if (typeof kitRows === "undefined" || kitRows.length < KIT_PADS) return;
  kitRows.forEach((r, pad) => {
    const k = kits[CH][pad];
    [...r.slots.children].forEach((o, i) => o.textContent = `${i + 1}: ${samples[i] ? samples[i].name : "(empty)"}`);
    r.play.textContent = r.key() < 128 ? keyName(r.key()) : "–";
    r.card.hidden = r.card.disabled = !k.hit;
    r.card.textContent = k.hit.split("/").pop();
    r.slot.value = k.hit ? "card" : k.slot;
    r.slot.title = k.hit ? `From the SD card: ${k.hit}` : "What this pad plays: a drum, or a sample slot";
    if (document.activeElement !== r.tune) r.tune.value = k.tune;
    r.level.value = k.level; r.levelOut.textContent = k.level + "%";
    r.decay.value = k.decay; r.decayOut.textContent = kitDecayText(k.decay, kitOwn(k));
    r.own.forEach((b, i) => {
      const names = kitOwn(k) ? [...DRUMS[k.slot - SYNTH_PAD].slice(1), "Drive"] : [], v = [k.tone, k.snap, k.drive][i];
      b.style.visibility = names.length ? "" : "hidden";
      b.title = names[i] || ""; b.firstChild.value = v; b.lastChild.textContent = `${names[i] || ""} ${v}%`;
    });
    r.up.style.visibility = kitOwn(k) || k.hit ? "hidden" : "";
    r.choke.value = k.choke;
    r.row.classList.toggle("empty", !kitOwn(k) && !k.hit && !(k.slot < 16 && samples[k.slot]));
  });
}
function kitSend(ch = CH) {
  const hits = kits[ch].map(k => k.hit).join("\n").trimEnd(), b = new Uint8Array(2 + KIT_PADS * 8 + hits.length);
  b[0] = MSG.KIT; b[1] = ch;
  kits[ch].forEach((k, pad) => b.set(KIT_PUT.map(f => k[f] & 255), 2 + pad * 8));
  b.set(new TextEncoder().encode(hits), 2 + KIT_PADS * 8);
  send(b);
}
function kitOnMessage(d) {
  const ch = d.getUint8(1);
  if (ch >= CHANNELS || d.byteLength < 2 + KIT_PADS * 8) return;
  const hits = textFrom(d, 2 + KIT_PADS * 8).split("\n");
  for (let pad = 0; pad < KIT_PADS; pad++) {
    kits[ch][pad] = Object.fromEntries(KIT_PUT.map((f, i) => [f, i === 1 ? d.getInt8(3 + pad * 8) : d.getUint8(2 + pad * 8 + i)]));
    kits[ch][pad].hit = hits[pad] || "";
  }
  if (ch === CH) kitShow();
  if (state[ch][ID.mode] === 5 && !source[ch]) { source[ch] = presetOf(ch); showNames(); }   // a built-in kit is known by its pads
}
widgets[ID.kitKey].push({ch: null, show: () => kitShow()});   // also when another channel is picked
kitShow();
