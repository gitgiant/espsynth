// Puts Claude's sounds, notes and songs on the synth from a Claude session, without the page's Claude tab or its API key:
// Claude reads the guide, writes the answer to a file, and this checks it, applies it and reads it back.
//   node tools/ask.js HOST guide          what an answer may hold: the tab's instructions, then the JSON schema
//   node tools/ask.js HOST now            the selected channel and pattern, and what the synth holds
//   node tools/ask.js HOST check FILE     says what an answer (JSON) would change; changes nothing
//   node tools/ask.js HOST apply FILE     the same, and does it
//                                        (songs/ holds songs made this way)
//   node tools/ask.js HOST play | stop   plays the song from its start (the open pattern, if the playlist is empty)
//   node tools/ask.js HOST playlist [NAME]   starts that playlist (none: all songs), says each song, and is done when the second plays
//                                        with ready after the name ("" for all songs): only chooses it, silently
//   node tools/ask.js HOST save NAME [over]   saves the open song on the synth, under a name that is still free; over: replaces that saved song
//   node tools/ask.js HOST votes          the saved songs that were voted up or down (reads each one: about a second a song, not while it plays)
//   node tools/ask.js HOST undo [force]   takes back the last apply (10 are kept, in ~/.config/espsynth/ask.json)
// It runs the script of the synth's own page (web/, the Claude tab: claude.js) with a stand-in for the browser, so
// the rules, Apply and Undo are the page's, and always those of the firmware that is on the synth. Node 22 or later.
const fs = require("fs"), os = require("os"), path = require("path"), vm = require("vm");
const [host, command, arg, more] = process.argv.slice(2);
const store = path.join(os.homedir(), ".config", "espsynth", "ask.json");
const fail = text => { console.error(text); process.exit(1); };
const wait = ms => new Promise(done => setTimeout(done, ms));
if (!host || !["guide", "now", "check", "apply", "save", "play", "stop", "playlist", "votes", "undo"].includes(command) || (["check", "apply", "save"].includes(command) && !arg)) fail("node tools/ask.js HOST guide | now | check FILE | apply FILE | save NAME [over] | play | stop | playlist [NAME] | votes | undo [force]");

// A page element that takes anything: it keeps what is set, lists a few more, and anything else of it is another one.
function stub() {
  const kept = {};
  return new Proxy(function () {}, {
    get: (_, k) => k === Symbol.toPrimitive ? hint => hint === "number" ? 0 : "" : k === Symbol.iterator ? () => Array.from({length: 16}, stub)[Symbol.iterator]() : k === "then" ? undefined : k === "querySelectorAll" ? () => []
      : k === "length" ? 0 : k in kept ? kept[k] : typeof k === "symbol" ? undefined : (kept[k] = stub()),
    set: (_, k, v) => { kept[k] = v; return true; },
    apply: () => stub(), construct: () => stub(),
  });
}
const elements = {}, saved = fs.existsSync(store) ? JSON.parse(fs.readFileSync(store, "utf8")) : {};
const browser = {
  document: Object.assign(stub(), {getElementById: id => elements[id] ??= stub(), hidden: false}), location: {hostname: host}, navigator: {}, innerWidth: 1280, innerHeight: 800, devicePixelRatio: 1,
  localStorage: {getItem: k => saved[k] ?? null, removeItem: k => { delete saved[k]; }, setItem: (k, v) => { saved[k] = v; fs.mkdirSync(path.dirname(store), {recursive: true}); fs.writeFileSync(store, JSON.stringify(saved)); }},
  addEventListener() {}, requestAnimationFrame() {}, cancelAnimationFrame() {}, matchMedia: () => ({matches: false, addEventListener() {}}), getComputedStyle: stub,
  Option: stub(), Image: stub(), Audio: stub(), AudioContext: stub(), ResizeObserver: stub(), confirm: text => arg === "force" || fail(text + "\nIf so: undo force"), prompt: () => null,
};
for (const [k, value] of Object.entries(browser)) Object.defineProperty(globalThis, k, {value, configurable: true, writable: true});
const page = code => vm.runInThisContext(code);

