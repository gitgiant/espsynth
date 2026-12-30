// Presses through the simulated synth: the whole firmware together, silent, in a few seconds. What each screen does is
// screens.sh's to check; this is for what that has no part of: the engine's sound, songs and settings kept, the panel's time.
//   sh tools/simulator/build.sh && node tools/simulator/check.js       pictures: tools/out/simulator/shots/*.pbm
const fs = require("fs"), path = require("path"), assert = require("assert");
const {start, OUT} = require("./synth_node.js");
const data = path.join(OUT, "check_data"), shots = path.join(OUT, "shots");
let failed = 0, checks = 0;
const is = (what, ok, saw = "") => { checks++; if (!ok) { failed++; console.log("FAIL", what, saw); } };
const names = fs.readFileSync(path.join(__dirname, "../../src/engine/param_list.h"), "utf8").match(/^[PMG]\((\w+)/gm)?.map(l => l.match(/\((\w+)/)[1]) ?? [];
const globals = new Set(fs.readFileSync(path.join(__dirname, "../../src/engine/param_list.h"), "utf8").match(/^G\((\w+)/gm).map(l => l.slice(2)));
const param = name => { const i = names.indexOf(name); assert(i >= 0, "no parameter " + name); return i; };

(async () => {
  fs.rmSync(data, {recursive: true, force: true});
  fs.mkdirSync(path.join(data, "songs"), {recursive: true});
  for (const f of fs.readdirSync(path.join(__dirname, "songs"))) fs.copyFileSync(path.join(__dirname, "songs", f), path.join(data, "songs", f));
  let s = await start({data});
  const loud = () => s.M._simLoudest();

  loud(); s.run(500);
  is("silent when nothing is played", loud() < 40);
  s.press("1"); s.run(300);
  is("a key sounds", loud() > 500);
  s.press(); s.run(3000); loud(); s.run(300);
  is("and ends", loud() < 40);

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
  const old = Buffer.from(song), t = old.indexOf("tempo="), volume = param("volume"), set = s.M._simParam(0, volume), o = s.M._malloc(old.length);
  old.write("volume=0".padEnd(old.indexOf("\n", t) - t, ".00000"), t);   // songs used to carry the volume they were saved at
  s.M.HEAPU8.set(old, o);
  is("a song saved at volume 0 leaves the volume alone", s.M._simSong(s.M.stringToNewUTF8("Neon Rain"), o, old.length) === 1 && set > 0 && s.M._simParam(0, volume) === set, s.M._simParam(0, volume));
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

  // Playlists: near its end a song is followed by the next one of the chosen playlist.
  let last = {};
  const notes = [];   // how much each pattern holds
  s.M.onWs = (client, bytes) => { if (bytes[0] === 0x92) { last.playing = bytes[1]; last.plays = bytes[19]; last.pattern = bytes[2]; } if (bytes[0] === 0x96 && bytes[1] === 7) last.own = [bytes[2], bytes[3]]; if (bytes[0] === 0x84) { if (bytes[4] & 1) notes[bytes[1]] = 0; notes[bytes[1]] += bytes.length - 5; } if (bytes[0] === 0x86) last.song = Buffer.from(bytes.slice(1)).toString().split("\n")[0]; if (bytes[0] === 0x31) last.lists = Buffer.from(bytes.slice(1)).toString(); };
  const ws = (what, bytes = []) => { const b = s.M._malloc(bytes.length + 1); s.M.HEAPU8.set(bytes, b); s.M._simWs(0, what, b, bytes.length); s.M._free(b); s.run(50); };
  const lists = text => ws(0, [0x31, 0, ...Buffer.from(text)]);
  const setting = (name, v) => ws(0, [3, 0, param(name), ...new Uint8Array(new Float32Array([v]).buffer)]);
  // The song's end from the playlist it sends on connect; then play its last bar.
  let end = 0;
  const hear = s.M.onWs;
  s.M.onWs = (client, bytes) => {
    hear(client, bytes);
    if (bytes[0] !== 0x85) return;
    if (bytes[1] & 1) end = 0;
    for (let o = 4; o + 12 <= bytes.length; o += 12) { const v = new DataView(bytes.buffer, bytes.byteOffset + o); end = Math.max(end, v.getUint32(0, true) + v.getUint16(4, true)); }
  };
  const playEnd = () => { const t = end - 96; ws(0, [0x22, 3, 0, t & 255, t >> 8 & 255, t >> 16 & 255, 0]); s.run(6000); };
  ws(1); s.run(200);
  ws(0, [0x14, 0, ...Buffer.from("Morning Mist")]); s.tap("M4"); s.run(500);
  is("play plays the song that was opened, not a pattern", last.playing && last.plays);
  // The player's own channel, Jam (Engine::JAM): a song opens with the player on it, and its sound is no part of the song.
  const all = ch => names.map((_, i) => i).filter(i => !globals.has(names[i])).map(i => s.M._simParam(ch, i)).join(), others = () => [0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11].map(all).join(), song8 = others(), own = all(8);
  s.press("circle"); s.knob(5); s.press(); s.run(300);
  const jam = all(8);
  is("a preset picked in an open song is on the player's own channel, and the song's stay", jam !== own && others() === song8 && last.own?.join() === "1,8", last.own);
  is("on an empty pattern", notes[last.pattern] === 0, [last.pattern, notes]);
  playEnd();
  is("a song opened by hand goes round", last.song === "Morning Mist" && s.M._simPlaying(), last.song);
  lists("P"); setting("volume", 0.2);
  playEnd();
  is("in a playlist the next one plays", last.song === "Counting Sheep" && s.M._simPlaying(), last.song);
  is("another song leaves the player's sound, which is no unsaved change", all(8) === jam);
  is("as loud as it was set", Math.abs(s.M._simParam(0, param("volume")) - 0.2) < 1e-4);
  const opened = s.M._simOpened();
  lists("C");
  is("the songs are not read from flash again for a list", s.M._simOpened() - opened <= 2, s.M._simOpened() - opened);   // on the board that held up everything for minutes
  lists("NTwo"); lists("STwo\nNeon Rain\nBasement Lights"); lists("P");
  playEnd();
  is("the playlist's next", last.song === "Basement Lights" && s.M._simPlaying(), last.song);
  playEnd();
  is("and round to its first", last.song === "Neon Rain" && s.M._simPlaying(), last.song);
  // In playlist mode M1 and M2 are the song before and the next.
  const skips = []; for (const key of ["M2", "M2", "M1"]) { s.tap(key); s.run(800); skips.push(last.song); }
  is("M2 next, M1 previous, at once", skips.join() === "Basement Lights,Neon Rain,Basement Lights" && s.M._simPlaying(), skips);
  setting("songNext", 1); lists("C"); lists("P");
  const heard = new Set([last.song]);
  for (let i = 0; i < 3; i++) { playEnd(); heard.add(last.song); }
  is("Shuffle: each of the four once", heard.size === 4, [...heard]);
  { const was = last.song; lists("F"); const then = last.song; lists("B"); is("Shuffle: previous is the one heard before", then !== was && last.song === was, [was, then, last.song]); }
  setting("songNext", 0); setting("reverbSize", 0.123);
  const mine = last.song;
  playEnd();
  is("a song with unsaved changes repeats", last.song === mine && s.M._simPlaying(), last.song);
  lists("F"); { const asked = last.song; lists("F"); is("skipped only when asked twice", asked === mine && last.song !== mine, [asked, last.song]); }
  setting("songNext", 2); lists("CTwo"); lists("P"); playEnd();
  is("Repeat plays it again", last.song === "Neon Rain" && s.M._simPlaying(), last.song);
  ws(0, [0x22, 0, 0]); s.run(8000);   // its echoes fade: the synth writes once it is silent

  // A jam that was recorded is part of the song, and then so is its sound.
  const file = name => Buffer.from(s.M.FS.readFile("data/songs/" + name + ".sng")).toString("latin1");
  ws(0, [0x13, 0, ...Buffer.from("Plain")]); is("a song without a jam is saved without its sound", !file("Plain").includes("\n[12]\n"));
  ws(0, [0x20, 15, 1, 0, 0, 96, 0, 8, 60, 100, 0, 0, 0]); ws(0, [0x13, 0, ...Buffer.from("Jammed")]); is("with one, with it", file("Jammed").includes("\n[12]\n"));
  const jammed = all(8);
  ws(0, [0x14, 0, ...Buffer.from("Plain")]); s.press("circle"); s.knob(4); s.press(); s.run(300); const next = all(8);
  ws(0, [0x14, 0, ...Buffer.from("Jammed")]); is("and opens with it", next !== jammed && all(8) === jammed);
  ws(0, [0x15, 0, ...Buffer.from("Jammed")]); ws(0, [0x15, 0, ...Buffer.from("Plain")]); ws(0, [0x14, 0, ...Buffer.from("Neon Rain")]); s.run(8000);

  const kept = sound();
  s.run(9000);
  s.keep();
  s = await start({data});
  is("the sounds are there after a restart", sound() === kept && all(8) === jammed, sound() + " / " + kept);
  s.M.onWs = hear; last = {}; ws(1); s.run(200);
  is("playlists are kept", last.lists === "Two\nTwo\tNeon Rain\tBasement Lights" && s.M._simParam(0, param("songNext")) === 2, last.lists);
  is("a restart is silent", s.M._simLoudest() < 40);
  s.shot(shots + "/4-restarted.pbm");

  // Songs on the SD card: 60 there, beside the four in flash.
  const card = path.join(OUT, "check_card"), neon = fs.readFileSync(path.join(__dirname, "songs", "Neon Rain.sng"));
  fs.rmSync(card, {recursive: true, force: true});
  fs.mkdirSync(path.join(card, "songs"), {recursive: true});
  for (let i = 0; i < 60; i++) fs.writeFileSync(path.join(card, "songs", `Card ${String(i).padStart(2, "0")}.sng`), neon);
  s = await start({data, card});
  is("60 songs on the card do not slow the start", s.M._simOpened() < 60, s.M._simOpened());
  let songs = [];
  s.M.onWs = (client, bytes) => { hear(client, bytes); if (bytes[0] === 0x86) songs = Buffer.from(bytes.slice(1)).toString().split("\n").slice(1); };
  ws(1); s.run(200);
  is("the list has both places'", songs.length === 64 && songs.includes("Card 59") && songs.includes("Neon Rain"), songs.length);
  let was = s.M._simOpened();
  ws(0, [0x14, 0, ...Buffer.from("Card 07")]);
  is("a song from the card opens", last.song === "Card 07" && s.M._simOpened() - was <= 8, last.song + " " + (s.M._simOpened() - was));
  const has = f => s.M.FS.analyzePath(f).exists;
  ws(0, [0x13, 0, ...Buffer.from("New One")]); ws(0, [0x13, 0, ...Buffer.from("Neon Rain")]);
  is("a new song is saved to the card, one in flash stays there", has("card/songs/New One.sng") && !has("data/songs/New One.sng") && !has("card/songs/Neon Rain.sng") && songs.length === 65, songs.length);
  ws(0, [0x13, 0, ...Buffer.from("New One")]);
  is("and again over itself", s.M.FS.readdir("card/songs").filter(f => f.startsWith("New One")).join() === "New One.sng");
  ws(0, [0x15, 0, ...Buffer.from("New One")]);
  is("deleted there", !has("card/songs/New One.sng") && songs.length === 64);
  s.M.FS.rename("card/songs/Card 07.sng", "card/songs/Card 07.sng.old");
  ws(0, [0x13, 0, ...Buffer.from("card 08")]);
  is("a twin in small letters goes to flash, and a song half replaced comes back", has("data/songs/card 08.sng") && has("card/songs/Card 07.sng") && songs.length === 65, songs.length);
  const toCard = name => { const why = s.M._simToCard(s.M.stringToNewUTF8(name)); return why ? s.M.UTF8ToString(why) : ""; };
  const inFlash = s.M.FS.readFile("data/songs/Morning Mist.sng");
  s.M.FS.writeFile("card/songs/Neon Rain.sng", inFlash);
  is("a song goes from flash to the card, but not over another one", toCard("Morning Mist") === "" && !has("data/songs/Morning Mist.sng") && Buffer.compare(s.M.FS.readFile("card/songs/Morning Mist.sng"), inFlash) === 0 &&
    toCard("Neon Rain") && has("data/songs/Neon Rain.sng") && toCard("card 08") && has("data/songs/card 08.sng"));
  is("a big file is read in parts, from the card too", s.M._simFileSize(s.M.stringToNewUTF8("/songs/Morning Mist.sng")) === inFlash.length);
  s.M.FS.unlink("card/songs/Neon Rain.sng"); s.M.FS.rename("card/songs/Morning Mist.sng", "data/songs/Morning Mist.sng");
  // A kit's pad that plays a sound from the card (hits.h): 0.3 s of a square wave, on a pad that is silent without it.
  const beep = Buffer.alloc(44 + 26460);
  beep.write("RIFF"); beep.writeUInt32LE(36 + 26460, 4); beep.write("WAVEfmt ", 8); beep.writeUInt32LE(16, 16); beep.writeUInt16LE(1, 20); beep.writeUInt16LE(1, 22);
  beep.writeUInt32LE(44100, 24); beep.writeUInt32LE(88200, 28); beep.writeUInt16LE(2, 32); beep.writeUInt16LE(16, 34); beep.write("data", 36); beep.writeUInt32LE(26460, 40);
  for (let i = 0; i < 13230; i++) beep.writeInt16LE(i % 100 < 50 ? 9000 : -9000, 44 + 2 * i);
  s.M.FS.mkdir("card/samples"); s.M.FS.mkdir("card/samples/Test"); s.M.FS.writeFile("card/samples/Test/Beep 1.wav", beep);
  const kit = hit => { ws(0, [0x2B, 0, ...Array(16).fill([255, 0, 100, 0, 0, 50, 50, 0]).flat(), ...Buffer.from(hit)]); s.run(6000); loud(); ws(0, [1, 0, 36, 110]); s.run(200); return loud(); };
  const five = Buffer.alloc(4), at36 = Buffer.alloc(4); five.writeFloatLE(5); at36.writeFloatLE(36 / 112);
  ws(0, [3, 0, param("mode"), ...five, param("kitKey"), ...at36]);
  const hits = [kit("Test/Beep 1"), kit("Test/None"), kit("Test/Beep 1"), kit("")];
  is("a drum pad plays its sound from the card, and none that is not there", hits[0] > 200 && hits[1] < 40 && hits[2] > 200 && hits[3] < 40, hits.join());
  s.M.FS.rename("card", "out");
  ws(0, [0x13, 0, ...Buffer.from("No Card")]);
  is("the card pulled out: saved to flash, its songs not listed", has("data/songs/No Card.sng") && songs.length === 6, songs.length);
  s.M.FS.rename("out", "card"); s.run(45000);
  ws(0, [0x15, 0, ...Buffer.from("No Card")]); s.run(200);
  is("and back in", songs.length === 65, songs.length);
  // The plug pulled while a changed song plays: the change is on the card.
  const note = [96, 0, 24, 0, 0, 61, 103, 0, 0, 0], holds = f => has(f) && Buffer.from(s.M.FS.readFile(f)).includes(Buffer.from(note));
  ws(0, [0x14, 0, ...Buffer.from("Card 07")]); s.run(8000);
  ws(0, [0x22, 1, 0]); s.run(4000);
  ws(0, [0x20, 0, 1, ...note]); s.run(12000);
  is("a change is on the card while it plays, and not yet in flash", s.M._simPlaying() && holds("card/rescue.sav") && !holds("data/song.bin"));
  s.keep();
  fs.writeFileSync(path.join(card, "rescue.sav"), s.M.FS.readFile("card/rescue.sav"));
  s = await start({data, card});
  s.M.onWs = hear; last = {}; ws(1); s.run(8000);
  is("after the restart it is in the song, and saved", holds("data/song.bin") && !has("card/rescue.sav") && last.song === "Card 07", [holds("data/song.bin"), has("card/rescue.sav"), last.song]);
  // The vote is in the song's own file, and no change that is not saved comes along.
  const tail = f => Buffer.from(s.M.FS.readFile(f)).subarray(-5).toString(), clean = Buffer.from(neon);
  const click = (n = 1) => { s.press("square"); s.run(100); for (let i = 0; i < n; i++) s.knobPress("square"); s.run(500); s.press(); s.run(300); };
  s.M.onWs = (client, bytes) => { hear(client, bytes); if (bytes[0] === 0x33) last.vote = bytes[1] - 1; };
  ws(0, [0x14, 0, ...Buffer.from("Card 09")]);
  is("a song without a vote", last.vote === 0);
  setting("reverbSize", 0.321); s.run(300); click();
  is("square held and the knob clicked: up", last.vote === 1, last.vote);
  s.shot(shots + "/5-voted.pbm");
  s.run(8000);
  is("it is in the song's file, and nothing else is", tail("card/songs/Card 09.sng") === "VOTE+" && Buffer.from(s.M.FS.readFile("card/songs/Card 09.sng")).subarray(0, -5).equals(clean));
  s.keep(); fs.rmSync(path.join(card, "rescue.sav")); fs.writeFileSync(path.join(card, "songs", "Card 09.sng"), s.M.FS.readFile("card/songs/Card 09.sng"));
  s = await start({data, card}); s.M.onWs = (client, bytes) => { hear(client, bytes); if (bytes[0] === 0x33) last.vote = bytes[1] - 1; };
  last = {}; ws(1); s.run(300);
  is("after a restart it is still known", last.song === "Card 09" && last.vote === 1, [last.song, last.vote]);
  click(2);
  is("clicked twice: down", last.vote === -1, last.vote);
  was = s.M._simOpened();
  ws(0, [0x14, 0, ...Buffer.from("Card 10")]);
  is("another song opened at once: the vote is saved first, without a look at every song", tail("card/songs/Card 09.sng") === "VOTE-" && last.vote === 0 && s.M._simOpened() - was <= 16, [last.vote, s.M._simOpened() - was]);
  ws(0, [0x14, 0, ...Buffer.from("Card 09")]);
  is("and comes back with the song", last.vote === -1);
  ws(0, [0x13, 0, ...Buffer.from("Copy")]);
  is("a copy under another name begins without one", last.vote === 0 && !tail("card/songs/Copy.sng").startsWith("VOTE") && tail("card/songs/Card 09.sng") === "VOTE-");
  ws(0, [0x14, 0, ...Buffer.from("Card 09")]); click(2);
  is("the same again takes it back", last.vote === 0);
  s.run(8000);
  is("and the file is as it was", Buffer.from(s.M.FS.readFile("card/songs/Card 09.sng")).equals(clean));
  // Voted while it plays, then the plug is pulled.
  s.tap("M4"); s.run(1000); ws(0, [0x33, 0, 2]); s.run(12000);
  is("a vote while it plays waits, but is on the card", s.M._simPlaying() && tail("card/rescue.sav") === "VOTE+" && tail("card/songs/Card 09.sng") !== "VOTE+");
  fs.writeFileSync(path.join(card, "rescue.sav"), s.M.FS.readFile("card/rescue.sav")); s.keep();
  s = await start({data, card}); s.M.onWs = (client, bytes) => { hear(client, bytes); if (bytes[0] === 0x33) last.vote = bytes[1] - 1; };
  last = {}; ws(1); s.run(8000);
  is("after the restart it is in the song", last.vote === 1 && tail("card/songs/Card 09.sng") === "VOTE+" && !s.M.FS.analyzePath("card/rescue.sav").exists, last.vote);
  ws(0, [0x16, 0]); ws(0, [0x33, 0, 2]);
  is("a song without a name takes no vote", last.vote === 0);
  console.log(failed ? `${failed} of ${checks} failed` : `all ${checks} passed`);
  process.exit(failed ? 1 : 0);
})();
