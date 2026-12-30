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
  listsShow();
  browserDraw();
}
// The open song's vote (1 up, -1 down), which the synth keeps in the song's file. The same button again takes it back.
let songVote = 0;
function voteShow(vote) {
  songVote = vote;
  for (const [id, is] of [["voteUp", 1], ["voteDown", -1]]) {
    $(id).disabled = !songName;
    $(id).classList.toggle("on", vote === is);
    $(id).setAttribute("aria-pressed", vote === is);
  }
}
const voteSend = vote => send(Uint8Array.of(MSG.VOTE, 0, 1 + (songVote === vote ? 0 : vote)));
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

// ---- playlists of saved songs (playlists.h): the synth has them and plays them ----
let playlists = [], playlistNow = "";          // [{name, songs}]; "": all songs
function listsOnMessage(d) {
  const [now, ...rest] = textFrom(d, 1).split("\n");
  playlistNow = now;
  playlists = rest.filter(Boolean).map(l => { const [name, ...songs] = l.split("\t"); return {name, songs}; });
  listsShow();
}
const listsSend = text => send(Uint8Array.of(MSG.PLAYLISTS, 0, ...new TextEncoder().encode(text)));
function listsShow() {
  const pick = $("plsPick"), add = $("plsAdd"), box = $("plsSongs"), l = playlists.find(p => p.name === playlistNow);
  pick.innerHTML = add.innerHTML = box.innerHTML = "";
  pick.add(new Option("All songs", ""));
  for (const p of playlists) pick.add(new Option(p.name, p.name));
  pick.value = l ? l.name : "";
  $("plsRename").disabled = $("plsDelete").disabled = !l;
  add.parentElement.hidden = !l;
  const put = songs => listsSend(["S" + l.name, ...songs].join("\n"));
  (l ? l.songs : songNames).forEach((song, i) => {
    const row = box.appendChild(el("div", "row")), name = row.appendChild(el("span"));
    name.textContent = `${i + 1}  ${song}`;
    name.style.flex = "1";
    if (song === songName) name.style.fontWeight = "bold";
    if (!l) return;
    const button = (sign, title, off, songs) => {
      const b = row.appendChild(el("button", "", sign));
      b.title = title; b.disabled = off; b.onclick = () => put(songs());
    };
    button("&#9650;", "Earlier", !i, () => l.songs.with(i, l.songs[i - 1]).with(i - 1, song));
    button("&#9660;", "Later", i === l.songs.length - 1, () => l.songs.with(i, l.songs[i + 1]).with(i + 1, song));
    button("&#10005;", "Take it out of the playlist (the song stays saved)", false, () => l.songs.filter(s => s !== song));
  });
  if (!l) return;
  add.add(new Option("Add a song...", ""));
  for (const s of songNames) if (!l.songs.includes(s)) add.add(new Option(s, s));
  add.onchange = () => { if (add.value) put([...l.songs, add.value]); };
}
function listsName(was) {
  const n = (prompt("Name of the playlist", was) || "").trim();
  if (!n || n === was) return "";
  if (NAME_OK.test(n)) return n;
  notice("Names are 1 to 24 letters, digits, spaces, - or _", true);
  return "";
}
$("plsPick").onchange = () => listsSend("C" + $("plsPick").value);
$("plsPlay").onclick = () => { if (replaceOk("The playlist")) listsSend("P"); };
$("plsBack").onclick = () => listsSend("B");
$("plsNext").onclick = () => listsSend("F");
$("plsNew").onclick = () => { const n = listsName(""); if (n) listsSend("N" + n); };
$("plsRename").onclick = () => { const n = listsName(playlistNow); if (n) listsSend("R" + playlistNow + "\n" + n); };
$("plsDelete").onclick = () => { if (confirm(`Delete the playlist "${playlistNow}"? Its songs stay saved.`)) listsSend("D" + playlistNow); };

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
$("voteUp").onclick = () => voteSend(1);
$("voteDown").onclick = () => voteSend(-1);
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
