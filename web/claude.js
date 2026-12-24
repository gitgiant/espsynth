
// ---- the Claude tab: ask for a change in words, look at the answer, Apply ----
// This page asks the Claude API itself (the browser needs the internet; the synth takes no part and
// never sees the key). The key stays in this browser (localStorage), so each device and each address
// of the synth needs it once. Claude can set what clSettings lists and write the selected channel's notes in the
// shown pattern. Its answer is checked against that, and nothing changes until Apply.
const CL_MODEL = "claude-opus-5-6", CL_KEY = "claudeKey";
const CL_PRICE = {input_tokens: 4, output_tokens: 20, cache_creation_input_tokens: 5, cache_read_input_tokens: .2};   // $ a million
// Besides the sound (PATCH_IDS): the channel's place in the mix, and the tempo. A new sound leaves these alone.
const CL_EXTRA = ["level", "pan", "send1", "send2", "tempo"].map(n => ID[n]);
const clSettings = [...PATCH_IDS, ...CL_EXTRA], clAllowed = new Set(clSettings);
const clObject = properties => ({type: "object", additionalProperties: false, required: Object.keys(properties), properties});
const CL_SCHEMA = clObject({
  name: {type: "string", description: "A name for the sound or the pattern: 1 to 24 letters, digits and spaces"},
  about: {type: "string", description: "One or two short plain sentences for the player: what changes and how it will sound"},
  start: {type: "string", enum: ["current", "defaults"], description: "defaults: a new sound. current: anything else"},
  settings: {type: "array", items: clObject({name: {type: "string"}, value: {type: "string"}})},
  pattern: clObject({
    write: {type: "boolean", description: "true: notes replaces this channel's notes in the pattern. false: the notes stay as they are"},
    bars: {type: "integer"},
    notes: {type: "array", items: clObject({beat: {type: "number"}, length: {type: "number"}, key: {type: "integer"}, velocity: {type: "integer"}})}})});

const clDefaults = () => new Map(PATCH_IDS.map(id => [id, PARAMS[id].def]));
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
  return PATCH_IDS.filter(id => Math.abs(values.get(id) - PARAMS[id].def) > 1e-4).map(id => PARAMS[id].name + "=" + clText(id, values.get(id))).join(", ") || "the defaults";
}
// An effect sounds only in a slot and switched on: gives it whichever of the two is missing.
function clChain(values) {
  const seen = new Set();
  for (const slot of SLOTS) {
    const n = Math.round(values.get(slot));
    if (n && seen.has(n)) values.set(slot, 0);
    else if (n) { seen.add(n); values.set(fxOn(n), 1); }
  }
  for (let n = 1; n < FX_NAMES.length; n++) {
    if (seen.has(n) || values.get(fxOn(n)) < .5) continue;
    const free = SLOTS.find(slot => !Math.round(values.get(slot)));
    if (free === undefined) values.set(fxOn(n), 0); else values.set(free, n);
  }
}
// What an answer makes of channel ch as it is now: {changes: [[id, from, to]], notes: null or the new ones, bars, wrong: [texts]}.
function clBuild(answer, ch) {
  const now = clNow(ch), values = new Map(now), wrong = [];
  if (answer.start === "defaults") for (const [id, v] of clDefaults()) values.set(id, v);
  for (const {name, value} of answer.settings) {
    if (!clAllowed.has(ID[name])) wrong.push(`there is no setting "${name}"`);
    else try { values.set(ID[name], clPosition(ID[name], value)); } catch (e) { wrong.push(String(e)); }
  }
  if (answer.start === "defaults" || answer.settings.length) clChain(values);
  const changes = clSettings.filter(id => Math.abs(values.get(id) - now.get(id)) > 1e-4).map(id => [id, now.get(id), values.get(id)]);
  const {write, bars, notes} = answer.pattern;
  if (!write) return {changes, notes: null, wrong};
  if (!(bars >= 1 && bars <= MAX_BARS)) wrong.push(`a pattern has 1 to ${MAX_BARS} bars, not ${bars}`);
  if (notes.length > 1000) wrong.push("a pattern takes at most 1000 notes from you");
  const bad = notes.filter(n => !(n.beat >= 0 && n.beat * TPQ < bars * BAR && n.length > 0 && n.key >= 0 && n.key <= 127 && n.velocity >= 1 && n.velocity <= 127));
  if (bad.length) wrong.push("these notes are outside the pattern or the ranges: " + bad.slice(0, 5).map(n => JSON.stringify(n)).join(" "));
  return {changes, bars, wrong, notes: notes.map(n => clampNote({start: n.beat * TPQ, len: n.length * TPQ, ch, key: n.key, vel: n.velocity, flags: 0, pan: 0, fine: 0}))};
}

