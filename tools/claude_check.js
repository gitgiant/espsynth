// Tests the page's Claude tab with a stand-in synth and stand-in answers: no board, no key, nothing spent.
//   python3 tools/build.py page && node tools/claude_check.js [SCREENSHOT.png [SONG.png]]     (needs Playwright)
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const {chromium, devices} = require("playwright");
const header = fs.readFileSync(path.join(__dirname, "..", "page_gz.h"), "utf8");
const page_html = zlib.gunzipSync(Buffer.from(header.split("PROGMEM = {")[1].match(/\d+/g).map(Number)));
let failures = 0;
function check(what, ok, detail = "") {
  if (!ok) failures++;
  console.log((ok ? "  ok    " : "  FAIL  ") + what + (ok || detail === "" ? "" : `  (${JSON.stringify(detail)})`));
}
// An answer: about channel 3's sound unless `more` says otherwise.
const set = (channel, name, start, settings = {}) => ({channel, name, start, settings: Object.entries(settings).map(([k, v]) => ({name: k, value: String(v)}))});
const answer = (name, start, settings, more = {}) =>
  ({name, about: `This is ${name}.`, new_song: false, tempo: 0, channels: start ? [set(3, name, start, settings)] : [], patterns: [], playlist: {write: false, clips: []}, ...more});
// The answer as the API streams it, cut in the middle of lines.
function streamed(stop, text) {
  const events = [{type: "message_start", message: {usage: {input_tokens: 1000, output_tokens: 1}}},
    {type: "content_block_start", index: 0, content_block: {type: "thinking", thinking: "", signature: ""}}, {type: "content_block_stop", index: 0},
    {type: "content_block_start", index: 1, content_block: {type: "text", text: ""}},
    ...(text.match(/[^]{1,50}/g) || []).map(t => ({type: "content_block_delta", index: 1, delta: {type: "text_delta", text: t}})),
    {type: "content_block_stop", index: 1}, {type: "message_delta", delta: {stop_reason: stop}, usage: {output_tokens: 500}}, {type: "message_stop"}];
  return events.filter(e => stop || e.type !== "message_delta").map(e => `event: ${e.type}\ndata: ${JSON.stringify(e)}\n\n`).join("");
}

