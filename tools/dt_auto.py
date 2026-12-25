"""The device test's automation checks (phase 3b). Part of tools/device_test.py (run that)."""
from dt_common import *

AUTO = 31                      # the checks use the last automation and put it back empty


def auto_msg(index, ch, param, length, pts):
    """MSG_AUTO: points are (tick, value 0..1)."""
    return bytes([0x25, index, ch, param]) + struct.pack("<H", length) + \
        b"".join(struct.pack("<HHbB", t, round(v * 65535), 0, 0) for t, v in pts)


async def new_page_auto(index, timeout=2.0):
    """What a page that connects now is told about automation `index` (None: nothing, i.e. empty)."""
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    found = None
    end = asyncio.get_event_loop().time() + timeout
    try:
        while (left := end - asyncio.get_event_loop().time()) > 0:
            try:
                m = await asyncio.wait_for(c.recv(), left)
            except asyncio.TimeoutError:
                break
            if isinstance(m, bytes) and m[0] == 0x25 and m[1] == index:
                found = m
                break
    finally:
        await c.close()
    return found


async def automation_checks(a, b, before):
    print("Automation (automation 32 on track 16: channel 8's cutoff; the other tracks muted while it plays)")
    ch, cut = 7, ID["cutoff"]
    pts = [(0, 0.2), (4 * BAR, 0.8)]                                   # a ramp over 4 bars
    msg = auto_msg(AUTO, ch, cut, 4 * BAR, pts)
    await drain(b)
    await a.send(msg)
    got = await recv_until(b, 0x25)
    check("an automation reaches the other page as it was sent", got == msg)
    check("a new page gets the automation", await new_page_auto(AUTO) == msg)
    bad = auto_msg(AUTO, 11, cut, 4 * BAR, pts)                        # there are 11 strips, 0 to 10
    await drain(a)
    await a.send(bad)
    got = await recv_until(a, 0x25)
    check("a bad automation is refused and the sender gets the board's back", got == msg)

    mute_was, clips_was = await new_page_playlist()
    S = -(-max([cl[0] + cl[1] for cl in clips_was] + [0]) // BAR) * BAR
    clip = struct.pack("<IHHBBBB", S, 4 * BAR, 0, TRACK, 1, AUTO, 0)   # kind 1: automation
    await a.send(bytes([0x23, 0, 1]) + clip)
    await a.send(mute_msg(0xFFFF & ~(1 << TRACK)))
    _, clips = await new_page_playlist()
    check("an automation clip goes on the playlist", (S, 4 * BAR, 0, TRACK, 1, AUTO, 0) in clips)

    bpm = 120
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    await a.send(setp(ch, cutoff=0.5))
    await asyncio.sleep(0.2)
    await drain(b)
    await b.send(song_play(S))
    # Page b only listens: the knob's values come in MSG_PARAMS, the place in MSG_PLAYHEAD.
    seen, tick = [], None
    end = asyncio.get_event_loop().time() + 3.0
    while asyncio.get_event_loop().time() < end:
        try:
            m = await asyncio.wait_for(b.recv(), 0.5)
        except asyncio.TimeoutError:
            continue
        if not isinstance(m, bytes):
            continue
        if m[0] == 0x92:
            h = playhead(m)
            if h["on"] and h["song"]:
                tick = h["tick"]
        elif m[0] == 0x03 and m[1] == ch:
            for o in range(2, len(m) - 4, 5):
                if m[o] == cut:
                    seen.append((tick, struct.unpack("<f", m[o + 1:o + 5])[0]))
    await a.send(bytes([0x22, 0, 0]))                                  # stop
    vals = [v for _, v in seen]
    check("the knob follows the clip: about 10 values a second", len(vals) >= 20, f"{len(vals)} in 3 s")
    check("... rising, as the line does", all(y >= x for x, y in zip(vals, vals[1:])) and vals and vals[-1] > vals[0],
          f"{vals[0]:.3f} to {vals[-1]:.3f}" if vals else "none")
    # Each value is the line's at the block before the next meter: within 1/10 s (19 ticks) of the playhead after it.
    errs = []
    for k in range(1, len(seen)):
        t = seen[k][0]
        if t is None or t < S:
            continue
        want = 0.2 + 0.6 * min(1, (t - S) / (4 * BAR))
        errs.append(abs(seen[k][1] - want))
    check("... and on the line (within 0.02, a tenth of a second)", errs and max(errs) < 0.02,
          f"largest difference {max(errs):.4f}" if errs else "no playhead")
    await asyncio.sleep(0.3)
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    st = None
    while st is None:
        m = await recv_until(c, 0x81)
        if m[1] == ch:
            st = state_of(m)
    await c.close()
    check("after stopping the cutoff stays where the clip left it", vals and abs(st["cutoff"] - vals[-1]) < 0.01,
          f"{st['cutoff']:.3f}")

    # Put it all back.
    await a.send(bytes([0x23, 0, 0]) + struct.pack("<IHHBBBB", S, 1, 0, TRACK, 0, 0, 0))
    await a.send(mute_msg(mute_was))
    await a.send(auto_msg(AUTO, 0, ID["cutoff"], BAR, []))
    await a.send(setp(0, tempo=before[0]["tempo"]))
    await a.send(setp(ch, **before[ch]))
    await asyncio.sleep(0.3)   # let the board take them before a new page looks (Wi-Fi can lag 100+ ms)
    mute, clips = await new_page_playlist()
    check("the playlist and automation are put back", sorted(clips) == sorted(clips_was) and mute == mute_was
          and await new_page_auto(AUTO, 1.0) is None, f"{len(clips)} clips")
