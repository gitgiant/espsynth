"""Joins two real synths in ensemble mode, silently, and puts everything back (a minute).

    python tools/ensemble_test.py [e-ink synth] [matrix synth]      (default eink-synth.local synth.local)

Both send silence to their amps while it runs (MSG_SILENT), and it stops at once unless the e-ink synth's
volume is 0 and nothing is playing. Needs both on the same firmware, and: pip install websockets numpy
"""
import asyncio, json, sys, urllib.request
import dt_common as D
from dt_common import check, setp, drain, recv_until, exact_state, meter

HOST, GUEST = (sys.argv[1:] + ["eink-synth.local", "synth.local"][len(sys.argv) - 1:])[:2]
KEYS = (48, 55, 60, 64)
NO_GO = (4, 5, 8)      # Sampler, Drum kit, Granular: stay on the first synth; a wavetable may be the user's own, so skip 3 too


def get(ip, path):
    return urllib.request.urlopen(f"http://{ip}{path}", timeout=8).read().decode()


async def page(ip):
    ws = await D.websockets.connect(f"ws://{ip}:81/", max_queue=None)
    hello = await recv_until(ws, 0x80)
    states = [exact_state(await recv_until(ws, 0x81)) for _ in range(D.CHANNELS)]
    return ws, hello, states


async def state(ip):
    ws, _, states = await page(ip)
    await ws.close()
    return states


async def link(ip, want, seconds=8):
    for _ in range(seconds * 2):
        text = await asyncio.to_thread(get, ip, "/link")
        if want in text:
            return text
        await asyncio.sleep(0.5)
    return text


def number(text, before):
    return int(text.split(before)[0].split()[-1])


async def main():
    boards = [json.loads(get(ip, "/board")) for ip in (HOST, GUEST)]
    print("before:", *boards, sep="\n  ")
    h, hello, hs = await page(HOST)
    g, ghello, gs = await page(GUEST)
    if hs[0]["volume"] > 0 or any(b["playing"] for b in boards):
        sys.exit("Not run: the e-ink synth's volume is not 0, or something is playing.")
    if list(hello[1:4]) != list(ghello[1:4]):
        sys.exit("Not run: the two synths have different firmware.")
    ch = next((c for c in range(D.CHANNELS) if round(hs[c]["mode"] * 8) not in NO_GO + (3,) and hs[c]["ensCh"] < 0.5), None)
    if ch is None or any(s["ensCh"] >= 0.5 for s in hs) or hs[0]["ensOn"] >= 0.5 or gs[0]["ensOn"] >= 0.5:
        sys.exit("Not run: no channel that can go, or ensemble is in use already.")
    print(f"channel {ch + 1}; the matrix synth's own volume {gs[0]['volume']:.3f}, cutoff {gs[ch]['cutoff']:.3f}")
    for ws in (h, g):
        await ws.send(bytes([7, 1]))
        await recv_until(ws, 0x83)
    try:
        drops = []
        for ws in (h, g):
            await drain(ws)
            drops.append(meter(await recv_until(ws, 0x90))["drop"])
        await h.send(setp(0, ensOn=1.0))
        await g.send(setp(0, ensOn=1.0))
        text = await link(HOST, "Second synth is there")
        check("they find each other", "Second synth is there: pick its channels" in text, text.replace("\n", " | "))
        await h.send(setp(ch, ensCh=1.0))
        text = await link(HOST, f"Second synth plays {ch + 1}")
        check("the channel goes over", f"Second synth plays {ch + 1}" in text)
        await asyncio.sleep(2)
        now = await state(GUEST)
        check("the matrix synth has the e-ink's volume, 0", now[0]["volume"] == 0, f"{now[0]['volume']:.3f}")
        far = [k for k in ("mode", "cutoff", "resonance", "o1Wave", "attack", "release", "level") if abs(now[ch][k] - hs[ch][k]) > 0.01]
        check("and that channel's sound", not far, ", ".join(far))
        before = await asyncio.to_thread(get, GUEST, "/link")
        voices = 0
        for k in KEYS * 4:
            await h.send(bytes([1, ch, k, 90]))
            await asyncio.sleep(0.12)
            await drain(g)
            voices = max(voices, meter(await recv_until(g, 0x90))["voices"])
            await h.send(bytes([2, ch, k]))
            await asyncio.sleep(0.12)
        after = await asyncio.to_thread(get, GUEST, "/link")
        came = number(after, " items came") - number(before, " items came")
        late = number(after, " notes late") - number(before, " notes late")
        check("16 notes came to the matrix synth, none late", came >= 32 and late == 0, f"{came} items, {late} late")
        check("and sounded there", voices > 0, f"{voices} voices at most")
        print("e-ink /link:\n" + get(HOST, "/link") + "matrix /link:\n" + after)
        for name, ws, was in (("e-ink", h, drops[0]), ("matrix", g, drops[1])):
            await drain(ws)
            m = meter(await recv_until(ws, 0x90))
            check(f"no late audio buffers on the {name} synth", m["drop"] == was, f"{m['drop'] - was}, processor at most {m['peak']} %")
    finally:
        for k in KEYS:
            await h.send(bytes([2, ch, k]))
        await h.send(setp(ch, ensCh=hs[ch]["ensCh"]))
        await asyncio.sleep(1)
        await h.send(setp(0, ensOn=0.0))
        await g.send(setp(0, ensOn=0.0))
        await asyncio.sleep(3)
        for name, ip, was in (("e-ink", HOST, hs), ("matrix", GUEST, gs)):
            now = await state(ip)
            diff = [f"{c + 1}.{k} {was[c][k]:.3f} to {now[c][k]:.3f}" for c in range(D.CHANNELS) for k in now[c] if abs(now[c][k] - was[c][k]) > 1e-4]
            check(f"the {name} synth has all its settings back", not diff, "; ".join(diff[:8]))
        await h.close()
        await g.close()
    print("after:", *(get(ip, "/board") for ip in (HOST, GUEST)), sep="\n  ")
    print("\nAll checks passed." if not D.failures else f"\n{len(D.failures)} FAILED: " + "; ".join(D.failures))


asyncio.run(main())