// The same text every time, so that the API keeps it cached and it costs a twentieth.
function clSystem() {
  const lines = [];
  let group = "";
  for (const id of clSettings) {
    const p = PARAMS[id];
    if (p.group !== group) lines.push(`[${group = p.group}]`);
    lines.push(`${p.name} (${p.label}): ${p.curve === "ENUM" ? p.choices.join(" | ") : `${p.lo} to ${p.hi} ${p.unit}`}; default ${clText(id, p.def)}`);
  }
  const sounds = Object.entries(PRESETS).map(([name, preset]) =>
    `${name} (${preset.group}): ` + clDescribed(new Map(PATCH_IDS.map(id => [id, PARAMS[id].name in preset ? preset[PARAMS[id].name] : PARAMS[id].def]))));
  return `You change the sound and the notes of a small hardware synthesizer. The player says what they want in their own words, often dictated, so allow for misheard words. Your answer is shown to them, and goes onto the channel they have selected when they press Apply.

You can set the settings listed below, and write that channel's notes in the pattern they have open. If they ask for something else (other channels, the firmware, the screens), change nothing and say in "about" that this tab cannot do it yet.

Settings: give only those that differ from where you start: the defaults for a new sound, or the channel as it is for a change ("darker", "a bit more bite", "less reverb"). For a change, move what the change needs and leave the rest alone. When only the notes are asked for, start from current with no settings.

A value is a number in the unit shown, without the unit, or one of the listed choices word for word.

- mode picks the kind of voice. Oscillator, Mix and Unison settings act in Analog; Wavetable uses its table instead of the oscillators' waves; FM uses the four operators (an algorithm such as 4>3>2>1 reads: 4 modulates 3, and so on; the last ones are heard); Pluck is a plucked string. Use Sampler, Drum kit and the User tables only if the channel already does, because they need samples you cannot see.
- An effect is heard when it stands in a slot (fx1 to fx6, in order) and its own switch is On.
- The filter and its envelope, the amp envelope, the LFOs and the matrix act in every mode.
- Up to 24 notes sound at once on a small processor, and chords are common: use unison of 3 or 4 and more than three or four effects only where the sound needs them.
- Keep it about as loud as the built-in sounds, and keep feedback and resonance short of howling unless they ask for that.
- level, pan, send1, send2 (the mixer) and tempo (the whole song) stay as they are, also under a new sound, unless they ask.

Notes: set write only when they ask for notes. notes is then everything the channel plays in the pattern, so for a change give the old notes too, changed. beat and length count quarter notes from the start of the pattern (0.25 is a sixteenth), key is the MIDI key (60 is C4), velocity 1 to 127. Keep the pattern's bars unless they ask. The other channels' notes are shown so that yours fit them.

The settings:
${lines.join("\n")}

The built-in sounds, as what differs from the defaults, to show what works on this synth:
${sounds.join("\n")}`;
}
const clNotesText = (notes, most) => notes.sort((a, b) => a.start - b.start).slice(0, most).map(n => `${+(n.start / TPQ).toFixed(3)}/${+(n.len / TPQ).toFixed(3)}/${n.key}/${n.vel}`).join(" ") + (notes.length > most ? " and more" : "");
let clLast = null;                             // the last request and answer: {text, name, sound, ch, applied}
function clRequest(text, ch, pat) {
  const now = clNow(ch), all = [...patterns[pat].notes.values()], parts = [];
  if (clLast && clLast.ch === ch) parts.push(`The player's request before this one: "${clLast.text}". You answered with ${clLast.name}, and they ${clLast.applied ? "applied it" : `did not apply it. Its sound was: ${clLast.sound}`}.`);
  parts.push(`The channel's sound now: ${clDescribed(now)}`, "Mixer and tempo now: " + CL_EXTRA.map(id => PARAMS[id].name + "=" + clText(id, now.get(id))).join(", "));
  parts.push(`The pattern: ${patterns[pat].len / BAR} bars of ${BAR / TPQ} quarter notes. Notes are beat/length/key/velocity.\nThis channel's notes: ${clNotesText(all.filter(n => n.ch === ch), 1000) || "none"}`);
  for (let c = 0; c < CHANNELS; c++) {
    const notes = all.filter(n => n.ch === c);
    if (c !== ch && notes.length) parts.push(`Channel ${c + 1}'s notes: ${clNotesText(notes, 150)}`);
  }
  return parts.concat("The player asks: " + text).join("\n\n");
}

