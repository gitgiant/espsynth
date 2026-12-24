"""Opens the synth's page in headless Chrome and checks it, at a computer and a phone width.

    python tools/page_check.py [host]

It clicks every Synth page, every preset (on channel 8, which it puts back to defaults
afterwards), changes a matrix slot, reloads to see that the board kept the change, and saves
screenshots to tools/out/page_*.png. It reports script errors and anything wider than the screen.
Presets are sent but no notes are played. The piano roll check draws, moves, stretches and
deletes a note in pattern 16 on channel 8 with the mouse; the notes it previews are silent (the
page asks the board for silence first); it also sets the note's velocity and fine pitch in the lane
under the notes, and draws a slide note. Then undo and redo, copy and paste, duplicate, the arrow
keys and every tool, with keys and the Tools panel (phase 2c). The playlist check (phase 3a) draws,
moves, stretches, trims, copies and deletes a clip of pattern 16 on track 16 after the song's own clips,
mutes a track, plays the song (silent) and opens a clip in the piano roll; it puts the playlist back.
Needs Chrome and: pip install websockets
"""
import asyncio, base64, json, os, shutil, subprocess, sys, tempfile, urllib.request
from pathlib import Path
from pc_files import midi_files
from pc_sampler import sampler_box
from pc_rec import recording
from pc_roll4b import navigation
from pc_roll4c import editing4c
from pc_roll4d import seeing4d
from pc_midimap import midi_learn
from pc_listen import browser_output
from pc_displays import displays
from pc_k0 import numpad
from pc_sync import tempo_kit
sys.stdout.reconfigure(encoding="utf-8")   # the page's texts have arrows
import websockets

HOST = sys.argv[1] if len(sys.argv) > 1 else "synth.local"
ONLY = sys.argv[sys.argv.index("--only") + 1] if "--only" in sys.argv else None
OUT = Path(__file__).resolve().parent / "out"
PORT = 9347
TPQ, BAR = 96, 384
SIZES = {"wide": (1280, 800, False), "phone": (390, 844, True)}
failures = []


def check(what, ok, detail=""):
    print(("  ok    " if ok else "  FAIL  ") + what + (f"  ({detail})" if detail else ""))
    if not ok:
        failures.append(what)


