// ---- the Drum kit box (Mode: Drum kit) ----
// A channel in Drum kit mode plays the board's sample slots as pads: 16 keys from the patch's First
// key, each with a slot, a tuning, a level, a decay and a choke group (protocol.h MSG_KIT; the pads
// are not parameters, so they are kept and sent here). A row a pad; its button plays it.
const KIT_PADS = 16;
const kitDefault = pad => ({slot: pad, tune: 0, level: 100, decay: 0, choke: 0});
const kits = Array.from({length: CHANNELS}, () => Array.from({length: KIT_PADS}, (_, pad) => kitDefault(pad)));
const kitBox = patchBoxes["Drum kit"];
kitBox.classList.add("kit");
const kitList = el("div", "kitPads");
kitBox.appendChild(kitList);
kitList.appendChild(el("div", "kitRow kitHead", "<span>Pad</span><span>Sound</span><span>Tune</span><span>Level</span><span>Decay</span><span>Choke</span><span></span>"));
const kitDecayText = d => d ? (t => t < 1 ? Math.round(t * 1000) + " ms" : t.toFixed(1) + " s")(0.01 * Math.pow(400, (d - 1) / 126)) : "Whole";
const kitRows = [];
for (let pad = 0; pad < KIT_PADS; pad++) {
  const row = el("div", "kitRow", `<button class="kitPlay" title="Play this pad"></button><select title="The sample slot this pad plays"></select>` +
    `<input type="number" min="-24" max="24" step="1" title="Tune, in semitones">` +
    `<label><input type="range" min="0" max="100" step="1" title="Level"><output></output></label>` +
    `<label><input type="range" min="0" max="127" step="1" title="Decay: far left plays the whole sound"><output></output></label>` +
    `<select title="Choke group: a pad silences the pads of its group that are still sounding (an open and a closed hat)"></select>` +
    `<button title="Put a WAV file in this pad's slot">WAV…</button>`);
  const [play, slot, tune, levelBox, decayBox, choke, up] = row.children, level = levelBox.firstChild, decay = decayBox.firstChild;
  slot.add(new Option("(none)", 255));
  for (let i = 0; i < 16; i++) slot.add(new Option(i + 1, i));
  ["–", 1, 2, 3, 4].forEach((name, i) => choke.add(new Option(name, i)));
  const key = () => Math.round(realValue(PARAMS[ID.kitKey], state[CH][ID.kitKey])) + pad;
  let held = -1, heldCh = 0;
  const down = e => { e.preventDefault(); if (held < 0 && key() < 128) sendNoteOn(heldCh = CH, held = key(), 100); };
  const upNote = () => { if (held >= 0) sendNoteOff(heldCh, held); held = -1; };
  play.addEventListener("pointerdown", down);
  for (const ev of ["pointerup", "pointerleave", "pointercancel"]) play.addEventListener(ev, upNote);
  const edit = () => {
    const k = kits[CH][pad];
    k.slot = +slot.value;
    k.tune = Math.max(-24, Math.min(24, Math.round(+tune.value) || 0));
    k.level = +level.value; k.decay = +decay.value; k.choke = +choke.value;
    kitShow();
    kitSend();
  };
  for (const c of [slot, tune, level, decay, choke]) c.onchange = edit;
  level.oninput = () => levelBox.lastChild.textContent = level.value + "%";
  decay.oninput = () => decayBox.lastChild.textContent = kitDecayText(+decay.value);
  tune.addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter") tune.blur(); });
  up.onclick = () => { const k = kits[CH][pad]; if (k.slot < 16) uploadSample(k.slot, up); else notice("Pick a slot for this pad first", true); };
  kitRows.push({row, play, slot, tune, level, levelOut: levelBox.lastChild, decay, decayOut: decayBox.lastChild, choke, key});
  kitList.appendChild(row);
}

function kitShow() {
  if (typeof kitRows === "undefined" || kitRows.length < KIT_PADS) return;
  kitRows.forEach((r, pad) => {
    const k = kits[CH][pad];
    [...r.slot.options].forEach((o, i) => { if (i) o.textContent = `${i}: ${samples[i - 1] ? samples[i - 1].name : "(empty)"}`; });
    r.play.textContent = r.key() < 128 ? keyName(r.key()) : "–";
    r.slot.value = k.slot < 16 ? k.slot : 255;
    if (document.activeElement !== r.tune) r.tune.value = k.tune;
    r.level.value = k.level; r.levelOut.textContent = k.level + "%";
    r.decay.value = k.decay; r.decayOut.textContent = kitDecayText(k.decay);
    r.choke.value = k.choke;
    r.row.classList.toggle("empty", !(k.slot < 16 && samples[k.slot]));
  });
}
function kitSend() {
  const b = new Uint8Array(2 + KIT_PADS * 5);
  b[0] = MSG.KIT; b[1] = CH;
  kits[CH].forEach((k, pad) => b.set([k.slot, k.tune & 255, k.level, k.decay, k.choke], 2 + pad * 5));
  send(b);
}
function kitOnMessage(d) {
  const ch = d.getUint8(1);
  if (ch >= CHANNELS || d.byteLength < 2 + KIT_PADS * 5) return;
  for (let pad = 0; pad < KIT_PADS; pad++) {
    const o = 2 + pad * 5;
    kits[ch][pad] = {slot: d.getUint8(o), tune: d.getInt8(o + 1), level: d.getUint8(o + 2), decay: d.getUint8(o + 3), choke: d.getUint8(o + 4)};
  }
  if (ch === CH) kitShow();
}
widgets[ID.kitKey].push({ch: null, show: () => kitShow()});   // also when another channel is picked
kitShow();