let clStop = null;                             // stops the request under way
async function clCall(messages) {
  let r;
  try {
    r = await fetch("https://api.anthropic.com/v1/messages", {method: "POST", signal: clStop.signal,
      headers: {"content-type": "application/json", "x-api-key": localStorage.getItem(CL_KEY), "anthropic-version": "2023-06-01",
                "anthropic-beta": "server-side-fallback-2026-07-01", "anthropic-dangerous-direct-browser-access": "true"},
      body: JSON.stringify({model: CL_MODEL, max_tokens: 24000, fallbacks: "default", messages,
        system: [{type: "text", text: clSystem(), cache_control: {type: "ephemeral"}}],
        output_config: {effort: "medium", format: {type: "json_schema", schema: CL_SCHEMA}}})});
  } catch (e) { throw clStop.signal.aborted ? "Stopped." : "Claude cannot be reached. Does this device have internet?"; }
  const reply = await r.json().catch(() => ({}));
  if (r.status === 401) throw "Claude does not accept this API key. Remove it and enter it again.";
  if (r.status === 429) throw "Too many requests for this key just now. Try again in a minute.";
  if (r.status >= 500) throw "Claude is busy. Try again in a minute.";
  if (!r.ok) throw "Claude could not answer: " + (reply.error?.message || r.status);
  return reply;
}
// Claude's checked answer; it gets one more try, with what was wrong. cost.usd adds up what was spent.
async function clAnswer(text, ch, pat, cost) {
  const messages = [{role: "user", content: clRequest(text, ch, pat)}];
  for (let n = 0; n < 2; n++) {
    const reply = await clCall(messages);
    for (const k in CL_PRICE) cost.usd += (reply.usage?.[k] || 0) * CL_PRICE[k] / 1e6;
    if (reply.stop_reason === "refusal") throw "Claude declined that one. Try other words.";
    if (reply.stop_reason === "max_tokens") throw "The answer got too long. Ask for less at once.";
    let answer, wrong;
    try {
      if (reply.stop_reason !== "end_turn") throw 0;
      answer = JSON.parse(reply.content.filter(b => b.type === "text").pop().text);
      wrong = clBuild(answer, ch).wrong;
    } catch (e) { throw "Claude's answer was not usable. Ask again."; }
    if (!wrong.length) return answer;
    messages.push({role: "assistant", content: reply.content},
                  {role: "user", content: "This does not fit the synth:\n" + wrong.join("\n") + "\nGive the whole answer again with that put right."});
  }
  throw "Claude's answer did not fit the synth. Ask again.";
}

