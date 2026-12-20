// ---- MIDI files (Standard MIDI File, format 0 or 1) ----
// Export: a pattern, or the whole song (the playlist's clips played out, as the board plays them),
// as a format 1 file at 96 ticks a beat: a first track with the tempo, then a track per synth channel
// on the MIDI channel of the same number. Slide notes, pan and fine pitch are left out (MIDI has no
// place for them per note).
// Import: notes are grouped by track and MIDI channel; each group becomes a synth channel (the same
// numbers if every group is on its own MIDI channel 1 to 8, otherwise 1, 2, 3 ... in order), at most 8.
// Times are scaled to 96 ticks a beat; the tempo that lasts longest in the file sets the synth's (one
// tempo for the whole song: notes keep their places in beats, tempo changes are not followed). A file that fits one pattern
// (64 bars, 2048 notes) goes into the first empty pattern; a longer one is cut into patterns of up to
// 64 bars (fewer if a part would hold more than 2048 notes), put one after another on an empty
// playlist track from bar 1.

// The notes a song plays: every clip of a pattern on an unmuted track, with its repeats and offset,
// notes cut at the clip's end and where the pattern starts again (as src/engine/seq.cpp plays them).
function songNotes(list = clips.values()) {
  const out = [];
  for (const c of list) {
    if (c.kind !== 0 || (c.flags & 1) || (trackMute >> c.track & 1)) continue;
    const pat = patterns[c.index], L = pat.len;
    for (let t = 0, pp = c.offset % L; t < c.len; pp = 0) {
      const seg = Math.min(L - pp, c.len - t);
      for (const n of pat.notes.values())
        if (n.start >= pp && n.start < pp + seg) out.push({...n, start: c.start + t + n.start - pp, len: Math.min(n.len, pp + seg - n.start)});
      t += seg;
    }
  }
  return out;
}
function patternNotes(p) {
  const L = patterns[p].len;
  return [...patterns[p].notes.values()].filter(n => n.start < L).map(n => ({...n, len: Math.min(n.len, L - n.start)}));
}

function midiWrite(notes, bpm, name) {
  const bytes = [], str = s => [...new TextEncoder().encode(s)];
  const vlq = v => { const b = [v & 127]; while ((v >>= 7)) b.unshift(v & 127 | 128); return b; };
  const u32 = v => [v >>> 24, v >> 16 & 255, v >> 8 & 255, v & 255];
  const chunk = (id, data) => bytes.push(...str(id), ...u32(data.length), ...data);
  const track = events => {                   // events: [tick, bytes]; sorted, then written with deltas
    events.sort((a, b) => a[0] - b[0] || a[2] - b[2]);
    const d = [];
    let at = 0;
    for (const [t, ev] of events) { d.push(...vlq(t - at), ...ev); at = t; }
    d.push(0, 0xff, 0x2f, 0);
    return d;
  };
  const used = [...new Set(notes.filter(n => !(n.flags & 3)).map(n => n.ch))].sort();
  chunk("MThd", [0, 1, 0, 1 + used.length, 0, TPQ]);
  const us = Math.round(60e6 / bpm), title = str(name).slice(0, 100);
  chunk("MTrk", track([[0, [0xff, 0x03, title.length, ...title], 0], [0, [0xff, 0x51, 3, us >> 16 & 255, us >> 8 & 255, us & 255], 0],
                       [0, [0xff, 0x58, 4, BAR / BEAT, BEAT === TPQ ? 2 : 3, 24, 8], 0]]));
  for (const ch of used) {
    const tn = str("Channel " + (ch + 1)), ev = [[0, [0xff, 0x03, tn.length, ...tn], 0]];
    for (const n of notes) {
      if (n.ch !== ch || (n.flags & 3)) continue;   // slides and muted notes stay out
      ev.push([n.start, [0x90 | ch, n.key, n.vel], 2], [n.start + n.len, [0x80 | ch, n.key, 64], 1]);   // offs before ons at a tick
    }
    chunk("MTrk", track(ev));
  }
  return new Uint8Array(bytes);
}