(async () => {
  const browser = await chromium.launch(), context = await browser.newContext(devices["iPhone 13"]), page = await context.newPage();
  const errors = [], asked = [];
  let replies = [];
  page.on("pageerror", e => errors.push(String(e)));
  page.on("dialog", d => d.accept());
  await page.addInitScript(() => {
    window.sent = [];
    window.WebSocket = class {
      constructor() {
        this.readyState = 0;
        setTimeout(() => { this.readyState = 1; this.onopen(); this.onmessage({data: Uint8Array.of(0x80, PROTOCOL, PARAMS.length, 8).buffer}); }, 10);
      }
      send(b) { sent.push([...new Uint8Array(b.buffer || b)]); }
    };
  });
  await page.route("http://synth.test/**", r => r.fulfill({contentType: "text/html", body: page_html}));
  await page.route("https://api.anthropic.com/**", async r => {
    asked.push({headers: r.request().headers(), body: r.request().postDataJSON()});
    const a = replies.shift();
    if (a === "offline") return r.abort();
    if (a === "slow") return;                  // never answers
    const status = typeof a === "number" ? a : 200, stop = a === "cut" ? null : typeof a === "string" ? a : "end_turn";
    await r.fulfill({status, headers: {"access-control-allow-origin": "*"}, contentType: status === 200 ? "text/event-stream" : "application/json",
      body: status === 200 ? streamed(stop, JSON.stringify(a)) : JSON.stringify({error: {message: "no"}})});
  });
  await page.goto("http://synth.test/");
  await page.waitForFunction(() => ws.readyState === 1);
  await page.waitForTimeout(100);
  const js = f => page.evaluate(f), text = id => page.textContent("#" + id), sends = type => page.evaluate(t => sent.filter(m => m[0] === t).length, type);
  const ask = async (words, ...with_) => {
    replies = with_;
    await page.fill("#clText", words);
    await page.click("#clSend");
    await page.waitForFunction(() => !clStop);
  };

  console.log("settings");
  const lost = await js(() => Object.entries(PRESETS).filter(([, preset]) => PATCH_IDS.some(id => {
    const v = preset[PARAMS[id].name] ?? PARAMS[id].def;
    return Math.abs(clPosition(id, clText(id, v)) - v) > 2e-3;
  })).map(([name]) => name));
  check("every preset survives being written as text", !lost.length, lost);
  const one = (settings, start = "defaults") => page.evaluate(a => { const b = clBuild(a); return {wrong: b.wrong, to: Object.fromEntries(b.changes.map(c => [PARAMS[c.id].name, c.to]))}; }, answer("x", start, settings));
  let b = await one({choOn: "On", fx1: "Reverb"});
  check("an effect gets its slot and its switch", !b.wrong.length && b.to.reverbOn === 1 && b.to.fx2 > 0, b);
  await js(() => { state[2][SLOTS[0]] = 4; });    // channel 3 has a chorus, switched off
  b = await one({cutoff: 1000}, "current");
  check("an effect the player switched off stays off", !b.wrong.length && !("choOn" in b.to), b);
  b = await one({fx2: "Chorus", fx1: "Empty"}, "current");
  check("until the answer puts it in a slot", b.to.choOn === 1, b);
  await js(() => { state[2][SLOTS[0]] = 0; });
  check("Claude is not told of the effects' switches", await js(() => !/^\w+On \(/m.test(clSystem())));
  b = await one({cutoff: 99999, level: -5});
  check("out of range is held at the end", b.to.level === 0 && (b.to.cutoff ?? 1) === 1 && !b.wrong.length, b);
  b = await one({mute: "On", o1Wave: "Blob", cutoff: "nan", resonance: ""});
  check("what does not fit is named", b.wrong.length === 4, b.wrong);

  b = await one({}, "Kick");
  check("a built-in sound is a place to start", !b.wrong.length && Object.keys(b.to).length > 3, b);
  check("one that does not exist is named", (await one({}, "Kickk")).wrong.length === 1);

  // The Drum synth: its drums go along with the sound.
  const kit = set(3, "x", "909 Kit"), other = {drum: "Snare", kit: "Studio", tune: 2, decay: 0, tone: 0, snap: -10, level: 90};
  const drums = list => page.evaluate(a => { const {wrong, drummed} = clBuild(a); return {wrong, drummed}; }, {...answer("x"), channels: [{...kit, drums: list}]});
  b = await drums([other]);
  check("a drum of another kit in a Drum synth", !b.wrong.length && b.drummed[0]?.to[2].kit === 5 && b.drummed[0].to[2].tune === 2 && b.drummed[0].to[0].level === 100, b);
  check("a drum out of range is named", (await drums([{...other, tune: 40}])).wrong.length === 1);
  check("no drums: the kit as it is", !(await drums([])).drummed.length);

  console.log("the key");
  await page.evaluate(() => openWin("Claude"));
  check("asks for it first", await page.isVisible("#clKey") && !await page.isVisible("#clText"));
  await page.fill("#clKey", "nonsense"); await page.click("#clKeySave");
  check("a wrong one is refused", !await page.isVisible("#clText"));
  await page.fill("#clKey", "sk-ant-stand-in"); await page.press("#clKey", "Enter");
  check("then shows the box", await page.isVisible("#clText") && !await page.isVisible("#clKey"));
  check("the synth never gets it", !await js(() => sent.some(m => String.fromCharCode(...m).includes("sk-ant"))));

  console.log("sounds");
  await js(() => { selectChannel(2); show(2, ID.cutoff, .25); show(2, ID.level, .5); sent.length = 0; });
  await page.type("#clText", "az 12r");
  check("typing plays nothing", await js(() => sent.every(m => m[0] === MSG.PING) && CH === 2));
  await ask("a warm pad", answer("Warm Pad!", "defaults", {cutoff: 900, attack: .8, fx1: "Chorus"}));
  check("the request is as the API wants it", asked[0].headers["x-api-key"] === "sk-ant-stand-in" && asked[0].body.messages[0].content.includes("cutoff="), asked[0]?.headers);
  check("nothing is sent before Apply", await sends(3) === 0 && await js(() => state[2][ID.cutoff]) === .25);
  check("the answer and its cost show", (await text("clName")) === "Warm Pad!" && (await text("clApply")) === "Apply to channel 3" && (await text("clStatus")).includes("1.4 cents"), await text("clStatus"));
  check("Apply is in sight on a phone", await js(() => { const r = $("clApply").getBoundingClientRect(); return document.elementFromPoint(r.x + 9, r.bottom - 4) === $("clApply"); }));
  await js(() => $("notice").classList.remove("on"));
  if (process.argv[2]) await page.waitForTimeout(400).then(() => page.screenshot({path: process.argv[2]}));
  check("no wider than the phone", await js(() => document.documentElement.scrollWidth <= innerWidth));
  await page.click("#clApply");
  check("Apply puts it on the channel", await sends(3) === 1 && await js(() => sent.find(m => m[0] === 3)[1] === 2 && Math.abs(state[2][ID.cutoff] - clPosition(ID.cutoff, "900")) < 1e-6 && state[2][ID.choOn] === 1));
  check("the mixer and other channels stay", await js(() => state[2][ID.level] === .5 && state[1].every((v, i) => v === PARAMS[i].def)));
  check("the picker names it", await js(() => picker.selectedOptions[0].text) === "Warm Pad");
  await page.click("#clUndo");
  check("Undo takes it off", await sends(3) === 2 && await js(() => state[2][ID.cutoff] === .25 && state[2][ID.choOn] === 0 && !source[2]));
  await page.click("#clApply");
  await ask("darker", answer("Dark Pad", "current", {cutoff: 300}));
  await page.click("#clUndo");
  check("what Undo keeps goes by name", await js(() => JSON.stringify(clNamed([[2, ID.fx1, 4]])) === '[[2,"fx1","Chorus"]]' && String(clNumbered([[2, "fx1", "Chorus"], [2, "gone", 1], [2, "cutoff", .5]])) === String([[2, ID.fx1, 4], [2, ID.cutoff, .5]])));
  check("Undo still takes back the one before", await js(() => state[2][ID.choOn] === 0 && !clDone.length));
  check("a change shows only itself", await js(() => $("clChanges").children.length) === 1, await text("clChanges"));
  check("Claude knows what came before", asked.at(-1).body.messages[0].content.includes('"a warm pad". They applied your answer'));
  await ask("odd", answer("Odd", "defaults", {wobble: 3}), answer("Better", "defaults", {cutoff: 500}));
  check("a wrong answer goes back once", (await text("clName")) === "Better" && asked.at(-1).body.messages[0].content.includes("wobble"));

  console.log("patterns");
  await js(() => { edit([{add: 1, n: {start: 0, len: 96, ch: 2, key: 60, vel: 90}}, {add: 1, n: {start: 0, len: 96, ch: 0, key: 48, vel: 90}}]); sent.length = 0; });
  const line = {patterns: [{pattern: 1, bars: 2, parts: [{channel: 3, loop_bars: 1, notes: "0/.25/40/100 2.5/0.25/40/100"}]}]};
  await ask("a bass line at 100", answer("Bass line", "", {}, {...line, tempo: 100}));
  check("Claude sees every channel's notes", asked.at(-1).body.messages[0].content.includes("channel 1: 0/1/48/90\nchannel 3: 0/1/60/90"), asked.at(-1).body.messages[0].content.slice(-600));
  const notes = () => js(() => [...patterns[PAT].notes.values()].map(n => [n.ch, n.start, n.key]).sort().join(" ") + " " + patterns[PAT].len + " " + bpm());
  const was = await notes();
  check("the notes wait for Apply", await sends(0x20) === 0);
  await page.click("#clApply");
  check("they replace this channel's only, and repeat", await notes() === "0,0,48 2,0,40 2,240,40 2,384,40 2,624,40 768 100", await notes());
  check("the synth gets them, the length and the tempo", await sends(0x20) === 1 && await sends(0x21) === 1 && await sends(3) === 1);
  await page.click("#clUndo");
  check("Undo brings the old ones back", await notes() === was, await notes());
  const far = {patterns: [{pattern: 1, bars: 1, parts: [{channel: 3, loop_bars: 1, notes: "4/1/60/90 1/1/60 x"}]}]};
  await ask("too far", answer("Far", "", {}, far), answer("Far", "", {}, far));
  check("notes that do not fit are refused, and named", (await text("clStatus")).includes("did not fit") && !await page.isVisible("#clAnswer") && asked.at(-1).body.messages[0].content.includes("4/1/60/90 1/1/60 x"));

  console.log("a song");
  await js(() => {
    edit([{add: 1, n: {start: 5, len: 9, ch: 7, key: 70, vel: 80, flags: 1, pan: 3}}], true, 11);
    plEdit([{add: 1, c: {start: 0, len: 384, offset: 0, track: 0, kind: 0, index: 11}}, {add: 1, c: {start: 0, len: 384, offset: 0, track: 5, kind: 1, index: 0}}]);
    show(6, ID.mute, 1); setTrackMute(5); $("songName").value = "Old song"; sent.length = 0;
  });
  const all = () => js(() => JSON.stringify([state, patterns.map(p => [p.len, [...p.notes.values()].map(n => [n.start, n.len, n.ch, n.key, n.vel, n.flags || 0, n.pan || 0]).sort()]),
    [...clips.values()].map(c => [c.start, c.len, c.track, c.kind, c.index]).sort(), trackMute, $("songName").value, songMode]));
  const before = await all();
  const song = answer("Night Drive", "", {}, {new_song: true, tempo: 96, channels: [set(1, "Kick", "Kick"), set(2, "Bass", "defaults", {cutoff: 400, level: 70}), set(3, "Pad", "current")],
    patterns: [{pattern: 1, bars: 4, parts: [{channel: 1, loop_bars: 1, notes: "0/.5/36/110 1/.5/36/110 2/.5/36/110 3/.5/36/110"}]}, {pattern: 2, bars: 2, parts: [{channel: 2, loop_bars: 2, notes: "0/4/40/100 4/4/43/100"}]}],
    playlist: {write: true, clips: [{track: 1, pattern: 1, bar: 1, bars: 16}, {track: 2, pattern: 2, bar: 5, bars: 12}]}});
  await ask("a whole song", song);
  check("nothing changes before Apply, and it says what goes", await all() === before && (await text("clAbout")).includes("replaces the song that is open") && (await text("clCount")).startsWith("the playlist, 2 patterns"), await text("clCount"));
  if (process.argv[3]) { await page.click("#clCount"); await page.screenshot({path: process.argv[3]}); }
  await page.click("#clApply");
  check("the song is on", await js(() => patterns[0].notes.size === 16 && patterns[1].notes.size === 2 && !patterns[11].notes.size && clips.size === 2 && songEnd() === 16 * BAR &&
    bpm() === 96 && state[6][ID.mute] === 0 && trackMute === 0 && songMode && $("songName").value === "Night Drive" && source[0].name === "Kick"));
  await ask("something else", answer("Other", "defaults", {cutoff: 700}));
  await page.click("#clApply");
  await page.reload();
  await page.waitForFunction(() => ws.readyState === 1); await page.waitForTimeout(100);
  await js(() => { for (const {before: b} of [...clDone].reverse()) clPut({...b, values: clNumbered(b.values)}); });   // the stand-in keeps nothing over a reload: what was kept is what counts
  check("after a reload, Undo still has the old song", await js(() => clDone.length === 2 && patterns[11].notes.size === 1 && clips.size === 2 && trackMute === 5 && state[6][ID.mute] === 1));
  await page.evaluate(() => openWin("Claude"));
  check("and its button", await page.isVisible("#clUndo"));
  await js(() => { localStorage.removeItem("claudeUndo"); clDone = []; clShow(); });
  const mid = await all();
  await ask("a whole song", song); await page.click("#clApply"); await page.click("#clUndo");
  check("Undo brings everything back", await all() === mid && mid !== before);
  await page.click("#clApply");
  check("and it can go on again", await js(() => clips.size) === 2 && await js(() => patterns[0].notes.size) === 16);
  await page.click("#clUndo");
  await ask("bad", ...Array(2).fill(answer("Bad", "", {}, {patterns: [{pattern: 17, bars: 1, parts: []}], playlist: {write: true, clips: [{track: 17, pattern: 1, bar: 1, bars: 1}, {track: 1, pattern: 1, bar: 1, bars: 1}, {track: 1, pattern: 2, bar: 1, bars: 1}]}})));
  check("clips that do not fit are named", ["pattern 17", '"track":17', "bar 1 on track 1"].every(t => asked.at(-1).body.messages[0].content.includes(t)));
  await ask("rearrange", answer("Order", "", {}, {playlist: {write: true, clips: [{track: 2, pattern: 12, bar: 3, bars: 1}]}}));
  await page.click("#clApply");
  check("a new order keeps the automation", await js(() => clips.size === 2 && [...clips.values()].some(c => c.kind === 1)));
  await page.click("#clUndo");

  console.log("when it goes wrong");
  await js(() => { sent.length = 0; });
  for (const [reply, says] of [["refusal", "declined"], ["max_tokens", "too long"], ["schema_enforcement_failed", "not usable"], [401, "key"], [429, "minute"], [529, "busy"], [400, "no"], ["offline", "internet"], ["cut", "broke off"]]) {
    await ask("x", reply);
    check(`${reply}: says so`, (await text("clStatus")).includes(says) && !await page.isVisible("#clAnswer") && await page.inputValue("#clText") === "x", await text("clStatus"));
  }
  replies = ["slow"];
  await page.click("#clSend"); await page.waitForTimeout(100); await page.click("#clSend");
  await page.waitForFunction(() => !clStop);
  check("Stop stops it", (await text("clStatus")) === "Stopped.");
  await page.click("#clForget");
  check("the key can be removed", await page.isVisible("#clKey") && !await js(() => localStorage.getItem("claudeKey")));
  check("nothing went to the synth", await sends(3) + await sends(0x20) === 0);
  check("no script errors", !errors.length, errors);
  await browser.close();
  console.log(failures ? `${failures} failed` : "all passed");
  process.exit(failures ? 1 : 0);
})();
