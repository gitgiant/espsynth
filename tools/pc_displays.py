"""page_check.py's checks of the Display tab (the displays' settings, display.cpp) and the Pins tab
(web/pins.js, drawn from the board's /pins). The matrix's mode is put back at the end.
Saves tools/out/page_display.png and page_pins.png."""
import asyncio
import json
import re
import urllib.request

BOX = "displayBoxes['LED matrix 32x8']"


async def choose_mode(tab, name):
    """Picks the matrix's Mode in its drop-down, by name, as a person would."""
    await tab.js(f"(s => {{ s.value = [...s.options].find(o => o.textContent === '{name}').value; s.dispatchEvent(new Event('change')); }})"
                 f"({BOX}.querySelector('[data-param=dspMatrix] select'))")


async def displays(tab, check, host, size="wide"):
    await tab.js("openWin('Display')")
    await tab.wait("ws && ws.readyState === 1 && !outdated")
    rows = await tab.js(f"{BOX} ? [...{BOX}.querySelectorAll('[data-param]')].map(r => r.dataset.param).join() : ''")
    check("the Display tab has the LED matrix's box", rows == "dspMatrix,dspMatrixSource,dspMatrixLight,dspMatrixIdle,dspMatrixTurn,dspMatrixFps,dspMatrixShades,dspMatrixPulse,dspMatrixPeek,dspMatrixShuffle,dspMatrixEvery", rows)
    check("the displays' settings are not in the Mixer tab", await tab.js("!Object.keys(globalBoxes).some(g => g.startsWith('LED'))"))
    was = await tab.js("state[0][ID.dspMatrix]")
    was_shuffle = await tab.js("state[0][ID.dspMatrixShuffle]")
    was_every = await tab.js("state[0][ID.dspMatrixEvery]")
    await tab.js("setParam(0, ID.dspMatrixShuffle, 0)")
    await choose_mode(tab, "Spectrum")
    await tab.js(f"(s => {{ s.value = 3; s.dispatchEvent(new Event('change')); }})({BOX}.querySelector('[data-param=dspMatrixSource] select'))")
    was_source = 0
    await asyncio.sleep(0.5)
    pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
    state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
    check("choosing Spectrum of channel 3 reaches the board", state.startswith("On: Spectrum of channel 3"), state)
    await tab.shot("display_" + size)
    # Every animation: reaches the board, and draws a frame well inside the slowest frame time.
    for mode in ["Cubes", "Stars", "Terrain", "Balls", "Rain", "Sweep", "Steps", "Meters", "Waterfall", "Orbit",
                 "Fire", "Plasma", "Ripples", "Fireworks", "Life"]:
        await choose_mode(tab, mode)
        await asyncio.sleep(1.5)
        pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
        state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
        m = re.search(r"([\d.]+) ms a frame", state)
        ms = float(m.group(1)) if m else 99
        check(f"{mode} reaches the board and takes under 3 ms a frame", state.startswith(f"On: {mode} of") and ms < 3, state)
    # Fake grey: 8 shades reach the board, and the display takes under 15% of its core.
    was_shades = await tab.js("state[0][ID.dspMatrixShades]")
    await tab.js(f"[...{BOX}.querySelectorAll('[data-param=dspMatrixShades] button')].find(b => b.textContent === '8').click()")
    await asyncio.sleep(2.5)
    pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
    state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
    m = re.search(r"([\d.]+)% of a core", state)
    check("8 shades reach the board and take under 15% of a core", "8 shades" in state and m and float(m.group(1)) < 15, state)
    # Smooth shading (a running sum a pixel), on the busiest grey animation.
    await choose_mode(tab, "Plasma")
    await tab.js(f"[...{BOX}.querySelectorAll('[data-param=dspMatrixShades] button')].find(b => b.textContent === 'Smooth').click()")
    await asyncio.sleep(2.5)
    pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
    state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
    m = re.search(r"([\d.]+)% of a core", state)
    check("smooth shades reach the board and take under 15% of a core", "smooth shades" in state and m and float(m.group(1)) < 15, state)
    # Shuffle: in order, every 5 s, Plasma gives way to Ripples; the Mode setting stays.
    await tab.js("setParam(0, ID.dspMatrixEvery, 0)")
    await tab.js(f"[...{BOX}.querySelectorAll('[data-param=dspMatrixShuffle] button')].find(b => b.textContent === 'In order').click()")
    await asyncio.sleep(1.5)
    pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
    state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
    check("Shuffle starts on the mode chosen", state.startswith("On: Plasma (shuffle) of"), state)
    await asyncio.sleep(5)
    pins = json.load(urllib.request.urlopen(f"http://{host}/pins", timeout=5))
    state = next(u["state"] for u in pins["uses"] if u["part"] == "LED matrix")
    mode_now = await tab.js("state[0][ID.dspMatrix]")
    check("Shuffle moves on to the next mode after 5 s and leaves the Mode setting", state.startswith("On: Ripples (shuffle) of") and mode_now == 14, f"{state} / Mode {mode_now}")
    await tab.js(f"setParam(0, ID.dspMatrixShuffle, {was_shuffle}); setParam(0, ID.dspMatrixEvery, {was_every})")
    await tab.js(f"setParam(0, ID.dspMatrix, {was}); setParam(0, ID.dspMatrixSource, {was_source}); setParam(0, ID.dspMatrixShades, {was_shades})")

    await tab.js("openWin('Pins')")
    ok = await tab.wait("document.querySelectorAll('#pinBoard .pin').length > 0", 10)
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
    await tab.js("openWin('Synth')")
