// The browser output: while the global setting Browser (the Output box, with Speaker and
// Headphones) is on, the board sends every open page the sound it renders (MSG_AUDIO: 512 frames
// at a time, 16 bits, stereo) and the page plays it, for a board with nothing plugged in. It is
// heard about 0.15 s after the board's own outputs; the playhead keeps the board's time.
//
// The frames go into a ring, and a ScriptProcessorNode reads them out (an AudioWorklet would be
// the modern way, but browsers only allow those on secure pages, which http://synth.local is not).
// Reading starts once `target` frames are waiting, which covers Wi-Fi's uneven delivery; each time
// the ring runs dry the target grows a little. The board's sample clock and this device's are never
// quite the same, so the reading speed leans up to 0.2 % either way to keep the ring near its target.
const LISTEN_RING = 32768;                      // frames (a power of two): 0.74 s
const listen = {on: false, asked: false, ctx: null, node: null, left: null, right: null,
                rate: 44100, written: 0, read: 0, playing: false, target: 4096, fill: 0};

function listenOnAudio(d) {
  const a = listen;
  if (!a.ctx) return;
  a.rate = d.getUint16(2, true) * 10;
  const s = new Int16Array(d.buffer, 8), n = s.length >> 1, mask = LISTEN_RING - 1;
  for (let i = 0; i < n; i++) {
    const k = (a.written + i) & mask;
    a.left[k] = s[2 * i] / 32768; a.right[k] = s[2 * i + 1] / 32768;
  }
  a.written += n;
}

function listenPlay(e) {
  const a = listen, mask = LISTEN_RING - 1, out = e.outputBuffer;
  const L = out.getChannelData(0), R = out.getChannelData(1), n = L.length;
  let have = a.written - a.read;
  if (have > a.target + LISTEN_RING / 2) { a.read = a.written - a.target; have = a.target; a.fill = have; }   // far behind (the tab slept): skip to now
  a.fill += (have - a.fill) * 0.05;
  const lean = Math.max(-0.002, Math.min(0.002, (a.fill - a.target) / a.rate * 0.1));
  const step = a.rate / a.ctx.sampleRate * (1 + lean);
  if (!a.playing && have >= a.target) { a.playing = true; a.read = a.written - a.target; a.fill = have = a.target; }   // what came in a burst beyond the target is skipped
  if (a.playing && have < n * step + 4) { a.playing = false; a.target = Math.min(a.target + 512, 8192); }   // ran dry
  if (!a.playing) { L.fill(0); R.fill(0); return; }
  for (const [from, to] of [[a.left, L], [a.right, R]]) {
    let pos = a.read;
    for (let i = 0; i < n; i++, pos += step) {  // a smooth curve through the four frames around pos
      const k = Math.floor(pos), t = pos - k, y0 = from[(k - 1) & mask], y1 = from[k & mask], y2 = from[(k + 1) & mask], y3 = from[(k + 2) & mask];
      to[i] = y1 + 0.5 * t * (y2 - y0 + t * (2 * y0 - 5 * y1 + 4 * y2 - y3 + t * (3 * (y1 - y2) + y3 - y0)));
    }
  }
  a.read += n * step;
}

// Follows the setting, and asks the board for the sound (again after each reconnect).
function listenSet(on) {
  const a = listen;
  if (on !== a.asked) { send(Uint8Array.of(MSG.LISTEN, on ? 1 : 0)); a.asked = on; }
  if (on === a.on) return;
  a.on = on;
  if (!on) { a.node.disconnect(); a.ctx.close(); a.ctx = a.node = null; return; }
  const AC = window.AudioContext || window.webkitAudioContext;
  if (!AC) { notice("This browser cannot play sound from a page", true); a.on = false; return; }
  try { a.ctx = new AC({sampleRate: 44100, latencyHint: "interactive"}); } catch (e) { a.ctx = new AC(); }
  a.left = a.left || new Float32Array(LISTEN_RING); a.right = a.right || new Float32Array(LISTEN_RING);
  a.left.fill(0); a.right.fill(0);
  a.written = a.read = 0; a.playing = false; a.target = 4096;
  a.node = a.ctx.createScriptProcessor(1024, 1, 2);
  a.node.onaudioprocess = listenPlay;
  a.node.connect(a.ctx.destination);
  // A browser lets a page make sound only after a click or a key press on it.
  setTimeout(() => { if (a.ctx && a.ctx.state !== "running") notice("Browser output is on: click the page or press a key to hear it"); }, 500);
}
function listenOnHello() { listen.asked = false; }
for (const type of ["pointerdown", "keydown"])
  addEventListener(type, () => { if (listen.ctx && listen.ctx.state !== "running") listen.ctx.resume(); }, true);
widgets[ID.outBrowser].push({ch: 0, show: v => listenSet(v >= 0.5)});
globalBoxes.Output.querySelector("[data-param=outBrowser]").title = "Play the sound in the browser, on every device that has this page open (about 0.15 s late)";
globalBoxes.Output.querySelector("[data-param=outSpeaker]").title = "The amp on the board";
globalBoxes.Output.querySelector("[data-param=outPhones]").title = "The headphone jack (the DAC's line out)";
