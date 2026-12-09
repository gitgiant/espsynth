"""Checks a running synth over the network. It plays notes out loud.

    python tools/device_test.py [host]              the checks (about a minute)
    python tools/device_test.py [host] --soak 600   then hold 16 voices for that many seconds and
                                                    report CPU and dropouts (the phase 1a finish line)

host defaults to synth.local. Needs: pip install websockets
"""
import asyncio, gzip, re, struct, sys, urllib.error, urllib.request
from pathlib import Path
import websockets

args = [a for a in sys.argv[1:] if not a.startswith("--")]
HOST = args[0] if args else "synth.local"
SOAK = int(sys.argv[sys.argv.index("--soak") + 1]) if "--soak" in sys.argv else 0
NAMES = re.findall(r"^[PMG]\(\s*(\w+)", (Path(__file__).resolve().parent.parent / "src/engine/param_list.h").read_text(), re.M)
ID = {n: i for i, n in enumerate(NAMES)}
CHANNELS = 8
failures = []


def check(what, ok, detail=""):
    print(("  ok    " if ok else "  FAIL  ") + what + (f"  ({detail})" if detail else ""))
    if not ok:
        failures.append(what)


async def recv_until(ws, typ, timeout=3):
    end = asyncio.get_event_loop().time() + timeout
    while True:
        left = end - asyncio.get_event_loop().time()
        if left <= 0:
            raise asyncio.TimeoutError()
        m = await asyncio.wait_for(ws.recv(), left)
        if m[0] == typ:
            return m


async def drain(ws):
    """Throw away what has piled up (the meter arrives 10 times a second), so the next read is fresh."""
    try:
        while True:
            await asyncio.wait_for(ws.recv(), 0.02)
    except asyncio.TimeoutError:
        pass


def meter(m):
    cpu, peak, pv, fx, v, mv, drop = struct.unpack("<HHHHBBI", m[1:15])
    return dict(cpu=cpu / 100, peak=peak / 100, perVoice=pv / 100, fx=fx / 100, voices=v, max=mv, drop=drop, levels=list(m[15:]))


async def avg_meter(ws, n=15):
    await drain(ws)
    ms = [meter(await recv_until(ws, 0x90)) for _ in range(n)][3:]
    a = {k: round(sum(m[k] for m in ms) / len(ms), 2) for k in ("cpu", "perVoice", "fx")}
    a["peak"] = max(m["peak"] for m in ms)
    a["voices"] = ms[-1]["voices"]
    a["drop"] = ms[-1]["drop"]
    return a


def setp(ch, **values):
    return bytes([3, ch]) + b"".join(bytes([ID[k]]) + struct.pack("<f", v) for k, v in values.items())


def params_in(m):
    return {NAMES[m[o]]: round(struct.unpack("<f", m[o + 1:o + 5])[0], 3) for o in range(2, len(m), 5)}


def state_of(m):
    return dict(zip(NAMES, (round(x, 3) for x in struct.unpack(f"<{len(NAMES)}f", m[2:]))))


async def connect():
    ws = await websockets.connect(f"ws://{HOST}:81/")
    hello = await recv_until(ws, 0x80)
    states = [state_of(await recv_until(ws, 0x81)) for _ in range(CHANNELS)]
    patches = (await recv_until(ws, 0x82))[1:].decode().split("\n")
    return ws, hello, states, [p for p in patches if p]


async def voices_now(ws):
    await drain(ws)
    for _ in range(3):
        m = meter(await recv_until(ws, 0x90))
    return m["voices"]