// Everything the synth holds comes on connecting, the last channel's drum kit at the end; the playhead (the picked pattern) within a second.
async function read() {
  globalThis.synced = false;
  globalThis.songs = [];                       // the open song's name, then the saved ones
  page(`connect(); { const got = ws.onmessage; ws.onmessage = e => { got(e); const d = new Uint8Array(e.data); if (d[0] === MSG.KIT && d[1] === CHANNELS - 1) synced = true; if (d[0] === MSG.SONG_LIST) songs = textFrom(new DataView(e.data), 1).split("\\n"); }; ws.onclose = () => {}; ws.onerror = () => {}; }`);
  for (let i = 0; i < 100 && !globalThis.synced; i++) await wait(100);
  if (!globalThis.synced) fail(page("outdated") ? "The synth's page and firmware do not match." : "The synth does not answer. Is it on?");
  await wait(1200);
}
const show = lines => console.log(lines.join("\n"));

(async () => {
  let board, html;
  try {
    html = await (await fetch(`http://${host}/`)).text();
    board = await (await fetch(`http://${host}/board`)).json();
  } catch (e) { fail("The synth does not answer. Is it on?"); }
  const script = html.slice(html.lastIndexOf("<script>") + 8, html.lastIndexOf("</script>")).replace(/^(winsStart|connect|skin\w*)\(.*\);\s*$/gm, "");
  page(script);
  globalThis.notice = text => console.log(text);
  page("listenSet = () => {}");                // Browser output may be on: no sound is wanted here
  if (command === "guide") { show([page("clSystem()"), "\nThe answer is one JSON object with this schema:", page("JSON.stringify(CL_SCHEMA)")]); process.exit(0); }
  await read();
  page(`$("songName").value = songName`);
  if (command === "now") {
    if (!board.channel) console.log("This firmware does not say which channel is selected: ask the player, and take no notice of the channel below.");
    globalThis.askChannel = (board.channel || 1) - 1;
    show([page(`clLast = null; clRequest("", askChannel, PAT).replace(/\\n\\nThe player asks: $/, "")`), "Undo takes back: " + (page(`clDone.at(-1)?.answer.name`) ?? "nothing")]);
    process.exit(0);
  }
  if (command === "save") {
    if (!page("NAME_OK").test(arg)) fail("Song names are 1 to 24 letters, digits, spaces, - or _");
    if (globalThis.songs.slice(1).includes(arg) && more !== "over") fail(`There is a saved song "${arg}" already. To replace it: save "${arg}" over`);
    globalThis.songs = [];                     // the synth sends the list again once it has saved
    page(`songMsg(MSG.SONG_SAVE, ${JSON.stringify(arg)})`);
    for (let i = 0; i < 100 && !globalThis.songs.slice(1).includes(arg); i++) await wait(100);
    if (!globalThis.songs.slice(1).includes(arg)) fail("The synth did not save it.");
    console.log(`Saved "${arg}" on the synth.`);
    process.exit(0);
  }
  if (command === "votes") {
    if (board.playing) fail("The synth is playing: reading every song could disturb it. Stop it first.");
    const votes = {"VOTE+": [], "VOTE-": []}, unread = [];
    for (const name of globalThis.songs.slice(1).filter(Boolean)) {
      const answer = await fetch(`http://${host}/song.sng?name=${encodeURIComponent(name)}`);
      if (!answer.ok) { unread.push(name); continue; }
      votes[Buffer.from(await answer.arrayBuffer()).subarray(-5).toString("latin1")]?.push(name);   // the vote is a song file's end (store.cpp)
    }
    show(["Up: " + (votes["VOTE+"].join(", ") || "none"), "Down: " + (votes["VOTE-"].join(", ") || "none"), ...unread.length ? ["Could not be read: " + unread.join(", ")] : []]);
    process.exit(0);
  }
  if (command === "play" || command === "stop") {
    page(command === "stop" ? "transport(0)" : "clips.size ? playSong(0) : transport(1)");
    await wait(1500);
    if (page("play.on") !== (command === "play")) fail(`The synth did not ${command}.`);
    console.log(command === "stop" ? "Stopped." : page("play.song") ? "Playing the song." : "Playing the pattern.");
    process.exit(0);
  }
  if (command === "playlist") {
    const name = arg ?? "";
    if (name && !page("playlists").some(l => l.name === name)) fail(`There is no playlist "${name}". There are: ${page("playlists").map(l => l.name).join(", ") || "none"}`);
    const songs = name ? page("playlists").find(l => l.name === name).songs : page("songNames");
    console.log(`${name || "All songs"}, ${page("PARAMS[ID.songNext].choices[Math.round(state[0][ID.songNext])]")}, volume ${page("clText(ID.volume, state[0][ID.volume])")}: ${songs.join(", ")}`);
    page(`listsSend("C" + ${JSON.stringify(name)})`);
    if (more === "ready") { await wait(1000); if (page("playlistNow") !== name) fail("The synth did not choose it."); console.log("Chosen, not started."); process.exit(0); }
    page(`listsSend("P")`);
    const heard = [], since = Date.now();
    while (heard.length < 2) {
      await wait(200);
      const now = page("songName");
      if (Date.now() - since > 3000 && page("play.on") && page("play.song") && now !== heard.at(-1)) { heard.push(now); console.log(`${Math.round((Date.now() - since) / 1000)} s: playing "${now}", volume ${page("clText(ID.volume, state[0][ID.volume])")}`); }
      if (Date.now() - since > (heard.length ? 900000 : 20000)) fail(heard.length ? "Still on the first song after 15 minutes." : "The synth did not start it.");
    }
    process.exit(0);
  }
  if (command === "undo") {
    if (!page("clDone.length")) fail("There is nothing to undo.");
    globalThis.expected = page("({...clDone.at(-1).before, values: clNumbered(clDone.at(-1).before.values)})");
    console.log("Undoing " + page("clDone.at(-1).answer.name"));
    page(`$("clUndo").onclick()`);
  } else {
    globalThis.answer = JSON.parse(fs.readFileSync(arg, "utf8"));
    const {wrong, changes, drums, patterns, clips} = page("clBuild(answer)");
    if (wrong.length) fail("This does not fit the synth:\n" + wrong.join("\n"));
    globalThis.expected = {values: changes.map(c => [c.ch, c.id, c.to]), drums, patterns, clips};
    show(page(`expected.values.map(([ch, id, v]) => "channel " + (ch + 1) + " " + PARAMS[id].name + ": " + clText(id, state[rowOf(ch, id)][id]) + " -> " + clText(id, v))`));
    for (const {ch} of drums) console.log(`channel ${ch + 1}: drums`);
    for (const m of patterns) console.log(`pattern ${m.p + 1}: ${m.bars} bars, ${m.notes.length} notes`);
    if (clips) console.log(`playlist: ${clips.length} clips`);
    if (command === "check") process.exit(0);
    if (!changes.length && !drums.length && !patterns.length && !clips) fail("Nothing to change.");
    page(`clShown = answer; $("clApply").onclick()`);
  }
  while (page("ws.bufferedAmount")) await wait(50);
  await wait(500);
  page("ws.close()");
  await read();                                // again from the synth itself
  const off = page(`[...expected.values.filter(([ch, id, v]) => Math.abs(state[rowOf(ch, id)][id] - v) > 1e-3).map(([ch, id]) => "channel " + (ch + 1) + " " + PARAMS[id].name),
    ...(expected.drums || []).filter(({ch, to}) => !kitSame(to, kits[ch])).map(({ch}) => "the drums of channel " + (ch + 1)),
    ...expected.patterns.filter(m => patterns[m.p].len !== m.bars * BAR || patterns[m.p].notes.size !== m.notes.length || !m.notes.every(n => sameNote(n, patterns[m.p].notes.get(spot(n))))).map(m => "pattern " + (m.p + 1)),
    ...expected.clips && (clips.size !== expected.clips.length || !expected.clips.every(c => sameClip(c, clips.get(cspot(c))))) ? ["the playlist"] : []]`);
  if (off.length) fail("The synth does not hold what was sent: " + off.join(", "));
  console.log("Done, and read back from the synth.");
  process.exit(0);
})().catch(e => fail(e.stack));
