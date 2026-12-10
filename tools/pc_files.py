"""The page check's Song tab and MIDI file checks (phase 3c). Part of tools/page_check.py (run that).

A MIDI file from another program: Windows' own C:/Windows/Media/town.mid (format 1, 384 ticks a beat,
11 tracks), read here by tools/smf.py and compared with what the page makes of it. It is then imported
for real, checked across a reload, and taken out again (its patterns emptied, its clips deleted, the
tempo put back)."""
import asyncio, base64, json
from pathlib import Path
import smf

TOWN = Path("C:/Windows/Media/town.mid")
ONESTOP = Path("C:/Windows/Media/onestop.mid")   # 4 minutes, 16 tracks, tempo changes: a long file

# 300 notes on channels 1, 3 and 6 (none overlapping another of the same key and channel: MIDI cannot
# tell those apart), plus 5 slide notes, which a MIDI file leaves out.
ROUND_TRIP = """(() => {
  let seed = 7; const r = n => (seed = (seed * 1103515245 + 12345) & 0x7fffffff) % n;
  const ns = [], busy = {};
  while (ns.length < 300) {
    const n = {start: r(16 * BAR), len: 1 + r(400), ch: [0, 2, 5][r(3)], key: 24 + r(80), vel: 1 + r(127), flags: 0, pan: 0, fine: 0};
    const k = n.ch + "," + n.key;
    if ((busy[k] || []).some(([a, b]) => n.start < b && a < n.start + n.len)) continue;
    (busy[k] = busy[k] || []).push([n.start, n.start + n.len]);
    ns.push(n);
  }
  const slides = Array.from({length: 5}, (_, i) => ({start: i * 96, len: 48, ch: 0, key: 110, vel: 100, flags: 1, pan: 0, fine: 0}));
  const f = midiRead(midiWrite([...ns, ...slides], 133, "t").buffer);
  const key = n => [n.start, n.len, n.ch, n.key, n.vel].join(",");
  const a = ns.map(key).sort(), b = f.groups.flatMap(g => g.notes.map(n => key({...n, ch: g.ch}))).sort();
  return JSON.stringify({sent: a.length, back: b.length, same: a.length === b.length && a.every((x, i) => x === b[i]), bpm: f.bpm});
})()"""


async def midi_files(tab, check):
    print("Song tab and MIDI files")
    await tab.js('selectTab("Song")')
    got = await tab.js('[$("songNow").textContent, $("songList").options.length, $("patchFileList").options.length].join("|")')
    check("the Song tab shows the open song and the saved lists", got.startswith("Now: "), got)
    await tab.shot("wide_song")
    head = await tab.js('fetch("/song.sng").then(r => r.arrayBuffer()).then(b => new TextDecoder().decode(new Uint8Array(b, 0, 8)))')
    check("Download song gets a song file", head == "SYNSONG4", head)

    r = json.loads(await tab.js(ROUND_TRIP))
    check("a MIDI file written and read back gives the same notes (slide notes left out)", r["same"] and r["sent"] == 300, str(r))
    check("... and the same tempo", abs(r["bpm"] - 133) < 0.01, str(r["bpm"]))

    if not TOWN.exists():
        print("        (no town.mid on this PC: the DAW file checks are skipped)")
        return
    data = TOWN.read_bytes()
    div, notes, tempos = smf.read(data)
    b64 = base64.b64encode(data).decode()
    load = f'midiRead(Uint8Array.from(atob("{b64}"), c => c.charCodeAt(0)).buffer)'
    page = json.loads(await tab.js(f'(f => JSON.stringify({{bpm: f.bpm, groups: f.groups.map(g => [g.ch, g.notes.map(n => [n.start, n.len, n.key, n.vel])])}}))({load})'))
    # The same notes, worked out here: grouped by track and channel, beats to 96 ticks (rounding half up, as the page does).
    rnd = lambda x: int(x + 0.5)
    want = {}
    for beat, tr, ch, key, vel, length in notes:
        s = rnd(beat * 96)
        want.setdefault((tr, ch), []).append([s, max(1, rnd((beat + length) * 96) - s), key, vel])
    want = [sorted(v) for _, v in sorted(want.items())]
    have = [sorted(n) for _, n in page["groups"]]
    check("a DAW's MIDI file (town.mid): every note at the right time, length, key and velocity",
          have == want, f"{sum(map(len, have))} notes in {len(have)} groups; expected {sum(map(len, want))} in {len(want)}")
    check("... and its tempo", abs(page["bpm"] - 60e6 / tempos[0][1]) < 0.01, f"{page['bpm']:.2f} bpm")

    # A real import: into empty patterns, then a reload to see the board has them.
    before = json.loads(await tab.js('JSON.stringify({free: patterns.map((p, i) => i).filter(i => !patterns[i].notes.size), lens: patterns.map(p => p.len), '
                                     'tempo: state[0][ID.tempo], clips: [...clips.keys()]})'))
    text = await tab.js(f'(() => {{ try {{ return midiImport({load}); }} catch (e) {{ return "ERROR " + e.message; }} }})()')
    kept = sum(len(g) for g in want[:8])
    check("Import MIDI file puts it into empty patterns", text.startswith(f"Imported {kept} notes"), text)
    if text.startswith("ERROR"):
        return
    used = [p for p in before["free"] if await tab.js(f"patterns[{p}].notes.size > 0")]
    try:
        shown = await tab.js(f'JSON.stringify({used}.map(p => [patterns[p].len, patterns[p].notes.size]))')
        await asyncio.sleep(1)
        await tab.call("Page.reload")
        await tab.wait("typeof patterns !== 'undefined' && patterns.some(p => p.notes.size) && $('dot').classList.contains('on')")
        await asyncio.sleep(2)
        again = await tab.js(f'JSON.stringify({used}.map(p => [patterns[p].len, patterns[p].notes.size]))')
        check("the board kept the imported patterns across a reload", again == shown, f"{again} / {shown}")
    finally:
        await take_out(tab, used, before)
    left = await tab.js(f'{used}.reduce((s, p) => s + patterns[p].notes.size, 0)')
    check("the imported notes are taken out again", left == 0, str(left))
    if ONESTOP.exists():
        await long_file(tab, check)


