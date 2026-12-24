// The number pad (the Keychron K0 Max; k0.h, MSG_K0 in protocol.h): its scale and chords in the Scale window, the rest
// in Setup. The board is in charge: a pick is sent, and the page shows what the board then says. The names follow k0.cpp.
const K0_WHAT = {profile: 0, layout: 1, scale: 2, root: 3, octave: 4, channel: 5, keys: 6, chord: 7, quality: 8,
  seventh: 9, ninth: 10, eleventh: 11, thirteenth: 12, sub: 13, bass: 14, latch: 15, SAVE: 16, PANIC: 17};
const K0_SETTINGS = 16, K0_CHORD_LAYOUT = 3;
const K0_CHORDS = ["Triad", "Seventh", "Sus2", "Sus4", "Power", "Add9", "Ninth", "Major", "Minor", "Diminished", "Augmented",
  "Major 7th", "Minor 7th", "Dominant 7th"];
const K0_LAYOUTS = ["Scale", "Iso", "Chromatic", "Chord", "Drum"];
const k0Customs = (names, count) => names.concat(Array.from({length: count}, (_, i) => "Custom " + (i + 1)));
const k0Numbers = (count, name) => Array.from({length: count}, (_, i) => name(i));
// The settings with choices: the box, the name, the choices, the value of the first one, a hint. usb: only a numpad on
// a USB cable has it, not the e-ink board's Bluetooth one.
const K0_CHOICES = {
  root: ["scaleCard", "Key", NAMES, 0, "The scale's root"],
  scale: ["scaleCard", "Scale", k0Customs(K0_SCALES, 8), 0, "The numpad's and the Pattern window's"],
  octave: ["scaleCard", "Octave", k0Numbers(11, i => i - 1), 0, "The first pad's"],
  layout: ["chordCard", "Keys play", K0_LAYOUTS, 0, "What the numpad's keys 1 to 9 play"],
  chord: ["chordCard", "Chord", k0Customs(K0_CHORDS, 8), 0, "What a key plays when the keys play chords"],
  quality: ["chordCard", "Quality", ["Scale's own", "Major", "Minor", "Sus4", "Sus2", "Diminished"], 0, "Every chord major, minor, suspended or diminished, in place of the one the scale gives"],
  channel: ["k0Box", "Plays channel", k0Numbers(16, i => i + 1), 1, "1 to 8 are the synth's channels"],
  profile: ["k0Box", "Profile", k0Numbers(8, i => "Profile " + (i + 1)), 0, "The numpad holds eight", "usb"],
  keys: ["k0Box", "Keys", ["Controller", "Number pad", "Control"], 0, "A MIDI controller, a plain number pad, or Control mode: the numpad works the synth (Fn + knob press; firmware 0.9 on)", "usb"],
};
// Those that are off or on.
const K0_SWITCHES = {
  seventh: ["chordCard", "7th", "Adds the seventh"], ninth: ["chordCard", "9th", "Adds the ninth"],
  eleventh: ["chordCard", "11th", "Adds the eleventh"], thirteenth: ["chordCard", "13th", "Adds the thirteenth"],
  sub: ["chordCard", "Sub", "The chord's root an octave down as well"], bass: ["chordCard", "Bass", "A key plays its root alone, an octave down"],
  latch: ["k0Box", "Latch", "Notes keep sounding after their key is let go, until it is struck again", "usb"],
};
const k0Fields = {}, k0Selects = {}, k0Buttons = {};
let k0There = false;
const k0Send = (what, value) => send(Uint8Array.of(MSG.K0, K0_WHAT[what], value));
function k0Put(what, value) { if (k0There) k0Send(what, value); return k0There; }   // for the piano roll's scale: false without a numpad
for (const [name, [box, title, texts, from, hint, usb]] of Object.entries(K0_CHOICES)) {
  const s = k0Selects[name] = el("select");
  s.title = hint;
  texts.forEach((t, i) => s.add(new Option(t, i + from)));
  s.onchange = () => k0Send(name, +s.value);
  const f = k0Fields[name] = field(title, s);
  if (usb) f.classList.add(usb);
  if (box === "k0Box") $(box).lastElementChild.before(f); else $(box).append(f);
}
const k0Adds = field("Add", el("div", "seg"));
$("chordCard").append(k0Adds);
for (const [name, [box, text, title, usb]] of Object.entries(K0_SWITCHES)) {
  const b = k0Buttons[name] = el("button", usb || "", text);
  b.title = title;
  b.onclick = () => k0Send(name, b.classList.contains("sel") ? 0 : 1);
  if (box === "k0Box") $(box).lastElementChild.prepend(b); else k0Adds.lastChild.append(b);
}
$("k0Save").classList.add("usb");
$("k0Save").onclick = () => k0Send("SAVE", 0);
$("k0Panic").onclick = () => k0Send("PANIC", 0);

function k0ForBoard() {                        // the e-ink board's numpad (extras.js calls it): keys 1-9 play notes or chords
  const s = k0Selects.layout;
  s.replaceChildren(new Option("Notes", 0), new Option("Chords", K0_CHORD_LAYOUT));
  while (k0Selects.channel.length > CHANNELS) k0Selects.channel.remove(CHANNELS);
}
function k0Show() {
  $("k0Box").hidden = $("scaleCard").hidden = $("chordCard").hidden = !k0There;
  $("k0None").hidden = k0There;
}
function k0OnMsg(d) {
  k0There = d.byteLength >= 4 + K0_SETTINGS && d.getUint8(1) === 1;
  k0Show();
  const eink = document.body.classList.contains("eink");
  if (!eink) $("k0Status").textContent = k0There ? `K0 Max, firmware ${d.getUint8(2)}.${d.getUint8(3)}` : "Not plugged in (a K0 Max, in the board's USB port)";
  if (!k0There) return;
  const value = name => d.getUint8(4 + K0_WHAT[name]);
  for (const [name, s] of Object.entries(k0Selects)) s.value = value(name);
  for (const [name, b] of Object.entries(k0Buttons)) b.classList.toggle("sel", value(name) === 1);
  const names = textFrom(d, 4 + K0_SETTINGS).split("\n");
  [...k0Selects.profile.options].forEach((o, i) => o.textContent = "Profile " + (i + 1) + (names[i] ? ": " + names[i] : ""));
  const chords = value("layout") === K0_CHORD_LAYOUT;   // the chord settings wait for it
  for (const f of [k0Fields.chord, k0Fields.quality, k0Adds]) f.classList.toggle("faint", !chords);
  setScale(value("root"), value("scale"));
}
k0Show();
