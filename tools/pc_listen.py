"""page_check.py's checks of the Output box and the browser output (web/listen.js): the three
switches are there, Browser On makes the page ask the board for the sound and play it (Chrome runs
muted, and nothing is played on the board), Off stops it. The setting is put back at the end.
Saves tools/out/page_output.png."""
import asyncio

BOX = "globalBoxes.Output"


async def click(tab, param, choice):
    """A real click (the browser lets a page make sound only after one) on a switch's Off or On."""
    await tab.call("Runtime.evaluate", userGesture=True, expression=
                   f"[...{BOX}.querySelectorAll('[data-param={param}] button')].find(b => b.textContent === '{choice}').click()")


async def browser_output(tab, check):
    await tab.js("document.getElementById('tabMixer').click()")
    await tab.wait("ws && ws.readyState === 1 && !outdated")
    rows = await tab.js(f"[...{BOX}.querySelectorAll('.choice')].map(r => r.firstChild.textContent + ':' + [...r.querySelectorAll('button')].map(b => b.textContent).join('/')).join()")
    check("the Output box has a switch each for Speaker, Headphones and Browser", rows == "Speaker:Off/On,Headphones:Off/On,Browser:Off/On", rows)
    was = await tab.js("state[0][ID.outBrowser]")
    await tab.js(f"{BOX}.scrollIntoView({{block: 'center'}})")
    await click(tab, "outBrowser", "On")
    ok = await tab.wait("listen.ctx && listen.ctx.state === 'running' && listen.playing", 5)
    check("Browser On: the page asks for the sound and starts playing it", ok, await tab.js("JSON.stringify([listen.asked, listen.ctx && listen.ctx.state, listen.written, listen.playing])"))
    await tab.shot("output")
    await asyncio.sleep(4.5)                    # the board saves the changed setting 3 s on, which leaves a gap: measure after it
    t0 = await tab.js("listen.target")
    a = await tab.js("[listen.written, listen.read, performance.now()]")
    await asyncio.sleep(4)
    b = await tab.js("[listen.written, listen.read, performance.now(), listen.target, listen.rate / listen.ctx.sampleRate, listen.fill]")
    secs = (b[2] - a[2]) / 1000
    got, played = (b[0] - a[0]) / 44100, (b[1] - a[1]) / 44100
    check("the sound arrives as fast as it is played", abs(got - secs) < 0.1 * secs and abs(played - secs) < 0.1 * secs, f"{got:.2f} s arrived, {played:.2f} s played in {secs:.2f} s")
    check("it did not run dry", b[3] == t0 and await tab.js("listen.playing"), f"waiting for {b[3]} frames, {b[5]:.0f} there; speed {b[4]:.4f}")
    await click(tab, "outBrowser", "Off")
    check("Browser Off: the page stops playing and tells the board", await tab.wait("!listen.ctx && !listen.asked", 3))
    await tab.js(f"setParam(0, ID.outBrowser, {was})")
    await asyncio.sleep(0.3)
