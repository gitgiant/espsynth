// The number pad row of the Synth tab: the Keychron K0 Max plugged into the board's USB port
// (k0.h; MSG_K0 in protocol.h). The numpad is in charge: a pick is sent, and the row shows what
// the numpad then says. The names follow k0.cpp.
const K0_WHAT = {profile: 0, layout: 1, scale: 2, root: 3, octave: 4, channel: 5, keys: 6, chord: 7, SAVE: 8};
const K0_SCALES = ["Major", "Minor", "Harmonic minor", "Melodic minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian",
  "Major pentatonic", "Minor pentatonic", "Blues", "Whole tone", "Hirajoshi", "In", "Kumoi", "Phrygian dominant", "Double harmonic",
  "Bhairav", "Hungarian minor", "Chromatic"];
const K0_CHORDS = ["Triad", "Seventh", "Sus2", "Sus4", "Power", "Add9", "Ninth", "Major", "Minor", "Diminished", "Augmented",
  "Major 7th", "Minor 7th", "Dominant 7th"];
const k0Customs = (names, count) => names.concat(Array.from({length: count}, (_, i) => "Custom " + (i + 1)));
// For each setting: its title, the choices' texts, and the value of the first one.
const K0_CHOICES = {
  profile: ["Profile: the numpad holds eight", Array.from({length: 8}, (_, i) => "Profile " + (i + 1)), 0],
  layout: ["Layout: what the pads play", ["Scale", "Iso", "Chromatic", "Chord", "Drum"], 0],
  root: ["Root", ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"], 0],
  scale: ["Scale", k0Customs(K0_SCALES, 8), 0],
  octave: ["Octave of the first pad", Array.from({length: 11}, (_, i) => "Oct " + (i - 1)), 0],
  chord: ["Chord: what a pad of the Chord layout plays", k0Customs(K0_CHORDS, 8), 0],
  channel: ["MIDI channel it sends on: 1 to 8 play the synth's channels", Array.from({length: 16}, (_, i) => "Ch " + (i + 1)), 1],
  keys: ["Keys: a MIDI controller, or a plain number pad", ["Controller", "Number pad"], 0],
};
const k0Selects = {};
for (const [name, [title, texts, from]] of Object.entries(K0_CHOICES)) {
  const s = k0Selects[name] = document.createElement("select");
  s.title = title;
  texts.forEach((t, i) => s.append(new Option(t, i + from)));
  s.onchange = () => send(Uint8Array.of(MSG.K0, K0_WHAT[name], +s.value));
  $("k0Box").insertBefore(s, $("k0Save"));
}
$("k0Save").onclick = () => send(Uint8Array.of(MSG.K0, K0_WHAT.SAVE, 0));

function k0OnMsg(d) {
  const there = d.byteLength >= 12 && d.getUint8(1) === 1;
  $("k0Box").hidden = !there;
  $("k0Status").textContent = there ? "" : "Not plugged in (the K0 Max, in the board's USB port)";
  if (!there) return;
  const name = textFrom(d, 12);
  for (const [key, s] of Object.entries(k0Selects)) s.value = d.getUint8(4 + K0_WHAT[key]);
  const p = d.getUint8(4);
  [...k0Selects.profile.options].forEach((o, i) => o.textContent = "Profile " + (i + 1) + (i === p && name ? ": " + name : ""));
  $("k0Box").title = `K0 Max, firmware ${d.getUint8(2)}.${d.getUint8(3)}`;
}
