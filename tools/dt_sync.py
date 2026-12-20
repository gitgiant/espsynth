"""The device test's checks of the drum kit and the tempo settings: the kit's pads between pages, in
a patch and in the sound (a tone uploaded into sample slot 16, played by pad 16 of channel 8); the
time signature (bar length, patterns keeping their bars, the loop); Swing (the playhead against
the samples played); and the board following a MIDI clock sent to its COM port, if the port is
free. Part of tools/device_test.py (run that; --only sync runs just these). Everything is put back."""
import time
from dt_common import *
from dt_files import OUT, http_get
from dt_sampler import SLOT, _post, freq, put, sample_list, wav_bytes

CH = 7                                         # channel 8
PADS = 16
KIT = 0x2B
FIRST = 48                                     # the kit's First key, as the knob's default


def kit_msg(ch, pads):
    return bytes([KIT, ch]) + b"".join(struct.pack("<BbBBB", *p) for p in pads)


def pads_in(m):
    return [struct.unpack("<BbBBB", m[o:o + 5]) for o in range(2, 2 + PADS * 5, 5)]


async def new_page_kits():
    """The kits a page is sent when it connects: {channel: pads}."""
    ws = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    kits, end = {}, asyncio.get_event_loop().time() + 4
    try:
        while len(kits) < CHANNELS and asyncio.get_event_loop().time() < end:
            m = await asyncio.wait_for(ws.recv(), 2)
            if m[0] == KIT and len(m) == 2 + PADS * 5:
                kits[m[1]] = pads_in(m)
    except asyncio.TimeoutError:
        pass
    await ws.close()
    return kits


async def hit(a, key, wait=0.12, vel=127):
    """A snapshot of the board's output `wait` s after a key of channel 8 went down."""
    await drain(a)
    await a.send(bytes([1, CH, key, vel]))
    await asyncio.sleep(wait)
    await a.send(bytes([6]))
    m = await recv_until(a, 0x91, 5)
    await a.send(bytes([2, CH, key]))
    return np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, struct.unpack("<H", m[1:3])[0] * 10


async def heads(ws, seconds):
    out, end = [], asyncio.get_event_loop().time() + seconds
    while asyncio.get_event_loop().time() < end:
        try:
            m = await asyncio.wait_for(ws.recv(), 0.3)
        except asyncio.TimeoutError:
            continue
        if m[0] == 0x92:
            out.append(playhead(m))
    return out


