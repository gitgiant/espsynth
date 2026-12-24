// ---- the Song tab: songs saved on the board, files to and from the PC ----
// A song is the patterns, the playlist, the automations, the tempo and every channel's patch and
// mixer settings. Save / Load / Delete / New work on the board (MSG_SONG_*); a loaded song reaches
// every open page as on connect. Download and Upload move songs (.sng) and patches (.txt) between
// the board and the PC (web_files.cpp); MIDI files are read and written here (midifile.js).
let songName = "";                             // the board's current song ("" after New)
function filesOnSongList(d) {
  const lines = d.byteLength > 1 ? textFrom(d, 1).split("\n") : [""];
  songName = lines[0];
  const names = lines.slice(1).filter(Boolean), list = $("songList"), was = list.value;
  list.innerHTML = "";
  if (!names.length) list.add(new Option("(none saved)", ""));
  for (const n of names) list.add(new Option(n, n));
  list.value = names.includes(was) ? was : names.includes(songName) ? songName : list.options[0].value;
  $("songLoad").disabled = $("songDelete").disabled = $("songDown").disabled = !names.length;
  $("songNow").textContent = songName ? songName : "A new song";
  if (songName && !$("songName").value) $("songName").value = songName;
  songNames = names;
  browserDraw();
}
// MSG_HELLO: the board is about to send everything again (connect, or a song was loaded). Automations
// it does not send are empty, and undo steps belong to the old song.
function filesOnHello() {
  autos.forEach(a => a.pts = []);
  if (autoSel >= 0) autoOpen(-1);
  history.forEach(h => { h.undo.length = 0; h.redo.length = 0; });
  plHistory.undo.length = 0; plHistory.redo.length = 0;
  showUndo(); plShowUndo();
  rollShown.done = plShown.done = false;       // show the new song from its start
}
function filesShowPatches(names) {
  const list = $("patchFileList");
  list.innerHTML = "";
  if (!names.length) list.add(new Option("(none saved)", ""));
  for (const n of names) list.add(new Option(n, n));
  $("patchDown").disabled = !names.length;
}

const NAME_OK = /^[A-Za-z0-9 _-]{1,24}$/;
const songMsg = (type, name = "") => send(Uint8Array.of(type, 0, ...new TextEncoder().encode(name)));
const songHasNotes = () => patterns.some(p => p.notes.size) || clips.size > 0;
const replaceOk = what => !songHasNotes() || confirm(`${what} replaces the song that is open now${songName ? ` ("${songName}")` : ""}. Anything not saved is lost. Go on?`);
// A file's name as a name the board takes: letters, digits, space, - and _, at most 24.
const nameFrom = f => f.replace(/\.[^.]*$/, "").replace(/[^A-Za-z0-9 _-]+/g, "_").replace(/^[ _]+|[ ]+$/g, "").slice(0, 24).trim() || "Imported";
function download(blobOrUrl, name) {
  const a = document.createElement("a");
  a.href = typeof blobOrUrl === "string" ? blobOrUrl : URL.createObjectURL(blobOrUrl);
  a.download = name;
  document.body.appendChild(a); a.click(); a.remove();
  if (typeof blobOrUrl !== "string") setTimeout(() => URL.revokeObjectURL(a.href), 10000);
}
function pickFile(accept, then) {
  const input = document.createElement("input");
  input.type = "file"; input.accept = accept;
  input.onchange = () => { if (input.files[0]) then(input.files[0]); };
  input.click();
}
async function upload(url, file) {
  const form = new FormData();
  form.append("file", file, file.name);
  const r = await fetch(url, {method: "POST", body: form});
  if (!r.ok) throw Error(await r.text());
}

function songOpen(n) { if (n && replaceOk(`Loading "${n}"`)) songMsg(MSG.SONG_LOAD, n); }
$("songLoad").onclick = () => songOpen($("songList").value);
$("songDelete").onclick = () => { const n = $("songList").value; if (n && confirm(`Delete the song "${n}" from the synth?`)) songMsg(MSG.SONG_DELETE, n); };
$("songNew").onclick = () => { if (replaceOk("A new song")) { $("songName").value = ""; songMsg(MSG.SONG_NEW); } };
$("songSave").onclick = () => {
  const n = $("songName").value.trim();
  if (!NAME_OK.test(n)) return notice("Song names are 1 to 24 letters, digits, spaces, - or _", true);
  if ([...$("songList").options].some(o => o.value === n) && n !== songName && !confirm(`Replace the saved song "${n}"?`)) return;
  songMsg(MSG.SONG_SAVE, n);
};
$("songDown").onclick = () => { const n = $("songList").value; if (n) download(`/song.sng?name=${encodeURIComponent(n)}`, n + ".sng"); };
$("songDownNow").onclick = () => download("/song.sng", (songName || "song") + ".sng");
$("songUp").onclick = () => pickFile(".sng", async f => {
  const n = nameFrom(f.name);
  if (!replaceOk(`Uploading "${f.name}"`)) return;
  try { await upload("/song.sng?name=" + encodeURIComponent(n), f); songMsg(MSG.SONG_LOAD, n); }
  catch (e) { notice(e.message, true); }
});
$("patchDown").onclick = () => { const n = $("patchFileList").value; if (n) download(`/patch.txt?name=${encodeURIComponent(n)}`, n + ".txt"); };
$("patchUp").onclick = () => pickFile(".txt", async f => {
  const n = nameFrom(f.name);
  try { await upload("/patch.txt?name=" + encodeURIComponent(n), f); notice(`Patch "${n}" is on the synth: pick it under My sounds`); }
  catch (e) { notice(e.message, true); }
});
$("midiIn").onclick = () => pickFile(".mid,.midi", async f => {
  try { notice(midiImport(midiRead(await f.arrayBuffer()))); }
  catch (e) { notice(e.message, true); }
});
$("midiOutPat").onclick = () => {
  const notes = patternNotes(PAT);
  if (!notes.length) return notice(`Pattern ${PAT + 1} has no notes`, true);
  download(new Blob([midiWrite(notes, bpm(), `Pattern ${PAT + 1}`)], {type: "audio/midi"}), `${songName || "pattern"} ${PAT + 1}.mid`);
};
$("midiOutSong").onclick = () => {
  const notes = songNotes();
  if (!notes.length) return notice("The playlist plays no notes", true);
  download(new Blob([midiWrite(notes, bpm(), songName || "Song")], {type: "audio/midi"}), `${songName || "song"}.mid`);
};
for (const id of ["songName"]) $(id).addEventListener("keydown", e => { e.stopPropagation(); if (e.key === "Enter") $("songSave").click(); });
