"""The device test's recording checks (phase 4a). Part of tools/device_test.py (run that; --only rec runs
just these; --rec-soak SECONDS sets how long the overdub loop runs, 20 by default).

The open song is downloaded first and put back at the end (also when a check fails half way; a copy
goes to tools/out/rec_backup.sng). Silent like the rest: connection A asked for silence at the amp.
MIDI notes go in over the COM port (raw MIDI bytes, as midi_bridge.py sends them) if it is free."""
import random
import time
from dt_common import *
from dt_files import OUT, http_get, put_back, song_msg

REC_SOAK = int(sys.argv[sys.argv.index("--rec-soak") + 1]) if "--rec-soak" in sys.argv else 20
PORT = sys.argv[sys.argv.index("--port") + 1] if "--port" in sys.argv else "COM11"
CH = 7                                  # channel 8
BPM = 120
TPS = BPM / 60 * 96                     # ticks a second
L = 384                                 # pattern 16 is one bar while recording: 2 s a pass


class Inbox:
    """Keeps what connection B is sent (recorded notes, playlist edits, automations, knobs, playhead)."""
    KEEP = (0x94, 0x23, 0x25, 0x03, 0x92, 0x21, 0x83, 0x90)

    def __init__(self, ws):
        self.ws, self.msgs = ws, []
        self.task = asyncio.create_task(self.run())

    async def run(self):
        try:
            async for m in self.ws:
                if isinstance(m, bytes) and m[0] in self.KEEP:
                    self.msgs.append((time.perf_counter(), m))
        except Exception:
            pass

    def take(self, typ):
        got = [m for _, m in self.msgs if m[0] == typ]
        self.msgs = [x for x in self.msgs if x[1][0] != typ]
        return got

    def clear(self):
        self.msgs = []

    async def head(self, want, timeout=4.0):
        """Waits for a playhead whose recording flags satisfy want(flags)."""
        end = time.perf_counter() + timeout
        while time.perf_counter() < end:
            for _, m in self.msgs:
                if m[0] == 0x92 and len(m) > 20 and want(m[20]):
                    return m[20]
            await asyncio.sleep(0.02)
        return None


def rec_notes(msgs):
    """MSG_REC_NOTES: [(pattern, group, exact start in ticks, [notes])]."""
    out = []
    for m in msgs:
        pattern, group, exact8 = struct.unpack("<BHi", m[1:8])
        out.append((pattern, group, exact8 / 256, [struct.unpack("<HHBBBBbb", m[o:o + 10]) for o in range(8, len(m) - 9, 10)]))
    return out


async def sync(a, n=15):
    """The board's clock as a page learns it: (offset in µs, board µs and position heard at the quickest answer)."""
    best = None
    for i in range(n):
        t0 = time.perf_counter()
        await a.send(bytes([0x27, 0]) + struct.pack("<I", i))
        while True:
            m = await recv_until(a, 0x93)
            if struct.unpack("<I", m[1:5])[0] == i:
                break
        t1 = time.perf_counter()
        _, board, pos8 = struct.unpack("<IIi", m[1:13])
        rtt = t1 - t0
        if best is None or rtt < best[0]:
            best = (rtt, board - (t0 + rtt / 2) * 1e6, (t0 + t1) / 2, pos8)
        await asyncio.sleep(0.03)
    rtt, offset, at, pos8 = best
    return dict(rtt=rtt, offset=offset, at=at, tick=pos8 / 256)


def board_us(clock, t):
    return round(t * 1e6 + clock["offset"]) % 2 ** 32


def when(clock, tick, after, loop=L):
    """The next PC time after `after` at which `tick` (in the loop) is heard."""
    t = clock["at"] + (tick - clock["tick"]) / TPS
    n = max(0, int((after - t) * TPS / loop) + 1) if t <= after else 0
    return t + n * loop / TPS


def note_on(ch, key, vel, stamp):
    return bytes([0x01, ch, key, vel]) + struct.pack("<I", stamp)


