// Tests the page's Claude tab with a stand-in synth and stand-in answers: no board, no key, nothing spent.
//   python3 tools/build.py page && node tools/claude_check.js [SCREENSHOT.png]     (needs Playwright)
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const {chromium, devices} = require("playwright");
const header = fs.readFileSync(path.join(__dirname, "..", "page_gz.h"), "utf8");
const page_html = zlib.gunzipSync(Buffer.from(header.split("PROGMEM = {")[1].match(/\d+/g).map(Number)));
let failures = 0;
function check(what, ok, detail = "") {
  if (!ok) failures++;
  console.log((ok ? "  ok    " : "  FAIL  ") + what + (ok || detail === "" ? "" : `  (${JSON.stringify(detail)})`));
}
const NO_PATTERN = {write: false, bars: 1, notes: []};
const answer = (name, start, settings, pattern = NO_PATTERN) =>
  ({name, about: `This is ${name}.`, start, pattern, settings: Object.entries(settings).map(([k, v]) => ({name: k, value: String(v)}))});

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
    const status = typeof a === "number" ? a : 200, stop = typeof a === "string" ? a : "end_turn";
    await r.fulfill({status, headers: {"access-control-allow-origin": "*"}, contentType: "application/json", body: JSON.stringify(status !== 200 ? {error: {message: "no"}} :
      {stop_reason: stop, content: [{type: "thinking", thinking: "", signature: "x"}, {type: "text", text: JSON.stringify(a)}], usage: {input_tokens: 1000, output_tokens: 500}})});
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
  const one = (settings, start = "defaults") => page.evaluate(a => { const b = clBuild(a, 0); return {wrong: b.wrong, to: Object.fromEntries(b.changes.map(([id, , v]) => [PARAMS[id].name, v]))}; }, answer("x", start, settings));
  let b = await one({choOn: "On", fx1: "Reverb"});
  check("an effect gets its slot and its switch", !b.wrong.length && b.to.reverbOn === 1 && b.to.fx2 > 0, b);
  b = await one({cutoff: 99999, level: -5});
  check("out of range is held at the end", b.to.level === 0 && (b.to.cutoff ?? 1) === 1 && !b.wrong.length, b);
  b = await one({mute: "On", o1Wave: "Blob", cutoff: "nan", resonance: ""});
  check("what does not fit is named", b.wrong.length === 4, b.wrong);

  console.log("the key");
  await page.click("#tabClaude");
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
  check("a change shows only itself", await js(() => $("clChanges").children.length) === 1, await text("clChanges"));
  check("Claude knows what came before", asked.at(-1).body.messages[0].content.includes('"a warm pad"') && asked.at(-1).body.messages[0].content.includes("applied it"));
  await ask("odd", answer("Odd", "defaults", {wobble: 3}), answer("Better", "defaults", {cutoff: 500}));
  check("a wrong answer goes back once", (await text("clName")) === "Better" && asked.at(-1).body.messages[2].content.includes("wobble"));

  console.log("patterns");
  await js(() => { edit([{add: 1, n: {start: 0, len: 96, ch: 2, key: 60, vel: 90}}, {add: 1, n: {start: 0, len: 96, ch: 0, key: 48, vel: 90}}]); sent.length = 0; });
  const line = {write: true, bars: 2, notes: [0, 1, 2.5, 7.75].map(beat => ({beat, length: .25, key: 40, velocity: 100}))};
  await ask("a bass line at 100", answer("Bass line", "current", {tempo: 100}, line));
  check("Claude sees every channel's notes", asked.at(-1).body.messages[0].content.includes("0/1/60/90") && asked.at(-1).body.messages[0].content.includes("Channel 1's notes: 0/1/48/90"));
  const notes = () => js(() => [...patterns[PAT].notes.values()].map(n => [n.ch, n.start, n.key]).sort().join(" ") + " " + patterns[PAT].len + " " + bpm());
  const was = await notes();
  check("the notes wait for Apply", await sends(0x20) === 0);
  await page.click("#clApply");
  check("they replace this channel's only", await notes() === "0,0,48 2,0,40 2,240,40 2,744,40 2,96,40 768 100", await notes());
  check("the synth gets them, the length and the tempo", await sends(0x20) === 1 && await sends(0x21) === 1 && await sends(3) === 1);
  await page.click("#clUndo");
  check("Undo brings the old ones back", await notes() === was, await notes());
  await ask("too far", ...Array(2).fill(answer("Far", "current", {}, {...line, bars: 1})));
  check("notes past the end are refused", (await text("clStatus")).includes("did not fit") && !await page.isVisible("#clAnswer"));

  console.log("when it goes wrong");
  await js(() => { sent.length = 0; });
  for (const [reply, says] of [["refusal", "declined"], ["max_tokens", "too long"], ["schema_enforcement_failed", "not usable"], [401, "key"], [429, "minute"], [529, "busy"], [400, "no"], ["offline", "internet"]]) {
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