async def kit_checks(a, b, before):
    print(f"Drum kit (channel 8, sample slot {SLOT}; both are put back)")
    kits = await new_page_kits()
    check("a new page gets every channel's 16 pads", sorted(kits) == list(range(CHANNELS)), str(sorted(kits)))
    was = kits.get(CH) or [(p, 0, 100, 0, 0) for p in range(PADS)]
    code, backup = http_get(f"/sample.wav?slot={SLOT}")
    if code == 200:
        (OUT / "slot16_backup.wav").write_bytes(backup)
    ws, *_ = await connect()
    old_name = sample_list(await recv_until(ws, 0x87, 5))[1].get(SLOT, {}).get("name")
    await ws.close()
    name = b"dt kit"
    try:
        # A 440 Hz tone, 2 s long, in slot 16: pad 16 plays it as it is.
        t = np.arange(2 * RATE) / RATE
        code, text = put(wav_bytes(0.5 * np.sin(2 * np.pi * 440 * t)), "dt kit tone")
        check("the tone uploads into slot 16", code == 200, f"HTTP {code} {text}")
        pads = [(p, 0, 100, 0, 0) for p in range(PADS)]
        pads[14] = (SLOT - 1, 12, 100, 0, 0)     # pad 15: the same sound an octave up
        pads[13] = (SLOT - 1, 0, 50, 0, 0)       # pad 14: at half level
        pads[12] = (SLOT - 1, 0, 100, 1, 0)      # pad 13: the shortest decay
        pads[11] = (255, 0, 100, 0, 0)         # pad 12: no sound
        pads[10] = (SLOT - 1, 0, 100, 0, 2)      # pads 10 and 11: one choke group
        pads[9] = (SLOT - 1, 12, 100, 0, 2)      # (pad 10 an octave up, to tell them apart)
        await drain(b)
        msg = kit_msg(CH, pads)
        await a.send(msg)
        got = await recv_until(b, KIT, 3)
        check("the pads reach the other page as they were sent", got == msg)
        check("and a new page", (await new_page_kits()).get(CH) == pads)
        await a.send(setp(CH, **{**DRY, "mode": 5, "kitKey": FIRST / 112, "mute": 0, "solo": 0, "level": 0.8}))
        await asyncio.sleep(0.3)
        x, rate = await hit(a, FIRST + 15)
        f0, loud = freq(x, rate), np.abs(x).max()
        check("pad 16 plays its slot at the sound's own pitch", abs(f0 - 440) < 6 and loud > 0.01, f"{f0:.1f} Hz, peak {loud:.3f}")
        await asyncio.sleep(0.5)
        x, rate = await hit(a, 0, 0.05)        # a key below the kit: the pad still sounds, 0.6 s after its key went up
        check("the sound plays on after its key is up", abs(freq(x, rate) - 440) < 6 and np.abs(x).max() > 0.5 * loud, f"peak {np.abs(x).max():.3f}")
        await asyncio.sleep(1.6)
        x, rate = await hit(a, FIRST + 16, 0.05)
        check("and ends with the sound; a key above the pads plays nothing", np.abs(x).max() < 0.002, f"peak {np.abs(x).max():.4f}")
        x, rate = await hit(a, FIRST + 14)
        check("Tune +12 plays it an octave up", abs(freq(x, rate) - 880) < 12, f"{freq(x, rate):.1f} Hz")
        await asyncio.sleep(1.2)
        x, rate = await hit(a, FIRST + 13)
        check("Level 50 % plays it at a quarter of the size", 0.2 < np.abs(x).max() / loud < 0.3, f"{np.abs(x).max() / loud:.2f}")
        await asyncio.sleep(2.2)
        x, rate = await hit(a, FIRST + 12, 0.2)
        check("the shortest Decay is silent after 0.2 s", np.abs(x).max() < 0.002, f"peak {np.abs(x).max():.4f}")
        x, rate = await hit(a, FIRST + 11)
        check("a pad with no sound plays nothing", np.abs(x).max() < 0.002, f"peak {np.abs(x).max():.4f}")
        await hit(a, FIRST + 10)
        x, rate = await hit(a, FIRST + 9)      # the other pad of the group
        low, high = harmonic(x, rate, 440), harmonic(x, rate, 880)
        check("a pad silences the sounding pad of its choke group", high > 0.005 and low < 0.05 * high, f"440 Hz {low:.4f}, 880 Hz {high:.4f}")
        await asyncio.sleep(2.2)
        await hit(a, FIRST + 15)
        x, rate = await hit(a, FIRST + 9)
        low, high = harmonic(x, rate, 440), harmonic(x, rate, 880)
        check("and no pad outside it", high > 0.005 and low > 0.5 * high, f"440 Hz {low:.4f}, 880 Hz {high:.4f}")
        await asyncio.sleep(2.2)

        # In a patch: saved with the pads, loaded over other pads.
        await a.send(bytes([0x10, CH]) + name)
        await recv_until(b, 0x82, 5)
        await drain(b)
        await a.send(kit_msg(CH, [(p, 0, 100, 0, 0) for p in range(PADS)]))
        await recv_until(b, KIT, 3)            # the other page has heard the plain pads: the next ones are the patch's
        await a.send(bytes([0x11, CH]) + name)
        got = await recv_until(b, KIT, 5)
        check("a patch holds its pads: loading it brings them back", got[1] == CH and pads_in(got) == pads, str(pads_in(got)[9:15]))
        await asyncio.sleep(0.3)
    finally:
        await a.send(bytes([0x12, 0]) + name)
        await a.send(kit_msg(CH, was))
        await a.send(setp(CH, **before[CH]))
        if old_name:
            code, _ = put(backup, old_name)
            print(f"        slot {SLOT} put back: \"{old_name}\" (HTTP {code})")
        else:
            _post(f"/sample.clear?slot={SLOT}", form=False)
        await asyncio.sleep(0.5)
        await drain(a); await drain(b)
    check("channel 8's pads are put back", (await new_page_kits()).get(CH) == was)