async def main():
    print("Page and update endpoint")
    r = urllib.request.urlopen(f"http://{HOST}/", timeout=5)
    body = r.read()
    check("page is served gzipped with the parameter table", r.headers.get("Content-Encoding") == "gzip" and "PARAMS" in gzip.decompress(body).decode(), f"{len(body)} bytes")
    try:
        req = urllib.request.Request(f"http://{HOST}/update", data=b"--x\r\nContent-Disposition: form-data; name=\"f\"; filename=\"a.bin\"\r\n\r\nzz\r\n--x--\r\n",
                                     headers={"Content-Type": "multipart/form-data; boundary=x", "Authorization": "Basic c3ludGg6d3Jvbmc="})
        code = urllib.request.urlopen(req, timeout=10).status
    except urllib.error.HTTPError as e:
        code = e.code
    check("update with a wrong password is refused", code == 401, f"HTTP {code}")

    print("Connect")
    a, hello, states, patches = await connect()
    b, _, _, _ = await connect()
    check("hello: protocol 2, parameter count, 8 channels", list(hello[1:4]) == [2, len(NAMES), CHANNELS], str(list(hello)))
    print("        channel 1:", states[0])
    print("        saved patches:", patches)
    before = states

    print("Two pages stay in sync")
    await a.send(setp(3, cutoff=0.3, resonance=5.0))             # resonance must clamp to 1
    got = await recv_until(b, 0x03)
    check("B hears A's change on channel 4, clamped", got[1] == 3 and params_in(got) == {"cutoff": 0.3, "resonance": 1.0}, f"ch {got[1]} {params_in(got)}")
    try:
        await recv_until(a, 0x03, 1)
        check("A gets no echo of its own change", False)
    except asyncio.TimeoutError:
        check("A gets no echo of its own change", True)
    await a.send(setp(5, reverbSize=0.9))                        # a global parameter, sent "on channel 6"
    await recv_until(b, 0x03)
    c, _, cs, _ = await connect()
    check("a new page gets the changed values", cs[3]["cutoff"] == 0.3 and cs[3]["resonance"] == 1.0 and cs[2]["cutoff"] == before[2]["cutoff"])
    check("a global parameter is the same on every channel", all(s["reverbSize"] == 0.9 for s in cs))
    await a.send(setp(3, cutoff=before[3]["cutoff"], resonance=before[3]["resonance"]) + setp(0, reverbSize=before[0]["reverbSize"])[2:])

    print("Notes belong to the page that plays them")
    await a.send(bytes([1, 0, 60, 100]))
    await c.send(bytes([1, 1, 64, 100]))
    await asyncio.sleep(0.3)
    check("two notes sound", await voices_now(a) == 2)
    await c.close()
    await asyncio.sleep(0.5)
    release = max(before[1]["release"], 0.01)
    await a.send(setp(1, release=0.0))
    await asyncio.sleep(0.5)
    check("closing one page releases only its own note", await voices_now(a) == 1)
    await a.send(bytes([5]) + b"")
    await a.send(setp(1, release=release))
    await asyncio.sleep(0.3)

    print("Patches")
    name = b"device test"
    await a.send(setp(2, wave=3, cutoff=0.22, filterType=1, fDecay=0.6, level=0.5))
    await a.send(bytes([0x10, 2]) + name)
    lst = (await recv_until(b, 0x82, 5))[1:].decode().split("\n")
    check("saving a patch puts it in everyone's list", "device test" in lst, str(lst))
    await a.send(setp(2, wave=0, cutoff=0.9, filterType=0, fDecay=0.1))
    await a.send(bytes([0x11, 6]) + name)                         # load it into channel 7
    st = await recv_until(b, 0x81, 5)
    s = state_of(st)
    check("loading it into channel 7 restores the patch", st[1] == 6 and (s["wave"], s["cutoff"], s["filterType"], s["fDecay"]) == (3, 0.22, 1, 0.6), f"ch {st[1]}")
    check("loading a patch leaves the mixer alone", s["level"] == before[6]["level"])
    await drain(a)
    await a.send(bytes([0x11, 2]) + b"../state")
    n = await recv_until(a, 0x83, 3)
    check("a bad patch name is refused", n[1] == 1, n[2:].decode())
    await a.send(bytes([0x12, 0]) + name)
    lst = (await recv_until(b, 0x82, 5))[1:].decode().split("\n")
    check("deleting removes it from the list", "device test" not in lst)
    for ch in (2, 6):   # put both channels back
        await a.send(setp(ch, **{k: v for k, v in before[ch].items()}))

    print("CPU meter (% of one core)")
    await asyncio.sleep(0.5)
    print("        idle:", await avg_meter(a))
    waves = ["sine", "triangle", "saw", "square"]
    for wave in range(4):
        for ch in range(CHANNELS):
            await a.send(setp(ch, wave=wave))
        for nv in (1, 16):
            for i in range(nv):
                await a.send(bytes([1, i % CHANNELS, 36 + 3 * i, 100]))
            await asyncio.sleep(0.3)
            m = await avg_meter(a)
            print(f"        {waves[wave]:8} {nv:2} voices:", m)
            if nv == 16:
                check(f"16 {waves[wave]} voices under 60% CPU", m["voices"] == 16 and m["cpu"] < 60, f"{m['cpu']}%")
            await a.send(bytes([5]))
            await asyncio.sleep(1.5)   # let the releases finish
    for ch in range(CHANNELS):
        await a.send(setp(ch, filterType=1, wave=3))
    for i in range(16):
        await a.send(bytes([1, i % CHANNELS, 36 + 3 * i, 100]))
    await asyncio.sleep(0.3)
    print("        square, 24 dB filter, 16 voices:", await avg_meter(a))
    await a.send(bytes([5]))
    for ch in range(CHANNELS):
        await a.send(setp(ch, wave=before[ch]["wave"], filterType=before[ch]["filterType"]))

    if SOAK:
        print(f"Soak: 16 saw voices on 8 channels for {SOAK} s")
        for ch in range(CHANNELS):
            await a.send(setp(ch, wave=2))
        await drain(a)
        start = meter(await recv_until(a, 0x90))["drop"]
        end = asyncio.get_event_loop().time() + SOAK
        top_cpu = top_peak = 0
        cpus = []
        step = 0
        while asyncio.get_event_loop().time() < end:
            # retrigger a different chord every 4 s so envelopes, stealing and tails all run
            await a.send(bytes([5]))
            for i in range(16):
                await a.send(bytes([1, i % CHANNELS, 36 + (3 * i + 5 * step) % 48, 100]))
            step += 1
            for _ in range(40):
                m = meter(await recv_until(a, 0x90))
                cpus.append(m["cpu"]); top_cpu = max(top_cpu, m["cpu"]); top_peak = max(top_peak, m["peak"])
        drops = m["drop"] - start
        await a.send(bytes([5]))
        for ch in range(CHANNELS):
            await a.send(setp(ch, wave=before[ch]["wave"]))
        print(f"        CPU average {sum(cpus) / len(cpus):.1f}%, highest 0.1 s average {top_cpu:.1f}%, worst single block {top_peak:.1f}%")
        check("soak: CPU stayed under 60%", top_cpu < 60, f"{top_cpu:.1f}%")
        check("soak: no dropouts", drops == 0, f"{drops}")

    await a.close()
    await b.close()
    print("\nAll checks passed." if not failures else f"\n{len(failures)} FAILED: " + "; ".join(failures))
    sys.exit(1 if failures else 0)


asyncio.run(main())
