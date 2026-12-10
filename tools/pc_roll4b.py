"""page_check.py's checks for phase 4b (hearing and moving around the roll): a loop region dragged on the
ruler (the board loops it; right click clears it), a click on the ruler moves the play marker, Alt +
right-drag scrubs (the notes passed are sent, the marker follows), middle-drag on the keys zooms
vertically round the key, Alt + wheel on a note changes its velocity in one undo step. In pattern 16
on channel 8, silent; everything is put back at the end."""
import asyncio
import json


async def mouse(tab, kind, x, y, button="left", mods=0, buttons=None):
    held = {"left": 1, "right": 2, "middle": 4}[button]
    await tab.call("Input.dispatchMouseEvent", type=kind, x=x, y=y, button=button, modifiers=mods,
                   buttons=0 if kind == "mouseReleased" else held if buttons is None else buttons,
                   clickCount=1 if kind != "mouseMoved" else 0)


async def drag(tab, x0, y0, x1, y1, button="left", mods=0, steps=8):
    await mouse(tab, "mousePressed", x0, y0, button, mods)
    for i in range(1, steps + 1):
        await mouse(tab, "mouseMoved", x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, button, mods)
        await asyncio.sleep(0.02)
    await mouse(tab, "mouseReleased", x1, y1, button, mods)


