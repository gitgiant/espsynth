// ---- the Favourites row (Patch page) ----
// Nine settings a channel keeps at hand: in Control mode the number pad's pads 1-9 pick them and its
// knob turns them, and the e-ink panel shows them as a grid (favs.h; MSG_FAVS in protocol.h). Laid
// out as the pads, the top row first. Where none is set the channel's engine picks one; right click
// any control (or hold it) to put it on a pad. They are saved with the patch.
var favReady = false;
const FAVS = 9, FAV_ORDER = [6, 7, 8, 3, 4, 5, 0, 1, 2];
const favs = Array.from({length: CHANNELS}, () => ({ids: Array(FAVS).fill(ID.cutoff), set: Array(FAVS).fill(false)}));
const favCells = [];
for (const place of FAV_ORDER) {
  const l = el("label", "fav", `<span></span><input type="range"><output></output>`);
  const [name, input, out] = l.children;
  const id = () => favs[CH].ids[place];
  input.oninput = () => setParam(rowOf(CH, id()), id(), +input.value);
  input.ondblclick = () => setParam(rowOf(CH, id()), id(), PARAMS[id()].def);
  l.addEventListener("contextmenu", e => {   // a favourite's own place: back to the engine's choice
    if (!favs[CH].set[place]) return;
    e.preventDefault(); e.mmDone = true;
    send(Uint8Array.of(MSG.FAVS, CH, place, 255));
    notice(`Pad ${place + 1}: back to the engine's choice`);
  });
  favCells[place] = {name, input, out};
  $("favBox").appendChild(l);
}
function favShow() {
  if (!favReady) return;
  favCells.forEach((c, place) => {
    const id = favs[CH].ids[place], p = PARAMS[id], v = state[rowOf(CH, id)][id];
    c.name.textContent = `${place + 1} ${p.label}`;
    c.name.title = `Pad ${place + 1}: ${p.group}, ${p.label}` + (favs[CH].set[place] ? " (right click: back to the engine's choice)" : " (the engine's choice)");
    c.name.classList.toggle("set", favs[CH].set[place]);
    if (p.curve === "ENUM") { c.input.min = 0; c.input.max = p.hi; c.input.step = 1; }
    else { c.input.min = 0; c.input.max = 1; c.input.step = p.unit === "st" || p.unit === "key" || p.unit === "n" ? 1 / (p.hi - p.lo) : 0.001; }
    if (+c.input.value !== v) c.input.value = v;
    c.out.textContent = valueText(p, v);
  });
}
function favRefresh(ch, id) {
  if (favReady && rowOf(ch, id) === rowOf(CH, id) && favs[CH].ids.includes(id)) favShow();
}
function favOnMessage(d) {
  const ch = d.getUint8(1);
  if (ch >= CHANNELS || d.byteLength < 2 + 2 * FAVS) return;
  for (let i = 0; i < FAVS; i++) {
    favs[ch].ids[i] = Math.min(d.getUint8(2 + i), PARAMS.length - 1);
    favs[ch].set[i] = d.getUint8(2 + FAVS + i) === 1;
  }
  if (ch === CH) favShow();
}
// In a control's right-click popup (midimap.js): which pad it is on, and a choice of pad.
function favPopupRow(r, ch) {
  if (r.kind !== 0) return null;
  const id = r.targets[0], on = favs[ch].ids.indexOf(id);
  const s = mmSelect([["Not on a pad", 255], ...Array.from({length: FAVS}, (_, i) => [`Pad ${i + 1}: in place of ${PARAMS[favs[ch].ids[i]].label}`, i])],
    on >= 0 ? on : 255, v => {
      if (+v === 255) { if (on >= 0) send(Uint8Array.of(MSG.FAVS, ch, on, 255)); }
      else send(Uint8Array.of(MSG.FAVS, ch, +v, id));
    }, "The number pad's Control mode: a pad picks this setting and the knob turns it");
  const row = el("div", "favPick", `<span>Favourite, channel ${ch + 1}</span>`);
  row.append(s);
  return row;
}
widgets[ID.mode].push({ch: null, show: () => favShow()});   // also when another channel is picked
favReady = true;
favShow();