def note_off(ch, key, stamp):
    return bytes([0x02, ch, key]) + struct.pack("<I", stamp)


def ms_off(got, want, loop=L):
    d = (got - want + loop / 2) % loop - loop / 2
    return d / TPS * 1000


async def rec_checks(a, b, before):
    print("Recording (pattern 16 on channel 8 at 120 bpm; the open song is put back at the end)")
    code, backup = http_get("/song.sng")
    if code != 200:
        check("the open song downloads first", False, f"HTTP {code}")
        return
    OUT.mkdir(exist_ok=True)
    (OUT / "rec_backup.sng").write_bytes(backup)
    box = None
    try:
        await a.send(song_msg(0x16))                                  # an empty song (sounds stay)
        await recv_until(a, 0x80, 10)
        await asyncio.sleep(1.0)
        await drain(a)
        await drain(b)
        box = Inbox(b)
        await a.send(setp(0, tempo=tempo_knob(BPM)))
        await a.send(bytes([0x21, PAT, 1]))
        await a.send(bytes([0x22, 2, PAT]))
        await asyncio.sleep(0.3)
        await pattern_mode(a, box)
        await knob_checks(a, box)
        await song_mode(a, box)
    finally:
        await a.send(bytes([0x26, 0, 0]))
        await a.send(bytes([0x22, 0, 0]))
        if box:
            box.task.cancel()
        await asyncio.sleep(0.3)
        check("the open song is put back as it was", await put_back(a, backup))


