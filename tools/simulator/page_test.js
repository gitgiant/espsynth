// Works the simulator's page in Chromium, as the synth serves it: from its own page's window, on an address that is not
// secure, and on a phone. Silent (no sound device is used). Needs Playwright.
//   sh tools/simulator/build.sh web && python3 tools/build.py page && NODE_PATH=$(npm root -g) node tools/simulator/page_test.js
const fs = require("fs"), http = require("http"), path = require("path"), {chromium, devices} = require("playwright");
const ROOT = path.join(__dirname, "../.."), SHOTS = path.join(ROOT, "tools/out/simulator/shots");
const song = fs.readFileSync(path.join(__dirname, "songs/Morning Mist.sng"));
const page = Buffer.from(fs.readFileSync(path.join(ROOT, "page_gz.h"), "utf8").split("{")[1].match(/\d+/g).map(Number));
const wav = Buffer.alloc(44 + 8820); wav.write("RIFF"); wav.writeUInt32LE(36 + 8820, 4); wav.write("WAVEfmt ", 8); wav.writeUInt32LE(16, 16); wav.writeUInt16LE(1, 20); wav.writeUInt16LE(1, 22);
wav.writeUInt32LE(44100, 24); wav.writeUInt32LE(88200, 28); wav.writeUInt16LE(2, 32); wav.writeUInt16LE(16, 34); wav.write("data", 36); wav.writeUInt32LE(8820, 40);
for (let i = 0; i < 4410; i++) wav.writeInt16LE(Math.round(9000 * Math.sin(i / 10)), 44 + 2 * i);
const server = http.createServer((q, r) => {
  const at = q.url.split("?")[0], gz = {"Content-Type": "text/html", "Content-Encoding": "gzip"};
  if (at === "/") return r.writeHead(200, gz).end(page);
  if (at === "/simulator") return r.writeHead(200, gz).end(fs.readFileSync(path.join(ROOT, "web/simulator.html.gz")));
  if (at === "/song.sng") return r.end(song);
  if (q.url === "/sample.wav?slot=3") return r.writeHead(200, {"Content-Disposition": 'attachment; filename="Beep.wav"'}).end(wav);
  r.writeHead(404).end();
});
let failed = 0, checks = 0;
const is = (what, ok, saw = "") => { checks++; if (!ok) { failed++; console.log("FAIL", what, saw); } };

