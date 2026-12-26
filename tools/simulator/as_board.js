// Lets the tools that talk to a synth on the network talk to a simulated one:
//   node -r ./tools/simulator/as_board.js tools/ask.js sim now | apply songs/neon-rain.json | save "Neon Rain"
// Its flash is tools/out/simulator/data, kept from one call to the next (delete it for a new synth). Its clock runs with the real one.
const fs = require("fs"), path = require("path");
const {start, OUT} = require("./synth_node.js");
const ROOT = path.join(__dirname, "../..");
let synth, sockets = [];
const booted = start({data: path.join(OUT, "data")}).then(s => {
  synth = s;
  s.M.onWs = (client, bytes) => sockets[client]?.onmessage?.({data: bytes.buffer});
  let last = Date.now();
  setInterval(() => { const now = Date.now(); s.run(Math.min(200, now - last)); last = now; }, 10).unref();
});
globalThis.fetch = async url => {
  await booted;
  const at = new URL(url).pathname;
  if (at === "/") return new Response(require("zlib").gunzipSync(Buffer.from(fs.readFileSync(path.join(ROOT, "page_gz.h"), "utf8").split("{")[1].match(/\d+/g))));
  if (at === "/board") return Response.json({name: "simulator", build: "", channel: synth.M._simChannel() + 1, playing: !!synth.M._simPlaying()});
  if (at === "/song.sng") { const file = `data/songs/${new URL(url).searchParams.get("name")}.sng`; if (synth.M.FS.analyzePath(file).exists) return new Response(synth.M.FS.readFile(file)); }
  return new Response("", {status: 404});
};
globalThis.WebSocket = class {
  constructor() {
    this.client = [0, 1, 2, 3, 4].find(i => !sockets[i]);
    this.readyState = this.bufferedAmount = 0;
    sockets[this.client] = this;
    booted.then(() => { this.readyState = 1; this.onopen?.(); this.tell(1); });
  }
  tell(what, bytes = new Uint8Array()) { const p = synth.M._malloc(bytes.length + 1); synth.M.HEAPU8.set(bytes, p); synth.M._simWs(this.client, what, p, bytes.length); synth.M._free(p); }
  send(b) { this.tell(0, ArrayBuffer.isView(b) ? new Uint8Array(b.buffer, b.byteOffset, b.byteLength) : new Uint8Array(b)); }
  close() { this.readyState = 3; this.tell(-1); sockets[this.client] = undefined; }
};
process.on("exit", () => { if (synth) { synth.run(8000); synth.keep(); } });   // the synth writes its settings after 3 s of silence
