"""Checks a running synth over the network. Silent: for as long as it runs, the board sends
silence to the amp while the engine works as usual, so nothing is heard and the figures are
the same as when it plays.

    python tools/device_test.py [host]              the checks (about a minute)
    python tools/device_test.py [host] --soak 600   then hold 24 three-oscillator voices for that
                                                    many seconds and report CPU and dropouts
    python tools/device_test.py [host] --seq-soak 600   then loop a pattern for that many seconds while
                                                    moving its notes every 5 s, and check its timing
    python tools/device_test.py [host] --song-soak 600   the same in Song mode: clips of a pattern on the
                                                    playlist, a clip moved every 5 s
    python tools/device_test.py [host] --loud       the same, out loud

host defaults to synth.local. Needs: pip install websockets numpy pyserial (the MIDI mapping checks send
MIDI on the board's COM port; --only midimap runs just those, as --only files / samples / rec / listen do theirs)
The sound checks ask the board for a snapshot of its output and measure it.
"""
from dt_common import *
from dt_sound import sound_checks
from dt_seq import sequencer_checks, playlist_checks, seq_soak
from dt_auto import automation_checks
from dt_files import song_file_checks
from dt_sampler import sampler_checks
from dt_rec import rec_checks
from dt_midimap import midimap_checks
from dt_listen import listen_checks
from dt_sync import sync_checks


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
    if not LOUD:
        # Before any note. The silence belongs to connection A and ends when this script does,
        # even if it is stopped half way.
        if hello[1] < 3:
            sys.exit("This board's firmware is too old to test silently. Flash it first, or add --loud.")
        await a.send(bytes([7, 1]))
        await recv_until(a, 0x83)
        print("        silent: the amp gets nothing until this script ends")
    b, _, _, _ = await connect()
    proto = int(re.search(r"PROTOCOL_VERSION = (\d+)", (Path(__file__).resolve().parent.parent / "protocol.h").read_text())[1])
    check(f"hello: protocol {proto}, parameter count, 8 channels", list(hello[1:4]) == [proto, len(NAMES), CHANNELS], str(list(hello)))
    print("        channel 1:", states[0])
    print("        saved patches:", patches)
    before = states
    if ONLY in ("files", "samples", "rec", "midimap", "listen", "sync"):
        await {"files": lambda: song_file_checks(a, b), "samples": lambda: sampler_checks(a, b, before), "rec": lambda: rec_checks(a, b, before),
               "midimap": lambda: midimap_checks(a, b, before), "listen": lambda: listen_checks(a, b, before),
               "sync": lambda: sync_checks(a, b, before)}[ONLY]()
        print("\nAll checks passed." if not failures else f"\n{len(failures)} FAILED: " + "; ".join(failures))
        sys.exit(1 if failures else 0)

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
    await a.send(setp(2, o1Wave=3, cutoff=0.22, filterType=1, fDecay=0.6, m8Dst=5, level=0.5, drvOn=1, choMix=0.75))
    await a.send(bytes([0x10, 2]) + name)
    lst = (await recv_until(b, 0x82, 5))[1:].decode().split("\n")
    check("saving a patch puts it in everyone's list", "device test" in lst, str(lst))
    await a.send(setp(2, o1Wave=0, cutoff=0.9, filterType=0, fDecay=0.1, m8Dst=0, drvOn=0, choMix=0.5))
    await a.send(bytes([0x11, 6]) + name)                         # load it into channel 7
    st = await recv_until(b, 0x81, 5)
    s = state_of(st)
    check("loading it into channel 7 restores the patch", st[1] == 6 and (s["o1Wave"], s["cutoff"], s["filterType"], s["fDecay"], s["m8Dst"]) == (3, 0.22, 1, 0.6, 5), f"ch {st[1]}")
    check("loading it brings its insert effects", (s["drvOn"], s["choMix"]) == (1, 0.75), str((s["drvOn"], s["choMix"])))
    check("loading a patch leaves level, pan, mute and solo alone", all(s[k] == before[6][k] for k in ("level", "pan", "mute", "solo")))
    await asyncio.sleep(0.5)   # the "Loaded" notice can be this late on Wi-Fi
    await drain(a)
    await a.send(bytes([0x11, 2]) + b"../state")
    n = await recv_until(a, 0x83, 3)
    check("a bad patch name is refused", n[1] == 1, n[2:].decode())
    await a.send(bytes([0x12, 0]) + name)
    lst = (await recv_until(b, 0x82, 5))[1:].decode().split("\n")
    check("deleting removes it from the list", "device test" not in lst)
    for ch in (2, 6):   # put both channels back
        await a.send(setp(ch, **{k: v for k, v in before[ch].items()}))

    await sequencer_checks(a, b, before)
    await playlist_checks(a, b, before)
    await automation_checks(a, b, before)
    await song_file_checks(a, b)
    await sampler_checks(a, b, before)
    await rec_checks(a, b, before)
    await midimap_checks(a, b, before)
    await listen_checks(a, b, before)
    await sync_checks(a, b, before)

    print("Sound (measured from snapshots of the output, on channel 8)")
    await sound_checks(a)
    await a.send(setp(7, **before[7]))

    print("CPU meter (% of one core)")
    await asyncio.sleep(1.5)
    print("        idle:", await avg_meter(a))
    saved = [dict(s) for s in before]

    async def play(label, voices=16, limit=60, each=None, **values):
        """Sets every channel to a plain patch changed by `values` (and by each(channel), if given),
        plays `voices` notes and reads the meter."""
        for ch in range(CHANNELS):
            own = each(ch) if each else {}
            await a.send(setp(ch, **{**DRY, "echoSend": saved[ch]["echoSend"], "reverbSend": saved[ch]["reverbSend"], "release": 0.2, **values, **own}))
        await asyncio.sleep(0.1)
        for i in range(voices):
            await a.send(bytes([1, i % CHANNELS, 36 + 3 * i, 100]))
        await asyncio.sleep(0.4)
        m = await avg_meter(a)
        print(f"        {label:42} {m['voices']:2} voices  {m['cpu']:5.1f}%  peak {m['peak']:5.1f}%  second core {m['second']:5.1f}%  "
              f"per voice {m['perVoice']:.2f}%  inserts {m['inserts']:4.1f}%  dropouts {m['drop']}")
        await a.send(bytes([5]))
        await asyncio.sleep(0.8)
        if limit:
            check(f"{label}: under {limit}% CPU", m["cpu"] < limit, f"{m['cpu']}%")
        return m

    two = dict(o2Level=1, o2Fine=0.57)
    three = dict(o2Level=1, o2Fine=0.57, o3Level=1, o3Fine=0.43)
    for wave, name in enumerate(["sine", "triangle", "saw", "pulse"]):
        await play(f"1 voice, 2 x {name}", voices=1, limit=0, o1Wave=wave, o2Wave=wave, **two)
    for wave, name in enumerate(["sine", "triangle", "saw", "pulse"]):
        await play(f"16 voices, 2 x {name}", o1Wave=wave, o2Wave=wave, **two)
    m = await play("16 voices, 3 x saw", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three)
    check("16 three-saw voices all sound", m["voices"] == 16, str(m["voices"]))
    m = await play("24 voices, 3 x saw", voices=24, limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three)
    check("24 three-saw voices all sound", m["voices"] == 24, str(m["voices"]))
    check("the second core takes a good share of 24 voices", m["second"] > 10, f"{m['second']}%")
    await play("3 x pulse", limit=70, o1Wave=3, o2Wave=3, o3Wave=3, **three)
    await play("3 x saw, unison 4", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, unison=3, uniDetune=0.5, **three)
    m = await play("3 x pulse, unison 4 (budget trims the voices)", limit=70, o1Wave=3, o2Wave=3, o3Wave=3, unison=3, uniDetune=0.5, **three)
    check("three-pulse unison-4 voices are held to the budget", 3 <= m["voices"] < 16, str(m["voices"]))
    await play("saw + synced saw", limit=70, o1Wave=2, o2Wave=2, o2Sync=1, o2Semi=19 / 24, **two)
    await play("2 x saw + ring", limit=70, o1Wave=2, o2Wave=2, ring=1, **two)
    await play("3 x saw + sub + noise", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, sub=1, noise=0.5, **three)
    await play("3 x saw, 24 dB filter", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, filterType=1, **three)
    busy = dict(l1Key=1, l2Key=1, modWheel=0.5)
    for n, (src, dst) in enumerate([(1, 1), (2, 4), (3, 5), (4, 6), (5, 7), (6, 2), (7, 3), (2, 8)], 1):
        busy.update({f"m{n}Src": src, f"m{n}Dst": dst, f"m{n}Amt": 0.56})
    await play("3 x saw, all 8 matrix slots in use", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three, **busy)
    fm = dict(mode=1, f2Level=1, f2Ratio=2)
    await play("FM, 2 operators", limit=70, **fm)
    await play("FM, 4 operators in a row, feedback", limit=70, **fm, f3Level=1, f3Ratio=3, f3Sustain=1, f4Level=1, f4Sustain=1, fmFeedback=0.5)
    await play("FM, 4 carriers", limit=70, **fm, fmAlgo=7, f3Level=1, f3Ratio=3, f3Sustain=1, f4Level=1, f4Sustain=1)
    m = await play("Pluck", limit=70, mode=2, plDecay=1)
    every = dict(drvOn=1, drvAmt=0.5, eqOn=1, eqLow=0.7, eqMid=0.3, eqHigh=0.6, cpOn=1, choOn=1)
    m = await play("3 x saw, all 4 inserts on 8 channels", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three, **every)
    check("all 4 inserts on 8 channels: all 16 voices sound", m["voices"] == 16, str(m["voices"]))

    # Voice stealing by the clock: with the CPU limit at 40% a heavy patch must lose voices until
    # the audio core is near 40%; with the limit back, the voices come back.
    limit_was = saved[0]["cpuLimit"]
    fm4 = dict(mode=1, f2Level=1, f2Ratio=2, f3Level=1, f3Ratio=3, f3Sustain=1, f4Level=1, f4Sustain=1, fmFeedback=0.5)
    await a.send(setp(0, cpuLimit=0))
    await asyncio.sleep(0.2)
    low = await play("FM 4 in a row, 24 notes, CPU limit 40%", voices=24, limit=0, **fm4)
    await a.send(setp(0, cpuLimit=limit_was))
    await asyncio.sleep(3)
    high = await play(f"the same, CPU limit back at {40 + 60 * limit_was:.0f}%", voices=24, limit=0, **fm4)
    check("CPU limit 40%: voices are taken away and the load settles near it", low["voices"] < high["voices"] and 28 < low["cpu"] < 45,
          f"{low['voices']} voices at {low['cpu']}%, against {high['voices']} at {high['cpu']}%")
    check("16 plucked strings all sound", m["voices"] == 16, str(m["voices"]))
    # A preset arriving while 24 voices play: every envelope of a channel changes in one block.
    for ch in range(CHANNELS):
        await a.send(setp(ch, **{**DRY, "release": 0.2, "o1Wave": 2, "o2Wave": 2, "o3Wave": 2, **three}))
    await asyncio.sleep(0.1)
    for i in range(24):
        await a.send(bytes([1, i % CHANNELS, 36 + 2 * i, 100]))
    await asyncio.sleep(0.5)
    await drain(a)
    drops, top = meter(await recv_until(a, 0x90))["drop"], 0
    envs = [f"{e}{k}" for e in ("f", "e1", "e2", "f1", "f2", "f3", "f4") for k in ("Attack", "Decay", "Sustain", "Release")]
    for n in range(10):
        await a.send(setp(n % CHANNELS, decay=0.3 + 0.03 * n, l1Rate=0.3 + 0.03 * n, l2Rate=0.3 + 0.03 * n, plDecay=0.3 + 0.03 * n,
                          **{k: 0.3 + 0.03 * n for k in envs}))
        for _ in range(3):
            m = meter(await recv_until(a, 0x90))
            top = max(top, m["peak"])
    await a.send(bytes([5]))
    await asyncio.sleep(0.8)
    print(f"        a preset change with 24 voices playing: worst block {top:.1f}%, dropouts {m['drop'] - drops}")
    check("a preset change with 24 voices playing causes no dropout", m["drop"] == drops, f"worst block {top:.1f}%")

    # Wavetable. The tables are in PSRAM, which is only fast for what its small cache holds, so the
    # cost depends on how many different waves are being read at once: one table at rest is the
    # least, 8 channels each sweeping through a table of its own the most.
    wt = dict(mode=3, **three)
    await play("Wavetable, 3 oscillators, at rest", limit=70, **wt, wtTable=1, wtPos=1)
    await play("Wavetable, 3 oscillators, between frames", limit=70, **wt, wtTable=1, wtPos=0.5)
    await play("Wavetable, 8 tables, all sweeping", limit=70, **wt, wtPos=0.5, m2Src=1, m2Dst=13, m2Amt=1,
               each=lambda ch: dict(wtTable=2 * ch, l1Rate=0.5 + 0.05 * ch))
    for ch in range(CHANNELS):
        await a.send(setp(ch, **saved[ch]))

    if SOAK:
        print(f"Soak: 24 three-saw voices on 8 channels for {SOAK} s, vibrato and a filter LFO running")
        soak = dict(DRY, o1Wave=2, o2Wave=2, o3Wave=2, **three, release=0.3, cutoff=0.6, modWheel=0.5,
                    m1Src=7, m1Dst=1, m1Amt=0.55, m2Src=2, m2Dst=5, m2Amt=0.6)
        for ch in range(CHANNELS):
            await a.send(setp(ch, **{**soak, "echoSend": saved[ch]["echoSend"], "reverbSend": saved[ch]["reverbSend"]}))
        await drain(a)
        start = meter(await recv_until(a, 0x90))["drop"]
        end = asyncio.get_event_loop().time() + SOAK
        top_cpu = top_peak = 0
        cpus = []
        step = 0
        while asyncio.get_event_loop().time() < end:
            # retrigger a different chord every 4 s so envelopes, stealing and tails all run
            await a.send(bytes([5]))
            for i in range(24):
                await a.send(bytes([1, i % CHANNELS, 36 + (2 * i + 5 * step) % 48, 100]))
            step += 1
            for _ in range(40):
                m = meter(await recv_until(a, 0x90))
                cpus.append(m["cpu"]); top_cpu = max(top_cpu, m["cpu"]); top_peak = max(top_peak, m["peak"])
        drops = m["drop"] - start
        await a.send(bytes([5]))
        for ch in range(CHANNELS):
            await a.send(setp(ch, **saved[ch]))
        print(f"        CPU average {sum(cpus) / len(cpus):.1f}%, highest 0.1 s average {top_cpu:.1f}%, worst single block {top_peak:.1f}%")
        check("soak: CPU stayed under 70%", top_cpu < 70, f"{top_cpu:.1f}%")
        check("soak: no dropouts", drops == 0, f"{drops}")

    if SEQ_SOAK:
        await seq_soak(a, SEQ_SOAK, before)
    if SONG_SOAK:
        await seq_soak(a, SONG_SOAK, before, song=True)

    await a.close()
    await b.close()
    print("\nAll checks passed." if not failures else f"\n{len(failures)} FAILED: " + "; ".join(failures))
    sys.exit(1 if failures else 0)


asyncio.run(main())
