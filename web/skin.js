// skin.js: the page's looks, picked in Setup and kept in this browser. Studio is the page's own; the two E-ink skins are
// drawn like the e-ink synth's screen: black and white only, with dots where Studio has a shade. style.css has each
// skin's colours for the page (html[data-skin]), `ink` here those for the canvases. A new skin needs both, and a line in SKINS.
const SKINS = {"": "Studio", "ink-dark": "E-ink dark", "ink-light": "E-ink light"};
const FONT = "system-ui, sans-serif", hsl = (s, l, a = 1) => hue => `hsl(${hue} ${s}% ${l}% / ${a})`;
const STUDIO_INK = {
  flat: false, font: FONT, bg: "#101216", head: "#1d2026", dim: "#8b8f98", mark: "#fff", cut: "#ffd36b",
  bar: "#3a3f49", bar2: "#2c3038", beat: "#2a2e36", line: "#20232a",
  row: "#1b1e24", rowBlack: "#15181d", rowIn: "#1c1f26", rowOut: "#111318", rowRoot: "#232833", trackOdd: "#17191e", trackOff: "#0c0d10",
  past: "rgba(0,0,0,.45)", plPast: "rgba(0,0,0,.3)", over: "rgba(0,0,0,.4)", again: "rgba(0,0,0,.35)",
  loop: "rgba(120,190,255,.35)", loopEdge: "rgba(120,190,255,.6)",
  keyGap: "#101216", keyWhite: "#d9d6cf", keyBlack: "#22252b", onWhite: "#3a3a3a", onBlack: "#8b8f98",
  lane: "#121418", muted: "#5a5e66", onMuted: "#c8ccd4", noteEdge: "rgba(0,0,0,.5)", onNote: "rgba(0,0,0,.75)", ghostMuted: "rgba(139,143,152,.15)",
  trackOn: "#4cb36a", trackDotOff: "#555", trackText: "#c9ccd2", trackTextOff: "#666",
  clip: hsl(35, 24), clipHead: hsl(45, 38), clipNotes: hsl(70, 72), clipEdge: hsl(45, 50), clipMap: hsl(45, 48),
  autoClip: "hsl(150 30% 18%)", autoHead: "hsl(150 40% 30%)", autoClipLine: "hsl(150 60% 65%)",
  autoLine: "hsl(150 60% 60%)", autoFill: "hsla(150 60% 50% / .15)", autoBar: "#2c323c", autoBeat: "#1b1f26",
  smpKept: "rgba(128,128,128,.12)", smpBeat: "rgba(128,128,128,.3)", smpBar: "rgba(128,128,128,.7)", smpLoop: "#5ab4e8",
};
let ink = STUDIO_INK;

// A tile of dots of one colour, the rest see-through.
function dots(w, h, color, on) {
  const c = document.createElement("canvas"), g = c.getContext("2d");
  c.width = w; c.height = h; g.fillStyle = color;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (on(x, y)) g.fillRect(x, y, 1, 1);
  return c;
}
const BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
const shade = part => (x, y) => BAYER[(y & 3) * 4 + (x & 3)] < part * 16;   // the e-ink's own way to draw a grey
function einkInk(dark) {
  const fg = dark ? "#fff" : "#000", bg = dark ? "#000" : "#fff", g = document.createElement("canvas").getContext("2d");
  const fill = (w, h, on) => g.createPattern(dots(w, h, fg, on), "repeat");
  const light = fill(4, 4, shade(1 / 16)), some = fill(4, 4, shade(.25)), half = fill(4, 4, shade(.5));
  const heads = [half, fill(4, 4, (x, y) => (x + y) % 4 === 0), fill(2, 3, (x, y) => !y), fill(3, 2, x => !x), some,
                 fill(4, 4, (x, y) => (x - y + 4) % 4 === 0), fill(4, 4, (x, y) => !x || !y), fill(4, 4, shade(.75))];   // a pattern's clips share one
  const head = hue => heads[hue * 233 % 360 % heads.length];       // 233 undoes patHue's 137: the pattern's number
  const is = color => () => color;
  return {
    flat: true, font: "Helvetica, Arial, sans-serif", bg, head: bg, dim: fg, mark: fg, cut: fg,
    bar: fg, bar2: fill(1, 2, (x, y) => !y), beat: fill(1, 3, (x, y) => !y), line: fill(1, 6, (x, y) => !y),
    row: bg, rowBlack: light, rowIn: bg, rowOut: light, rowRoot: bg, trackOdd: bg, trackOff: light,
    past: fill(4, 4, shade(.125)), plPast: fill(4, 4, shade(.125)), over: some, again: fg, loop: half, loopEdge: fg,
    keyGap: "#000", keyWhite: "#fff", keyBlack: "#000", onWhite: "#000", onBlack: "#fff",
    lane: bg, muted: some, onMuted: fg, noteEdge: bg, onNote: bg, ghostMuted: light, ghost: some,
    trackOn: fg, trackDotOff: some, trackText: fg, trackTextOff: fg,
    clip: is(bg), clipHead: head, clipNotes: is(fg), clipEdge: is(fg), clipMap: is(fg),
    autoClip: bg, autoHead: light, autoClipLine: fg, autoLine: fg, autoFill: light, autoBar: fg, autoBeat: fill(1, 3, (x, y) => !y),
    smpKept: light, smpBeat: fill(1, 3, (x, y) => !y), smpBar: fg, smpLoop: fg, fg,
  };
}
function setSkin(name) {
  if (!(name in SKINS)) name = "";
  const root = document.documentElement, dark = name === "ink-dark";
  root.dataset.skin = name;
  ink = name ? einkInk(dark) : STUDIO_INK;
  if (name) {
    const fg = dark ? "#fff" : "#000", image = (...d) => `url(${dots(...d).toDataURL()})`;
    root.style.setProperty("--dots", image(4, 4, fg, shade(.25)));
    root.style.setProperty("--half", image(4, 4, fg, shade(.5)));
    root.style.setProperty("--fade", image(160, 4, fg, (x, y) => shade(1 - x / 160)(x, y)));   // the bar at the foot of its screen
  }
  document.querySelector("meta[name=theme-color]").content = css("--bg");
  $("skins").querySelectorAll("button").forEach(b => b.classList.toggle("sel", b.dataset.skin === name));
  rollDraw(); plDraw(); autoPaint(); samplerDraw();
}
for (const name in SKINS) {
  const b = el("button");
  b.textContent = SKINS[name]; b.dataset.skin = name;
  b.onclick = () => { setSkin(name); try { localStorage.setItem("skin", name); } catch (e) {} };
  $("skins").append(b);
}