// ---- on the page ----
let clShown = null;                            // the answer on show: {answer, ch, pat, before (once applied)}
function clStatus(text, warn = false) { $("clStatus").textContent = text; $("clStatus").classList.toggle("warn", warn); }
function clShowKey() {
  const has = !!localStorage.getItem(CL_KEY);
  $("clSetup").hidden = has;
  $("clAsk").hidden = !has;
}
const clValue = (id, v) => PARAMS[id].curve === "ENUM" ? PARAMS[id].choices[Math.round(v)] : valueText(PARAMS[id], v);
function clShow() {
  $("clAnswer").hidden = !clShown;
  if (!clShown) return;
  const {answer, ch, pat, before} = clShown;
  if (!before) {
    const {changes, notes, bars} = clBuild(answer, ch), list = $("clChanges");
    clShown.empty = !changes.length && !notes;
    list.textContent = "";
    const line = text => { list.appendChild(el("div")).textContent = text; };
    if (notes) line(`Pattern ${pat + 1}: ${notes.length} notes over ${bars} ${bars === 1 ? "bar" : "bars"}, in place of this channel's ${[...patterns[pat].notes.values()].filter(n => n.ch === ch).length}`);
    for (const [id, from, to] of changes) line(`${PARAMS[id].group}, ${PARAMS[id].label}: ${clValue(id, from)} \u2192 ${clValue(id, to)}`);
    $("clCount").textContent = clShown.empty ? "No changes" : `${changes.length} setting${changes.length === 1 ? "" : "s"}${notes ? " and the notes" : ""}`;
  }
  $("clName").textContent = answer.name;
  $("clAbout").textContent = answer.about;
  $("clApply").textContent = before ? `On channel ${ch + 1}` : `Apply to channel ${ch + 1}`;
  $("clApply").disabled = !!before || clShown.empty;
  $("clUndo").hidden = !before;
}
function clSetNotes(pat, ch, notes, bars) {
  if (patterns[pat].len !== bars * BAR) {
    patterns[pat].len = bars * BAR;
    send(Uint8Array.of(MSG.SEQ_LENGTH, pat, bars));
    if (pat === PAT) showBars();
  }
  edit([...patterns[pat].notes.values()].filter(n => n.ch === ch).map(n => ({add: 0, n})).concat(notes.map(n => ({add: 1, n}))), true, pat);
}
function clSet(ch, values) {
  for (const [id, v] of values) show(ch, id, v);
  sendParams(ch, values.map(([id]) => id));
}
$("clApply").onclick = () => {
  if (!ws || ws.readyState !== 1 || outdated) return notice("The synth is not connected", true);
  const {answer, ch, pat} = clShown, {changes, notes, bars} = clBuild(answer, ch);
  if (notes && patterns[pat].notes.size + notes.length > MAX_NOTES) return notice(`A pattern holds at most ${MAX_NOTES} notes`, true);
  clShown.before = {values: changes.map(([id, from]) => [id, from]), source: source[ch],
                    notes: notes && [...patterns[pat].notes.values()].filter(n => n.ch === ch), bars: patterns[pat].len / BAR};
  if (changes.length) clSet(ch, changes.map(([id, , to]) => [id, to]));
  if (notes) clSetNotes(pat, ch, notes, bars);
  if (changes.some(([id]) => inPatch.has(id))) {
    source[ch] = {name: answer.name.replace(/[^A-Za-z0-9 _-]+/g, " ").trim().slice(0, 24).trim() || "Claude", made: true, snap: snapshot(ch)};
    showPicker();
  }
  if (clLast) clLast.applied = true;
  clShow();
};
$("clUndo").onclick = () => {
  const {ch, pat, before} = clShown;
  if (before.values.length) clSet(ch, before.values);
  if (before.notes) clSetNotes(pat, ch, before.notes, before.bars);
  source[ch] = before.source;
  showPicker();
  clShown.before = null;
  if (clLast) clLast.applied = false;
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
  const since = performance.now(), tick = () => clStatus(`Claude is working on it, ${Math.round((performance.now() - since) / 1000)} s`), timer = setInterval(tick, 1000);
  tick();
  let problem = "";
  try {
    const answer = await clAnswer(text, ch, pat, cost);
    clShown = {answer, ch, pat, before: null};
    const values = answer.start === "defaults" ? clDefaults() : clNow(ch);
    for (const [id, , to] of clBuild(answer, ch).changes) values.set(id, to);
    clLast = {text, name: answer.name, sound: clDescribed(values), ch, applied: false};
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
