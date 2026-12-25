// extras.js: the settings that only the e-ink board has (extras.h there; MSG_EXTRAS in protocol.h): how the numpad's
// chords and scales behave, its key lights, the panel's looks. The board says which there are, by group and name, with
// their choices, so a setting added in extras.cpp shows here by itself, in the group's box or a new one in Setup.
let extras = [];                               // {show(value)}
const extraBoxes = {Scale: $("scaleCard"), Chords: $("chordCard")};
function extrasOnNames(text) {
  document.body.classList.add("eink");         // hides what only the older board has
  for (const f of document.querySelectorAll(".extra")) f.remove();
  const lists = [];
  extras = text.split("\n").filter(Boolean).map((line, which) => {
    const [group, name, list] = line.split("\t"), choices = lists[which] = /^=\d+$/.test(list) ? lists[which - list.slice(1)] : list.split("|");
    if (group === "Live FX") return {show() {}};   // in that window (live.js)
    const put = v => send(Uint8Array.of(MSG.EXTRAS, 0, which, v));
    const box = extraBoxes[group] ??= $("setup").insertBefore(card(group === "Screen" ? "E-ink screen" : group, group === "Key lights" ? "lights" : ""), $("setup").children[Object.keys(extraBoxes).length - 2]);
    let control;
    const x = {show: v => { control.value = v; }};
    if (choices.join("").length > 24 || choices.length > 4) {
      control = el("select");
      choices.forEach((c, i) => control.add(new Option(c, i)));
      control.onchange = () => put(+control.value);
    } else {
      control = el("div", "seg");
      const buttons = choices.map((c, i) => { const b = el("button"); b.textContent = c; b.onclick = () => put(i); control.append(b); return b; });
      x.show = v => buttons.forEach((b, i) => b.classList.toggle("sel", i === v));
    }
    const row = field("", control);
    row.firstChild.textContent = name;
    row.classList.add("extra");
    box.append(row);
    return x;
  });
  k0ForBoard();
}
function extrasOnMsg(d) {
  const battery = d.getUint8(1), n = d.getUint8(2);
  extras.forEach((x, i) => { if (i < n) x.show(d.getUint8(3 + i)); });
  const names = textFrom(d, 3 + n).split("\n");
  $("padCard").hidden = false;
  $("padNames").replaceChildren(...[7, 8, 9, 4, 5, 6, 1, 2, 3].map(key => {
    const b = el("div", "", `<b></b><small>${key}</small>`);
    b.firstChild.textContent = names[key - 1] || "";
    return b;
  }));
  $("k0Status").textContent = battery === 255 ? "Not connected. Switch it on, with its side switch on BT" : `Connected, battery ${battery} %`;
}