async def pattern_mode(a, box):
    await a.send(bytes([0x26, 0, 1]))
    check("Record lights on the other page", await box.head(lambda f: f & 1) is not None)
    box.clear()
    await a.send(bytes([0x22, 1, PAT, 0, 0]))
    check("Play counts in first", await box.head(lambda f: f & 2, 2) is not None)
    # The click is there (in the output the snapshot sees; the amp gets silence).
    clicks = 0
    for _ in range(8):
        await a.send(bytes([0x06]))
        m = await recv_until(a, 0x91, 3)
        x = np.frombuffer(m[3:], dtype="<i2").astype(float) / 32768
        clicks = max(clicks, float(np.max(np.abs(x))))
        if clicks > 0.05:
            break
    check("the count-in clicks (seen in a snapshot; the amp gets nothing)", clicks > 0.05, f"peak {clicks:.3f}")
    check("then it records", await box.head(lambda f: f & 4 and not f & 2, 3) is not None)
    clock = await sync(a)
    print(f"        clock: quickest ping {clock['rtt'] * 1000:.1f} ms")

    # MIDI over the COM port: sent at known moments, compared with where they landed.
    try:
        import serial
        port = serial.Serial()
        port.port, port.baudrate, port.dtr, port.rts = PORT, 115200, False, False
        port.open()
    except Exception as e:
        port = None
        print(f"        MIDI over {PORT} skipped: {e}")
    if port:
        box.take(0x94)
        targets = [(48 + i, 20 + 45 * i + random.random() * 30) for i in range(8)]
        for key, tick in targets:
            t = when(clock, tick, time.perf_counter() + 0.2)
            while time.perf_counter() < t:
                pass
            port.write(bytes([0x90 | CH, key, 100]))
            port.flush()
            await asyncio.sleep(0.05)
            port.write(bytes([0x80 | CH, key, 0]))
            port.flush()
        await asyncio.sleep(0.3)
        port.close()
        got = {n[0][3]: exact for _, _, exact, n in rec_notes(box.take(0x94))}
        errs = [ms_off(got[k], tick) for k, tick in targets if k in got]
        check("every MIDI note is recorded", len(errs) == len(targets), f"{len(errs)} of {len(targets)}")
        if errs:
            mean = sum(errs) / len(errs)
            spread = max(abs(e - mean) for e in errs)
            print(f"        MIDI notes land {mean:+.2f} ms from where they were sent (the COM port's own lag), each within {spread:.2f} ms of that")
            check("MIDI notes keep their timing within 1 ms (raw, nothing quantized)", spread <= 1.0, f"{spread:.2f} ms")
            check("and land within 5 ms of where they were sent", abs(mean) <= 5, f"{mean:+.2f} ms")

    # Page notes, stamped, sent late by up to 80 ms (Wi-Fi lag): they still land where they were played.
    box.take(0x94)
    targets = [(72 + i, 15 + 45 * i + random.random() * 30) for i in range(8)]
    for key, tick in targets:
        t = when(clock, tick, time.perf_counter() + 0.2)
        stamp = board_us(clock, t)
        await asyncio.sleep(max(0, t - time.perf_counter()) + random.random() * 0.08)
        await a.send(note_on(CH, key, 100, stamp))
        await a.send(note_off(CH, key, (stamp + 60000) % 2 ** 32))
    await asyncio.sleep(0.3)
    got = {n[0][3]: exact for _, _, exact, n in rec_notes(box.take(0x94))}
    errs = [abs(ms_off(got[k], tick)) for k, tick in targets if k in got]
    check("every page note is recorded", len(errs) == len(targets), f"{len(errs)} of {len(targets)}")
    check("page notes sent up to 80 ms late land within 10 ms of where they were played", errs and max(errs) <= 10,
          f"worst {max(errs) if errs else 0:.1f} ms")

    # Overdub: notes every pass; nothing lost, each pass its own group.
    box.take(0x94)
    sent = []
    box.take(0x90)
    t_end = time.perf_counter() + REC_SOAK
    i = 0
    resync = time.perf_counter() + 3
    while time.perf_counter() < t_end:
        if time.perf_counter() > resync:
            clock = await sync(a, 4)
            resync = time.perf_counter() + 3
        key, tick = 24 + i % 96, (10 + i * 37) % 370
        t = when(clock, tick, time.perf_counter() + 0.1)
        await asyncio.sleep(max(0, t - time.perf_counter()))
        while time.perf_counter() < t:                            # Windows' asyncio can wake up to 15 ms early
            await asyncio.sleep(0)
        stamp = board_us(clock, t)
        await a.send(note_on(CH, key, 90, stamp))
        await a.send(note_off(CH, key, (stamp + 30000) % 2 ** 32))
        sent.append((key, round(tick)))
        i += 1
    await asyncio.sleep(0.5)
    rec = rec_notes(box.take(0x94))
    groups = {g for _, g, _, _ in rec}
    passes = REC_SOAK / (L / TPS)
    pats = await read_patterns_now()
    have = {(n[3], n[0]) for n in pats[PAT][1] if n[2] == CH}
    lost = [s for s in sent if not any((s[0], s[1] + d) in have for d in (-1, 0, 1))]
    drops = [meter(m)["drop"] for _, m in box.msgs if m[0] == 0x90]
    box.take(0x90)
    check(f"overdub for {REC_SOAK} s: every note sent is in the pattern", not lost, f"{len(sent)} sent, {len(lost)} missing")
    check("no dropouts while overdubbing", len(drops) > 5 and drops[-1] == drops[0], f"{drops[-1] - drops[0] if drops else '?'}")
    check("each pass is one group (one undo step)", abs(len(groups) - passes) <= 2, f"{len(groups)} groups in about {passes:.0f} passes")


async def read_patterns_now():
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    try:
        return await read_patterns(c)
    finally:
        await c.close()