def swung(e, percent):
    """Where even time `e` (ticks) is in the pattern with Swing on: each pair of 16ths split unevenly."""
    first = 48 * percent / 100
    pair, r = divmod(e, 48)
    return pair * 48 + (r * 24 / first if r < first else 24 + (r - first) * 24 / (48 - first))


async def tempo_checks(a, b, before):
    print("Time signature and swing (pattern 16, playing with no sound)")
    c, *_ = await connect()
    pats = await read_patterns(c)
    await c.close()
    g = before[0]
    bar0 = round(1 + 15 * g["sigBeats"]) * (48 if g["sigUnit"] >= 0.5 else 96)
    bars = {p: pats[p][0] // bar0 for p in pats}
    check("every pattern is a whole number of bars", all(pats[p][0] == bars[p] * bar0 for p in pats), f"bar {bar0}")
    bpm = 150
    tps = bpm / 60 * 96 / RATE                 # ticks a sample
    try:
        await a.send(bytes([0x22, 0, 0]))
        await a.send(setp(0, tempo=tempo_knob(bpm), swing=0))
        await a.send(bytes([0x21, PAT, 1]))
        for beats, unit, bar in ((3, 0, 288), (7, 1, 336), (5, 0, 480)):
            await a.send(setp(0, sigBeats=(beats - 1) / 15, sigUnit=unit))
            await asyncio.sleep(0.8)
            c, *_ = await connect()
            now = await read_patterns(c)
            await c.close()
            ok = all(now[p][0] == (1 if p == PAT else bars[p]) * bar for p in now)
            await drain(a)
            await a.send(bytes([0x22, 1, PAT]))
            hs = [h for h in await heads(a, 60 / bpm * bar / 96 * 2 + 0.6) if h["on"]]
            await a.send(bytes([0x22, 0, 0]))
            await asyncio.sleep(0.2)
            top, wraps = max((h["tick"] for h in hs), default=0), sum(q["tick"] < p["tick"] for p, q in zip(hs, hs[1:]))
            check(f"{beats}/{8 if unit else 4}: a bar is {bar} ticks, patterns keep their bars, and pattern 16 loops there",
                  ok and bar * 0.8 < top < bar and wraps >= 1, f"lengths {'right' if ok else sorted(set(v[0] for v in now.values()))}, playhead up to {top:.0f}, {wraps} loops")
        await a.send(setp(0, sigBeats=g["sigBeats"], sigUnit=g["sigUnit"]))
        await asyncio.sleep(0.8)

        for percent in (66, 75, 50):
            await a.send(setp(0, swing=(percent - 50) / 25))
            await asyncio.sleep(0.3)
            await drain(a)
            await a.send(bytes([0x22, 1, PAT]))
            hs = [h for h in await heads(a, 2.5) if h["on"] and h["samples"] > 0]
            await a.send(bytes([0x22, 0, 0]))
            await asyncio.sleep(0.2)
            # The board counts time played in even ticks; where the pattern is, is the swung place.
            near = lambda x: (x + 192) % 384 - 192
            off = [near(h["tick"] - swung(h["samples"] * tps, percent)) for h in hs]
            straight = [near(h["tick"] - h["samples"] * tps) for h in hs]
            worst, lean = max((abs(x) for x in off), default=99), max((abs(x) for x in straight), default=0)
            check(f"Swing {percent} %: the playhead is where the swung clock puts it", len(hs) > 8 and worst < 1.5 and (percent == 50 or lean > 4),
                  f"{len(hs)} readings, worst {worst:.2f} ticks; up to {lean:.1f} ticks from straight time")
    finally:
        await a.send(bytes([0x22, 0, 0]))
        await a.send(setp(0, tempo=g["tempo"], swing=g["swing"], sigBeats=g["sigBeats"], sigUnit=g["sigUnit"]))
        await asyncio.sleep(0.8)
        await a.send(bytes([0x21, PAT, bars[PAT]]))
        await asyncio.sleep(0.4)
    c, *_ = await connect()
    now = await read_patterns(c)
    await c.close()
    check("the time signature and every pattern's length are put back", all(now[p][0] == pats[p][0] for p in pats), str([now[p][0] for p in sorted(now)]))


async def clock_checks(a, b, before):
    print("MIDI clock in (sent to the board's COM port)")
    try:
        port = midi_port("COM11")
    except OSError as e:
        print(f"        skipped, no COM port: {e}")
        return
    g = before[0]

    async def ticks(bpm, seconds, first=b""):
        """A steady clock at `bpm` for `seconds`, `first` (Start) just before its first tick."""
        step, t = 60 / bpm / 24, time.perf_counter()
        end = t + seconds
        if first:
            port.write(first)
        while t < end:
            port.write(b"\xf8")
            t += step
            while time.perf_counter() < t:
                await asyncio.sleep(0.0005)

    def tempo_heard(msgs):
        v = [params_in(m).get("tempo") for m in msgs if m[0] == 0x03]
        v = [x for x in v if x is not None]
        return 20 + 280 * v[-1] if v else None

    async def collect(ws, job):
        got = []

        async def read():
            while True:
                got.append(await ws.recv())
        r = asyncio.create_task(read())
        await job
        await asyncio.sleep(0.3)
        r.cancel()
        return got

    try:
        await asyncio.sleep(1)
        await drain(a)
        await recv_until(a, 0x90, 3)           # the meter still comes: opening the port did not reset the board
        await a.send(bytes([0x22, 0, 0]))
        await a.send(setp(0, tempo=tempo_knob(140), clockIn=0, swing=0))
        await asyncio.sleep(0.3)
        await drain(b)
        got = await collect(b, ticks(100, 1.5))
        check("Follow off: a clock changes nothing", tempo_heard(got) is None, str(tempo_heard(got)))
        await a.send(setp(0, clockIn=1))
        await asyncio.sleep(0.3)
        await drain(b)
        got = await collect(b, ticks(100, 3))
        bpm = tempo_heard(got)
        check("Follow on: the tempo goes to the clock's 100 bpm", bpm is not None and abs(bpm - 100) < 1, f"{bpm}")
        got = await collect(b, ticks(87, 3))
        bpm = tempo_heard(got)
        check("and follows it to 87 bpm", bpm is not None and abs(bpm - 87) < 1, f"{bpm}")
        # Start, then ticks: it plays, at the clock's tempo, in step with the ticks sent.
        await drain(a)
        job = asyncio.create_task(ticks(120, 6, b"\xfa"))
        await asyncio.sleep(1.0)
        hs = [h for h in await heads(a, 4.5) if h["on"]]
        await job
        rate = (hs[-1]["ticks"] - hs[0]["ticks"]) / (hs[-1]["samples"] - hs[0]["samples"]) * RATE / 96 * 60 if len(hs) > 4 else 0
        check("Start and the clock: the transport plays at the clock's tempo", abs(rate - 120) < 1.5, f"{len(hs)} readings, {rate:.2f} bpm")
        port.write(b"\xfc")
        await asyncio.sleep(0.5)
        check("Stop stops it", (await head_now(a))["on"] == 0)
        # No clock for a while: it carries on at the last tempo, and a tempo set here counts again.
        await asyncio.sleep(1.0)
        await a.send(setp(0, tempo=tempo_knob(133)))
        await asyncio.sleep(0.3)
        await a.send(bytes([0x22, 1, PAT]))
        hs = [h for h in await heads(a, 2.0) if h["on"] and h["samples"] > 0]
        await a.send(bytes([0x22, 0, 0]))
        rate = (hs[-1]["ticks"] - hs[0]["ticks"]) / (hs[-1]["samples"] - hs[0]["samples"]) * RATE / 96 * 60 if len(hs) > 4 else 0
        check("the clock gone: the tempo set on the page counts again", abs(rate - 133) < 1, f"{rate:.2f} bpm")
    finally:
        port.write(b"\xfc")
        port.close()
        await a.send(bytes([0x22, 0, 0]))
        await a.send(setp(0, clockIn=g["clockIn"], tempo=g["tempo"], swing=g["swing"]))
        await asyncio.sleep(0.5)
        await drain(a); await drain(b)


async def sync_checks(a, b, before):
    await kit_checks(a, b, before)
    await tempo_checks(a, b, before)
    await clock_checks(a, b, before)
