"""page_check.py's checks for phase 4d (seeing more): the Mute tool (click, drag, one undo step), Alt + M /
Alt + Shift + M, the Muted box in the note properties, muted notes kept out of scrubbing and MIDI files,
ghost notes in their channel's colour and a double right-click on one going to its channel, the scale
highlight and Lock (new, painted and dragged notes land on the scale), note names on wide notes,
brightness from velocity. In pattern 16 on channels 7 and 8, silent; everything is put back at the end."""
import asyncio
import json

from pc_roll4b import mouse, drag
from pc_roll4c import click

SHIFT, ALT = 8, 1


async def alt_m(tab, shift=False):
    mods = ALT | (SHIFT if shift else 0)
    for kind in ("rawKeyDown", "keyUp"):
        await tab.call("Input.dispatchKeyEvent", type=kind, key="M" if shift else "m", code="KeyM", windowsVirtualKeyCode=77, modifiers=mods)


async def seeing4d(tab, check):
    old_pat = await tab.js("PAT")
    old_scale = await tab.js("JSON.stringify([scaleRoot, $('scale').value, scaleLock])")
    await tab.js("send(Uint8Array.of(7, 1)); document.getElementById('tabRoll').click(); selectChannel(7); "
                 "{ const ps = document.getElementById('patSel'); ps.value = 15; ps.onchange(); }")
    await asyncio.sleep(1.5)
    ok = await tab.js("PAT === 15 && !play.on")
    check("4d: stopped, on pattern 16", ok)
    if not ok:
        return
    old_snap = await tab.js("snap")
    await tab.js("edit([...patterns[15].notes.values()].filter(n => n.ch >= 6).map(n => ({add: 0, n})), false); "
                 "history[15].undo.length = history[15].redo.length = 0; showUndo(); ghosts = true; $('ghosts').classList.add('sel'); "
                 "$('scale').value = 0; $('scale').onchange(); "
                 "snap = 24; newLen = 24; newVel = 100; setTool('draw'); "
                 "view.ppt = (W - KEYS_W) / BAR; view.x = 0; view.rowH = 14; view.top = 72; rollDraw()")
    await asyncio.sleep(0.3)
    r = json.loads(await tab.js("JSON.stringify(canvas.getBoundingClientRect())"))

    async def X(t):
        return await tab.js(f"{r['left']} + tickX({t})")

    async def Y(k):
        return await tab.js(f"{r['top']} + keyY({k}) + view.rowH / 2")

    async def notes():   # [start, len, key, flags]
        return await tab.js("JSON.stringify(mineNotes().map(n => [n.start, n.len, n.key, n.flags]).sort((a, b) => a[0] - b[0] || a[2] - b[2]))")

    def put(*ns, ch=7):   # [start, len, key, vel, flags]
        return tab.js("edit([" + ",".join(f"{{add: 1, n: {{start: {s}, len: {l}, ch: {ch}, key: {k}, vel: {v}, flags: {f}, pan: 0, fine: 0}}}}"
                                          for s, l, k, v, f in ns) + "], false)")

    async def clear():
        await tab.js("edit([...patterns[15].notes.values()].filter(n => n.ch >= 6).map(n => ({add: 0, n})), false); "
                     "history[15].undo.length = 0; selected.clear(); setTool('draw'); showUndo(); rollDraw()")

    async def pixel(x, y):   # page coordinates -> [r, g, b] on the canvas
        await tab.js("paint()")
        return json.loads(await tab.js(f"JSON.stringify([...ctx.getImageData(Math.round(({x} - {r['left']}) * devicePixelRatio), "
                                       f"Math.round(({y} - {r['top']}) * devicePixelRatio), 1, 1).data].slice(0, 3))"))

    # The Mute tool: a click mutes a note (one undo step), a click on a muted one unmutes it, a drag does each note it passes.
    await put((0, 48, 60, 100, 0), (96, 48, 60, 100, 0), (192, 48, 60, 100, 1))
    await tab.js("$('tools').querySelector('[data-tool=mute]').click()")
    check("4d: the Mute button picks the Mute tool", await tab.js("tool === 'mute'"))
    await click(tab, await X(10), await Y(60))
    got = await notes()
    check("4d: a click with the Mute tool mutes the note", got == "[[0,48,60,2],[96,48,60,0],[192,48,60,1]]", got)
    check("4d: the mute is one undo step", await tab.js("history[15].undo.length === 1"))
    await drag(tab, await X(20), await Y(60), await X(220), await Y(60))
    got = await notes()
    check("4d: a drag from a muted note unmutes every note it passes", got == "[[0,48,60,0],[96,48,60,0],[192,48,60,1]]", got)
    await drag(tab, await X(110), await Y(60), await X(220), await Y(60))
    got = await notes()
    check("4d: a drag from an unmuted note mutes them (a slide note stays a slide)", got == "[[0,48,60,0],[96,48,60,2],[192,48,60,3]]", got)
    check("4d: each drag is one undo step", await tab.js("history[15].undo.length === 3"))
    await tab.js("undo(true)")
    check("4d: undo unmutes them again", await notes() == "[[0,48,60,0],[96,48,60,0],[192,48,60,1]]")

    # Alt + M mutes the selection, Alt + Shift + M unmutes it; with nothing selected, all the channel's notes.
    await tab.js("setTool('draw'); selected.clear(); selected.add('7,60,0'); selected.add('7,60,96'); rollDraw()")
    await alt_m(tab)
    got = await notes()
    check("4d: Alt + M mutes the selected notes", got == "[[0,48,60,2],[96,48,60,2],[192,48,60,1]]", got)
    await tab.js("selected.clear()")
    await alt_m(tab)
    check("4d: Alt + M with nothing selected mutes the channel's notes", await notes() == "[[0,48,60,2],[96,48,60,2],[192,48,60,3]]")
    await alt_m(tab, shift=True)
    check("4d: Alt + Shift + M unmutes them", await notes() == "[[0,48,60,0],[96,48,60,0],[192,48,60,1]]")

    # A muted note is drawn grey; the note box shows and sets Muted.
    await tab.js("setMuted([patterns[15].notes.get('7,60,96')], true)")
    px = await pixel(await X(110), await Y(60) + 3)
    check("4d: a muted note is drawn grey", max(px) - min(px) < 16 and max(px) > 40, str(px))
    await tab.js("openNoteBox(patterns[15].notes.get('7,60,96'))")
    check("4d: the note box shows Muted", await tab.js("$('nbMute').checked"))
    await tab.js("$('nbMute').checked = false; noteBoxOk()")
    check("4d: unticking Muted in the note box unmutes it", await notes() == "[[0,48,60,0],[96,48,60,0],[192,48,60,1]]")

    # Muted notes are left out of scrubbing and of MIDI files.
    await tab.js("setMuted([patterns[15].notes.get('7,60,0')], true); window._on = []; { const s0 = ws.send; "
                 "ws.send = b => { b = new Uint8Array(b.buffer || b); if (b[0] === MSG.NOTE_ON) _on.push(b[2]); }; scrubSpan(-1, 200); "
                 "for (const t of scrubOff.values()) clearTimeout(t); scrubOff.clear(); delete ws.send; }")
    check("4d: scrubbing skips a muted note", await tab.js("_on.length") == 2, await tab.js("JSON.stringify(_on)"))
    got = await tab.js("midiRead(midiWrite(mineNotes(), 120, 'x').buffer).groups.reduce((a, g) => a + g.notes.length, 0)")
    check("4d: a MIDI file leaves out muted notes (and slides)", got == 1, f"{got} notes")
    await clear()

    # Ghosts: in their channel's colour; a double right-click on one goes to its channel.
    await put((0, 192, 64, 100, 0), ch=6)
    px = await pixel(await X(96), await Y(64))
    check("4d: a ghost note is tinted with its channel's colour", max(px) - min(px) > 15, str(px))
    x, y = await X(96), await Y(64)
    await mouse(tab, "mousePressed", x, y, "right")
    await mouse(tab, "mouseReleased", x, y, "right")
    check("4d: one right click on a ghost stays on the channel", await tab.js("CH === 7 && patterns[15].notes.has('6,64,0')"))
    await mouse(tab, "mousePressed", x, y, "right")
    await mouse(tab, "mouseReleased", x, y, "right")
    check("4d: a double right-click on a ghost goes to its channel", await tab.js("CH === 6"))
    await tab.js("selectChannel(7)")
    await clear()

    # Scale: C major shades C#; with Lock a click on C# puts the note on C, a drag to F# lands on F, paint stays on the scale.
    await tab.js("$('scaleRoot').value = 0; $('scaleRoot').onchange(); $('scale').value = 1; $('scale').onchange()")
    a, b = await pixel(await X(300), await Y(61)), await pixel(await X(300), await Y(62))
    check("4d: rows outside the scale are shaded darker", sum(a) + 15 < sum(b), f"C# {a}, D {b}")
    check("4d: Lock is off until picked", await tab.js("!scaleLock && !$('scaleLock').disabled"))
    await click(tab, await X(10), await Y(61))
    check("4d: without Lock a click on C# places C#", await notes() == "[[0,24,61,0]]")
    await clear()
    await tab.js("$('scaleLock').click()")
    await click(tab, await X(10), await Y(61))
    check("4d: with Lock a click on C# places C", await notes() == "[[0,24,60,0]]", await notes())
    await drag(tab, await X(10), await Y(60), await X(10), await Y(66))
    check("4d: with Lock a note dragged to F# lands on F", await notes() == "[[0,24,65,0]]", await notes())
    await clear()
    await tab.js("setTool('paint')")
    await drag(tab, await X(5), await Y(63), await X(5 + 24 * 2), await Y(63), steps=6)
    got = await notes()
    check("4d: with Lock painting along D# paints D", got == "[[0,24,62,0],[24,24,62,0],[48,24,62,0]]", got)
    await clear()
    await tab.js("$('chord').value = 1; $('chord').onchange(); $('scaleRoot').value = 9; $('scaleRoot').onchange(); $('scale').value = 2; $('scale').onchange()")
    await click(tab, await X(10), await Y(60))
    got = await notes()
    check("4d: with A minor locked a Major chord on C becomes C E G", got == "[[0,24,60,0],[0,24,64,0],[0,24,67,0]]", got)
    await click(tab, await X(110), await Y(62))
    got = await tab.js("JSON.stringify(mineNotes().filter(n => n.start >= 96).map(n => n.key).sort())")
    check("4d: ... and on D it becomes D F A (in the scale)", got == "[62,65,69]", got)
    await tab.js("$('chord').value = 0; $('chord').onchange()")
    await clear()
    await tab.js(f"{{ const [r, s, l] = {old_scale}; $('scaleRoot').value = r; $('scale').value = s; scaleRoot = +r; scale = SCALES[+s][1]; scaleLock = l; showScale(); }}")

    # Note names on notes wide enough; brightness from velocity.
    await put((0, 96, 60, 127, 0), (192, 6, 62, 127, 0), (96, 96, 64, 20, 0))
    names = await tab.js("{ const t = []; const f = ctx.fillText; ctx.fillText = function (s, ...a) { t.push(s); return f.call(this, s, ...a); }; "
                         "paint(); ctx.fillText = f; JSON.stringify(t.filter(s => ['C4', 'D4', 'E4'].includes(s))) }")
    names = json.loads(names)   # C4 is also on the key strip
    check("4d: wide notes show their name, a narrow one not", names.count("C4") == 2 and "E4" in names and "D4" not in names, str(names))
    hi, lo = await pixel(await X(80), await Y(60) + 3), await pixel(await X(176), await Y(64) + 3)
    check("4d: a loud note is brighter than a quiet one", sum(hi) > sum(lo) + 60, f"vel 127 {hi}, vel 20 {lo}")
    await clear()

    await tab.js("history[15].undo.length = history[15].redo.length = 0; setTool('draw'); newLen = 24; newVel = 100; "
                 f"snap = {old_snap}; showUndo(); rollDraw(); selectChannel(0); {{ const ps = document.getElementById('patSel'); ps.value = {old_pat}; ps.onchange(); }}")
    await asyncio.sleep(1)                                  # let the clean-up reach the board before the page closes
