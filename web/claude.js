
// ---- the Claude tab: ask for a sound, notes or a whole song in words, look at the answer, Apply ----
// This page asks the Claude API itself (the browser needs the internet; the synth takes no part and
// never sees the key). The key stays in this browser (localStorage), so each device and each address
// of the synth needs it once. Claude can set what clSettings lists on any channel, and write patterns and the
// playlist. Its answer is checked against that, and nothing changes until Apply. What was there before is
// kept in this browser too, so that Undo still works after a reload.
const CL_MODEL = "claude-opus-5-6", CL_KEY = "claudeKey";
const CL_PRICE = {input_tokens: 4, output_tokens: 20, cache_creation_input_tokens: 5, cache_read_input_tokens: .2};   // $ a million
// Besides the sound (PATCH_IDS): the channel's place in the mix. A new sound leaves it alone.
const CL_EXTRA = ["level", "pan", "send1", "send2"].map(n => ID[n]);
const clSettings = [...PATCH_IDS, ...CL_EXTRA], clAllowed = new Set(clSettings);
const clObject = properties => ({type: "object", additionalProperties: false, required: Object.keys(properties), properties});
const clList = properties => ({type: "array", items: clObject(properties)});
const clInt = {type: "integer"}, clString = {type: "string"};
const CL_SCHEMA = clObject({
  name: {type: "string", description: "A name for the sound, the pattern or the song: 1 to 24 letters, digits and spaces"},
  about: {type: "string", description: "One to three short plain sentences for the player: what changes and how it will sound"},
  new_song: {type: "boolean", description: "true: every pattern and the playlist are emptied first. false: what you do not give stays"},
  tempo: {type: "number", description: "bpm; 0 leaves it as it is"},
  channels: clList({channel: clInt, name: clString, start: {type: "string", description: "current, defaults, or the name of a built-in sound"},
                    settings: clList({name: clString, value: clString}),
                    words: {type: "string", description: "What the channel sings when its mode is Voice, a phrase a line; empty leaves its words as they are"},
                    drums: {...clList({drum: {type: "string", enum: DRUM_NAMES}, kit: {type: "string", enum: ["", ...DRUM_KITS]}, tune: clInt, decay: clInt, tone: clInt, snap: clInt, level: clInt}),
                            description: "Drum synth only: the drums that differ from the channel's kit. kit: another kit's drum in its place, or empty; tune -24 to 24 semitones; decay, tone, snap -100 to 100, 0 as the kit has it; level 0 to 200, 100 as the kit has it"}}),
  patterns: clList({pattern: clInt, bars: clInt, parts: clList({channel: clInt, loop_bars: clInt, notes: clString})}),
  playlist: clObject({write: {type: "boolean", description: "true: clips replaces the pattern clips of the playlist"},
                      clips: clList({track: clInt, pattern: clInt, bar: clInt, bars: clInt})})});

