// The number pad rows of the Synth tab: the Keychron K0 Max plugged into the board's USB port
// (k0.h; MSG_K0 in protocol.h). The numpad is in charge: a pick is sent, and the rows show what
// the numpad then says. The names follow k0.cpp.
const K0_WHAT = {profile: 0, layout: 1, scale: 2, root: 3, octave: 4, channel: 5, keys: 6, chord: 7, quality: 8,
  seventh: 9, ninth: 10, eleventh: 11, thirteenth: 12, sub: 13, bass: 14, latch: 15, SAVE: 16, PANIC: 17};
const K0_SETTINGS = 16, K0_CHORD_LAYOUT = 3;
const K0_SCALES = ["Major", "Minor", "Harmonic minor", "Melodic minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian",
  "Major pentatonic", "Minor pentatonic", "Blues", "Whole tone", "Hirajoshi", "In", "Kumoi", "Phrygian dominant", "Double harmonic",
  "Bhairav", "Hungarian minor", "Chromatic"];
const K0_CHORDS = ["Triad", "Seventh", "Sus2", "Sus4", "Power", "Add9", "Ninth", "Major", "Minor", "Diminished", "Augmented",
  "Major 7th", "Minor 7th", "Dominant 7th"];
const K0_LAYOUTS = ["Scale", "Iso", "Chromatic", "Chord", "Drum"];
const k0Customs = (names, count) => names.concat(Array.from({length: count}, (_, i) => "Custom " + (i + 1)));
// For each setting with choices: its row, its title, the choices' texts, and the value of the first one.
const K0_CHOICES = {
  profile: ["k0Box", "Profile: the numpad holds eight", Array.from({length: 8}, (_, i) => "Profile " + (i + 1)), 0],
  layout: ["k0Box", "Layout: what the pads play", K0_LAYOUTS, 0],
  root: ["k0Box", "Root", ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"], 0],
  scale: ["k0Box", "Scale", k0Customs(K0_SCALES, 8), 0],
  octave: ["k0Box", "Octave of the first pad", Array.from({length: 11}, (_, i) => "Oct " + (i - 1)), 0],
  channel: ["k0Box", "MIDI channel it sends on: 1 to 8 play the synth's channels", Array.from({length: 16}, (_, i) => "Ch " + (i + 1)), 1],
  keys: ["k0Box", "Keys: a MIDI controller, a plain number pad, or Control mode (Fn + knob press: the numpad works the synth and the e-ink panel; firmware 0.9 on)", ["Controller", "Number pad", "Control"], 0],
  chord: ["k0Chords", "Chord: what a pad of the Chord layout plays", k0Customs(K0_CHORDS, 8), 0],
  quality: ["k0Chords", "Quality: every chord major, minor, suspended or diminished, in place of the one the scale gives",
    ["Scale's own", "Major", "Minor", "Sus4", "Sus2", "Diminished"], 0],
};
// The settings that are off or on: buttons, lit when on.
const K0_SWITCHES = {
  latch: ["k0Box", "Latch", "Notes keep sounding after their key is let go, until it is struck again"],
  seventh: ["k0Chords", "7th", "Adds the seventh"], ninth: ["k0Chords", "9th", "Adds the ninth"],
  eleventh: ["k0Chords", "11th", "Adds the eleventh"], thirteenth: ["k0Chords", "13th", "Adds the thirteenth"],
  sub: ["k0Chords", "Sub", "The chord's root an octave down as well"],
  bass: ["k0Chords", "Bass", "A pad plays its root alone, an octave down"],
};
const k0Selects = {}, k0Buttons = {};
for (const [name, [box, title, texts, from]] of Object.entries(K0_CHOICES)) {
  const s = k0Selects[name] = document.createElement("select");
  s.title = title;
  texts.forEach((t, i) => s.append(new Option(t, i + from)));
  s.onchange = () => send(Uint8Array.of(MSG.K0, K0_WHAT[name], +s.value));
  $(box).insertBefore(s, $(box).querySelector("button, span"));
}
for (const [name, [box, text, title]] of Object.entries(K0_SWITCHES)) {
  const b = k0Buttons[name] = document.createElement("button");
  b.textContent = text;
  b.title = title + ". Not part of a profile: a profile change or unplugging takes it off";
  b.onclick = () => send(Uint8Array.of(MSG.K0, K0_WHAT[name], b.classList.contains("sel") ? 0 : 1));
  $(box).insertBefore(b, $(box).querySelector("#k0Panic, span"));
}
$("k0Save").onclick = () => send(Uint8Array.of(MSG.K0, K0_WHAT.SAVE, 0));
$("k0Panic").onclick = () => send(Uint8Array.of(MSG.K0, K0_WHAT.PANIC, 0));

function k0OnMsg(d) {
  const there = d.byteLength >= 4 + K0_SETTINGS && d.getUint8(1) === 1;
  $("k0Box").hidden = $("k0ChordRow").hidden = !there;
  $("k0Status").textContent = there ? "" : "Not plugged in (the K0 Max, in the board's USB port)";
  if (!there) return;
  const value = name => d.getUint8(4 + K0_WHAT[name]);
  for (const [name, s] of Object.entries(k0Selects)) s.value = value(name);
  for (const [name, b] of Object.entries(k0Buttons)) b.classList.toggle("sel", value(name) === 1);
  const names = textFrom(d, 4 + K0_SETTINGS).split("\n");
  [...k0Selects.profile.options].forEach((o, i) => o.textContent = "Profile " + (i + 1) + (names[i] ? ": " + names[i] : ""));
  // The chord settings wait for the Chord layout: say so when the pads play something else.
  $("k0ChordNote").textContent = value("layout") === K0_CHORD_LAYOUT ? "" : `Heard when the layout is Chord (it is ${K0_LAYOUTS[value("layout")]})`;
  $("k0Box").title = `K0 Max, firmware ${d.getUint8(2)}.${d.getUint8(3)}`;
}
