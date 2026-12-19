"""page_check.py's checks of the Display tab (the displays' settings, display.cpp) and the Pins tab
(web/pins.js, drawn from the board's /pins). The matrix's mode is put back at the end.
Saves tools/out/page_display.png and page_pins.png."""
import asyncio
import json
import urllib.request

BOX = "displayBoxes['LED matrix 32x8']"


async def displays(tab, check, host, size="wide"):
    await tab.js("document.getElementById('tabDisplay').click()")
    await tab.wait("ws && ws.readyState === 1 && !outdated")
    rows = await tab.js(f"{BOX} ? [...{BOX}.querySelectorAll('[data-param]')].map(r => r.dataset.param).join() : ''")
    check("the Display tab has the LED matrix's box", rows == "dspMatrix,dspMatrixSource,dspMatrixLight,dspMatrixIdle,dspMatrixTurn,dspMatrixFps", rows)
    check("the displays' settings are not in the Mixer tab", await tab.js("!Object.keys(globalBoxes).some(g => g.startsWith('LED'))"))
    was = await tab.js("state[0][ID.dspMatrix]")
    await tab.js(f"[...{BOX}.querySelectorAll('[data-param=dspMatrix] button')].find(b => b.textContent === 'Spectrum').click()")
    await tab.js(f"(s => {{ s.value = 3; s.dispatchEvent(new Event('change')); }})({BOX}.querySelector('[data-param=dspMatrixSource] select'))")
    was_source = 0
    await asyncio.sleep(0.5)
    pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
    state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
    check("choosing Spectrum of channel 3 reaches the board", state.startswith("On: Spectrum of channel 3"), state)
    await tab.shot("display_" + size)
    await tab.js(f"setParam(0, ID.dspMatrix, {was}); setParam(0, ID.dspMatrixSource, {was_source})")

    await tab.js("document.getElementById('tabPins').click()")
    ok = await tab.wait("document.querySelectorAll('#pinBoard .pin').length > 0", 5)
    n = await tab.js("document.querySelectorAll('#pinBoard .pin').length")
    check("the Pins tab draws both headers (44 pins)", ok and n == 44, n)
    labels = await tab.js("[...document.querySelectorAll('#pinBoard .pinLabel')].map(l => l.textContent).filter(t => t.startsWith('LED matrix')).join()")
    check("the matrix's three wires are labelled", labels.count("LED matrix") == 3, labels)
    await tab.js("[...document.querySelectorAll('#pinParts button')].find(b => b.textContent === 'LED matrix').click()")
    lit = await tab.js("[...document.querySelectorAll('#pinBoard .pin.lit')].map(p => p.textContent).join()")
    check("picking the matrix lights its pins and its power", set(lit.split(",")) >= {"13", "14", "21", "3V3", "GND"}, lit)
    wires = await tab.js("[...document.querySelectorAll('#pinPart tr')].map(r => r.cells[0].textContent + '>' + r.cells[2].textContent).join()")
    check("its connector lists VCC to 3V3", "VCC>3V3" in wires and "DIN>GPIO 13" in wires, wires)
    await tab.shot("pins_" + size)
    await tab.js("[...document.querySelectorAll('#pinParts button')][0].click()")
    await tab.js("document.getElementById('tabSynth').click()")