// The effects' own On switches: clChain sets them, so Claude is not told of them.
const clSwitch = new Set(FX_NAMES.slice(1).map((_, i) => fxOn(i + 1)));
const clNow = ch => new Map(clSettings.map(id => [id, state[rowOf(ch, id)][id]]));
function clText(id, v) {                       // a setting as Claude reads and writes it: a choice, or a number in its unit
  const p = PARAMS[id];
  if (p.curve === "ENUM") return p.choices[Math.round(v)];
  return p.name === "glide" && v <= 0 ? "0" : String(+realValue(p, v).toPrecision(4));
}
function clPosition(id, text) {                // the knob position for such a text; throws what is wrong with it
  const p = PARAMS[id];
  text = String(text).trim();
  if (p.curve === "ENUM") {
    const at = p.choices.findIndex(c => c.toLowerCase() === text.toLowerCase());
    if (at < 0) throw `${p.name} has no choice "${text}"; it has: ${p.choices.join(", ")}`;
    return at;
  }
  const x = +text;
  if (!text || !isFinite(x)) throw `${p.name}: "${text}" is not a number`;
  if (p.name === "glide" && x <= 0) return 0;
  const v = p.curve === "EXP" ? Math.log(Math.max(x, p.lo) / p.lo) / Math.log(p.hi / p.lo) : (x - p.lo) / (p.hi - p.lo);
  return Math.max(0, Math.min(1, v));
}
function clDescribed(values) {                 // a sound as text: what differs from the defaults
  const off = SLOTS.filter(s => { const n = Math.round(values.get(s)); return n && values.get(fxOn(n)) < .5; });   // as good as an empty slot
  return PATCH_IDS.filter(id => !clSwitch.has(id) && !off.includes(id) && Math.abs(values.get(id) - PARAMS[id].def) > 1e-4).map(id => PARAMS[id].name + "=" + clText(id, values.get(id))).join(", ") || "the defaults";
}
// An effect sounds only in a slot and switched on: gives it whichever of the two is missing. Those in `quiet` stay
// in their slot, switched off, as the player left them.
function clChain(values, quiet = new Set()) {
  const seen = new Set();
  for (const slot of SLOTS) {
    const n = Math.round(values.get(slot));
    if (n && seen.has(n)) values.set(slot, 0);
    else if (n) { seen.add(n); if (!quiet.has(n)) values.set(fxOn(n), 1); }
  }
  for (let n = 1; n < FX_NAMES.length; n++) {
    if (seen.has(n) || values.get(fxOn(n)) < .5) continue;
    const free = SLOTS.find(slot => !Math.round(values.get(slot)));
    if (free === undefined) values.set(fxOn(n), 0); else values.set(free, n);
  }
}
// The notes of one part, "beat/length/key/velocity" with spaces between, repeated every loop_bars to the pattern's end.
function clNotes(part, bars, wrong) {
  const ch = part.channel - 1, loop = part.loop_bars, where = `channel ${part.channel}'s notes: `, notes = [], bad = [];
  if (!(ch >= 0 && ch < CHANNELS)) { wrong.push(`there is no channel ${part.channel}`); return notes; }
  if (!(loop >= 1 && loop <= bars)) { wrong.push(where + `loop_bars ${loop} is not 1 to the pattern's ${bars}`); return notes; }
  for (const text of part.notes.split(/\s+/).filter(Boolean)) {
    const n = text.split("/").map(x => x === "" ? NaN : +x), [beat, length, key, vel] = n;
    if (n.length !== 4 || !(beat >= 0 && Math.round(beat * TPQ) < loop * BAR && length > 0 && key >= 0 && key <= 127 && key % 1 === 0 && vel >= 1 && vel <= 127)) { bad.push(text); continue; }
    for (let at = 0; at < bars * BAR; at += loop * BAR) notes.push(clampNote({start: at + beat * TPQ, len: length * TPQ, ch, key, vel, flags: 0, pan: 0, fine: 0}));
  }
  if (bad.length) wrong.push(where + "not beat/length/key/velocity within the loop and the ranges: " + bad.slice(0, 8).join(" "));
  return notes;
}
// What an answer makes of the synth as it is now: {changes: [{ch, id, from, to}], sounds: {ch: name},
// sung: [{ch, from, to}] (words), patterns: [{p, bars, notes (every channel's)}], clips: all of the playlist, or null, wrong: [texts]}.
function clBuild(answer) {
  const wrong = [], changes = [], sounds = {}, sung = [], drummed = [], fresh = answer.new_song;
  const change = (ch, id, to) => { const from = state[rowOf(ch, id)][id]; if (Math.abs(to - from) > 1e-4) changes.push({ch, id, from, to}); };
  for (const {channel, name, start, settings, words: lyrics, drums} of answer.channels) {
    const ch = channel - 1, preset = PRESETS[start], bad = text => wrong.push(`channel ${channel}: ${text}`);
    if (!(ch >= 0 && ch < CHANNELS)) { wrong.push(`there is no channel ${channel}`); continue; }
    if (ch in sounds) { bad("given twice"); continue; }
    const values = clNow(ch);
    if (preset || start === "defaults") for (const id of PATCH_IDS) values.set(id, preset?.[PARAMS[id].name] ?? PARAMS[id].def);
    else if (start !== "current") bad(`there is no built-in sound "${start}"`);
    const quiet = new Set(start === "current" ? SLOTS.map(s => Math.round(values.get(s))).filter(n => n && values.get(fxOn(n)) < .5) : []);
    for (const {name, value} of settings) {
      if (!clAllowed.has(ID[name])) bad(`there is no setting "${name}"`);
      else try {
        values.set(ID[name], clPosition(ID[name], value));
        if (SLOTS.includes(ID[name])) quiet.delete(values.get(ID[name]));
        for (const n of quiet) if (fxOn(n) === ID[name]) quiet.delete(n);
      } catch (e) { bad(String(e)); }
    }
    if (start !== "current" || settings.length) clChain(values, quiet);
    sounds[ch] = name;
    if (lyrics && lyrics.trim() !== words[ch].text) sung.push({ch, from: words[ch].text, to: lyrics.trim()});
    if (start !== "current" || drums?.length) {
      const to = drumSets[ch].map(d => start === "current" ? {...d} : drumDefault());
      for (const {drum, kit, ...d} of drums || []) {
        const i = DRUM_NAMES.indexOf(drum), k = kit ? DRUM_KITS.indexOf(kit) : -1;
        if (i < 0 || (kit && k < 0) || !(Math.abs(d.tune) <= 24 && ["decay", "tone", "snap"].every(f => Math.abs(d[f]) <= 100) && d.level >= 0 && d.level <= 200)) bad(`this drum is out of range: ${JSON.stringify({drum, kit, ...d})}`);
        else to[i] = {kit: k + 1, ...d};
      }
      if (!to.every((d, i) => drumSame(d, drumSets[ch][i]))) drummed.push({ch, from: drumSets[ch].map(d => ({...d})), to});
    }
    for (const id of clSettings) change(ch, id, values.get(id));
  }
  if (answer.tempo) change(0, ID.tempo, clPosition(ID.tempo, answer.tempo));
  if (fresh) for (let ch = 0; ch < CHANNELS; ch++) for (const name of ["mute", "solo"]) change(ch, ID[name], 0);

  const made = new Map();
  if (fresh) for (let p = 0; p < PATTERNS; p++) made.set(p, {p, bars: 1, notes: []});
  const given = new Set();
  for (const {pattern, bars, parts} of answer.patterns) {
    const p = pattern - 1;
    if (!(p >= 0 && p < PATTERNS)) { wrong.push(`there is no pattern ${pattern}, only 1 to ${PATTERNS}`); continue; }
    if (given.has(p)) { wrong.push(`pattern ${pattern} is given twice`); continue; }
    given.add(p);
    if (!(bars >= 1 && bars <= MAX_BARS)) { wrong.push(`pattern ${pattern} has ${bars} bars, not 1 to ${MAX_BARS}`); continue; }
    const written = new Set(parts.map(part => part.channel - 1)), notes = new Map();
    if (!fresh) for (const n of patterns[p].notes.values()) if (!written.has(n.ch)) notes.set(spot(n), n);
    for (const part of parts) for (const n of clNotes(part, bars, wrong)) notes.set(spot(n), n);
    if (notes.size > MAX_NOTES) wrong.push(`pattern ${pattern} has ${notes.size} notes; it holds ${MAX_NOTES}`);
    made.set(p, {p, bars, notes: [...notes.values()]});
  }

  let list = null;
  if (fresh || answer.playlist.write) {
    const kept = fresh ? [] : [...clips.values()].filter(c => c.kind), spots = new Set(kept.map(cspot));   // kind 1: automation
    list = [...kept];
    for (const c of answer.playlist.write ? answer.playlist.clips : []) {
      const clip = {start: (c.bar - 1) * BAR, len: c.bars * BAR, offset: 0, track: c.track - 1, kind: 0, index: c.pattern - 1, flags: 0};
      if (!(c.track >= 1 && c.track <= TRACKS && c.pattern >= 1 && c.pattern <= PATTERNS && c.bar >= 1 && c.bars >= 1 && clip.len <= 65535 && clip.start + clip.len <= MAX_SONG)) wrong.push("this clip is out of range: " + JSON.stringify(c));
      else if (spots.has(cspot(clip))) wrong.push(`two clips start at bar ${c.bar} on track ${c.track}`);
      else { spots.add(cspot(clip)); list.push(clip); }
    }
    if (list.length > MAX_CLIPS) wrong.push(`the playlist holds ${MAX_CLIPS} clips, not ${list.length}`);
  }
  return {changes, sounds, sung, drummed, patterns: [...made.values()], clips: list, wrong};
}