def find_chrome():
    for p in (shutil.which("chrome"), "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", r"C:\Program Files\Google\Chrome\Application\chrome.exe",
              r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
              r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"):
        if p and os.path.isfile(p):
            return p
    sys.exit("Chrome was not found")


class Tab:
    def __init__(self, ws):
        self.ws, self.n, self.errors, self.waiting = ws, 0, [], {}

    async def pump(self):
        async for raw in self.ws:
            m = json.loads(raw)
            if "id" in m:
                f = self.waiting.pop(m["id"], None)
                if f and not f.done():
                    f.set_result(m)
            elif m.get("method") == "Runtime.exceptionThrown":
                d = m["params"]["exceptionDetails"]
                self.errors.append(d.get("exception", {}).get("description") or d.get("text"))
            elif m.get("method") == "Runtime.consoleAPICalled" and m["params"]["type"] == "error":
                self.errors.append(" ".join(str(a.get("value", a.get("description"))) for a in m["params"]["args"]))

    async def call(self, method, **params):
        self.n += 1
        f = self.waiting[self.n] = asyncio.get_event_loop().create_future()
        await self.ws.send(json.dumps({"id": self.n, "method": method, "params": params}))
        return (await asyncio.wait_for(f, 20)).get("result", {})

    async def js(self, expr):
        r = await self.call("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=True)
        if "exceptionDetails" in r:
            raise RuntimeError(expr + " -> " + str(r["exceptionDetails"].get("exception", {}).get("description")))
        return r["result"].get("value")

    async def wait(self, expr, seconds=15):
        for _ in range(int(seconds * 10)):
            if await self.js(expr):
                return True
            await asyncio.sleep(0.1)
        return False

    async def shot(self, name):
        r = await self.call("Page.captureScreenshot", format="png")
        (OUT / f"page_{name}.png").write_bytes(base64.b64decode(r["data"]))


# Anything in the page that sticks out past the right edge of the screen (scrolling strips excepted).
TOO_WIDE = """(() => { const bad = []; for (const e of document.querySelectorAll('body *')) {
  if (!e.offsetParent || e.closest('#strips') || e.closest('#meter') || e.closest('#keys')) continue;
  const r = e.getBoundingClientRect(); if (r.width && r.right > innerWidth + 1) bad.push(e.tagName + '#' + e.id + '.' + e.className + ' ' + Math.round(r.right)); }
  return bad.slice(0, 8).join('; '); })()"""
# Controls squeezed too small to use, or text cut off inside a drop-down or button.
CRAMPED = """(() => { const bad = []; for (const e of document.querySelectorAll('main input[type=range], main select, main button')) {
  if (!e.offsetParent) continue; const r = e.getBoundingClientRect();
  if (r.width < (e.type === 'range' && !e.closest('.strip') ? 70 : 24)) bad.push(e.tagName + '.' + e.className + ' in ' + (e.closest('fieldset,.row,.strip')?.querySelector('legend,.label,.name')?.textContent || '?') + ' ' + Math.round(r.width) + 'px'); }
  return bad.slice(0, 8).join('; '); })()"""


async def look(tab, size):
    w, h, mobile = SIZES[size]
    await tab.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=2 if mobile else 1, mobile=mobile)
    await tab.call("Emulation.setTouchEmulationEnabled", enabled=mobile)
    await tab.call("Page.navigate", url=f"http://{HOST}/")
    if not await tab.wait("document.getElementById('meter')?.textContent.startsWith('CPU')"):
        sys.exit(f"{size}: the page did not connect. Script errors: {tab.errors[:3]}")
    check(f"{size}: page connects and shows the meter", True)
    pages = await tab.js("Object.keys(pageEls)")
    for i, name in enumerate(pages):
        await tab.js(f"pageButtons[{json.dumps(name)}].click()")
        await tab.js("document.querySelector('main').scrollTop = 0")
        shown = await tab.js("Object.keys(pageEls).filter(k => !pageEls[k].hidden).join()")
        check(f"{size}: page '{name}' shows alone", shown == name, shown)
        for what, expr in (("wider than the screen", TOO_WIDE), ("cramped controls", CRAMPED)):
            bad = await tab.js(expr)
            check(f"{size}: '{name}' has nothing {what}" if what.startswith("wider") else f"{size}: '{name}' has no {what}", not bad, bad)
        await tab.shot(f"{size}_{i + 1}")
        if await tab.js("(m => m.scrollHeight > m.clientHeight + 4)(document.querySelector('main'))"):
            await tab.js("(m => m.scrollTop = m.scrollHeight)(document.querySelector('main'))")
            await tab.shot(f"{size}_{i + 1}_end")
    await tab.js("document.getElementById('tabMixer').click()")
    bad = await tab.js(TOO_WIDE)
    check(f"{size}: mixer has nothing wider than the screen", not bad, bad)
    bad = await tab.js(CRAMPED)
    check(f"{size}: mixer has no cramped controls", not bad, bad)
    boxes = await tab.js("Object.keys(insertBoxes).filter(k => insertBoxes[k].offsetParent).join()")
    chain = await tab.js("chainOf(STRIP).map(fxGroup).sort().join()")
    check(f"{size}: mixer shows a box for each effect in the channel's chain", ",".join(sorted(filter(None, boxes.split(",")))) == chain, boxes)
    await tab.shot(f"{size}_mixer")
    if await tab.js("(m => m.scrollHeight > m.clientHeight + 4)(document.querySelector('main'))"):
        await tab.js("(m => m.scrollTop = m.scrollHeight)(document.querySelector('main'))")
        await tab.shot(f"{size}_mixer_end")
    await tab.js("document.getElementById('tabRoll').click()")
    await asyncio.sleep(0.3)
    bad = await tab.js(TOO_WIDE)
    check(f"{size}: piano roll has nothing wider than the screen", not bad, bad)
    wh = await tab.js("[canvas.clientWidth, canvas.clientHeight, innerWidth]")
    check(f"{size}: the piano roll gets most of the screen", wh[0] > 0.85 * wh[2] - 40 and wh[1] > 280, f"{wh[0]} x {wh[1]}")
    await tab.shot(f"{size}_roll")
    await tab.js("document.getElementById('tabPlaylist').click()")
    await asyncio.sleep(0.3)
    bad = await tab.js(TOO_WIDE)
    check(f"{size}: playlist has nothing wider than the screen", not bad, bad)
    wh = await tab.js("[plCanvas.clientWidth, plCanvas.clientHeight, innerWidth]")
    check(f"{size}: the playlist gets most of the screen", wh[0] > 0.85 * wh[2] - 40 and wh[1] > 280, f"{wh[0]} x {wh[1]}")
    await tab.shot(f"{size}_playlist")
    await tab.js("document.getElementById('tabSynth').click()")


async def mouse(tab, kind, x, y, button="left"):
    await tab.call("Input.dispatchMouseEvent", type=kind, x=x, y=y, button=button, buttons={"left": 1, "right": 2}[button] if kind != "mouseReleased" else 0,
                   clickCount=1 if kind != "mouseMoved" else 0)


async def roll(tab):
    """The piano roll with a mouse, in pattern 16 on channel 8, silent."""
    await tab.js("send(Uint8Array.of(7, 1))")       # silence at the amp while this page is connected
    was = await tab.js("PAT")
    await tab.js("document.getElementById('tabRoll').click(); selectChannel(7); showPattern(15); transport(2, 15); patPickedAt = performance.now()")
    saved = await tab.js("JSON.stringify([...patterns[15].notes.values()].filter(n => n.ch === 7))")
    await tab.js("edit([...patterns[15].notes.values()].filter(n => n.ch === 7).map(n => ({add: 0, n})))")
    await tab.js("tool = 'draw'; snap = 24; newLen = 24; view.x = 0; view.ppt = 1; view.top = 72; paint()")
    left, top = await tab.js("(r => [r.left, r.top])(canvas.getBoundingClientRect())")
    at = lambda tick, key: tab.js(f"[tickX({tick}) + {left}, keyY({key}) + {top} + view.rowH / 2]")
    mine = "JSON.stringify([...patterns[15].notes.values()].filter(n => n.ch === 7).map(n => [n.start, n.len, n.key]).sort((a, b) => a[0] - b[0] || a[2] - b[2]))"
    x, y = await at(100, 60)
    await mouse(tab, "mousePressed", x, y)
    await mouse(tab, "mouseReleased", x, y)
    got = await tab.js(mine)
    check("roll: a click adds a note, on the snap", got == "[[96,24,60]]", got)
    x, y = await at(104, 60)
    x2, y2 = await at(200, 62)
    await mouse(tab, "mousePressed", x, y)
    for i in range(1, 6):
        await mouse(tab, "mouseMoved", x + (x2 - x) * i / 5, y + (y2 - y) * i / 5)
    await mouse(tab, "mouseReleased", x2, y2)
    got = await tab.js(mine)
    check("roll: dragging moves it (a beat later, two keys up)", got == "[[192,24,62]]", got)
    x, y = await at(214, 62)                         # its right end
    x2, _ = await at(264, 62)
    await mouse(tab, "mousePressed", x, y)
    for i in range(1, 6):
        await mouse(tab, "mouseMoved", x + (x2 - x) * i / 5, y)
    await mouse(tab, "mouseReleased", x2, y)
    got = await tab.js(mine)
    check("roll: dragging its end stretches it", got == "[[192,72,62]]", got)
    # The lane: velocity to the top (127); then fine pitch to -50 cents, a right click back to 0, and -50 again.
    lane = "(n => [n.vel, n.pan, n.fine, n.flags])([...patterns[15].notes.values()].find(n => n.ch === 7 && n.start === 192))"
    lx = (await at(192, 62))[0] + 1
    ly = await tab.js(f"H - LANE_H + {top}")
    await mouse(tab, "mousePressed", lx, ly + 4)
    await mouse(tab, "mouseReleased", lx, ly + 4)
    got = await tab.js(lane)
    check("lane: a click at its top sets the velocity to 127", got == [127, 0, 0, 0], str(got))
    await tab.js("document.getElementById('lane').value = 'fine'; document.getElementById('lane').dispatchEvent(new Event('change'))")
    fy = await tab.js(f"laneY(-50) + {top}")
    await mouse(tab, "mousePressed", lx - 30, fy)
    for i in range(1, 7):
        await mouse(tab, "mouseMoved", lx - 30 + 10 * i, fy)
    await mouse(tab, "mouseReleased", lx + 30, fy)
    got = await tab.js(lane)
    check("lane: dragging across the note sets its fine pitch", got == [127, 0, -50, 0], str(got))
    await mouse(tab, "mousePressed", lx, fy, "right")
    await mouse(tab, "mouseReleased", lx, fy, "right")
    got = await tab.js(lane)
    check("lane: a right click puts it back to 0", got == [127, 0, 0, 0], str(got))
    await mouse(tab, "mousePressed", lx, fy)
    await mouse(tab, "mouseReleased", lx, fy)
    await tab.shot("wide_roll_lane")
    # A slide note.
    await tab.js("document.getElementById('slide').click()")
    x, y = await at(290, 64)
    await mouse(tab, "mousePressed", x, y)
    await mouse(tab, "mouseReleased", x, y)
    await tab.js("document.getElementById('slide').click()")
    slide = "JSON.stringify([...patterns[15].notes.values()].filter(n => n.ch === 7 && n.flags & 1).map(n => [n.start, n.len, n.key]))"
    got = await tab.js(slide)
    check("roll: with Slide on, a click draws a slide note (as long as the last one stretched)", got == "[[288,72,64]]", got)
    await tab.shot("wide_roll_slide")
    await asyncio.sleep(0.5)
    await tab.call("Page.reload")
    await tab.wait("document.getElementById('meter')?.textContent.startsWith('CPU')")
    await asyncio.sleep(0.5)
    got = await tab.js(mine)
    check("roll: the board kept the notes across a reload", got == "[[192,72,62],[288,72,64]]", got)
    got = [await tab.js(lane), await tab.js(slide)]
    check("roll: ... with the lane's values and the slide", got == [[127, 0, -50, 0], "[[288,72,64]]"], str(got))
    await tab.js("document.getElementById('lane').value = 'vel'; document.getElementById('lane').dispatchEvent(new Event('change'))")
    await tab.js("send(Uint8Array.of(7, 1)); document.getElementById('tabRoll').click(); selectChannel(7); showPattern(15); "
                 "patPickedAt = performance.now(); view.x = 0; view.ppt = 1; view.top = 72; paint()")
    left, top = await tab.js("(r => [r.left, r.top])(canvas.getBoundingClientRect())")
    for tick, key in ((200, 62), (292, 64)):
        x, y = await at(tick, key)
        await mouse(tab, "mousePressed", x, y, "right")
        await mouse(tab, "mouseReleased", x, y, "right")
    got = await tab.js(mine)
    check("roll: a right click deletes a note", got == "[]", got)
    await tab.shot("wide_roll_used")
    await editing(tab, mine)
    # Put back what was there, and the pattern the board had.
    await tab.js(f"edit({saved}.map(n => ({{add: 1, n}}))); showPattern({was}); transport(2, {was})")
    await asyncio.sleep(0.5)
    await tab.js("selectChannel(0); document.getElementById('tabSynth').click()")


async def playlist(tab):
    """The playlist with a mouse and keys: a clip of pattern 16 on track 16, after the song's own clips."""
    await tab.js("send(Uint8Array.of(7, 1))")
    was = await tab.js("PAT")
    await tab.js("document.getElementById('tabPlaylist').click(); showPattern(15); transport(2, 15); patPickedAt = performance.now()")
    saved = await tab.js("JSON.stringify([...clips.values()])")
    mute_was = await tab.js("trackMute")
    S = await tab.js("songEnd()")
    await tab.js(f"plTool = 'draw'; plSnap = {BAR}; pv.x = {S}; pv.ppt = 0.25; pv.top = 15; plPaint()")
    left, top = await tab.js("(r => [r.left, r.top])(plCanvas.getBoundingClientRect())")
    at = lambda tick, track: tab.js(f"[pTickX({tick}) + {left}, trackY({track}) + {top} + pv.rowH / 2]")
    mine = f"JSON.stringify([...clips.values()].filter(c => c.start >= {S}).map(c => [c.start - {S}, c.len, c.offset, c.track, c.index]).sort((a, b) => a[0] - b[0] || a[3] - b[3]))"

    async def drag(a, b, steps=5):
        await mouse(tab, "mousePressed", *a)
        for i in range(1, steps + 1):
            await mouse(tab, "mouseMoved", a[0] + (b[0] - a[0]) * i / steps, a[1] + (b[1] - a[1]) * i / steps)
        await mouse(tab, "mouseReleased", *b)

    x, y = await at(S + 20, 15)
    await mouse(tab, "mousePressed", x, y)
    await mouse(tab, "mouseReleased", x, y)
    got = await tab.js(mine)
    check("playlist: a click puts the picked pattern there, as long as the pattern", got == f"[[0,{BAR},0,15,15]]", got)
    await drag(await at(S + 100, 15), await at(S + 2 * BAR + 100, 14))
    got = await tab.js(mine)
    check("playlist: dragging moves it two bars on and a track up", got == f"[[{2 * BAR},{BAR},0,14,15]]", got)
    await drag(await at(S + 3 * BAR - 4, 14), await at(S + 6 * BAR, 14))
    got = await tab.js(mine)
    check("playlist: dragging its right end makes it longer (the pattern repeats)", got == f"[[{2 * BAR},{4 * BAR},0,14,15]]", got)
    await tab.js(f"plSnap = {TPQ}")
    await drag(await at(S + 2 * BAR + 4, 14), await at(S + 2 * BAR + TPQ, 14))
    got = await tab.js(mine)
    check("playlist: dragging its left end trims the start (the pattern starts a beat in)",
          got == f"[[{2 * BAR + TPQ},{4 * BAR - TPQ},{TPQ},14,15]]", got)
    await tab.shot("wide_playlist_clip")
    # Undo puts the trim back; redo does it again.
    await key(tab, "z", 2)
    got = await tab.js(mine)
    check("playlist: Ctrl+Z takes back the trim", got == f"[[{2 * BAR},{4 * BAR},0,14,15]]", got)
    await key(tab, "y", 2)
    # Copy and paste: straight after.
    await tab.js(f"plSel.clear(); plSel.add('14,{S + 2 * BAR + TPQ}')")
    await key(tab, "c", 2)
    await key(tab, "v", 2)
    got = await tab.js(mine)
    check("playlist: Ctrl+C, Ctrl+V pastes straight after it (in whole bars)",
          got == f"[[{2 * BAR + TPQ},{4 * BAR - TPQ},{TPQ},14,15],[{6 * BAR + TPQ},{4 * BAR - TPQ},{TPQ},14,15]]", got)
    # Mute a track by its name.
    hx, hy = await tab.js(f"[{left} + 20, trackY(14) + {top} + pv.rowH / 2]")
    await mouse(tab, "mousePressed", hx, hy)
    await mouse(tab, "mouseReleased", hx, hy)
    m = await tab.js("trackMute")
    check("playlist: clicking a track's name mutes it", m == mute_was ^ (1 << 14), f"{m:#x}")
    await asyncio.sleep(0.5)
    await tab.call("Page.reload")
    await tab.wait("document.getElementById('meter')?.textContent.startsWith('CPU')")
    await asyncio.sleep(0.5)
    got = [await tab.js(mine), await tab.js("trackMute")]
    check("playlist: the board kept the clips and the mute across a reload",
          got == [f"[[{2 * BAR + TPQ},{4 * BAR - TPQ},{TPQ},14,15],[{6 * BAR + TPQ},{4 * BAR - TPQ},{TPQ},14,15]]", mute_was ^ (1 << 14)], str(got))
    await tab.js(f"send(Uint8Array.of(7, 1)); setTrackMute({mute_was}); document.getElementById('tabPlaylist').click(); "
                 f"pv.x = {S}; pv.ppt = 0.25; pv.top = 15; plPaint()")
    left, top = await tab.js("(r => [r.left, r.top])(plCanvas.getBoundingClientRect())")
    mode = await tab.js("document.getElementById('mode').textContent")
    check("playlist: opening it makes Play play the song", mode == "Song", mode)
    # Play the song from the clip (click the ruler there), silent.
    rx = (await at(S + 2 * BAR + 10, 14))[0]
    await mouse(tab, "mousePressed", rx, top + 5)
    await mouse(tab, "mouseReleased", rx, top + 5)
    await tab.js("document.getElementById('play').click()")
    await asyncio.sleep(1.0)
    got = await tab.js("[play.on, play.song, Math.round(playTick())]")
    check("playlist: Play plays the song from where the ruler was clicked", got[0] and got[1] and S + 2 * BAR <= got[2] < S + 4 * BAR, str(got))
    await tab.shot("wide_playlist_playing")
    await tab.js("document.getElementById('play').click()")
    await asyncio.sleep(0.5)
    # A right click deletes; a double click opens the pattern in the piano roll.
    x, y = await at(S + 7 * BAR, 14)
    await mouse(tab, "mousePressed", x, y, "right")
    await mouse(tab, "mouseReleased", x, y, "right")
    got = await tab.js(mine)
    check("playlist: a right click deletes a clip", got == f"[[{2 * BAR + TPQ},{4 * BAR - TPQ},{TPQ},14,15]]", got)
    x, y = await at(S + 3 * BAR, 14)
    for n in (1, 2):
        await tab.call("Input.dispatchMouseEvent", type="mousePressed", x=x, y=y, button="left", buttons=1, clickCount=n)
        await tab.call("Input.dispatchMouseEvent", type="mouseReleased", x=x, y=y, button="left", buttons=0, clickCount=n)
    got = await tab.js("[tab, PAT, document.getElementById('mode').textContent]")
    check("playlist: a double click opens its pattern in the piano roll", got == ["Roll", 15, "Pattern"], str(got))
    # Put the playlist back.
    await tab.js(f"plEdit([...clips.values()].filter(c => c.start >= {S}).map(c => ({{add: 0, c}}))); "
                 f"plEdit({saved}.filter(c => !clips.has(cspot(c))).map(c => ({{add: 1, c}}))); setTrackMute({mute_was}); "
                 f"showPattern({was}); transport(2, {was})")
    await asyncio.sleep(0.5)
    got = await tab.js("clips.size")
    check("playlist: put back as it was", got == len(json.loads(saved)), f"{got} clips")
    await tab.js("document.getElementById('tabSynth').click()")


async def automation(tab):
    """Automation clips: a new one from the playlist bar, points with the mouse in the editor, a clip
    drawn on track 16, and channel 8's Cutoff knob following it while the song plays (silent)."""
    await tab.js("send(Uint8Array.of(7, 1))")
    ch_was = await tab.js("CH")
    await tab.js("document.getElementById('tabPlaylist').click(); selectChannel(7)")
    cut_was = await tab.js("state[7][ID.cutoff]")
    mute_was = await tab.js("trackMute")
    S = await tab.js("songEnd()")
    await tab.js(f"plTool = 'draw'; plSnap = {BAR}; pv.x = {S}; pv.ppt = 0.25; pv.top = 15; plPaint(); "
                 "document.getElementById('autoParam').value = ID.cutoff; document.getElementById('autoNew').click()")
    i = await tab.js("autoSel")
    got = await tab.js("[document.getElementById('autoEd').hidden, brushAuto, autos[autoSel].ch, autos[autoSel].param === ID.cutoff, autos[autoSel].pts.length]")
    check("automation: + Automation opens a new one for the channel's Cutoff, with two points", got == [False, True, 7, True, 2], str(got))
    al, at_ = await tab.js("(r => [r.left, r.top])(autoCanvas.getBoundingClientRect())")
    pt = lambda tick, v: tab.js(f"[aX({tick}) + {al}, aY({v}) + {at_}]")
    x, y = await pt(2 * BAR, 0.9)
    await mouse(tab, "mousePressed", x, y)
    await mouse(tab, "mouseReleased", x, y)
    got = await tab.js("autos[autoSel].pts.map(p => [p.tick, Math.round(p.value * 100)])")
    check("automation: a click in the editor adds a point there", len(got) == 3 and got[1][0] == 2 * BAR and abs(got[1][1] - 90) <= 2, str(got))
    x2, y2 = await pt(3 * BAR, 0.3)
    await mouse(tab, "mousePressed", x, y)
    for k in range(1, 6):
        await mouse(tab, "mouseMoved", x + (x2 - x) * k / 5, y + (y2 - y) * k / 5)
    await mouse(tab, "mouseReleased", x2, y2)
    got = await tab.js("autos[autoSel].pts.map(p => [p.tick, Math.round(p.value * 100)])")
    check("automation: dragging a point moves it", len(got) == 3 and got[1][0] == 3 * BAR and abs(got[1][1] - 30) <= 2, str(got))
    await mouse(tab, "mousePressed", x2, y2, "right")
    await mouse(tab, "mouseReleased", x2, y2, "right")
    got = await tab.js("autos[autoSel].pts.length")
    check("automation: a right click deletes a point", got == 2, str(got))
    # A plain ramp, then a clip of it on track 16.
    await tab.js(f"autos[autoSel].pts = [{{tick: 0, value: 0.2}}, {{tick: {4 * BAR}, value: 0.8}}]; autoSend(autoSel, true); autoPaint()")
    await tab.js(f"pv.x = {S}; pv.top = 15; plClamp(); plPaint()")      # the editor made the tracks' view smaller
    left, top = await tab.js("(r => [r.left, r.top])(plCanvas.getBoundingClientRect())")
    x, y = await tab.js(f"[pTickX({S + 20}) + {left}, trackY(15) + {top} + pv.rowH / 2]")
    await mouse(tab, "mousePressed", x, y)
    await mouse(tab, "mouseReleased", x, y)
    got = await tab.js(f"JSON.stringify([...clips.values()].filter(c => c.start >= {S}).map(c => [c.start - {S}, c.len, c.track, c.kind, c.index]))")
    check("automation: Draw puts down the open automation", got == f"[[0,{4 * BAR},15,1,{i}]]", got)
    await tab.js(f"setTrackMute({0xFFFF & ~(1 << 15)}); playSong({S})")
    await asyncio.sleep(1.0)
    v1 = await tab.js("state[7][ID.cutoff]")
    await asyncio.sleep(1.0)
    v2 = await tab.js("state[7][ID.cutoff]")
    await tab.shot("wide_playlist_automation")
    await tab.js("transport(0)")
    check("automation: channel 8's Cutoff knob follows the clip while the song plays", 0.2 < v1 < v2 < 0.8, f"{v1:.3f}, then {v2:.3f}")
    # Put it back.
    await tab.js(f"plEdit([...clips.values()].filter(c => c.start >= {S}).map(c => ({{add: 0, c}}))); autos[{i}].pts = []; "
                 f"autoSend({i}, true); autoOpen(-1); setTrackMute({mute_was}); setParam(7, ID.cutoff, {cut_was}); "
                 f"selectChannel({ch_was}); document.getElementById('tabSynth').click()")
    await asyncio.sleep(0.3)
    got = await tab.js(f"[[...clips.values()].filter(c => c.start >= {S}).length, state[7][ID.cutoff] === {cut_was}, brushAuto]")
    check("automation: put back as it was", got == [0, True, False], str(got) + " " + str(await tab.js(f"[state[7][ID.cutoff], {cut_was}, play.on, songMode]")))


async def key(tab, k, mods=0):
    """A key press: k is 'z', 'ArrowUp', 'Delete' ...; mods 2 = Ctrl, 8 = Shift."""
    code = {"ArrowUp": 38, "ArrowDown": 40, "ArrowLeft": 37, "ArrowRight": 39, "Delete": 46, "Escape": 27}.get(k) or ord(k.upper())
    for kind in ("rawKeyDown", "keyUp"):
        await tab.call("Input.dispatchKeyEvent", type=kind, key=k, code=k if len(k) > 1 else "Key" + k.upper(),
                       windowsVirtualKeyCode=code, modifiers=mods)


async def editing(tab, mine):
    """Phase 2c: undo and redo, copy and paste, duplicate, arrow keys, and the tools, on pattern 16
    channel 8 (empty when this starts), with keys and the Tools panel; then a reload to see that the
    board holds what the page shows."""
    await tab.js("selected.clear(); newLen = 24; history[15].undo.length = history[15].redo.length = 0; showUndo()")
    left, top = await tab.js("(r => [r.left, r.top])(canvas.getBoundingClientRect())")
    at = lambda tick, key: tab.js(f"[tickX({tick}) + {left}, keyY({key}) + {top} + view.rowH / 2]")
    for tick, k in ((0, 60), (96, 62)):
        x, y = await at(tick + 4, k)
        await mouse(tab, "mousePressed", x, y)
        await mouse(tab, "mouseReleased", x, y)
    got = await tab.js(mine)
    check("edit: two notes drawn", got == "[[0,24,60],[96,24,62]]", got)
    await key(tab, "z", 2)
    got = await tab.js(mine)
    check("edit: Ctrl+Z takes the last one away", got == "[[0,24,60]]", got)
    await key(tab, "y", 2)
    got = await tab.js(mine)
    check("edit: Ctrl+Y brings it back", got == "[[0,24,60],[96,24,62]]", got)
    await key(tab, "a", 2)
    await key(tab, "ArrowUp")
    await key(tab, "ArrowRight")
    got = await tab.js(mine)
    check("edit: arrow keys move the selection a key up and a grid step on", got == "[[24,24,61],[120,24,63]]", got)
    await key(tab, "ArrowUp", 8)
    got = await tab.js(mine)
    check("edit: Shift + arrow up moves it an octave", got == "[[24,24,73],[120,24,75]]", got)
    for _ in range(3):
        await key(tab, "z", 2)
    got = await tab.js(mine)
    check("edit: undoing three times puts them back", got == "[[0,24,60],[96,24,62]]", got)
    await key(tab, "c", 2)
    await key(tab, "v", 2)
    got = await tab.js(mine)
    check("edit: Ctrl+C, Ctrl+V pastes straight after the copied notes", got == "[[0,24,60],[96,24,62],[192,24,60],[288,24,62]]", got)
    await key(tab, "z", 2)
    await tab.js("startTick = pasteAt = 384; paint()")
    await key(tab, "v", 2)
    got = await tab.js(mine)
    check("edit: ... and after a click on the ruler, at the play marker", got == "[[0,24,60],[96,24,62],[384,24,60],[480,24,62]]", got)
    sel = await tab.js("[...selected].sort().join(' ')")
    check("edit: ... and selects what it pasted", sel == "7,60,384 7,62,480", sel)
    await key(tab, "b", 2)
    got = await tab.js(mine)
    check("edit: Ctrl+B duplicates it straight after", got == "[[0,24,60],[96,24,62],[384,24,60],[480,24,62],[576,24,60],[672,24,62]]", got)
    await key(tab, "Delete")
    await key(tab, "x", 2)
    got = await tab.js(mine + " + localStorage.getItem('rollClip').length")
    check("edit: Delete, then Ctrl+X with nothing selected cuts the lot", got.startswith("[]"), got)
    await key(tab, "v", 2)
    got = await tab.js(mine)
    check("edit: ... which pastes back where it was", got == "[[0,24,60],[96,24,62],[384,24,60],[480,24,62]]", got)
    # The tools: a chord, arpeggiated, from the panel.
    await tab.js("document.getElementById('toolsBtn').click()")
    await tab.js("replace(mineNotes(), [0, 4, 7].map(d => ({start: 768, len: 96, ch: 7, key: 60 + d, vel: 100, flags: 0, pan: 0, fine: 0})))")
    await tab.js("[...document.getElementById('toolPick').children].find(b => b.textContent === 'Arpeggiate').click()")
    await tab.shot("wide_roll_tools")
    await tab.js("document.getElementById('toolApply').click()")
    got = await tab.js(mine)
    check("tools: Arpeggiate plays the chord up, a 1/16 each", got == "[[768,22,60],[792,22,64],[816,22,67],[840,22,60]]", got)
    await tab.js("[...document.getElementById('toolPick').children].find(b => b.textContent === 'Strum').click()")
    await key(tab, "z", 2)
    await tab.js("document.getElementById('toolApply').click()")
    got = await tab.js(mine)
    check("tools: undo, then Strum spreads the chord's starts", got == "[[768,96,60],[772,92,64],[776,88,67]]", got)
    await tab.js("replace(mineNotes(), [[5, 62], [29, 64], [52, 65]].map(([s, k]) => ({start: s, len: 20, ch: 7, key: k, vel: 100, flags: 0, pan: 0, fine: 0})), false)")
    await key(tab, "q", 2)
    got = await tab.js(mine)
    check("tools: Ctrl+Q quantizes the starts", got == "[[0,20,62],[24,20,64],[48,20,65]]", got)
    await tab.js("[...document.getElementById('toolPick').children].find(b => b.textContent === 'Swing').click(); "
                 "(i => { i.value = 67; i.dispatchEvent(new Event('change')); })(document.querySelector('#toolOpts input'))")
    await tab.js("document.getElementById('toolApply').click()")
    got = await tab.js(mine)
    check("tools: Swing at 67% moves the off-beat a third of a step", got == "[[0,20,62],[32,20,64],[48,20,65]]", got)
    await tab.js("[...document.getElementById('toolPick').children].find(b => b.textContent === 'Chop').click()")
    await tab.js("document.getElementById('snap').value = 12; document.getElementById('snap').dispatchEvent(new Event('change'))")
    await tab.js("document.getElementById('toolApply').click()")
    n = await tab.js("mineNotes().length")
    check("tools: Chop at 1/32 cuts 3 notes of 20 ticks into 6", n == 6, str(n))
    await tab.js("document.getElementById('snap').value = 24; document.getElementById('snap').dispatchEvent(new Event('change'))")
    await tab.js("[...document.getElementById('toolPick').children].find(b => b.textContent === 'Randomize').click()")
    await tab.js("document.getElementById('toolApply').click()")
    v = await tab.js("mineNotes().map(n => n.vel)")
    check("tools: Randomize keeps velocities within 16 of 100", all(84 <= x <= 116 for x in v), str(v))
    await tab.js("document.getElementById('toolsBtn').click()")
    await key(tab, "z", 2)
    await key(tab, "z", 2)
    want = await tab.js(mine)
    check("edit: undo takes back the chop", want == "[[0,20,62],[32,20,64],[48,20,65]]", want)
    await asyncio.sleep(0.5)
    await tab.call("Page.reload")
    await tab.wait("document.getElementById('meter')?.textContent.startsWith('CPU')")
    await asyncio.sleep(0.5)
    got = await tab.js(mine)
    check("edit: the board holds what the page showed", got == want, got)
    await tab.js("send(Uint8Array.of(7, 1)); document.getElementById('tabRoll').click(); selectChannel(7); showPattern(15); patPickedAt = performance.now()")
    await tab.js("edit(mineNotes().map(n => ({add: 0, n})))")


async def board_map():
    """The board's MIDI mappings, as a page that connects now is sent them (MSG_MIDI_MAP), or None."""
    async with websockets.connect(f"ws://{HOST}:81/", max_queue=None) as ws:
        try:
            while True:
                m = await asyncio.wait_for(ws.recv(), 5)
                if m[0] == 0x28:
                    return m
        except asyncio.TimeoutError:
            return None


async def board_caught_up(ok, timeout=15):
    """Waits until a separate connection sees `ok(states)` true on the board."""
    from dt_common import connect
    end = asyncio.get_running_loop().time() + timeout
    while True:
        ws, _, states, _ = await connect()
        await ws.close()
        if ok(states) or asyncio.get_running_loop().time() > end:
            return
        await asyncio.sleep(0.3)


async def drive(tab):
    """Presets and the matrix, on channel 8."""
    await tab.js("selectChannel(7)")
    names = await tab.js("Object.keys(PRESETS)")
    for name in names:
        await tab.js(f"picker.value = {json.dumps('p:' + name)}; picker.dispatchEvent(new Event('change'))")
        wrong = await tab.js(f"""(() => {{ const want = PRESETS[{json.dumps(name)}], bad = [];
          PATCH_IDS.forEach(id => {{ const p = PARAMS[id], v = p.name in want ? want[p.name] : p.def;
            if (Math.abs(state[7][id] - v) > 1e-6) bad.push(p.name); }});
          for (const k in want) if (!(k in ID) && k !== 'group' && k !== 'hint') bad.push('unknown ' + k);
          if (!PRESET_GROUPS.includes(want.group)) bad.push('no group');
          if (picker.value !== {json.dumps('p:' + name)}) bad.push('not shown in the picker');
          if ($('presetHint').textContent !== want.hint) bad.push('hint not shown');
          return bad.join(); }})()""")
        check(f"preset {name} sets the page", not wrong, wrong)
    # The Oscillators page shows the boxes of the patch's Mode and no others.
    await tab.js("pageButtons['Oscillators'].click()")
    want = {"Pad": "Voice,Oscillator 1,Oscillator 2,Oscillator 3,Mix,Unison", "EPiano": "Voice,FM,Operator 1,Operator 2,Operator 3,Operator 4",
            "Sweep": "Voice,Wavetable,Oscillator 1,Oscillator 2,Oscillator 3,Mix,Unison", "Guitar": "Voice,Tuning,Pluck"}
    for name, boxes in want.items():
        await tab.js(f"pick({json.dumps('p:' + name)})")
        got = await tab.js("[...pageEls['Oscillators'].children].filter(f => !f.hidden).map(f => f.firstChild.textContent).join()")
        check(f"mode of {name}: its boxes show", got == boxes, got)
    rows = await tab.js("[...patchBoxes['Oscillator 1'].children].filter(r => r.dataset.param && !r.hidden).map(r => r.dataset.param).join()")
    check("a string's tuning box has octave, semitone and fine", rows == "o1Oct,o1Semi,o1Fine", rows)
    await tab.shot("wide_pluck")
    await tab.js("pick('p:Sweep')")
    rows = await tab.js("[...patchBoxes['Oscillator 2'].children].filter(r => r.dataset.param && !r.hidden).map(r => r.dataset.param).join()")
    check("a wavetable oscillator has no wave, width or sync", rows == "o2Oct,o2Semi,o2Fine,o2Level", rows)
    await tab.shot("wide_wavetable")
    await tab.js("pick('p:EPiano')")
    await tab.shot("wide_fm")
    # Out-of-range choices would show as an empty drop-down.
    empty = await tab.js("[...document.querySelectorAll('main select')].filter(s => s.selectedIndex < 0).length")
    check("no drop-down is left empty", empty == 0, f"{empty} empty")
    # The picker: previous / next, and each channel keeps what it was set from.
    await tab.js("setParam(7, ID.cutoff, 0.2)")
    await tab.js("stepPicker(1); stepPicker(-1)")
    shown = await tab.js("picker.options[picker.selectedIndex].text + '|' + edited(7)")
    check("next then previous comes back to the preset, unedited", shown == "EPiano|false", shown)
    await tab.js("selectChannel(6); selectChannel(7)")
    shown = await tab.js("picker.value")
    check("the channel remembers its preset", shown == "p:EPiano", shown)
    await tab.js("pageButtons['Modulation'].click()")
    await tab.js("""(() => { const row = document.querySelectorAll('.slot')[2], [src, dst, amt] = row.children;
      src.value = 2; src.dispatchEvent(new Event('change')); dst.value = 5; dst.dispatchEvent(new Event('change'));
      amt.value = 0.8; amt.dispatchEvent(new Event('input')); })()""")
    await asyncio.sleep(0.5)
    text = await tab.js("document.querySelectorAll('.slot')[2].querySelector('output').textContent")
    check("matrix slot 3 shows its amount", text == "60%", text)
    shown = await tab.js("picker.options[picker.selectedIndex].text")
    check("editing marks the preset as edited", shown == "EPiano *", shown)
    # The 55 presets above went out as whole patches, and the board takes each in at its own pace
    # (tens of ms on its backup network); what it has not read when the page reloads is dropped.
    await board_caught_up(lambda st: (st[7]["m3Src"], st[7]["m3Dst"], round(st[7]["m3Amt"], 2)) == (2, 5, 0.8))
    await tab.call("Page.reload")
    await tab.wait("document.getElementById('meter')?.textContent.startsWith('CPU')")
    await asyncio.sleep(0.5)
    got = await tab.js("[state[7][ID.m3Src], state[7][ID.m3Dst], Math.round(state[7][ID.m3Amt] * 100)].join()")
    check("the board kept the matrix change across a reload", got == "2,5,80", got)
    await tab.js("selectChannel(7)")
    await tab.js("pageButtons['Modulation'].click()")
    shown = await tab.js("(r => [r.children[0].value, r.children[1].value].join())(document.querySelectorAll('.slot')[2])")
    check("the reloaded page shows it", shown == "2,5", shown)
    # Put channel 8 back.
    await tab.js("PARAMS.forEach((p, id) => { if (p.scope === 'P') setParam(7, id, p.def); })")
    await asyncio.sleep(0.5)
    await tab.js("selectChannel(0)")


async def main():
    OUT.mkdir(exist_ok=True)
    profile = tempfile.mkdtemp(prefix="synth_page_")
    chrome = subprocess.Popen([find_chrome(), "--headless=new", f"--remote-debugging-port={PORT}", f"--user-data-dir={profile}",
                               "--no-first-run", "--mute-audio", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(50):
            try:
                tabs = json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json", timeout=1))
                break
            except OSError:
                await asyncio.sleep(0.2)
        else:
            sys.exit("Chrome did not start")
        url = next(t["webSocketDebuggerUrl"] for t in tabs if t["type"] == "page")
        async with websockets.connect(url, max_size=None) as ws:
            tab = Tab(ws)
            pump = asyncio.create_task(tab.pump())
            await tab.call("Page.enable")
            await tab.call("Runtime.enable")
            if ONLY == "4c":                    # page_check.py HOST --only 4c: just the 4c editing checks
                await look(tab, "wide")
                await editing4c(tab, check)
            elif ONLY == "4d":                  # page_check.py HOST --only 4d: just the 4d checks
                await look(tab, "wide")
                await seeing4d(tab, check)
            elif ONLY == "midi":                # page_check.py HOST --only midi: just MIDI learn
                await look(tab, "wide")
                await midi_learn(tab, check, board_map)
                await look(tab, "phone")
                await midi_learn(tab, check, board_map)
            elif ONLY == "listen":              # page_check.py HOST --only listen: just the Output box and the browser output
                await look(tab, "wide")
                await browser_output(tab, check)
            elif ONLY == "display":             # page_check.py HOST --only display: just the Display and Pins tabs
                await look(tab, "wide")
                await displays(tab, check, HOST)
                await look(tab, "phone")
                await displays(tab, check, HOST, "phone")
            elif ONLY == "numpad":              # page_check.py HOST --only numpad: just the number pad row
                await look(tab, "wide")
                await numpad(tab, check)
                await look(tab, "phone")
                await numpad(tab, check, "phone")
            elif ONLY == "sync":                # page_check.py HOST --only sync: just the tempo settings and the drum kit
                await look(tab, "wide")
                await tempo_kit(tab, check)
                await look(tab, "phone")
                await tempo_kit(tab, check, "phone")
            elif ONLY == "drive":               # page_check.py HOST --only drive: just the presets, picker and matrix
                await look(tab, "wide")
                await drive(tab)
            else:
                await look(tab, "wide")
                await drive(tab)
                await sampler_box(tab, check)
                await roll(tab)
                await playlist(tab)
                await automation(tab)
                await recording(tab, check)
                await navigation(tab, check)
                await editing4c(tab, check)
                await seeing4d(tab, check)
                await midi_files(tab, check)
                await midi_learn(tab, check, board_map)
                await browser_output(tab, check)
                await displays(tab, check, HOST)
                await numpad(tab, check)
                await tempo_kit(tab, check)
                await look(tab, "phone")
            check("no script errors", not tab.errors, "; ".join(tab.errors[:5]))
            pump.cancel()
    finally:
        chrome.terminate()
        try:
            chrome.wait(5)
        except subprocess.TimeoutExpired:
            chrome.kill()
        shutil.rmtree(profile, ignore_errors=True)
    print(f"\nscreenshots: {OUT}")
    print("PAGE CHECK FAILED: " + ", ".join(failures) if failures else "page check passed")
    sys.exit(1 if failures else 0)


asyncio.run(main())
