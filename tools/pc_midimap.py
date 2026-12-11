"""page_check.py's MIDI learn checks (web/midimap.js): a right click opens a control's popup, which
listens; a control heard (as the board would report it) is mapped to that control on the channel
shown; the dot, the range band, editing the range, Web MIDI moving the knob through the mapping, a
long press on a touch screen, and the Mappings list. Uses channel 8; the mappings and the cutoff
are put back at the end. Saves tools/out/page_midimap.png (the popup) and page_midimap_list.png."""
import asyncio

TAKES = 15                                     # seconds: on its backup network the board takes messages in slowly


async def board_has(board_map, ok):
    """Waits (up to TAKES s) until the board's mapping table satisfies ok(bytes)."""
    end = asyncio.get_event_loop().time() + TAKES
    while True:
        got = await board_map()
        if (got is not None and ok(got)) or asyncio.get_event_loop().time() > end:
            return got is not None and ok(got)
        await asyncio.sleep(0.5)

CUTOFF_SLIDER = "document.querySelector('[data-param=cutoff] input')"


async def midi_learn(tab, check, board_map):
    """board_map(): the board's MIDI mapping table as bytes (a new connection's MSG_MIDI_MAP)."""
    await tab.js("document.getElementById('tabSynth').click(); selectChannel(7)")
    orig = await tab.js("JSON.stringify(maps)")
    cutoff_before = await tab.js("state[7][ID.cutoff]")
    await tab.js("window.__sent = []; { const o = send; send = b => { __sent.push(Array.from(new Uint8Array(b.buffer || b).slice(0, 3))); o(b); }; }")
    x, y = await tab.js(f"""(() => {{ const e = {CUTOFF_SLIDER};
      selectPage(Object.keys(pageEls).find(k => pageEls[k].contains(e))); e.scrollIntoView({{block: 'center'}});
      const b = e.getBoundingClientRect(); return [b.x + b.width / 2, b.y + b.height / 2]; }})()""")
    for t in ("mousePressed", "mouseReleased"):
        await tab.call("Input.dispatchMouseEvent", type=t, x=x, y=y, button="right", clickCount=1)
    await asyncio.sleep(0.3)
    shown = await tab.js("[!pop.el.hidden, pop.el.querySelector('h3')?.textContent, pop.listening, __sent.some(m => m.join() === '41,0,1')].join('|')")
    check("midi: a right click on Cutoff opens its popup, listening (the board is told)",
          shown == "true|MIDI learn: Filter: Cutoff, channel 8|true|true", shown)
    await tab.shot("midimap_listening")

    # The board hears CC30 on MIDI channel 16 and tells the page learning.
    await tab.js("mmOnHeard(new DataView(Uint8Array.of(0x95, 0, 30, 15, 64, 1).buffer))")
    made = await tab.js("JSON.stringify(maps.filter(m => m.src === 0 && m.num === 30 && m.midiCh === 15))")
    check("midi: the control heard is mapped to Cutoff on channel 8, full range",
          made == '[{"src":0,"num":30,"midiCh":15,"kind":0,"target":%d,"ch":7,"curve":0,"from":0,"to":1}]' % await tab.js("ID.cutoff"), made)
    shown = await tab.js("[pop.listening, __sent.some(m => m.join() === '41,0,0'), !!pop.el.querySelector('.mmRow.fresh'), "
                         f"{CUTOFF_SLIDER}.parentElement.classList.contains('mm'), {CUTOFF_SLIDER}.parentElement.title.includes('CC 30 ch 16')].join()")
    check("midi: it stops listening, shows the new mapping; Cutoff has its dot and names the control", shown == "false,true,true,true,true", shown)
    cid = await tab.js("ID.cutoff")
    check("midi: the board has the new mapping", await board_has(board_map, lambda m: bytes([0, 30, 15, 0, cid, 7]) in m))

    await tab.js("(() => { const i = pop.el.querySelectorAll('.mmRow.fresh input[type=range]')[1]; i.value = 0.5; i.dispatchEvent(new Event('input')); })()")
    shown = await tab.js(f"[maps.find(m => m.num === 30 && m.midiCh === 15).to, {CUTOFF_SLIDER}.style.background.includes('gradient')].join()")
    check("midi: To set to the middle; the slider shows the mapped range", shown == "0.5,true", shown)
    await tab.shot("midimap")

    # Web MIDI here goes through the same mapping (the board would for its own ports).
    await tab.js("onMidi({data: [0xBF, 30, 127]})")
    hi = await tab.js("state[7][ID.cutoff]")
    await tab.js("onMidi({data: [0xBF, 30, 0]})")
    lo = await tab.js("state[7][ID.cutoff]")
    await tab.js("onMidi({data: [0xBE, 30, 127]})")
    other = await tab.js("state[7][ID.cutoff]")
    check("midi: Web MIDI CC30 on channel 16 moves Cutoff from 0 to 0.5, and not on channel 15", [hi, lo, other] == [0.5, 0, 0], str([hi, lo, other]))

    await tab.js("document.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape', bubbles: true}))")
    check("midi: Escape closes the popup", await tab.js("pop.el.hidden"))

    # A long press on Play (touch) opens its popup; the click that ends it does not press Play.
    await tab.js("""window.__clicks = 0; document.getElementById('play').addEventListener('click', () => __clicks++);
      (e => { const b = e.getBoundingClientRect();
        e.dispatchEvent(new PointerEvent('pointerdown', {pointerType: 'touch', bubbles: true, clientX: b.x + 5, clientY: b.y + 5})); })(document.getElementById('play'))""")
    await asyncio.sleep(0.7)
    await tab.js("(e => { e.dispatchEvent(new PointerEvent('pointerup', {pointerType: 'touch', bubbles: true})); e.click(); })(document.getElementById('play'))")
    shown = await tab.js("[!pop.el.hidden, pop.el.querySelector('h3')?.textContent, __clicks, play.on].join('|')")
    check("midi: a long press on Play opens its popup, and does not play", shown == "true|MIDI learn: Play / stop|0|false", shown)
    await tab.js("mmClose()")

    await tab.js("document.getElementById('mmList').click()")
    shown = await tab.js("[pop.el.querySelector('h3')?.textContent, pop.el.querySelectorAll('.mmRow').length === maps.length, maps.length].join('|')")
    check("midi: Mappings lists every mapping", shown.startswith("MIDI mappings|true|"), shown)
    await tab.shot("midimap_list")
    await tab.js("mmClose()")

    await tab.js(f"maps = JSON.parse({orig!r}); mmSend(); mmBadges(); setParam(7, ID.cutoff, {cutoff_before})")
    await asyncio.sleep(0.6)
    check("midi: the mappings are put back", (await tab.js(f"{CUTOFF_SLIDER}.parentElement.title.includes('CC 30')")) is False)
    check("midi: and the board has them back", await board_has(board_map, lambda m: bytes([0, 30, 15, 0, cid, 7]) not in m))
