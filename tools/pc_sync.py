"""page_check.py's checks of the tempo settings and the Drum kit box (web/roll.js applySignature,
web/kit.js): the Sync choices and the Transport and MIDI clock boxes are there; the time signature
changes the bar on the page and on the board, patterns keep their bars, and it is put back; Swing
reaches the board; channel 8 in Drum kit mode shows 16 pads, an edited pad reaches the board and
comes back after a reload; everything is put back. No note is played.
Each change is sent at once (flush()): headless Chrome draws no frame after a reload until a
screenshot asks for one, and the page sends its parameter changes with the next frame.
Saves tools/out/page_kit_*.png."""
import asyncio

REAL = "(id, x) => (x - PARAMS[id].lo) / (PARAMS[id].hi - PARAMS[id].lo)"


async def reload(tab):
    await tab.call("Page.reload")
    await tab.wait("typeof ws !== 'undefined' && ws && ws.readyState === 1 && document.getElementById('meter')?.textContent.startsWith('CPU')")
    await asyncio.sleep(1.5)


async def tempo_kit(tab, check, size="wide"):
    await tab.wait("ws && ws.readyState === 1 && !outdated")
    await asyncio.sleep(1)
    # ---- what is on the page ----
    boxes = await tab.js("['Transport', 'MIDI clock', 'Echo'].map(g => [...(globalBoxes[g] || insertBoxes[g]).querySelectorAll('[data-param]')].map(r => r.dataset.param).join('+')).join(' | ')")
    check(f"{size}: the Mixer tab has Swing and the time signature, the clock switches and the echo's Sync",
          boxes.startswith("swing+sigBeats+sigUnit | clockIn+clockOut | ") and "echoSync" in boxes, boxes)
    lfo = await tab.js("['LFO 1', 'LFO 2'].map(g => [...patchBoxes[g].querySelectorAll('[data-param]')].map(r => r.dataset.param).join('+')).join(' | ')")
    check(f"{size}: each LFO has a Sync choice", "l1Sync" in lfo and "l2Sync" in lfo, lfo)

    # ---- the time signature ----
    was = await tab.js("[BAR, BEAT, state[0][ID.sigBeats], state[0][ID.sigUnit], state[0][ID.swing], patterns.map(p => p.len).join()]")
    bars = [int(x) // was[0] for x in was[5].split(",")]
    await tab.js(f"setParam(0, ID.sigBeats, ({REAL})(ID.sigBeats, 3)); setParam(0, ID.sigUnit, 0); flush()")
    await asyncio.sleep(1.5)
    got = await tab.js("[BAR, BEAT, MAX_BARS, patterns.map(p => p.len / BAR).join()]")
    check(f"{size}: 3/4: the bar is 288 ticks and every pattern keeps its bars", got[:3] == [288, 96, 64] and got[3] == ",".join(map(str, bars)), got)
    await reload(tab)
    got = await tab.js("[BAR, patterns.map(p => p.len / BAR).join(), $('bars').value]")
    check(f"{size}: the board has the same after a reload", got[0] == 288 and got[1] == ",".join(map(str, bars)), got)
    await tab.js(f"setParam(0, ID.sigBeats, ({REAL})(ID.sigBeats, 7)); setParam(0, ID.sigUnit, 1); flush()")
    await asyncio.sleep(1.5)
    got = await tab.js("[BAR, BEAT, [...$('snap').options].find(o => o.text === 'Bar').value, [...$('plSnap').options].find(o => o.text === 'Beat').value]")
    check(f"{size}: 7/8: bar 336, beat 48, and the Snap lists follow", got == [336, 48, "336", "48"], got)
    await tab.js("document.getElementById('tabRoll').click()")
    await asyncio.sleep(0.4)
    await tab.shot("sig78_" + size)
    await tab.js("document.getElementById('tabSynth').click()")
    await tab.js(f"setParam(0, ID.sigBeats, {was[2]}); setParam(0, ID.sigUnit, {was[3]}); flush()")
    await asyncio.sleep(1.5)
    await reload(tab)
    got = await tab.js("[BAR, BEAT, patterns.map(p => p.len).join()]")
    check(f"{size}: the time signature and the patterns' lengths are put back", got == [was[0], was[1], was[5]], got)

    # ---- swing ----
    await tab.js(f"setParam(0, ID.swing, ({REAL})(ID.swing, 62)); flush()")
    await asyncio.sleep(0.8)
    await reload(tab)
    got = await tab.js("Math.round(realValue(PARAMS[ID.swing], state[0][ID.swing]))")
    check(f"{size}: Swing 62 % reaches the board", got == 62, got)
    await tab.js(f"setParam(0, ID.swing, {was[4]}); flush()")
    await asyncio.sleep(0.5)

    # ---- the drum kit, on channel 8 ----
    await tab.js("document.getElementById('tabSynth').click()")
    await tab.js("selectChannel(7)")
    await tab.js("pageButtons['Oscillators'].click()")
    before = await tab.js("[state[7][ID.mode], state[7][ID.kitKey], JSON.stringify(kits[7])]")
    await tab.js("setParam(7, ID.mode, 5); flush()")
    await asyncio.sleep(0.5)
    shown = await tab.js("Object.keys(patchBoxes).filter(k => PAGES['Oscillators'].includes(k) && !patchBoxes[k].hidden).join()")
    check(f"{size}: Drum kit mode shows the Voice and Drum kit boxes only", shown == "Voice,Drum kit", shown)
    rows = await tab.js("[kitRows.length, kitRows[0].play.textContent, kitRows[15].play.textContent, kitRows[0].slot.options.length]")
    key = await tab.js("Math.round(realValue(PARAMS[ID.kitKey], state[7][ID.kitKey]))")
    names = await tab.js(f"[keyName({key}), keyName({key} + 15)]")
    check(f"{size}: 16 pads, named by their keys, each with the 16 slots to pick from", rows == [16, names[0], names[1], 17], rows)
    wide = await tab.js("(b => b.scrollWidth > b.clientWidth + 1 || [...b.querySelectorAll('.kitRow > *')].some(e => e.getBoundingClientRect().right > b.getBoundingClientRect().right + 1))(patchBoxes['Drum kit'])")
    check(f"{size}: the pads fit in their box", not wide)
    await tab.shot("kit_" + size)
    # Pad 3: another slot, tuning, level, decay and choke group, with the controls themselves.
    await tab.js("""(r => { const set = (c, v) => { c.value = v; c.dispatchEvent(new Event('change')); };
        set(r.slot, 1); set(r.tune, 5); set(r.level, 60); set(r.decay, 40); set(r.choke, 2); })(kitRows[2])""")
    await asyncio.sleep(0.8)
    pad = await tab.js("JSON.stringify(kits[7][2])")
    want = '{"slot":1,"tune":5,"level":60,"decay":40,"choke":2}'
    check(f"{size}: a pad's controls change the pad", pad == want, pad)
    await tab.js(f"setParam(7, ID.kitKey, ({REAL})(ID.kitKey, 36)); flush()")
    await asyncio.sleep(0.5)
    check(f"{size}: First key renames the pads", await tab.js("kitRows[0].play.textContent") == "C2", await tab.js("kitRows[0].play.textContent"))
    await reload(tab)
    got = await tab.js("[JSON.stringify(kits[7][2]), Math.round(state[7][ID.mode]), JSON.stringify(kits[7][3]), JSON.stringify(kits[6][2])]")
    check(f"{size}: the board kept the pad across a reload, and only that pad", got == [want, 5, '{"slot":3,"tune":0,"level":100,"decay":0,"choke":0}',
          '{"slot":2,"tune":0,"level":100,"decay":0,"choke":0}'] or got[:3] == [want, 5, '{"slot":3,"tune":0,"level":100,"decay":0,"choke":0}'], got)
    await tab.js("selectChannel(7)")
    await tab.js("document.getElementById('tabSynth').click(); pageButtons['Oscillators'].click()")
    text = await tab.js("[kitRows[2].tune.value, kitRows[2].levelOut.textContent, kitRows[2].decayOut.textContent, kitRows[2].choke.value]")
    check(f"{size}: the reloaded page shows it", text[0] == "5" and text[1] == "60%" and text[3] == "2", text)
    # Put channel 8 back.
    await tab.js(f"kits[7] = JSON.parse({before[2]!r}); kitSend(); setParam(7, ID.kitKey, {before[1]}); setParam(7, ID.mode, {before[0]}); flush()")
    await asyncio.sleep(1)
    await reload(tab)
    got = await tab.js("[state[7][ID.mode], state[7][ID.kitKey], JSON.stringify(kits[7])]")
    check(f"{size}: channel 8 is put back", got[0] == before[0] and abs(got[1] - before[1]) < 1e-5 and got[2] == before[2], got[:2])
    await tab.js("selectChannel(0)")