// The same text every time, so that the API keeps it cached and it costs a twentieth.
function clSystem() {
  const lines = [], told = new Map();          // a control like one before it (the matrix's eight slots) is not spelled out again
  let group = "";
  for (const id of clSettings) {
    if (clSwitch.has(id)) continue;
    const p = PARAMS[id];
    if (p.group !== group) lines.push(`[${group = p.group}]`);
    const range = p.curve === "ENUM" ? p.choices.join(" | ") : `${p.lo} to ${p.hi} ${p.unit}`, like = range.length > 40 && told.get(range);
    if (!like) told.set(range, p.name);
    lines.push(`${p.name} (${p.label}): ${like ? "as " + like : range}; default ${clText(id, p.def)}`);
  }
  // The Showcase sounds are told by their hints alone, to keep the request small.
  const sounds = Object.entries(PRESETS).map(([name, preset]) =>
    `${name} (${preset.group}): ` + (preset.group === "Showcase" ? preset.hint : clDescribed(new Map(PATCH_IDS.map(id => [id, PARAMS[id].name in preset ? preset[PARAMS[id].name] : PARAMS[id].def])))));
  return `You make sounds, notes and whole songs on a small hardware synthesizer. The player says what they want in their own words, often dictated, so allow for misheard words. Your answer is shown to them, and goes onto the synth when they press Apply.

The synth has ${CHANNELS} channels, each with one sound; ${PATTERNS} patterns, each holding notes for any of the channels; and a playlist that arranges patterns into a song. Give only what changes and leave the lists empty otherwise. A sound, a change to it, or notes without a channel named are for the selected channel and the open pattern. If they ask for something you cannot set here (the firmware, the screens, automation), change nothing and say in "about" that this tab cannot do it yet.

channels: start is what the settings are put on top of: current (the channel as it is, for a change such as "darker" or "less reverb"), defaults, or the name of a built-in sound, which is the quickest way to a good sound. Give only the settings that differ from it. For a change, move what the change needs and leave the rest alone. name is the sound's name.

A value is a number in the unit shown, without the unit, or one of the listed choices word for word.

- mode picks the kind of voice. Oscillator, Mix and Unison settings act in Analog, Formant (the oscillators through a mouth: voVowel runs A E I O U, for choirs and wordless singing) and Wavetable, which uses its table instead of the oscillators' waves; FM uses the four operators (an algorithm such as 4>3>2>1 reads: 4 modulates 3, and so on; the last ones are heard); Pluck is a plucked string; Modal is something struck (moHard: soft to hard mallet). Osc 1's octave, semitone and fine tune Pluck, Modal, Sampler and Granular. Sampler, Drum kit and Granular (a sample as a cloud of grains, to stretch or freeze it) need a sample: use them only with one that is listed as loaded. A loop in the Sampler plays in time by itself (smpLoop Auto, smpFit Stretch): one note at key 60 as long as it should play, attack at its shortest, filter Off or wide open; another key moves its pitch, not its time. smpSlice cuts it up instead: the root key plays the first slice, each key above it the next, so 1/8 on a loop of 16 beats gives 32 slices on keys 60 to 91 to put in a new order. Use the User tables only if the channel already does.
- Voice sings real English words: the channel's words field holds them, a phrase a line, and each note sings the next syllable (notes that start together share one). Start from Singer. Give the part exactly one note for each syllable of the words, counted as they are spoken, over all the patterns in the order they play; the words start again when they run out and when the song repeats. Notes of half a beat or longer, at a tempo that leaves each at least 0.25 seconds, in the keys 45 to 69 and mostly by step, are understood best. filter Off, attack at its shortest. Keep words simple, one singer clearly louder than the rest; a choir is chords on that channel.
- Drum synth holds a whole drum set on one channel, made without samples: the key's name picks the drum, in any octave: C ${DRUM_NAMES[0]}, ${["C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"].map((k, i) => k + " " + DRUM_NAMES[i + 1]).join(", ")} (so 36 is the kick, 38 the snare, 42 the closed hat, 46 the open hat, which the closed one cuts off). drumKit is the set; pick the one that suits the style, and change single drums in the channel's drums field, also with drums out of another kit, so that songs do not all have the same drums. drumTune, drumDecay and drumSnap act on the whole set. Drums play to their end, whatever the note's length. filter Off. Velocity makes them louder and brighter: use it for accents and ghost notes. Only effects that suit the whole set belong on the channel.
- fold bends the oscillators' sum back on itself (West Coast): best on one Sine or Triangle, moved by an envelope or velocity through the matrix. The matrix's Position is the table position, the vowel, or the place in the sample; FM amount moves o1Bend too. Key counts three octaves either way of C4 as the whole amount; Random is one number for each note, so notes differ a little. l1Fade lets LFO 1's vibrato come in after a note has started. o1Bend: oscillator 2 bends oscillator 1's phase (o2Level can be 0), for glassy to harsh tones.
- An effect is heard when it stands in a slot (fx1 to fx6, in order).
- The filter and its envelope, the amp envelope, the LFOs and the matrix act in every mode.
- Up to 24 notes sound at once on a small processor, and chords are common: use unison of 3 or 4 and more than three or four effects only where the sound needs them.
- The player's keys play every note equally hard, so a sound must be complete without velocity: get life from envelopes, LFOs and effects.
- Keep it about as loud as the built-in sounds, and keep feedback and resonance short of howling unless they ask for that.
- level, pan, send1 and send2 (the mixer) stay as they are, also under a new sound: set them when they ask, or to balance a song.

patterns: a part is everything one channel plays in that pattern and replaces what it had there, so for a change give the old notes too, changed; channels without a part keep theirs. notes is text: beat/length/key/velocity for each note, with spaces between, such as "0/0.5/60/110 1.5/0.25/67/90". beat and length count quarter notes from the start of the pattern, key is the MIDI key (60 is C4), velocity 1 to 127. A part that repeats is written once: loop_bars is the length of what you wrote, and it repeats to the pattern's end. Keep a pattern's bars unless they ask. Do not rewrite a part that is shown cut off ("and more").

playlist: set write to arrange patterns; clips is then all of the playlist's pattern clips. bar counts from 1; a clip longer than its pattern repeats it; clips on different tracks sound together.

A new song or composition: set new_song, give every channel you use a sound, set the tempo, and always write the playlist. Unless they say otherwise, aim for one to two minutes with a shape: an intro, sections that differ, and an ending. A song stays small and easy to vary when each pattern holds one or two instruments (drums, bass, chords, melody) on a playlist track of its own, so that sections come from which clips play. For drums use one channel with a sound from Drum kits. Give the kick or the snare a Drum synth channel of its own where it needs its own effects (a snare in a big reverb), or where other channels duck under the kick alone (cpKey). A channel each with the sounds from Drums & Perc (all at about key 60) also works. Leave room under the 24 notes, counting releases, and balance the levels. If they want to add to the song they have, leave new_song false and build on what is there.

The settings:
${lines.join("\n")}

The built-in sounds, as what differs from the defaults, to show what works on this synth:
${sounds.join("\n")}`;
}
const clNotesText = (notes, most) => notes.sort((a, b) => a.start - b.start).slice(0, most).map(n => `${+(n.start / TPQ).toFixed(3)}/${+(n.len / TPQ).toFixed(3)}/${n.key}/${n.vel}`).join(" ") + (notes.length > most ? " and more" : "");
let clLast = null;                             // the last request and answer: {text, shown: the answer, applied}
function clRequest(text, ch, pat) {
  const parts = [];
  if (clLast) parts.push(`The player's request before this one: "${clLast.text}". They ${clLast.applied ? "applied" : "did not apply"} your answer:\n${JSON.stringify(clLast.shown).slice(0, 20000)}`);
  parts.push(`Selected: channel ${ch + 1}, pattern ${pat + 1}. Tempo ${clText(ID.tempo, state[0][ID.tempo])} bpm. A bar has ${BAR / TPQ} quarter notes. Samples loaded: ${samples.map((s, i) => `${i + 1} ${s.name}${s.bpm ? ` (a loop, ${s.beats} beats at ${Math.round(s.bpm)} bpm)` : ""}`).filter(Boolean).join(", ") || "none"}.`);
  for (let c = 0; c < CHANNELS; c++) {
    const now = clNow(c);
    if (Math.round(state[c][ID.mode]) === drumMode) for (const [i, d] of drumSets[c].entries()) if (!drumSame(d, drumDefault())) parts.push(`Channel ${c + 1}'s ${DRUM_NAMES[i]}: ${JSON.stringify({...d, kit: d.kit ? DRUM_KITS[d.kit - 1] : ""})}`);
    if (words[c].text) parts.push(`Channel ${c + 1}'s words, ${words[c].syllables || "?"} syllables:\n${words[c].text}`);
    parts.push(`Channel ${c + 1}'s sound: ${clDescribed(now)}; ${CL_EXTRA.map(id => PARAMS[id].name + "=" + clText(id, now.get(id))).join(", ")}`);
  }
  let room = 4000;                             // notes told in all; the open pattern comes first
  for (const p of [pat, ...patterns.keys()].filter((p, i) => !i || p !== pat)) {
    const all = [...patterns[p].notes.values()], lines = [];
    for (let c = 0; c < CHANNELS; c++) {
      const notes = all.filter(n => n.ch === c), most = Math.min(notes.length, room, p === pat ? 1000 : 400);
      room -= most;
      if (notes.length) lines.push(`channel ${c + 1}: ${clNotesText(notes, most)}`);
    }
    if (lines.length || p === pat) parts.push(`Pattern ${p + 1}, ${patterns[p].len / BAR} bars. ${lines.join("\n") || "Empty."}`);
  }
  const list = [...clips.values()].filter(c => !c.kind).sort((a, b) => a.start - b.start);
  parts.push("The playlist: " + (list.map(c => `track ${c.track + 1} pattern ${c.index + 1} bar ${+(c.start / BAR + 1).toFixed(3)} bars ${+(c.len / BAR).toFixed(3)}`).join("; ") || "empty"));
  return parts.concat("The player asks: " + text).join("\n\n");
}

