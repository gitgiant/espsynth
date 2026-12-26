// The simulated synth in node, for check.js and as_board.js: no sound, no waiting. `await start({data})` gives
//   run(ms)                 lets that much of its time pass (about a hundred times faster than time)
//   tap(key), press(...keys), knob(clicks), knobPress(...keys held)     what a hand does on the numpad, keys by their caps ("circle", "M1", "7")
//   shot(name)              the panel as a PBM file, the way it is looked at
// data: a folder that stands for the synth's flash, read at the start and written by keep(). card: one for the SD card, not written.
const fs = require("fs"), path = require("path");
const OUT = path.join(__dirname, "../out/simulator");
const CODES = {circle: 0x29, triangle: 0x4C, square: 0x2B, cross: 0x2A, M1: 0x68, M2: 0x69, M3: 0x6A, M4: 0x6B, knob: 0x6E,
  Num: 0x53, "/": 0x54, "*": 0x55, "-": 0x56, "+": 0x57, Enter: 0x58, 1: 0x59, 2: 0x5A, 3: 0x5B, 4: 0x5C, 5: 0x5D, 6: 0x5E, 7: 0x5F, 8: 0x60, 9: 0x61, 0: 0x62, ".": 0x63};

async function start({data, card, numpad = true} = {}) {
  const M = await require(path.join(OUT, "synth.js"))({locateFile: f => path.join(OUT, f)});
  const walk = (at, to) => { for (const f of fs.readdirSync(at, {withFileTypes: true})) f.isDirectory() ? (M.FS.mkdir(to + "/" + f.name), walk(path.join(at, f.name), to + "/" + f.name)) : M.FS.writeFile(to + "/" + f.name, fs.readFileSync(path.join(at, f.name))); };
  M.FS.mkdir("data");
  if (data && fs.existsSync(data)) walk(data, "data");
  if (card) { M.FS.mkdir("card"); walk(card, "card"); }
  M._simStart();
  const buffer = M._malloc(8), run = ms => M._simRun(0, Math.round(ms * 44.1));
  const report = bytes => { M.HEAPU8.set(bytes, buffer); M._simReport(buffer, bytes.length); run(20); };
  const press = (...keys) => { const r = [0, 0, 0, 0, 0, 0, 0, 0]; keys.forEach((k, i) => { r[2 + i] = CODES[k] ?? (() => { throw Error("no key " + k); })(); }); report(r); };
  const use = code => { report([code, 0]); report([0, 0]); };
  const synth = {
    M, run, press,
    tap: (key, ms = 60) => { press(key); run(ms); press(); run(500); },
    knob: clicks => { for (let i = 0; i < Math.abs(clicks); i++) { use(clicks > 0 ? 0xE9 : 0xEA); run(100); } run(500); },
    knobPress: (...held) => { press(...held, "knob"); press(...held); use(0xE2); run(held.length ? 100 : 500); },
    picture: () => Buffer.from(M.HEAPU8.slice(M._simPanel(), M._simPanel() + 99 * 272)).reverse().map(b => { let r = 0; for (let i = 0; i < 8; i++) r |= (b >> i & 1) << 7 - i; return r; }),   // the panel is mounted upside down
    shot: file => { fs.mkdirSync(path.dirname(file), {recursive: true}); fs.writeFileSync(file, Buffer.concat([Buffer.from("P4\n792 272\n"), synth.picture().map(b => b ^ 255)])); },
    keep: () => {
      const walkOut = (from, to) => { fs.mkdirSync(to, {recursive: true}); for (const f of M.FS.readdir(from)) if (f[0] !== ".") { const p = from + "/" + f; M.FS.isDir(M.FS.stat(p).mode) ? walkOut(p, path.join(to, f)) : fs.writeFileSync(path.join(to, f), M.FS.readFile(p)); } };
      fs.rmSync(data, {recursive: true, force: true});
      walkOut("data", data);
    },
  };
  run(6000);
  if (numpad) { M._simNumpad(1, 87); run(1000); }
  return synth;
}
module.exports = {start, OUT};