async def navigation(tab, check):
    old_pat = await tab.js("PAT")
    await tab.js("send(Uint8Array.of(7, 1)); document.getElementById('tabRoll').click(); selectChannel(7); "
                 "{ const ps = document.getElementById('patSel'); ps.value = 15; ps.onchange(); } "
                 "history[15].undo.length = history[15].redo.length = 0; showUndo()")
    await asyncio.sleep(1.5)
    ok = await tab.js("PAT === 15 && play.pattern === 15 && !songMode && !play.on")
    check("4b: stopped, in Pattern mode, on pattern 16", ok)
    if not ok:
        return
    old_len = await tab.js("patterns[15].len / BAR")
    old_snap = await tab.js("snap")
    await tab.js("send(Uint8Array.of(MSG.SEQ_LENGTH, 15, 2)); patterns[15].len = 2 * BAR; showBars(); snap = 96; "
                 "view.ppt = (W - KEYS_W) / (2 * BAR); view.x = 0; view.rowH = 14; rollDraw()")
    await asyncio.sleep(0.3)
    r = json.loads(await tab.js("JSON.stringify(canvas.getBoundingClientRect())"))
    X = lambda t: tab.js(f"{r['left']} + tickX({t})")
    ruler_y = r["top"] + 10

    # The ruler: drag sets the loop region on the board.
    await drag(tab, await X(110), ruler_y, await X(280), ruler_y)
    await asyncio.sleep(1.3)                                # the board's playhead says what it holds
    loop = await tab.js("JSON.stringify(play.loop)")
    check("4b: dragging on the ruler sets a loop region, snapped (the board holds it)", loop == '{"pat":15,"from":96,"to":288}', loop)
    await tab.js("transport(1, 15, 0)")
    await tab.wait("play.on", 3)
    await asyncio.sleep(60 / await tab.js("bpm()") * 3.5)  # past the region's end
    ticks = []
    for _ in range(15):
        await asyncio.sleep(0.1)
        ticks.append(await tab.js("Math.round(playTick())"))
    await tab.js("transport(0)")
    check("4b: play loops the region once it gets there", all(96 <= t < 288 for t in ticks), str(ticks))
    await tab.wait("!play.on", 3)
    await mouse(tab, "mousePressed", await X(150), ruler_y, "right")
    await mouse(tab, "mouseReleased", await X(150), ruler_y, "right")
    await asyncio.sleep(1.3)
    check("4b: right click on the ruler clears the region", await tab.js("play.loop === null"))
    await mouse(tab, "mousePressed", await X(500), ruler_y)
    await mouse(tab, "mouseReleased", await X(500), ruler_y)
    check("4b: a click on the ruler moves the play marker (to the beat)", await tab.js("startTick === 480"), str(await tab.js("startTick")))

    # Scrub: Alt + right-drag over a note sends it; the marker follows.
    await tab.js("edit([{add: 1, n: {start: 200, len: 48, ch: 7, key: 60, vel: 100, flags: 0, pan: 0, fine: 0}}]); view.top = 72; rollDraw(); "
                 "window.__notes = []; if (!window.__send) { window.__send = send; "
                 "send = b => { const u = new Uint8Array(b.buffer || b); if (u[0] === MSG.NOTE_ON) __notes.push(u[1] * 128 + u[2]); return __send(b); }; }")
    await asyncio.sleep(0.1)
    ny = await tab.js(f"{r['top']} + keyY(60) + view.rowH / 2")
    await drag(tab, await X(20), ny - 40, await X(400), ny - 40, "right", mods=1)
    sent = await tab.js("JSON.stringify(__notes)")
    check("4b: Alt + right-drag scrubs: the note passed plays", sent == str([7 * 128 + 60]), sent)
    check("4b: and the play marker follows", await tab.js("startTick === 384"), str(await tab.js("startTick")))
    check("4b: scrubbing deletes nothing", await tab.js("patterns[15].notes.has('7,60,200')"))

    # Vertical zoom round the key pressed.
    ky = ny
    before = await tab.js(f"[view.rowH, yKey({ky} - {r['top']})]")
    await drag(tab, r["left"] + 20, ky, r["left"] + 20, ky - 60, "middle")
    after = await tab.js(f"[view.rowH, yKey({ky} - {r['top']})]")
    check("4b: middle-drag up on the keys zooms in, round the key pressed", after[0] > before[0] and after[1] == before[1], f"{before} -> {after}")
    await drag(tab, r["left"] + 20, ky, r["left"] + 20, ky + 60, "middle")
    await tab.js("view.top = 72; view.rowH = 14; rollDraw()")
    await asyncio.sleep(0.1)

    # Alt + wheel away from a note: vertical zoom round the key under the pointer.
    zy = await tab.js(f"{r['top']} + keyY(66) + view.rowH / 2")
    before = await tab.js(f"[view.rowH, yKey({zy} - {r['top']})]")
    await tab.call("Input.dispatchMouseEvent", type="mouseWheel", x=await X(600), y=zy, deltaX=0, deltaY=-100, modifiers=1)
    await asyncio.sleep(0.1)
    after = await tab.js(f"[view.rowH, yKey({zy} - {r['top']})]")
    check("4b: Alt + wheel away from a note zooms vertically, round the key under the pointer", after[0] > before[0] and after[1] == before[1], f"{before} -> {after}")
    await tab.js("view.top = 72; view.rowH = 14; rollDraw()")
    await asyncio.sleep(0.1)

    # Alt + wheel on the note: velocity, one undo step.
    undos = await tab.js("history[15].undo.length")
    nx, ny = await X(220), await tab.js(f"{r['top']} + keyY(60) + view.rowH / 2")
    for _ in range(3):
        await tab.call("Input.dispatchMouseEvent", type="mouseWheel", x=nx, y=ny, deltaX=0, deltaY=-100, modifiers=1)
        await asyncio.sleep(0.05)
    vel = await tab.js("patterns[15].notes.get('7,60,200').vel")
    check("4b: Alt + wheel up on a note raises its velocity", vel == 109, str(vel))
    await asyncio.sleep(0.9)
    check("4b: the turns are one undo step", await tab.js(f"history[15].undo.length === {undos} + 1"))
    await tab.js("undo(true)")
    check("4b: undo puts the velocity back", await tab.js("patterns[15].notes.get('7,60,200').vel === 100"))

    await tab.js("edit([{add: 0, n: patterns[15].notes.get('7,60,200')}]); if (window.__send) { send = __send; delete window.__send; } "
                 f"startTick = pasteAt = 0; snap = {old_snap}; send(Uint8Array.of(MSG.SEQ_LENGTH, 15, {old_len})); patterns[15].len = {old_len} * BAR; "
                 f"showBars(); rollDraw(); selectChannel(0); {{ const ps = document.getElementById('patSel'); ps.value = {old_pat}; ps.onchange(); }}")