let clStop = null;                             // stops the request under way
// One request. The answer streams in, which keeps a long one from timing out. Returns {stop, text, usage}; onText hears the text so far.
async function clCall(content, onText) {
  let r;
  try {
    r = await fetch("https://api.anthropic.com/v1/messages", {method: "POST", signal: clStop.signal,
      headers: {"content-type": "application/json", "x-api-key": localStorage.getItem(CL_KEY), "anthropic-version": "2023-06-01",
                "anthropic-beta": "server-side-fallback-2026-07-01", "anthropic-dangerous-direct-browser-access": "true"},
      body: JSON.stringify({model: CL_MODEL, max_tokens: 64000, stream: true, fallbacks: "default", messages: [{role: "user", content}],
        system: [{type: "text", text: clSystem(), cache_control: {type: "ephemeral"}}],
        output_config: {effort: "medium", format: {type: "json_schema", schema: CL_SCHEMA}}})});
  } catch (e) { throw clStop.signal.aborted ? "Stopped." : "Claude cannot be reached. Does this device have internet?"; }
  if (r.status === 401) throw "Claude does not accept this API key. Remove it and enter it again.";
  if (r.status === 429) throw "Too many requests for this key just now. Try again in a minute.";
  if (r.status >= 500) throw "Claude is busy. Try again in a minute.";
  if (!r.ok) throw "Claude could not answer: " + ((await r.json().catch(() => ({}))).error?.message || r.status);
  const reply = {stop: null, text: "", usage: {}}, reader = r.body.getReader(), decoder = new TextDecoder();
  let rest = "";
  try {
    for (;;) {
      const {done, value} = await reader.read();
      if (done) break;
      const lines = (rest + decoder.decode(value, {stream: true})).split("\n");
      rest = lines.pop();
      for (const line of lines) {
        if (!line.startsWith("data:")) continue;
        const m = JSON.parse(line.slice(5));
        if (m.type === "error") throw "Claude is busy. Try again in a minute.";
        if (m.type === "content_block_start" && m.content_block.type === "text") reply.text = m.content_block.text || "";   // the last text block is the answer
        if (m.type === "content_block_delta" && m.delta.type === "text_delta") onText(reply.text += m.delta.text);
        if (m.type === "message_delta") reply.stop = m.delta.stop_reason;
        Object.assign(reply.usage, m.message?.usage, m.usage);
      }
    }
  } catch (e) { throw clStop.signal.aborted ? "Stopped." : typeof e === "string" ? e : "The connection to Claude broke off. Ask again."; }
  if (!reply.stop) throw "The connection to Claude broke off. Ask again.";
  return reply;
}
// Claude's checked answer; it gets one more try, with what was wrong. cost.usd adds up what was spent.
async function clAnswer(text, ch, pat, cost, onText) {
  const request = clRequest(text, ch, pat);
  let content = request;
  for (let n = 0; n < 2; n++) {
    const reply = await clCall(content, onText);
    for (const k in CL_PRICE) cost.usd += (reply.usage[k] || 0) * CL_PRICE[k] / 1e6;
    if (reply.stop === "refusal") throw "Claude declined that one. Try other words.";
    if (reply.stop === "max_tokens") throw "The answer got too long. Ask for less at once.";
    let answer, wrong;
    try {
      if (reply.stop !== "end_turn") throw 0;
      answer = JSON.parse(reply.text);
      wrong = clBuild(answer).wrong;
    } catch (e) { throw "Claude's answer was not usable. Ask again."; }
    if (!wrong.length) return answer;
    content = `${request}\n\nYour first answer to this was:\n${reply.text}\n\nThat does not fit the synth:\n${wrong.slice(0, 40).join("\n")}\nGive the whole answer again with that put right.`;
  }
  throw "Claude's answer did not fit the synth. Ask again.";
}

