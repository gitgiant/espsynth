// Presses through the simulated synth: the whole firmware together, silent, in a few seconds. What each screen does is
// screens.sh's to check; this is for what that has no part of: the engine's sound, songs and settings kept, the panel's time.
//   sh tools/simulator/build.sh && node tools/simulator/check.js       pictures: tools/out/simulator/shots/*.pbm
const fs = require("fs"), path = require("path"), assert = require("assert");
const {start, OUT} = require("./synth_node.js");
const data = path.join(OUT, "check_data"), shots = path.join(OUT, "shots");
let failed = 0, checks = 0;
const is = (what, ok, saw = "") => { checks++; if (!ok) { failed++; console.log("FAIL", what, saw); } };
const names = fs.readFileSync(path.join(__dirname, "../../src/engine/param_list.h"), "utf8").match(/^[PMG]\((\w+)/gm)?.map(l => l.match(/\((\w+)/)[1]) ?? [];
const param = name => { const i = names.indexOf(name); assert(i >= 0, "no parameter " + name); return i; };

(async () => {
  fs.rmSync(data, {recursive: true, force: true});
  fs.mkdirSync(path.join(data, "songs"), {recursive: true});
  for (const f of fs.readdirSync(path.join(__dirname, "songs"))) fs.copyFileSync(path.join(__dirname, "songs", f), path.join(data, "songs", f));
  let s = await start({data, numpad: false});
  const same = (a, b) => Buffer.compare(a, b) === 0, look = () => s.picture(), loud = () => s.M._simLoudest();
  s.shot(shots + "/0-no-numpad.pbm");
  const without = look();
  s.M._simNumpad(1, 87); s.run(1500);
  is("the home screen changes when the numpad is there", !same(without, look()));

  loud(); s.run(500);
  is("silent when nothing is played", loud() < 40);
  s.press("1"); s.run(300);
  is("a key sounds", loud() > 500);
  s.press(); s.run(3000); loud(); s.run(300);
  is("and ends", loud() < 40);

  const home = look();
  for (const [key, name] of [["circle", "sound"], ["triangle", "mix"], ["square", "song"], ["cross", "setup"]]) {
    s.tap(key); s.run(800); s.shot(`${shots}/1-${name}.pbm`);
    const open = look();
    is(`${key} opens a tab`, !same(open, home));
    s.tap(key); s.run(800);
    if (key === "square") { s.shot(shots + "/1-song-setup.pbm"); s.tap(key); s.run(800); }   // the song, then its settings
    is(`${key} closes it`, same(look(), home));
  }

  const cutoff = param("cutoff"), sound = () => [cutoff, param("release"), param("o1Wave"), param("attack")].map(p => s.M._simParam(0, p)).join();
  const before = sound();
  s.press("circle"); s.knob(3); s.press(); s.run(500);
  is("circle and the knob pick a preset", sound() !== before);
  s.shot(shots + "/2-preset.pbm");

  let n = s.M._simPictures();
  s.press("1"); s.run(200); s.press(); s.run(3000);
  is("the panel is not asked for more than it can show", s.M._simPictures() - n <= 7, s.M._simPictures() - n);

  const song = fs.readFileSync(path.join(__dirname, "songs", "Neon Rain.sng")), p = s.M._malloc(song.length);
  s.M.HEAPU8.set(song, p);
  is("a song file opens", s.M._simSong(s.M.stringToNewUTF8("Neon Rain"), p, song.length) === 1);
  is("another file does not", s.M._simSong(s.M.stringToNewUTF8("Nothing"), p + 9, 200) === 0);
  s.run(1500);
  s.tap("M4"); loud(); s.run(6000);
  is("M4 plays it", s.M._simPlaying() && loud() > 1000);
  s.shot(shots + "/3-playing.pbm");
  s.press("M4"); s.run(600);
  const armed = s.M._simRecord();
  s.press("M4", "5"); s.run(200); s.press("M4"); s.run(200); s.press(); s.run(500);
  is("M4 held: record until it is let go", armed === 1 && s.M._simRecord() === 0);
  s.tap("M3"); s.run(500); s.press("0"); s.run(500); loud(); s.run(1000);
  is("live FX: 0 held drops it all", loud() < 40);
  s.shot(shots + "/3-live-fx.pbm");
  s.press(); s.run(500); loud(); s.run(1000);
  is("let go, it plays on", loud() > 1000);
  s.tap("M3"); s.run(500);
  s.tap("M4"); s.run(1000);
  is("and stops it", !s.M._simPlaying());

  const kept = sound(), channel = 2;
  s.press("triangle"); s.knob(2); s.press(); s.run(500);
  is("triangle and the knob pick the channel", s.M._simChannel() === channel, s.M._simChannel());
  s.run(9000);
  s.keep();
  s = await start({data});
  is("the sounds are there after a restart", sound() === kept, sound() + " / " + kept);
  is("a restart is silent", s.M._simLoudest() < 40);
  s.shot(shots + "/4-restarted.pbm");
  console.log(failed ? `${failed} of ${checks} failed` : `all ${checks} passed`);
  process.exit(failed ? 1 : 0);
})();
