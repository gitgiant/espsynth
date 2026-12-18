"""The device test's checks of the browser output (MSG_LISTEN, MSG_AUDIO). Part of tools/device_test.py
(run that; --only listen runs just these). It turns the Browser output on, listens as a page would for a
few seconds, and puts the setting back. Nothing is played: in a silent run the frames are all zero.
"""
from dt_common import *

AUDIO, FRAMES = 0x97, 512


async def audio_for(ws, secs):
    """The MSG_AUDIO messages that arrive in `secs`, and the last meter seen."""
    got, last, end = [], None, asyncio.get_event_loop().time() + secs
    while (left := end - asyncio.get_event_loop().time()) > 0:
        try:
            m = await asyncio.wait_for(ws.recv(), left)
        except asyncio.TimeoutError:
            break
        if m[0] == AUDIO:
            got.append(m)
        elif m[0] == 0x90:
            last = meter(m)
    return got, last


async def listen_checks(a, b, before):
    print("Browser output")
    was = before[0]["outBrowser"]
    await drain(a)
    drop0 = meter(await recv_until(a, 0x90))["drop"]
    await a.send(setp(0, outBrowser=1))
    got, _ = await audio_for(a, 0.5)
    check("nothing is sent to a page that has not asked", not got, f"{len(got)} messages")
    await a.send(bytes([8, 1]))
    # The changed setting is written to flash 3 s later (the synth being silent), which holds the
    # web loop up for about 0.25 s and leaves a gap in the (silent) stream: measure after it.
    await audio_for(a, 4.5)
    secs = 4
    (got, m), (other, _) = await asyncio.gather(audio_for(a, secs), audio_for(b, secs))
    frames = len(got) * FRAMES
    check(f"{secs} s of sound arrive in {secs} s", abs(frames - secs * RATE) < 0.08 * secs * RATE, f"{frames / RATE:.2f} s in {len(got)} messages")
    check("each message is 512 stereo frames at 44.1 kHz", all(len(x) == 8 + 4 * FRAMES and x[2:4] == struct.pack("<H", RATE // 10) for x in got))
    counts = [struct.unpack("<I", x[4:8])[0] for x in got]
    gaps = [(q - p) - FRAMES for p, q in zip(counts, counts[1:]) if q - p != FRAMES]
    check("no frames are left out", not gaps, f"{len(gaps)} gaps, {sum(gaps)} frames" if gaps else "")
    check("the other page gets none", not other, f"{len(other)} messages")
    check("sending it makes no dropouts", m and m["drop"] == drop0, f"{m['drop'] - drop0 if m else '?'} more; CPU {m['cpu'] if m else '?'}%")
    if not LOUD:
        check("in a silent run the frames are silence", all(not any(x[8:]) for x in got))
    await a.send(setp(0, outBrowser=0))
    await audio_for(a, 0.3)
    got, _ = await audio_for(a, 0.5)
    check("Browser off stops it", not got, f"{len(got)} messages")
    await a.send(setp(0, outBrowser=1))
    got, _ = await audio_for(a, 1)
    check("Browser on starts it again", len(got) > 40, f"{len(got)} messages")
    await a.send(bytes([8, 0]))
    await audio_for(a, 0.3)
    got, _ = await audio_for(a, 0.5)
    check("a page that says stop gets no more", not got, f"{len(got)} messages")
    await a.send(setp(0, outBrowser=was))
    await drain(b)
