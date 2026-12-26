// rack.js: the Channels window, and the sound browser under the side list.
// A row for each channel: mute, volume, its sound, and the open pattern, a bar at a time. A channel with nothing or
// only short notes of one key shows step buttons, one for each 1/16; any other shows its notes small, and a click opens
// them in the piano roll. A step is an ordinary note, so the piano roll, undo and the synth know nothing of steps.
const STEP_KEY = 60;                           // middle C
const rackRows = [], rackBox = $("rackRows");
let rackPage = 0;                              // the bar shown
for (let ch = 0; ch < CHANNELS; ch++) {
  const row = el("div", "rackRow", `<button class="led" title="Mute"></button><button class="name"><span></span><i></i></button><div class="lane"></div>`);
  const [led, name, lane] = row.children;
  led.onclick = () => setParam(ch, ID.mute, state[ch][ID.mute] >= .5 ? 0 : 1);
  widgets[ID.mute].push({ch, show: v => led.classList.toggle("off", v >= .5)});
  learnable(led, 0, [ID.mute], ch);
  led.after(knob(ID.level, ch));
  name.style.borderLeftColor = chColor(ch);
  name.title = "Pick this channel. Double-click opens its sound";
  name.onclick = () => selectChannel(ch);
  name.ondblclick = () => openWin("Synth");
  levelBars[ch].push(name.lastChild);
  lane.dataset.ch = ch;
  rackBox.append(row);
  rackRows.push({row, name: name.firstChild, lane});
  refresh(ch, ID.mute); refresh(ch, ID.level);
}
const rackNow = rackBox.appendChild(el("div"));   // where it is playing
rackNow.id = "rackNow";

