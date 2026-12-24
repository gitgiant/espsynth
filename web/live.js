// live.js: the Live FX window (fxpad.h, MSG_LIVEFX in protocol.h): the numpad's effects as buttons, held with the mouse, a
// finger or this computer's own numpad. The board is in charge: a press is sent, and the window shows what it then says.
const LIVE = {KEY: 0, KEEP: 1, COMBO: 2, PUT: 3, SETTING: 4, OPEN: 5, CLEAR: 6};
// Cap, effect (in the order of LiveFx::Fx; -1: Enter), column, row, columns, rows; KeyboardEvent.code.
const LIVE_KEYS = [["Num", 11, 1, 1, 1, 1, "NumLock"], ["/", 12, 2, 1, 1, 1, "NumpadDivide"], ["*", 13, 3, 1, 1, 1, "NumpadMultiply"], ["-", 14, 4, 1, 1, 1, "NumpadSubtract"],
  ["7", 6, 1, 2, 1, 1, "Numpad7"], ["8", 7, 2, 2, 1, 1, "Numpad8"], ["9", 8, 3, 2, 1, 1, "Numpad9"], ["+", 10, 4, 2, 1, 2, "NumpadAdd"],
  ["4", 3, 1, 3, 1, 1, "Numpad4"], ["5", 4, 2, 3, 1, 1, "Numpad5"], ["6", 5, 3, 3, 1, 1, "Numpad6"],
  ["1", 0, 1, 4, 1, 1, "Numpad1"], ["2", 1, 2, 4, 1, 1, "Numpad2"], ["3", 2, 3, 4, 1, 1, "Numpad3"], ["Enter", -1, 4, 4, 1, 2, "NumpadEnter"],
  ["0", 9, 1, 5, 2, 1, "Numpad0"], [".", 15, 3, 5, 1, 1, "NumpadDecimal"]];
const live = {names: [], choices: [], settings: [], character: [], amount: [], pick: 0, open: false, down: new Map()};
const liveSend = (...bytes) => send(Uint8Array.of(MSG.LIVEFX, 0, ...bytes));
const livePads = $("livePads"), liveCombos = $("liveCombos"), liveBox = $("liveBox");

function liveHold(b, start, end) {             // a button that is held
  let by = null;
  b.addEventListener("pointerdown", e => { if (e.button || by !== null) return; e.preventDefault(); by = e.pointerId; b.setPointerCapture(by); start(); });
  for (const ev of ["pointerup", "pointercancel", "lostpointercapture"]) b.addEventListener(ev, e => { if (e.pointerId === by) { by = null; end(); } });
  b.addEventListener("contextmenu", e => e.preventDefault());
}
const liveButtons = LIVE_KEYS.map(([cap, fx, x, y, w, h]) => {
  const b = el("button", "", `<small>${cap}</small><span></span>`);
  b.style.gridArea = `${y} / ${x} / span ${h} / span ${w}`;
  if (fx < 0) { b.lastChild.textContent = "Keep on"; b.title = "What is held stays on. Again, with nothing held: off"; b.onclick = () => liveSend(LIVE.KEEP); }
  else liveHold(b, () => { live.pick = fx; liveSend(LIVE.KEY, fx, 1); livePicked(); }, () => liveSend(LIVE.KEY, fx, 0));
  livePads.append(b);
  return b;
});
const liveCombo = [0, 1, 2].map(i => {
  const b = el("button", "", `M${i + 1}`);
  b.title = "With effects held or kept on: saves them here. Later, hold it: plays them all";
  liveHold(b, () => liveSend(LIVE.COMBO, i, 1), () => liveSend(LIVE.COMBO, i, 0));
  liveCombos.append(b);
  return b;
});
// Beside the keys: the effect pressed last, the DJ filter, what they act on, the settings.
const liveSlider = (lo, hi, step, put) => { const s = el("input"); s.type = "range"; s.min = lo; s.max = hi; s.step = step; s.oninput = () => put(+s.value); return s; };
const liveName = el("h3"), liveCharacter = el("select");
liveCharacter.onchange = () => liveSend(LIVE.PUT, 0, live.pick, +liveCharacter.value);
const liveAmount = liveSlider(0, 100, 5, v => liveSend(LIVE.PUT, 1, live.pick, v));
const liveDj = liveSlider(-100, 100, 5, v => liveSend(LIVE.PUT, 2, 0, v & 255)), liveRes = liveSlider(0, 100, 5, v => liveSend(LIVE.PUT, 3, 0, v));
liveDj.title = "Left dark, right thin. Double-click: off";
liveDj.ondblclick = () => liveSend(LIVE.PUT, 2, 0, 0);
const liveTarget = el("select");
["Whole mix", ...Array.from({length: CHANNELS}, (_, i) => "Channel " + (i + 1))].forEach((t, i) => liveTarget.add(new Option(t, i)));
liveTarget.onchange = () => liveSend(LIVE.PUT, 4, 0, +liveTarget.value);
const liveOff = el("button", "", "All off");
liveOff.title = "Ends every effect that is kept on, and the DJ filter";
liveOff.onclick = () => liveSend(LIVE.CLEAR);
liveBox.append(liveName, field("How", liveCharacter), field("Amount", liveAmount), field("DJ filter", liveDj), field("Resonance", liveRes), field("Acts on", liveTarget), liveOff);
const liveSettings = el("div");
liveBox.append(liveSettings);

