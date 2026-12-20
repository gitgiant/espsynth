"""page_check.py's checks of the Synth tab's number pad row (web/k0.js, k0.cpp): with a K0 Max in
the board's USB port, the layout, the chord, the chord quality, a chord modifier and latch are
changed from the page and put back (nothing is saved on the numpad, and no note is played); with none, the row says so.
Saves tools/out/page_numpad_*.png."""
import asyncio

PICK = "(n, v) => { const s = k0Selects[n]; s.value = v; s.dispatchEvent(new Event('change')); }"


async def numpad(tab, check, size="wide"):
    await tab.js("document.getElementById('tabSynth').click()")
    await tab.js("[...document.querySelectorAll('#pageTabs button')].find(b => b.textContent === 'Patch').click()")
    await tab.wait("ws && ws.readyState === 1 && !outdated")
    await asyncio.sleep(1)
    names = await tab.js("Object.keys(k0Selects).join()")
    names += " / " + await tab.js("Object.keys(k0Buttons).join()")
    check("the number pad rows have their settings, All notes off and Save",
          names == "profile,layout,root,scale,octave,channel,keys,chord,quality / latch,seventh,ninth,eleventh,thirteenth,sub,bass"
          and await tab.js("!!document.getElementById('k0Save') && !!document.getElementById('k0Panic')"), names)
    if await tab.js("document.getElementById('k0Box').hidden"):
        text = await tab.js("document.getElementById('k0Status').textContent")
        check("no numpad: the row says so", text.startswith("Not plugged in"), text)
        print("      (no numpad is plugged in: its settings were not tried)")
        await tab.shot("numpad_" + size)
        return
    read = ("Object.entries(k0Selects).map(([n, s]) => s.selectedOptions[0] ? s.selectedOptions[0].textContent : '?')"
            ".concat(Object.entries(k0Buttons).filter(([n, b]) => b.classList.contains('sel')).map(([n]) => n)).join(' | ')")
    was = await tab.js(read)
    check("a numpad is plugged in: every setting shows a choice", "?" not in was, was)
    layout, chord = await tab.js("+k0Selects.layout.value"), await tab.js("+k0Selects.chord.value")
    # The pick is sent, and the row then shows what the numpad says: wait for its word.
    quality = await tab.js("+k0Selects.quality.value")
    check("the profile list has the profiles' names", await tab.js("[...k0Selects.profile.options].filter(o => o.textContent.includes(': ')).length") == 8,
          await tab.js("[...k0Selects.profile.options].map(o => o.textContent).join(', ')"))
    note = await tab.js("document.getElementById('k0ChordNote').textContent")
    check("the Chords row says when the layout is not Chord", (note == "") == (layout == 3), note)
    for name, value, back in (("layout", 0 if layout == 3 else 3, layout), ("chord", 0 if chord == 13 else 13, chord),
                              ("quality", 0 if quality == 4 else 4, quality)):
        await tab.js(f"({PICK})('{name}', {value})")
        await tab.js(f"k0Selects.{name}.value = {back}")   # so that only the numpad's answer can show the new one
        await asyncio.sleep(1)
        now = await tab.js(f"+k0Selects.{name}.value")
        check(f"{name} picked on the page: the numpad says it took it", now == value, await tab.js(read))
    # The switches: a click turns one on, the numpad says so, a click turns it off.
    for name in ("seventh", "latch"):
        on = await tab.js(f"k0Buttons.{name}.classList.contains('sel')")
        await tab.js(f"k0Buttons.{name}.click()")
        await asyncio.sleep(1)
        check(f"{name} clicked: the numpad says it is {'off' if on else 'on'}", await tab.js(f"k0Buttons.{name}.classList.contains('sel')") != on, await tab.js(read))
        if name == "seventh":
            await tab.shot("numpad_" + size)
        await tab.js(f"k0Buttons.{name}.click()")
        await asyncio.sleep(1)
    for name, back in (("quality", quality), ("chord", chord), ("layout", layout)):
        await tab.js(f"({PICK})('{name}', {back})")
        await tab.js(f"k0Selects.{name}.value = -1")
        await asyncio.sleep(1)
    check("put back as it was", await tab.js(read) == was, await tab.js(read))