const rackNotes = ch => [...patterns[PAT].notes.values()].filter(n => n.ch === ch);
const isSteps = notes => notes.every(n => n.key === notes[0].key && n.start % STEP === 0 && n.len <= 2 * STEP && !(n.flags & 3));
// The key that new steps of a channel get: that of its notes, else a kit's first pad, else middle C.
function stepKey(ch, notes) {
  if (notes.length) return notes[0].key;
  if (Math.round(state[ch][ID.mode]) === drumMode) return 36;   // its kick
  return PARAMS[ID.mode].choices[Math.round(state[ch][ID.mode])] === "Drum kit" ? Math.round(realValue(PARAMS[ID.kitKey], state[ch][ID.kitKey])) : STEP_KEY;
}
var rackReady = true, rackDue = false;         // var: the other files ask for a drawing before this one has run
function rackDraw() {
  if (!rackReady || rackDue) return;
  rackDue = true;
  requestAnimationFrame(() => { rackDue = false; if (isOpen("Rack")) rackPaint(); });
}
function rackPaint() {
  const len = patterns[PAT].len, bars = Math.max(1, Math.round(len / BAR)), steps = Math.round(BAR / STEP);
  rackPage = Math.min(rackPage, bars - 1);
  $("rackBar").textContent = `Bar ${rackPage + 1} of ${bars}`;
  $("rackPrev").disabled = !rackPage;
  $("rackNext").disabled = rackPage === bars - 1;
  for (const id of ["rackPrev", "rackNext", "rackBar"]) $(id).hidden = bars < 2;
  rackRows.forEach(({row, name, lane}, ch) => {
    const notes = rackNotes(ch), from = rackPage * BAR;
    row.classList.toggle("sel", ch === CH);
    name.textContent = soundName(ch);
    lane.className = "lane " + (isSteps(notes) ? "steps" : "mini");
    if (isSteps(notes)) {
      const on = new Set(notes.map(n => n.start));
      lane.style.setProperty("--n", steps);
      lane.title = "";
      lane.innerHTML = Array.from({length: steps}, (_, i) => `<b class="${Math.floor(i * STEP / BEAT) % 2 ? "odd" : ""}${on.has(from + i * STEP) ? " on" : ""}"></b>`).join("");
    } else {
      const keys = notes.map(n => n.key), lo = Math.min(...keys), span = Math.max(1, Math.max(...keys) - lo);
      lane.title = "Open these notes";
      lane.innerHTML = notes.filter(n => n.start < from + BAR && n.start + n.len > from).map(n => {
        const a = Math.max(0, n.start - from), b = Math.min(BAR, n.start + n.len - from);
        return `<b style="left:${a / BAR * 100}%;width:${(b - a) / BAR * 100}%;bottom:${8 + (n.key - lo) / span * 74}%;background:${chColor(n.ch)}"></b>`;
      }).join("");
    }
  });
  rackFollow();
}
let rackMoving = false;
function rackFollow() {                        // the column that sounds, while the open pattern plays
  if (rackMoving) return;
  rackMoving = true;
  const step = () => {
    const on = play.on && !play.song && play.pattern === PAT && isOpen("Rack");
    if (!on) { rackMoving = false; rackNow.hidden = true; return; }
    const at = Math.floor(playTick() / STEP) * STEP - rackPage * BAR, lane = rackRows[0].lane;
    rackNow.hidden = at < 0 || at >= BAR;
    rackNow.style.left = lane.offsetLeft + at / BAR * lane.offsetWidth + "px";
    rackNow.style.width = STEP / BAR * lane.offsetWidth + "px";
    requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}
$("rackPrev").onclick = () => { rackPage--; rackDraw(); };
$("rackNext").onclick = () => { rackPage++; rackDraw(); };

// A press sets or clears a step, and dragging on does the same to the steps it crosses.
let stepping = null;
function stepAt(x) {
  const r = stepping.lane.getBoundingClientRect(), i = Math.floor((x - r.left) / r.width * Math.round(BAR / STEP));
  if (i < 0 || i >= Math.round(BAR / STEP)) return;
  const start = rackPage * BAR + i * STEP, key = stepping.key, there = patterns[PAT].notes.get(spot({ch: stepping.ch, key, start}));
  if (stepping.on === undefined) stepping.on = !there;
  if (stepping.on === !!there) return;
  edit([{add: stepping.on ? 1 : 0, n: there || {start, len: STEP, ch: stepping.ch, key, vel: 100, flags: 0, pan: 0, fine: 0}}]);
}
rackBox.addEventListener("pointerdown", e => {
  const lane = e.target.closest(".lane");
  if (!lane || e.button) return;
  const ch = +lane.dataset.ch, notes = rackNotes(ch);
  if (ch !== CH) selectChannel(ch);
  if (!isSteps(notes)) { openWin("Roll"); return; }
  stepping = {ch, lane, key: stepKey(ch, notes)};
  rackBox.setPointerCapture(e.pointerId);
  stepAt(e.clientX);
});
rackBox.addEventListener("pointermove", e => { if (stepping) stepAt(e.clientX); });
for (const ev of ["pointerup", "pointercancel"]) rackBox.addEventListener(ev, () => { stepping = null; });

// ---- the browser: built-in sounds by kind, the saved ones, the saved songs ----
let songNames = [];
function browserDraw() {
  if (!rackReady) return;
  const open = new Set([...$("browser").querySelectorAll("details[open]")].map(d => d.dataset.group));
  const groups = PRESET_GROUPS.map(g => [g, Object.keys(PRESETS).filter(n => PRESETS[n].group === g).map(n => [n, "p:" + n])]);
  if (savedNames.length) groups.push(["My sounds", savedNames.map(n => [n, "s:" + n])]);
  if (songNames.length) groups.push(["Songs", songNames.map(n => [n, "song:" + n])]);
  $("browser").replaceChildren(...groups.map(([group, items]) => {
    const d = el("details", "", "<summary></summary>");
    d.dataset.group = group;
    d.open = open.has(group);
    d.firstChild.textContent = group;
    for (const [name, value] of items) {
      const b = el("button");
      b.textContent = name;
      b.dataset.value = value;
      b.onclick = () => { if (value.startsWith("song:")) songOpen(name); else pick(value); b.blur(); };
      d.append(b);
    }
    return d;
  }));
  browserMark();
}
function browserMark() {                       // what the selected channel plays
  if (!rackReady) return;
  const now = source[CH] ? entryOf(source[CH]) : "";
  for (const b of $("browser").querySelectorAll("button")) b.classList.toggle("sel", b.dataset.value === now || b.dataset.value === "song:" + songName);
}
browserDraw();