(async () => {
  await new Promise(done => server.listen(0, done));
  const base = `http://synth.test:${server.address().port}`;
  const browser = await chromium.launch({args: ["--host-resolver-rules=MAP synth.test 127.0.0.1", "--mute-audio"]});
  const open = async (options, at) => {
    const context = await browser.newContext(options), p = await context.newPage();
    p.on("pageerror", e => is("no script error", false, e.message));
    await p.goto(base + at);
    return p;
  };
  const ready = f => f.waitForFunction(() => globalThis.simulator?.synth, null, {timeout: 20000});
  const loudest = f => f.evaluate(() => simulator.synth._simLoudest());

  const desk = async () => {
    const p = await open({viewport: {width: 1280, height: 800}}, "/");
    await p.click("#tabSimulator");
    const f = await (await p.$("#simFrame")).contentFrame();
    await f.waitForURL(/simulator/);
    await ready(f);
    is("the address is not a secure one", !(await f.evaluate(() => isSecureContext)));
    await f.click('[data-key="M3"]');
    await f.waitForTimeout(500);
    await loudest(f);
    await p.keyboard.down("Numpad5"); await f.waitForTimeout(500);
    is("the keyboard's 5 sounds", await loudest(f) > 500);
    await p.screenshot({path: SHOTS + "/page-window.png"});
    await p.keyboard.up("Numpad5"); await f.waitForTimeout(2500); await loudest(f); await f.waitForTimeout(300);
    is("and stops", await loudest(f) < 40);
    await f.click('[data-key="1"]', {button: "right"}); await f.waitForTimeout(800); await loudest(f); await f.waitForTimeout(300);
    is("a right-clicked key stays down", await loudest(f) > 300);
    await f.click('[data-key="1"]', {button: "right"});
    const cutoff = () => f.evaluate(() => Array.from({length: 40}, (_, i) => simulator.synth._simParam(simulator.synth._simChannel(), i)).join());
    const was = await cutoff();
    await f.click('[data-key="circle"]', {button: "right"});
    await f.hover("#pad"); await p.mouse.wheel(0, 120); await f.waitForTimeout(400);
    await f.click('[data-key="circle"]', {button: "right"}); await f.waitForTimeout(300);
    is("circle held and the wheel pick a preset", await cutoff() !== was);
    await f.click("#copy");
    await f.waitForFunction(() => /song is open/.test(document.querySelector("#say").textContent));
    is("the synth's song and its sample come over", /with 1 sample/.test(await f.textContent("#say")), await f.textContent("#say"));
    await p.keyboard.press("Space"); await f.waitForTimeout(1500);
    is("Space plays it", await f.evaluate(() => simulator.synth._simPlaying()) && await loudest(f) > 500);
    await p.keyboard.press("Space"); await f.waitForTimeout(6000);   // it writes its settings after 3 s of silence
    await p.click('.win[data-win="Simulator"] .winBar button:last-child');
    is("closed, it runs no more", await p.getAttribute("#simFrame", "src") === "about:blank");
    await p.click("#tabSimulator");
    const again = await (await p.$("#simFrame")).contentFrame();
    await again.waitForURL(/simulator/); await ready(again);
    is("the song is kept", await again.evaluate(() => simulator.synth.FS.readdir("data/songs").includes("From the synth.sng")));
  };
  const phone = async () => {
    const p = await open(devices["iPhone 13"], "/simulator");
    await ready(p);
    const box = await (await p.$("#pad")).boundingBox(), view = p.viewportSize();
    is("all of it fits a phone", box.x >= 0 && box.x + box.width <= view.width && box.y + box.height <= view.height, JSON.stringify(box));
    const cdp = await p.context().newCDPSession(p);
    const middle = async key => { const b = await (await p.$(`[data-key="${key}"]`)).boundingBox(); return {x: b.x + b.width / 2, y: b.y + b.height / 2}; };
    const a = {...await middle("1"), id: 1}, b = {...await middle("3"), id: 2};
    await cdp.send("Input.dispatchTouchEvent", {type: "touchStart", touchPoints: [a]});
    await cdp.send("Input.dispatchTouchEvent", {type: "touchStart", touchPoints: [a, b]});
    await p.waitForTimeout(500);
    is("two fingers hold two keys", await p.evaluate(() => document.querySelectorAll(".key.down").length) === 2);
    await p.screenshot({path: SHOTS + "/page-phone.png"});
    await cdp.send("Input.dispatchTouchEvent", {type: "touchEnd", touchPoints: []});
    is("and let them go", await p.evaluate(() => document.querySelectorAll(".key.down").length) === 0);
    const k = await (await p.$("#knob")).boundingBox(), c = [k.x + k.width / 2, k.y + k.height / 2], at = d => ({x: c[0] + 20 * Math.sin(d * Math.PI / 180), y: c[1] - 20 * Math.cos(d * Math.PI / 180), id: 1});
    await cdp.send("Input.dispatchTouchEvent", {type: "touchStart", touchPoints: [at(0)]});
    for (let d = 10; d <= 120; d += 10) await cdp.send("Input.dispatchTouchEvent", {type: "touchMove", touchPoints: [at(d)]});
    await cdp.send("Input.dispatchTouchEvent", {type: "touchEnd", touchPoints: []});
    is("a finger turns the knob", /(60|75|90|105|120)deg/.test(await p.evaluate(() => document.querySelector("#knob").style.getPropertyValue("--turn"))), await p.evaluate(() => document.querySelector("#knob").style.cssText));
    await p.waitForTimeout(800);                // Chromium takes a tap right after a drag for part of it
    await p.tap("#helpOpen");
    is("the help opens", await p.waitForSelector("#wipe", {timeout: 3000}).then(() => true, () => false));
  };
  const narrow = async () => {                 // the synth's page on a phone: under More
    const p = await open({viewport: {width: 390, height: 780}, hasTouch: true}, "/");
    await p.click('#phoneTabs [data-win="More"]');
    await p.click("#tabSimulator");
    const f = await (await p.$("#simFrame")).contentFrame();
    await f.waitForURL(/simulator/); await ready(f);
    const box = await (await p.$("#simFrame")).boundingBox();
    is("the window fills a phone", box.width > 360 && box.height > 500, JSON.stringify(box));
    await p.screenshot({path: SHOTS + "/page-narrow.png"});
  };
  await Promise.all([desk(), phone(), narrow()].map(t => t.catch(e => is("ran to its end", false, e.message.slice(0, 400)))));
  await browser.close();
  server.close();
  console.log(failed ? `${failed} of ${checks} failed` : `all ${checks} passed`);
  process.exit(failed ? 1 : 0);
})();