// Reads a file: {groups: [{name, ch (MIDI channel), notes: [{start, len, key, vel}]}], bpm (or 0)},
// times already at 96 ticks a beat. Throws an Error with a message for the user.
function midiRead(buf) {
  const b = new Uint8Array(buf);
  let at = 0;
  const id = () => String.fromCharCode(...b.subarray(at, at + 4));
  const u32 = o => (b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]) >>> 0;
  if (b.length < 14 || id() !== "MThd") throw Error("That is not a MIDI file");
  const ntrks = b[10] << 8 | b[11], div = b[12] << 8 | b[13];
  if (div & 0x8000) throw Error("MIDI files timed in SMPTE frames are not supported");
  const scale = t => Math.round(t * TPQ / div);
  at = 8 + u32(4);
  const groups = new Map();
  const tempos = [];                          // [tick, microseconds a beat]
  let last = 0;
  for (let tr = 0; tr < ntrks && at + 8 <= b.length; tr++) {
    const isTrack = id() === "MTrk", end = Math.min(b.length, at + 8 + u32(at + 4));
    at += 8;
    if (!isTrack) { at = end; tr--; continue; }
    let t = 0, status = 0, name = "";
    const mine = [];                          // the groups this track started
    const open = new Map();                   // "ch,key" -> [{t, vel}] (first in, first out)
    const vlq = () => { let v = 0, c; do { c = b[at++]; v = v * 128 + (c & 127); } while (c & 128 && at < end); return v; };
    while (at < end) {
      t += vlq();
      let s = b[at];
      if (s & 128) at++; else s = status;      // running status
      if (s === 0xff) {
        const type = b[at++], len = vlq(), data = b.subarray(at, at + len);
        if (type === 0x51 && len === 3) tempos.push([t, data[0] << 16 | data[1] << 8 | data[2]]);
        if (type === 0x03 && !name) name = new TextDecoder().decode(data).trim();
        at += len;
        if (type === 0x2f) break;
        continue;
      }
      if (s === 0xf0 || s === 0xf7) { const len = vlq(); at += len; continue; }
      if (s < 0x80) throw Error("This MIDI file is damaged");
      status = s;
      const kind = s >> 4, ch = s & 15, d1 = b[at], d2 = b[at + 1];
      at += kind === 0xc || kind === 0xd ? 1 : 2;
      if (kind !== 8 && kind !== 9) continue;
      const k = ch + "," + d1;
      if (kind === 9 && d2 > 0) { if (!open.has(k)) open.set(k, []); open.get(k).push({t, vel: d2}); continue; }
      const on = open.get(k)?.shift();
      if (!on) continue;
      const g = tr + "," + ch;
      if (!groups.has(g)) { groups.set(g, {name, ch, notes: []}); mine.push(groups.get(g)); }
      const start = scale(on.t);
      last = Math.max(last, t);
      groups.get(g).notes.push({start, len: Math.max(1, scale(t) - start), key: d1, vel: Math.max(1, Math.min(127, on.vel))});
    }
    for (const g of mine) if (!g.name) g.name = name;   // the name can come after the first notes
    at = end;
  }
  // The tempo that holds for the most ticks (a file without one is at 120 bpm, which is left alone).
  tempos.sort((x, y) => x[0] - y[0]);
  const held = new Map();
  tempos.forEach(([t, us], i) => held.set(us, (held.get(us) || 0) + Math.max(0, Math.min(last, i + 1 < tempos.length ? tempos[i + 1][0] : last) - t) + 1e-9));
  const us = [...held].sort((x, y) => y[1] - x[1])[0]?.[0];
  return {groups: [...groups.values()].filter(g => g.notes.length), bpm: us ? 60e6 / us : 0};
}

// Puts a read file into the song (see the top of this file). Returns a line for the user.
function midiImport(file) {
  let gs = file.groups;
  if (!gs.length) throw Error("The MIDI file has no notes");
  const dropped = gs.length > CHANNELS ? gs.length - CHANNELS : 0;
  gs = gs.slice(0, CHANNELS);
  const own = new Set(gs.map(g => g.ch)).size === gs.length && gs.every(g => g.ch < CHANNELS);
  const notes = [];
  gs.forEach((g, i) => { for (const n of g.notes) notes.push({...n, ch: own ? g.ch : i, flags: 0, pan: 0, fine: 0}); });
  const endBar = Math.ceil(Math.max(...notes.map(n => n.start + n.len)) / BAR);
  // Parts of `bars` bars, halved until none holds more than MAX_NOTES.
  let bars = Math.min(MAX_BARS, endBar), parts;
  for (;;) {
    parts = Array.from({length: Math.ceil(endBar / bars)}, () => []);
    for (const n of notes) parts[Math.floor(n.start / (bars * BAR))].push(n);
    if (parts.every(p => p.length <= MAX_NOTES) || bars === 1) break;
    bars = Math.max(1, bars >> 1);
  }
  if (parts.some(p => p.length > MAX_NOTES)) throw Error("Too many notes in one bar of the MIDI file");
  const free = patterns.map((p, i) => i).filter(i => !patterns[i].notes.size);
  if (free.length < parts.length) throw Error(`The MIDI file needs ${parts.length} empty patterns; there are ${free.length}`);
  let track = -1;
  if (parts.length > 1) {
    for (let t = 0; t < TRACKS && track < 0; t++) if (![...clips.values()].some(c => c.track === t)) track = t;
    if (track < 0) throw Error("The MIDI file is long: it needs an empty playlist track for its clips");
  }
  const clipOps = [];
  parts.forEach((part, i) => {
    const p = free[i], from = i * bars * BAR, len = Math.min(bars, endBar - i * bars);
    const ops = part.map(n => ({add: 1, n: {...n, start: n.start - from, len: Math.max(1, Math.min(n.len, len * BAR - (n.start - from)))}}));
    patterns[p].len = len * BAR;
    send(Uint8Array.of(MSG.SEQ_LENGTH, p, len));
    applyOps(p, ops);
    sendOps(p, ops);
    if (track >= 0) clipOps.push({add: 1, c: {start: from, len: len * BAR, offset: 0, track, kind: 0, index: p, flags: 0}});
  });
  if (clipOps.length) plEdit(clipOps);
  if (file.bpm) setParam(0, ID.tempo, Math.max(0, Math.min(1, (Math.round(file.bpm) - tempoP.lo) / (tempoP.hi - tempoP.lo))));
  const chans = gs.map((g, i) => `${g.name || "MIDI channel " + (g.ch + 1)} → ${(own ? g.ch : i) + 1}`).join(", ");
  showPattern(free[0]);
  return `Imported ${notes.length} notes into pattern${parts.length > 1 ? "s " + parts.map((_, i) => free[i] + 1).join(", ") + ` (clips on track ${track + 1})` : " " + (free[0] + 1)}` +
         `${file.bpm ? ", " + Math.round(file.bpm) + " bpm" : ""}. Channels: ${chans}${dropped ? `; ${dropped} more left out` : ""}`;
}