function livePicked() {
  const i = live.pick;
  if (!live.names.length) return;
  if (liveCharacter.dataset.of !== String(i)) {
    liveCharacter.dataset.of = i;
    liveCharacter.replaceChildren(...live.choices[i].map((t, v) => new Option(t, v)));
  }
  liveName.textContent = live.names[i];
  liveCharacter.value = live.character[i];
  if (document.activeElement !== liveAmount || !liveAmount.matches(":active")) liveAmount.value = live.amount[i];
}
function liveOnNames(text) {                   // the 16 effects, then the settings
  const lines = text.split("\n").map(l => l.split("\t")), n = 16;
  live.names = lines.slice(0, n).map(l => l[0]);
  live.choices = lines.slice(0, n).map(l => l[1].split("|"));
  LIVE_KEYS.forEach(([, fx], i) => { if (fx >= 0) liveButtons[i].lastChild.textContent = live.names[fx]; });
  live.settings = lines.slice(n).map(([name, choices], i) => {
    const s = el("select");
    choices.split("|").forEach((t, v) => s.add(new Option(t, v)));
    s.onchange = () => liveSend(LIVE.SETTING, i, +s.value);
    return s;
  });
  liveSettings.replaceChildren(...live.settings.map((s, i) => field(lines[n + i][0], s)));
  liveCharacter.dataset.of = "";
  live.open = false;                           // a new connection: the board hears again that the window is open
  liveShown();
}
function liveOnMsg(d) {
  const active = d.getUint16(2, true), kept = d.getUint16(4, true), combos = d.getUint8(6), comboDown = d.getUint8(7), focus = d.getInt8(9);
  live.settings.forEach((s, i) => { s.value = d.getUint8(12 + i); });
  const at = 12 + live.settings.length;
  for (let i = 0; i < 16; i++) { live.character[i] = d.getUint8(at + i); live.amount[i] = d.getUint8(at + 16 + i); }
  LIVE_KEYS.forEach(([, fx], i) => {
    liveButtons[i].classList.toggle("sel", fx < 0 ? kept !== 0 : !!(active >> fx & 1));
    liveButtons[i].classList.toggle("kept", fx >= 0 && !!(kept >> fx & 1));
  });
  liveCombo.forEach((b, i) => { b.classList.toggle("sel", !!(comboDown >> i & 1)); b.classList.toggle("has", !!(combos >> i & 1)); });
  liveTarget.value = d.getInt8(8) + 1;
  if (!liveDj.matches(":active")) liveDj.value = d.getInt8(10);
  if (!liveRes.matches(":active")) liveRes.value = d.getUint8(11);
  if (focus >= 0) live.pick = focus;
  livePicked();
}
function liveShown() {                         // the board keeps the last seconds of sound only while somebody may want them
  const on = isOpen("Live");
  if (on === live.open || !live.names.length) return;
  live.open = on;
  liveSend(LIVE.OPEN, on ? 1 : 0);
}
// This computer's numpad, while the window is in front.
addEventListener("keydown", e => {
  const key = tab === "Live" && isOpen("Live") && e.target.tagName !== "INPUT" && LIVE_KEYS.find(k => k[6] === e.code);
  if (!key || e.ctrlKey || e.metaKey || e.altKey) return;
  e.preventDefault();
  e.stopImmediatePropagation();
  if (e.repeat || live.down.has(e.code)) return;
  live.down.set(e.code, key[1]);
  if (key[1] < 0) liveSend(LIVE.KEEP); else { live.pick = key[1]; liveSend(LIVE.KEY, key[1], 1); livePicked(); }
}, true);
function liveKeyUp(code) { const fx = live.down.get(code); live.down.delete(code); if (fx >= 0) liveSend(LIVE.KEY, fx, 0); }
addEventListener("keyup", e => liveKeyUp(e.code));
addEventListener("blur", () => { for (const code of [...live.down.keys()]) liveKeyUp(code); });
document.addEventListener("visibilitychange", liveShown);