async def long_file(tab, check):
    """A file longer than a pattern: parts in empty patterns, clips one after another on an empty track.
    What the clips play must be the file's notes, each at its start and key (a pattern holds one note per
    channel, key and start, so notes the file doubles there are one)."""
    b64 = base64.b64encode(ONESTOP.read_bytes()).decode()
    load = f'midiRead(Uint8Array.from(atob("{b64}"), c => c.charCodeAt(0)).buffer)'
    before = json.loads(await tab.js('JSON.stringify({free: patterns.map((p, i) => i).filter(i => !patterns[i].notes.size), lens: patterns.map(p => p.len), '
                                     'tempo: state[0][ID.tempo], clips: [...clips.keys()]})'))
    text = await tab.js(f'(() => {{ try {{ return midiImport({load}); }} catch (e) {{ return "ERROR " + e.message; }} }})()')
    check("a long MIDI file (onestop.mid) goes into several patterns with clips", "clips on track" in text, text[:150])
    used = [p for p in before["free"] if await tab.js(f"patterns[{p}].notes.size > 0")]
    try:
        got = json.loads(await tab.js(f'''(() => {{
          const f = {load}, gs = f.groups.slice(0, CHANNELS);
          const own = new Set(gs.map(g => g.ch)).size === gs.length && gs.every(g => g.ch < CHANNELS);
          const want = new Set(gs.flatMap((g, i) => g.notes.map(n => [n.start, own ? g.ch : i, n.key].join(","))));
          const was = new Set({json.dumps(before["clips"])}), mine = [...clips.values()].filter(c => !was.has(cspot(c))).sort((a, b) => a.start - b.start);
          const have = new Set(songNotes(mine).map(n => [n.start, n.ch, n.key].join(",")));
          const inOrder = mine.every((c, i) => c.track === mine[0].track && c.start === (i ? mine[i - 1].start + mine[i - 1].len : 0));
          return JSON.stringify({{clips: mine.length, inOrder, want: want.size, have: have.size, same: want.size === have.size && [...want].every(k => have.has(k)), bpm: Math.round(f.bpm)}});
        }})()'''))
        check("its clips play every note of the file at the right time and key", got["same"] and got["inOrder"] and got["clips"] > 1, str(got))
    finally:
        await take_out(tab, used, before)


async def take_out(tab, used, before):
    await tab.js(f'''(() => {{
      for (const p of {used}) {{
        const ops = [...patterns[p].notes.values()].map(n => ({{add: 0, n}}));
        applyOps(p, ops); sendOps(p, ops);
        patterns[p].len = {json.dumps(before["lens"])}[p]; send(Uint8Array.of(MSG.SEQ_LENGTH, p, patterns[p].len / BAR));
      }}
      const was = new Set({json.dumps(before["clips"])});
      plEdit([...clips.values()].filter(c => !was.has(cspot(c))).map(c => ({{add: 0, c}})), false);
      setParam(0, ID.tempo, {before["tempo"]});
    }})()''')
    await asyncio.sleep(1)
