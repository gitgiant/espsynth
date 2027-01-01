// The Pins tab: the board's two headers as they sit on the board, every pin labelled with what
// is wired to it, for wiring by. The firmware's pin table (pins.h / pins.cpp, at /pins) is the
// only source: this page draws it and never changes it (a wrong pin can stop the board booting).
// Click a part to see only its pins and its connector, wire by wire.
let pinData = null, pinPart = null, pinTimer = 0;
const PART_COLORS = ["#f2a33a", "#4cb3d9", "#9b7be0", "#4cb36a", "#e0607a", "#d9c44c", "#5fd0b0", "#c08a5a", "#8fa0ff", "#e08a4c"];

function pinsShown(on) {
  clearInterval(pinTimer);
  if (!on) return;
  pinsFetch();
  pinTimer = setInterval(pinsFetch, 3000);   // states change: a knob found, a device plugged in
}

async function pinsFetch() {
  try { pinData = await (await fetch("/pins", {cache: "no-store"})).json(); }
  catch (e) { if (!pinData) $("pinBoard").textContent = "The board did not answer."; return; }
  pinsDraw();
}

function pinParts() {
  const parts = [];
  for (const u of pinData.uses) if (!parts.includes(u.part)) parts.push(u.part);
  for (const p of pinData.power) if (!parts.includes(p.part)) parts.push(p.part);
  return parts;
}
const partColor = part => oneInk(PART_COLORS[pinParts().indexOf(part) % PART_COLORS.length]);
const usesOf = gpio => pinData.uses.filter(u => u.gpio === gpio);
const reservedOf = gpio => pinData.reserved.find(r => r.gpio === gpio);
const stateOf = part => (pinData.uses.find(u => u.part === part) || {}).state || "";
const notFitted = part => /^Not (wired|found)/.test(stateOf(part));

function pinsDraw() {
  const parts = pinParts();
  if (pinPart && !parts.includes(pinPart)) pinPart = null;
  // The parts, as buttons.
  const bar = $("pinParts");
  bar.innerHTML = "";
  for (const part of [null, ...parts]) {
    const b = el("button", part === pinPart ? "sel" : "", part || "All");
    if (part) b.style.borderColor = partColor(part);
    b.onclick = () => { pinPart = part; pinsDraw(); };
    bar.appendChild(b);
  }
  // The board: left header, the board itself, right header; the antenna end at the top.
  const board = $("pinBoard");
  board.innerHTML = "";
  const rows = Math.max(pinData.left.length, pinData.right.length);
  board.style.gridTemplateRows = `28px repeat(${rows}, 24px) 34px`;
  board.appendChild(el("div", "pinAntenna", "antenna"));
  const body = el("div", "pinBody", "ESP32-S3<br>DevKitC-1");
  body.style.gridRow = `2 / span ${rows}`;
  board.appendChild(body);
  board.appendChild(el("div", "pinUsb", "<span>COM</span><span>USB</span>"));
  pinData.left.forEach((name, i) => pinCell(board, name, i, "left"));
  pinData.right.forEach((name, i) => pinCell(board, name, i, "right"));
  pinPartPanel();
  pinTable();
}

// One header pin: its number and, outside it, what is on it.
function pinCell(board, name, i, side) {
  const gpio = /^\d+$/.test(name) ? +name : null;
  const uses = gpio === null ? [] : usesOf(gpio);
  const res = gpio === null ? null : reservedOf(gpio);
  const power = gpio === null ? pinData.power.filter(p => p.to.split(", ").includes(name)) : [];
  const mine = pinPart && (uses.some(u => u.part === pinPart) || power.some(p => p.part === pinPart));
  const pin = el("div", "pin " + side + (gpio === null ? " power" : "") + (res && !uses.length ? " reserved" : ""), name);
  pin.style.gridRow = i + 2;
  const label = el("div", "pinLabel " + side);
  label.style.gridRow = i + 2;
  if (uses.length) {
    const u = uses[0];
    label.textContent = `${u.part} ${u.signal}`;
    label.style.color = partColor(u.part);
    pin.style.borderColor = partColor(u.part);
    if (notFitted(u.part)) label.classList.add("unfitted");
    label.title = [u.note, u.state].filter(Boolean).join(". ");
  } else if (res) {
    label.textContent = res.why.split(":")[0].split(";")[0];
    label.title = res.why;
    label.classList.add("reserved");
  } else if (gpio !== null) {
    label.textContent = "free";
    label.classList.add("free");
  } else if (mine) {
    label.textContent = power.filter(p => p.part === pinPart).map(p => `${p.part} ${p.signal}`).join(", ");
    label.style.color = partColor(pinPart);
  }
  if (pinPart) {
    const lit = mine || false;
    pin.classList.toggle("dim", !lit);
    label.classList.toggle("dim", !lit);
    pin.classList.toggle("lit", lit);
  }
  const pick = () => { if (uses.length) { pinPart = uses[0].part === pinPart ? null : uses[0].part; pinsDraw(); } };
  pin.onclick = label.onclick = pick;
  board.appendChild(side === "left" ? label : pin);
  board.appendChild(side === "left" ? pin : label);
}

// The part picked: its connector, wire by wire, and where each goes.
function pinPartPanel() {
  const box = $("pinPart");
  if (!pinPart) {
    box.innerHTML = `<p class="dimText">Pick a part to see its wires. USB port: ${pinData.usb}.</p>` +
      `<p class="dimText">Pins are set in the firmware (pins.h), not here: a wrong pin can stop the board from booting.</p>`;
    return;
  }
  const wires = [
    ...pinData.uses.filter(u => u.part === pinPart).map(u => ({signal: u.signal, to: "GPIO " + u.gpio, note: u.note})),
    ...pinData.power.filter(p => p.part === pinPart).map(p => ({signal: p.signal, to: p.to, note: p.note})),
  ];
  const state = pinPart === "USB host" ? pinData.usb : stateOf(pinPart);
  box.innerHTML = `<h3 style="color:${partColor(pinPart)}">${pinPart}</h3>` + (state ? `<p class="dimText">${state}</p>` : "") +
    "<table>" + wires.map(w => `<tr><td>${w.signal}</td><td>&rarr;</td><td><b>${w.to}</b></td><td class="dimText">${w.note}</td></tr>`).join("") + "</table>";
}

// Every GPIO: used, reserved or free.
function pinTable() {
  const gpios = [...pinData.left, ...pinData.right].filter(n => /^\d+$/.test(n)).map(Number).sort((a, b) => a - b);
  let h = "<tr><th>GPIO</th><th>Part</th><th>Signal</th><th>State</th><th>Note</th></tr>";
  for (const g of gpios) {
    const uses = usesOf(g), res = reservedOf(g);
    if (pinPart && !uses.some(u => u.part === pinPart)) continue;
    if (uses.length) for (const u of uses)
      h += `<tr><td>${g}</td><td style="color:${partColor(u.part)}">${u.part}</td><td>${u.signal}</td><td>${u.state}</td><td class="dimText">${u.note}</td></tr>`;
    else if (res) h += `<tr class="reserved"><td>${g}</td><td colspan="4">${res.why}</td></tr>`;
    else h += `<tr class="free"><td>${g}</td><td colspan="4">free</td></tr>`;
  }
  $("pinTable").innerHTML = h;
}
