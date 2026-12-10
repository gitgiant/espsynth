"""page_check.py's checks for phase 4c (editing the roll): Shift + drag on a note copies it, Shift + drag on
empty space and the Paint tool (B) paint a note per grid step, the Slice tool (C) cuts notes along a line
and with a click, new notes take the last touched note's length and velocity, double-click opens a
note's properties box (typed, Enter applies, one undo step), the chord stamp, Humanize. In pattern 16 on
channel 8, silent; everything is put back at the end."""
import asyncio
import json

from pc_roll4b import mouse, drag

SHIFT, ALT = 8, 1


async def press_key(tab, key, code, vk):
    for kind in ("rawKeyDown", "keyUp"):
        await tab.call("Input.dispatchKeyEvent", type=kind, key=key, code=code, windowsVirtualKeyCode=vk)


async def click(tab, x, y, count=1):
    for kind in ("mousePressed", "mouseReleased"):
        await tab.call("Input.dispatchMouseEvent", type=kind, x=x, y=y, button="left", buttons=0 if kind == "mouseReleased" else 1,
                       clickCount=count)


async def editing4c(tab, check):
    old_pat = await tab.js("PAT")
    await tab.js("send(Uint8Array.of(7, 1)); document.getElementById('tabRoll').click(); selectChannel(7); "
                 "{ const ps = document.getElementById('patSel'); ps.value = 15; ps.onchange(); }")
    await asyncio.sleep(1.5)
    ok = await tab.js("PAT === 15 && !play.on")
    check("4c: stopped, on pattern 16", ok)
    if not ok:
        return
    old_len = await tab.js("patterns[15].len / BAR")
    old_snap = await tab.js("snap")
    await tab.js("send(Uint8Array.of(MSG.SEQ_LENGTH, 15, 2)); patterns[15].len = 2 * BAR; showBars(); "
                 "edit(mineNotes().map(n => ({add: 0, n})), false); history[15].undo.length = history[15].redo.length = 0; showUndo(); "
                 "snap = 24; newLen = 24; newVel = 100; setTool('draw'); "
                 "view.ppt = (W - KEYS_W) / (2 * BAR); view.x = 0; view.rowH = 14; view.top = 72; rollDraw()")
    await asyncio.sleep(0.3)
    r = json.loads(await tab.js("JSON.stringify(canvas.getBoundingClientRect())"))

    async def X(t):
        return await tab.js(f"{r['left']} + tickX({t})")

    async def Y(k):
        return await tab.js(f"{r['top']} + keyY({k}) + view.rowH / 2")

    async def notes():
        return await tab.js("JSON.stringify(mineNotes().map(n => [n.start, n.len, n.key, n.vel]).sort((a, b) => a[0] - b[0] || a[2] - b[2]))")

    def put(*ns):   # [start, len, key, vel]
        return tab.js("edit([" + ",".join(f"{{add: 1, n: {{start: {s}, len: {l}, ch: 7, key: {k}, vel: {v}, flags: 0, pan: 0, fine: 0}}}}"
                                          for s, l, k, v in ns) + "], false)")

    async def clear():
        await tab.js("edit(mineNotes().map(n => ({add: 0, n})), false); history[15].undo.length = 0; selected.clear(); newLen = 24; newVel = 100; showUndo(); rollDraw()")

    # Shift + drag on a note: a copy where it is dropped, the original stays; one undo step.
    await put((0, 48, 60, 90))
    await drag(tab, await X(10), await Y(60), await X(10 + 96), await Y(62), mods=SHIFT)
    got = await notes()
    check("4c: Shift + drag on a note copies it, the original stays", got == "[[0,48,60,90],[96,48,62,90]]", got)
    check("4c: the copy is one undo step, and selected", await tab.js("history[15].undo.length === 1 && selected.size === 1 && selected.has('7,62,96')"))
    await tab.js("undo(true)")
    check("4c: undo takes the copy away", await notes() == "[[0,48,60,90]]")
    await clear()

    # Shift + drag on empty space paints a note on each grid step, at the key under the pointer.
    await drag(tab, await X(5), await Y(64), await X(5 + 24 * 3), await Y(64), mods=SHIFT, steps=12)
    got = await notes()
    check("4c: Shift + drag on empty space paints one note per grid step", got == "[[0,24,64,100],[24,24,64,100],[48,24,64,100],[72,24,64,100]]", got)
    check("4c: the paint is one undo step", await tab.js("history[15].undo.length === 1"))
    await clear()

    # B: the Paint tool; a drag that rises paints rising keys. B again: back to Draw.
    await press_key(tab, "b", "KeyB", 66)
    check("4c: B picks the Paint tool", await tab.js("tool === 'paint'"))
    await drag(tab, await X(5), await Y(60), await X(5 + 24 * 2), await Y(62), steps=2)
    got = await notes()
    check("4c: the Paint tool paints, following the key", got == "[[0,24,60,100],[24,24,61,100],[48,24,62,100]]", got)
    await press_key(tab, "b", "KeyB", 66)
    check("4c: B again goes back to Draw", await tab.js("tool === 'draw'"))
    await clear()

    # Slice (C): a line down across two notes cuts both at the grid line nearest to where it crosses.
    await put((0, 192, 60, 100), (0, 192, 62, 100))
    await press_key(tab, "c", "KeyC", 67)
    check("4c: C picks the Slice tool", await tab.js("tool === 'slice'"))
    await drag(tab, await X(98), await Y(64), await X(98), await Y(58))
    got = await notes()
    check("4c: a slice line cuts the notes it crosses (snapped)", got == "[[0,96,60,100],[0,96,62,100],[96,96,60,100],[96,96,62,100]]", got)
    await click(tab, await X(140), await Y(60))
    got = await notes()
    check("4c: a click with the Slice tool cuts the note under it", "[96,48,60,100]" in got and "[144,48,60,100]" in got, got)
    check("4c: each slice is one undo step", await tab.js("history[15].undo.length === 2"))
    await press_key(tab, "c", "KeyC", 67)
    await clear()

    # New notes take the length and velocity of the last note touched.
    await put((0, 72, 60, 70))
    await click(tab, await X(10), await Y(60))
    await click(tab, await X(200), await Y(65))
    got = await notes()
    check("4c: a new note takes the last touched note's length and velocity", got == "[[0,72,60,70],[192,72,65,70]]", got)
    await clear()

    # Double-click: the properties box; typed values, Enter applies as one undo step.
    await tab.js("newLen = 24; newVel = 100")
    await put((96, 48, 60, 100))
    await click(tab, await X(110), await Y(60))
    await click(tab, await X(110), await Y(60), count=2)
    shown = await tab.js("!document.getElementById('noteBox').hidden && [nbStart.value, nbLen.value, nbKey.value, nbVel.value].join()")
    check("4c: double-click a note opens its properties", shown == "1:5:0,0:2:0,C4,100", str(shown))
    await tab.js("nbStart.value = '2:1:12'; nbLen.value = '0:4'; nbKey.value = 'F#4'; nbVel.value = 64; nbPan.value = -30; nbFine.value = 12; nbStart.focus()")
    await press_key(tab, "Enter", "Enter", 13)
    got = await tab.js("JSON.stringify(mineNotes().map(n => [n.start, n.len, n.key, n.vel, n.pan, n.fine]))")
    check("4c: Enter applies the typed values", got == "[[396,96,66,64,-30,12]]", got)
    check("4c: and closes the box, one undo step", await tab.js("document.getElementById('noteBox').hidden && history[15].undo.length === 1"))
    await tab.js("openNoteBox(mineNotes()[0]); nbKey.value = 'H9'")
    await tab.js("nbOk.click()")
    check("4c: a bad value is refused and named", await tab.js("!noteBox.hidden && nbErr.textContent === 'Key?'"))
    await press_key(tab, "Escape", "Escape", 27)
    check("4c: Escape closes the box", await tab.js("noteBox.hidden"))
    await tab.js("undo(true)")
    check("4c: undo puts the note back", await notes() == "[[96,48,60,100]]")
    await clear()

    # The chord stamp: a click places the chord, the clicked key as its root.
    await tab.js("$('chord').value = 2; $('chord').onchange(); newLen = 96")
    await click(tab, await X(10), await Y(60))
    got = await notes()
    check("4c: with Chord Minor a click places C, Eb, G", got == "[[0,96,60,100],[0,96,63,100],[0,96,67,100]]", got)
    await tab.js("$('chord').value = 0; $('chord').onchange()")
    await clear()

    # Humanize: starts within its ticks, velocities within its amount; one undo step.
    await tab.js("edit(Array.from({length: 16}, (_, i) => ({add: 1, n: {start: i * 24, len: 12, ch: 7, key: 60 + i % 5, vel: 100, flags: 0, pan: 0, fine: 0}})), false)")
    await tab.js("toolName = 'Humanize'; showTool(); runTool()")
    bad = await tab.js("mineNotes().filter(n => Math.abs(n.start - Math.round(n.start / 24) * 24) > 3 || Math.abs(n.vel - 100) > 10).length")
    moved = await tab.js("mineNotes().filter(n => n.start % 24 || n.vel !== 100).length")
    check("4c: Humanize moves starts up to 3 ticks and velocity up to 10", bad == 0 and moved > 4, f"{bad} out of range, {moved} changed")
    check("4c: Humanize sits next to Quantize in the Tools panel", await tab.js("[...$('toolPick').children].slice(0, 2).map(b => b.textContent).join()") == "Quantize,Humanize")
    await tab.js("toolName = 'Quantize'; showTool()")

    await clear()
    await tab.js("history[15].undo.length = history[15].redo.length = 0; setTool('draw'); newLen = 24; newVel = 100; "
                 f"snap = {old_snap}; send(Uint8Array.of(MSG.SEQ_LENGTH, 15, {old_len})); patterns[15].len = {old_len} * BAR; "
                 f"showBars(); rollDraw(); selectChannel(0); {{ const ps = document.getElementById('patSel'); ps.value = {old_pat}; ps.onchange(); }}")
    await asyncio.sleep(1)                                  # let the clean-up reach the board before the page closes
