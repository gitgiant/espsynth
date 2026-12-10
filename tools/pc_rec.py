"""page_check.py's recording checks (phase 4a): the Rec button and R key, a count-in, notes played on
the computer keyboard going into pattern 16 on channel 8, one undo step per pass. Silent; pattern 16
gets its length back and the recorded notes are undone at the end."""
import asyncio


async def key_down(tab, k):
    await tab.call("Input.dispatchKeyEvent", type="rawKeyDown", key=k, code="Key" + k.upper(), windowsVirtualKeyCode=ord(k.upper()))


async def key_up(tab, k):
    await tab.call("Input.dispatchKeyEvent", type="keyUp", key=k, code="Key" + k.upper(), windowsVirtualKeyCode=ord(k.upper()))


async def tap(tab, k, hold=0.15):
    await key_down(tab, k)
    await asyncio.sleep(hold)
    await key_up(tab, k)


async def recording(tab, check):
    # Pattern 16 picked as a user does (the selector tells the board; showPattern alone would not, and the
    # page would follow the board back to the pattern it plays, which may be the user's).
    old_pat = await tab.js("PAT")
    await tab.js("send(Uint8Array.of(7, 1)); document.getElementById('tabRoll').click(); selectChannel(7); "
                 "{ const ps = document.getElementById('patSel'); ps.value = 15; ps.onchange(); } "
                 "history[15].undo.length = history[15].redo.length = 0; showUndo()")
    await asyncio.sleep(1.5)                                # a playhead or two from the board
    ok = await tab.js("PAT === 15 && play.pattern === 15 && !songMode && !play.on")
    check("rec: stopped, in Pattern mode, on pattern 16 (else nothing is recorded)", ok,
          await tab.js("JSON.stringify([PAT, play.pattern, songMode, play.on])"))
    if not ok:
        return
    old_len = await tab.js("patterns[15].len / BAR")
    mine = "JSON.stringify([...patterns[15].notes.values()].filter(n => n.ch === 7).map(n => n.key).sort())"
    before = await tab.js(mine)
    await tab.js("send(Uint8Array.of(MSG.SEQ_LENGTH, 15, 1)); patterns[15].len = BAR; showBars(); rollDraw()")
    bar_s = await tab.js("4 * 60 / bpm()")
    await tab.wait("clock.offset !== null", 5)
    await tap(tab, "r")
    check("rec: R turns Record on (the button lights)", await tab.wait("play.rec & 1 && document.getElementById('rec').classList.contains('sel')", 3))
    await tab.js("document.activeElement?.blur()")
    await tab.call("Input.dispatchKeyEvent", type="rawKeyDown", key=" ", code="Space", windowsVirtualKeyCode=32)
    await tab.call("Input.dispatchKeyEvent", type="keyUp", key=" ", code="Space", windowsVirtualKeyCode=32)
    check("rec: Space plays, counting in first (the button blinks)", await tab.wait("play.rec & 2 && document.getElementById('rec').classList.contains('count')", 3))
    check("rec: then it records", await tab.wait("(play.rec & 4) && !(play.rec & 2)", bar_s + 3))
    base = await tab.js("12 * (octave + 1)")
    await asyncio.sleep(0.2)
    await tap(tab, "a")                                     # pass 1: C
    await asyncio.sleep(bar_s)
    await tap(tab, "d")                                     # pass 2: E
    await asyncio.sleep(0.5)
    await tab.js("transportToggle()")
    await tab.js("document.getElementById('rec').click()")
    check("rec: the Rec button turns it off", await tab.wait("!(play.rec & 1) && !document.getElementById('rec').classList.contains('sel')", 3))
    got = await tab.js(mine)
    want = sorted(eval(before) + [base, base + 4])
    check("rec: both notes are in the roll", got == str(want).replace(" ", ""), got)
    steps = await tab.js("history[15].undo.map(s => s.rec).join()")
    check("rec: two passes, two undo steps", len(steps.split(",")) == 2 and steps.split(",")[0] != steps.split(",")[1], steps)
    await tab.js("undo(true)")
    got = await tab.js(mine)
    check("rec: undo takes back the second pass only", got == str(sorted(eval(before) + [base])).replace(" ", ""), got)
    await tab.js("undo(true)")
    got = await tab.js(mine)
    check("rec: and again the first", got == before, got)
    await tab.js(f"send(Uint8Array.of(MSG.SEQ_LENGTH, 15, {old_len})); patterns[15].len = {old_len} * BAR; showBars(); rollDraw(); selectChannel(0); "
                 f"{{ const ps = document.getElementById('patSel'); ps.value = {old_pat}; ps.onchange(); }}")