// ---- on the page ----
const CL_DONE = "claudeUndo", CL_UNDOS = 10;
let clShown = null;                            // the answer on show
let clDone = [];                               // applied and not undone, the last one last: {answer, before: what Undo puts back}
const clOn = () => !!clShown && clDone.at(-1)?.answer === clShown;
function clStatus(text, warn = false) { $("clStatus").textContent = text; $("clStatus").classList.toggle("warn", warn); }
function clShowKey() {
  const has = !!localStorage.getItem(CL_KEY);
  $("clSetup").hidden = has;
  $("clAsk").hidden = !has;
}
const clValue = (id, v) => PARAMS[id].curve === "ENUM" ? PARAMS[id].choices[Math.round(v)] : valueText(PARAMS[id], v);
const clMany = (n, what) => `${n} ${what}${n === 1 ? "" : "s"}`;
function clShow() {
  $("clAnswer").hidden = !clShown;
  $("clUndo").hidden = !clDone.length;
  $("clUndo").title = clDone.length ? `Take back "${clDone.at(-1).answer.name}"` : "";
  if (!clShown) return;
  const answer = clShown, on = clOn();
  let empty = false;
  if (!on) {
    const {changes, sounds, sung, drummed, patterns: made, clips: list} = clBuild(answer), box = $("clChanges");
    const line = text => { box.appendChild(el("div")).textContent = text; };
    const full = made.filter(m => m.notes.length || !answer.new_song);
    empty = !changes.length && !sung.length && !drummed.length && !made.length && !list;
    box.textContent = "";
    if (list) line(`Playlist: ${clMany(list.length, "clip")}, ${clMany(Math.ceil(Math.max(0, ...list.map(c => c.start + c.len)) / BAR), "bar")}`);
    for (const m of full) line(`Pattern ${m.p + 1}: ${clMany(m.bars, "bar")}, ${clMany(m.notes.length, "note")}, channels ${[...new Set(m.notes.map(n => n.ch + 1))].sort().join(", ") || "none"}`);
    for (const {ch, to} of drummed) line(`Channel ${ch + 1}, drums changed: ${DRUM_NAMES.filter((_, i) => !drumSame(to[i], drumSets[ch][i])).join(", ")}`);
    for (const {ch, to} of sung) line(`Channel ${ch + 1} sings: ${to.replace(/\n/g, " / ")}`);
    for (const {ch, id, from, to} of changes) line(`${PARAMS[id].scope === "G" ? "" : `Channel ${ch + 1}${sounds[ch] ? ` (${sounds[ch]})` : ""}, `}${PARAMS[id].group}, ${PARAMS[id].label}: ${clValue(id, from)} \u2192 ${clValue(id, to)}`);
    $("clCount").textContent = empty ? "No changes" : [list && "the playlist", full.length && clMany(full.length, "pattern"), changes.length && clMany(changes.length, "setting"), drummed.length && "drums", sung.length && "words"].filter(Boolean).join(", ");
  }
  const only = answer.channels.length === 1 && !answer.patterns.length && !answer.playlist.write ? ` to channel ${answer.channels[0].channel}` : "";
  $("clName").textContent = answer.name;
  $("clAbout").textContent = answer.about + (answer.new_song ? on ? " Undo brings back the song that was open." : " Apply replaces the song that is open; Undo brings it back." : "");
  $("clApply").textContent = on ? "Applied" : answer.new_song ? "Apply the song" : "Apply" + only;
  $("clApply").disabled = on || empty;
}
function clKeep() {                            // for Undo after a reload; the oldest go when the browser's store is full
  for (let from = Math.max(0, clDone.length - CL_UNDOS); from <= clDone.length; from++)
    try { return localStorage.setItem(CL_DONE, JSON.stringify(clDone.slice(from))); } catch (e) { }
}
// What Undo keeps lasts longer than a firmware, where a setting can get another number: it is kept by name, a choice by its text.
const clNamed = values => values.map(([ch, id, v]) => [ch, PARAMS[id].name, PARAMS[id].curve === "ENUM" ? PARAMS[id].choices[Math.round(v)] : v]);
const clNumbered = values => values.filter(([, name, v]) => name in ID && (typeof v === "number" || PARAMS[ID[name]].choices?.includes(v)))
  .map(([ch, name, v]) => [ch, ID[name], typeof v === "number" ? v : PARAMS[ID[name]].choices.indexOf(v)]);