async def knob_checks(a, box):
    # Still recording in Pattern mode: a cutoff sweep over one pass.
    cut = ID["cutoff"]
    box.take(0x23)
    box.take(0x25)
    for i in range(41):
        await a.send(setp(CH, cutoff=i / 40))
        await asyncio.sleep(L / TPS / 41)
    await a.send(bytes([0x26, 0, 0]))
    await a.send(bytes([0x22, 0, 0]))
    await asyncio.sleep(0.5)
    clips = [struct.unpack("<IHHBBBB", m[o + 1:o + 13]) for m in box.take(0x23) for o in range(2, len(m) - 12, 13) if m[o] == 1]
    auto_clip = [c for c in clips if c[4] == 1]
    pat_clip = [c for c in clips if c[4] == 0 and c[5] == PAT]
    check("a knob moved while recording gets an automation clip under the pattern's clip",
          auto_clip and pat_clip and auto_clip[0][0] == pat_clip[0][0], f"{clips}")
    autos = box.take(0x25)
    last = autos[-1] if autos else b""
    pts = [struct.unpack("<HH", last[o:o + 4]) for o in range(6, len(last) - 3, 4)]
    # The sweep began part-way through the pass, so in loop order it wraps: start from its lowest point.
    lo = min(range(len(pts)), key=lambda k: pts[k][1]) if pts else 0
    pts = pts[lo:] + pts[:lo]
    rising = len(pts) > 8 and all(q[1] >= p[1] for p, q in zip(pts, pts[1:]))
    check("the automation is channel 8's cutoff, rising", last and last[2] == CH and last[3] == cut and rising, f"{len(pts)} points")
    # Played back: the knob follows it in Pattern mode, and in Song mode.
    for song in (False, True):
        await a.send(setp(CH, cutoff=0.5))
        box.take(0x03)
        await a.send(song_play(auto_clip[0][0] if auto_clip else 0) if song else bytes([0x22, 1, PAT, 0, 0]))
        await asyncio.sleep(L / TPS + 0.3)
        await a.send(bytes([0x22, 0, 0]))
        vals = [struct.unpack("<f", m[o + 1:o + 5])[0] for m in box.take(0x03) if m[1] == CH for o in range(2, len(m) - 4, 5) if m[o] == cut]
        check(f"the sweep plays back in {'Song' if song else 'Pattern'} mode (the knob follows)",
              len(vals) > 5 and min(vals) < 0.2 and max(vals) > 0.8, f"{len(vals)} moves, {min(vals, default=0):.2f}..{max(vals, default=0):.2f}")
        await asyncio.sleep(0.3)


async def song_mode(a, box):
    box.take(0x23)
    box.take(0x94)
    box.take(0x92)                                                # old playheads (Pattern mode's take) would pass head() at once
    await a.send(bytes([0x26, 0, 1]))
    await a.send(song_play(0))
    check("Song mode: counts in, then records", await box.head(lambda f: f & 4 and not f & 2, 4) is not None)
    clock = await sync(a, 8)
    for key, tick in ((60, 30), (62, BAR + 50), (64, 2 * BAR + 100)):
        t = clock["at"] + (tick - clock["tick"]) / TPS
        await asyncio.sleep(max(0, t - time.perf_counter()))
        stamp = board_us(clock, t)
        await a.send(note_on(CH, key, 100, stamp))
        await a.send(note_off(CH, key, (stamp + 100000) % 2 ** 32))
    await asyncio.sleep(0.5)
    await a.send(bytes([0x22, 0, 0]))
    await asyncio.sleep(0.5)
    await a.send(bytes([0x26, 0, 0]))
    rec = rec_notes(box.take(0x94))
    pats = {p for p, _, _, _ in rec}
    clips = [struct.unpack("<IHHBBBB", m[o + 1:o + 13]) for m in box.take(0x23) for o in range(2, len(m) - 12, 13) if m[o] == 1]
    p = next(iter(pats)) if len(pats) == 1 else None
    mine = [c for c in clips if c[4] == 0 and c[5] == p]
    check("Song mode: the take goes into a new pattern", p is not None and p != PAT and len(rec) == 3, f"patterns {pats}, {len(rec)} notes")
    check("with a clip from bar 1, cut to the 3 bars that have notes", mine and mine[0][0] == 0 and mine[-1][1] == 3 * BAR,
          f"{mine[-1] if mine else None}")
