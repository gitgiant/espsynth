// ---- favourites ----
// Nine settings a channel keeps at hand for the number pad's Control mode (on the older board: Fn + knob press): its
// pads 1-9 pick them and its knob turns them, and the e-ink panel shows them as a grid (favs.h; MSG_FAVS in protocol.h).
// Where none is set the channel's engine picks one. Here they are only set: right click any control (or hold it).
const FAVS = 9;
const favs = Array.from({length: CHANNELS}, () => ({ids: Array(FAVS).fill(ID.cutoff), set: Array(FAVS).fill(false)}));
function favOnMessage(d) {
  const ch = d.getUint8(1);
  if (ch >= CHANNELS || d.byteLength < 2 + 2 * FAVS) return;
  for (let i = 0; i < FAVS; i++) {
    favs[ch].ids[i] = Math.min(d.getUint8(2 + i), PARAMS.length - 1);
    favs[ch].set[i] = d.getUint8(2 + FAVS + i) === 1;
  }
}
// In a control's right-click popup (midimap.js): which pad it is on, and a choice of pad.
function favPopupRow(r, ch) {
  if (r.kind !== 0 || document.body.classList.contains("eink")) return null;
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