// Puts {values: [[ch, id, v]], patterns: [{p, bars, notes}], clips, mute} on the synth, and here. Notes and clips that stay are not sent.
function clPut({values, patterns: made, clips: list, mute}) {
  const byChannel = {};
  for (const [ch, id, v] of values) { show(ch, id, v); (byChannel[ch] = byChannel[ch] || []).push(id); }
  for (const ch in byChannel) sendParams(+ch, byChannel[ch]);
  for (const {p, bars, notes} of made) {
    const pat = patterns[p], want = new Map(notes.map(n => [spot(n), n]));
    if (pat.len !== bars * BAR) {
      pat.len = bars * BAR;
      send(Uint8Array.of(MSG.SEQ_LENGTH, p, bars));
    }
    edit([...pat.notes.values()].filter(n => !want.has(spot(n))).map(n => ({add: 0, n}))
      .concat(notes.filter(n => !sameNote(n, pat.notes.get(spot(n)))).map(n => ({add: 1, n}))), true, p);
  }
  if (list) {
    const want = new Map(list.map(c => [cspot(c), c]));
    plEdit([...clips.values()].filter(c => !want.has(cspot(c))).map(c => ({add: 0, c}))
      .concat(list.filter(c => !sameClip(c, clips.get(cspot(c)))).map(c => ({add: 1, c}))));
  }
  if (mute !== null && mute !== trackMute) setTrackMute(mute);
  showBars();
  rollDraw();
  plDraw();
}
const clReady = () => ws && ws.readyState === 1 && !outdated || (notice("The synth is not connected", true), false);
$("clApply").onclick = () => {
  if (!clReady()) return;
  const answer = clShown, {changes, sounds, sung, drummed, patterns: made, clips: list, wrong} = clBuild(answer), fresh = answer.new_song;
  if (wrong.length) return notice("The synth has changed since. Ask again.", true);
  const before = {words: sung.map(s => [s.ch, s.from]), drums: drummed.map(d => [d.ch, d.from]), values: clNamed(changes.map(c => [c.ch, c.id, c.from])), patterns: made.map(({p}) => ({p, bars: patterns[p].len / BAR, notes: [...patterns[p].notes.values()]})),
                    clips: list && [...clips.values()], mute: fresh ? trackMute : null, sources: Object.keys(sounds).map(ch => [ch, source[ch]]),
                    saveAs: $("songName").value, songName, songMode};
  clDone.push({answer, before});
  clDone.splice(0, clDone.length - CL_UNDOS);
  clKeep();
  if (fresh && play.on) transport(0);
  for (const {ch, to} of sung) wordsPut(ch, to);
  for (const {ch, to} of drummed) drumsPut(ch, to);
  clPut({values: changes.map(c => [c.ch, c.id, c.to]), patterns: made, clips: list, mute: fresh ? 0 : null});
  const clean = name => name.replace(/[^A-Za-z0-9 _-]+/g, " ").trim().slice(0, 24).trim() || "Claude";
  for (const ch in sounds) if (changes.some(c => c.ch === +ch && inPatch.has(c.id))) source[ch] = {name: clean(sounds[ch]), made: true, snap: snapshot(ch)};
  showPicker();
  if (fresh) { $("songName").value = clean(answer.name); setSongMode(true); songStart = 0; }   // Play plays it; Save does not offer the old song's name
  if (clLast?.shown === answer) clLast.applied = true;
  clShow();
};
$("clUndo").onclick = () => {
  if (!clReady()) return;
  const {answer, before} = clDone.at(-1);
  if (before.songName !== songName && !confirm(`The open song is another one than when "${answer.name}" was applied, or has a new name. Undo it all the same?`)) return;
  if (answer.new_song && play.on) transport(0);
  for (const [ch, text] of before.words || []) wordsPut(ch, text);
  for (const [ch, set] of before.drums || []) drumsPut(ch, set);
  clPut({...before, values: clNumbered(before.values)});
  for (const [ch, was] of before.sources) source[ch] = was;
  showPicker();
  if (answer.new_song) { $("songName").value = before.saveAs; setSongMode(before.songMode); }
  clDone.pop();
  clKeep();
  if (clLast?.shown === answer) clLast.applied = false;
  clShow();
};
$("clSend").onclick = async () => {
  if (clStop) return clStop.abort();
  const text = $("clText").value.trim(), ch = CH, pat = PAT, cost = {usd: 0};
  if (!text) return $("clText").focus();
  if (!ws || ws.readyState !== 1 || outdated) return clStatus("The synth is not connected.", true);
  clStop = new AbortController();
  $("clSend").textContent = "Stop";
  clShown = null;
  clShow();
  let written = 0;
  const since = performance.now(), tick = () => clStatus(`Claude is ${written ? "writing" : "thinking"}, ${Math.round((performance.now() - since) / 1000)} s`), timer = setInterval(tick, 1000);
  tick();
  let problem = "";
  try {
    const answer = await clAnswer(text, ch, pat, cost, t => { written = t.length; });
    clShown = answer;
    clLast = {text, shown: answer, applied: false};
    $("clText").value = "";
  } catch (e) { problem = typeof e === "string" ? e : "Something went wrong: " + e.message; }
  clearInterval(timer);
  clStop = null;
  $("clSend").textContent = "Ask";
  clShow();
  if (clShown) $("clAnswer").scrollIntoView({block: "nearest"});
  clStatus((problem + (cost.usd ? ` About ${(cost.usd * 100).toFixed(1)} cents.` : "")).trim(), !!problem);
};
$("clKeySave").onclick = () => {
  const key = $("clKey").value.trim();
  if (!/^sk-ant-\S+$/.test(key)) return notice("An API key starts with sk-ant-", true);
  localStorage.setItem(CL_KEY, key);
  $("clKey").value = "";
  clShowKey();
};
$("clForget").onclick = () => { if (confirm("Remove the API key from this browser?")) { localStorage.removeItem(CL_KEY); clShowKey(); } };
for (const [id, button] of [["clKey", "clKeySave"], ["clText", "clSend"]])   // typing here plays no notes
  $(id).addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter" && !e.shiftKey && !e.isComposing) { e.preventDefault(); if (!clStop) $(button).click(); } });
clShowKey();
try {
  clDone = JSON.parse(localStorage.getItem(CL_DONE)) || JSON.parse(localStorage.getItem("claudeDone"))   // the first day's, by number
    ?.map(d => ({...d, before: {...d.before, values: clNamed(d.before.values)}})) || [];
} catch (e) { }
clShow();
