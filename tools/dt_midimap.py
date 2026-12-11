"""The device test's MIDI mapping checks (midimap.h). Part of tools/device_test.py (run that;
--only midimap runs just these).

MIDI goes in as raw bytes on the board's COM port (as midi_bridge.py sends it), so nothing else may
have the port open. Only controls the test has mapped are sent: a mapped note is taken by its
mapping and plays nothing. It uses channel 3 and puts back its settings and the board's mappings.
"""
import serial
from dt_common import *

PORT = "COM10"
CH = 2                                         # synth channel 3


def mapping(src, num, midi_ch, kind, target, ch, curve=0, lo=0.0, hi=1.0):
    return bytes([src, num, midi_ch, kind, target, ch, curve, 0]) + struct.pack("<ff", lo, hi)


def map_msg(maps):
    return bytes([0x28, 0]) + b"".join(maps)


async def params_for(ws, secs=0.6):
    """Every parameter change heard in `secs`: [(channel, {name: value})]."""
    got, end = [], asyncio.get_event_loop().time() + secs
    while (left := end - asyncio.get_event_loop().time()) > 0:
        try:
            m = await asyncio.wait_for(ws.recv(), left)
        except asyncio.TimeoutError:
            break
        if m[0] == 0x03:
            got.append((m[1], params_in(m)))
    return got


async def first(ws, typ, secs=1.0):
    try:
        return await recv_until(ws, typ, secs)
    except asyncio.TimeoutError:
        return None


async def map_seen(ws, want, secs=2.0):
    """True once `ws` is sent the table `want` (it may still have older ones queued)."""
    end = asyncio.get_event_loop().time() + secs
    while (left := end - asyncio.get_event_loop().time()) > 0:
        m = await first(ws, 0x28, left)
        if m == want:
            return True
    return False


async def midimap_checks(a, b, before):
    print("MIDI mappings (MIDI on the COM port)")
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    original = await first(c, 0x28, 5)
    await c.close()
    check("a page that connects gets the mappings", original is not None and (len(original) - 2) % 16 == 0,
          f"{(len(original) - 2) // 16 if original else '-'} mappings")
    if original is None:
        return
    port = serial.Serial()
    port.port, port.baudrate, port.dtr, port.rts, port.timeout = PORT, 115200, False, False, 0.2
    port.open()

    async def midi(*data):
        port.write(bytes(data))
        await asyncio.sleep(0.05)

    try:
        cutoff, reverb, reso, drive = ID["cutoff"], ID["reverbSend"], ID["resonance"], ID["drvOn"]
        test = [
            mapping(0, 20, 255, 0, cutoff, CH, 0, 0.2, 0.6),    # CC20 any channel: cutoff 0.2..0.6
            mapping(0, 20, 255, 0, reverb, CH, 0, 0.0, 0.5),    # and the reverb send (one knob, two targets)
            mapping(0, 21, 0, 0, reso, CH, 2, 1.0, 0.0),        # CC21 on MIDI ch 1 only: resonance, Exp, inverted
            mapping(1, 36, 9, 0, drive, CH),                    # note 36 on MIDI ch 10: Drive on/off
            mapping(0, 23, 255, 1, 1, 255),                     # CC23: Record (an action)
        ]
        await a.send(map_msg(test))
        check("the other page hears the new mappings", await map_seen(b, map_msg(test)))
        c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
        got = await first(c, 0x28, 5)
        await c.close()
        check("and so does a page that connects now", got == map_msg(test))

        await a.send(map_msg([mapping(0, 1, 255, 0, 250, 0)]))       # no such parameter
        back = await map_seen(a, map_msg(test))
        check("a table with a bad mapping is refused: the page gets the board's back", back)

        await drain(b)
        await midi(0xB0, 20, 127)
        changes = await params_for(b)
        check("CC20 at 127 moves both of its targets to their To", (CH, {"cutoff": 0.6}) in changes and (CH, {"reverbSend": 0.5}) in changes, str(changes))
        await midi(0xB5, 20, 0)                                       # MIDI channel 6: the mapping takes any
        changes = await params_for(b)
        check("CC20 at 0 on another MIDI channel: their From", (CH, {"cutoff": 0.2}) in changes and (CH, {"reverbSend": 0.0}) in changes, str(changes))
        await midi(0xB0, 20, 64)
        changes = await params_for(b)
        check("CC20 at 64: part way", (CH, {"cutoff": round(0.2 + 0.4 * 64 / 127, 3)}) in changes, str(changes))
        await midi(0xB0, 21, 64)
        changes = await params_for(b)
        check("CC21 (Exp, From 1 To 0) at 64", (CH, {"resonance": round(1 - (64 / 127) ** 2, 3)}) in changes, str(changes))
        await midi(0xB1, 21, 64)
        changes = await params_for(b)
        check("CC21 on MIDI channel 2 does nothing (mapped to channel 1 only)", not changes, str(changes))

        await a.send(setp(CH, drvOn=0))
        await drain(b)
        await midi(0x99, 36, 100); await midi(0x89, 36, 0)
        changes = await params_for(b)
        check("a pad (note 36, MIDI ch 10) turns Drive on", (CH, {"drvOn": 1.0}) in changes, str(changes))
        await midi(0x99, 36, 100); await midi(0x99, 36, 0)
        changes = await params_for(b)
        check("and off again", (CH, {"drvOn": 0.0}) in changes, str(changes))

        await drain(b)
        await midi(0xB0, 20, 100)
        heard = await first(b, 0x95)
        check("pages hear that a mapped control moved (for its blink)", heard is not None and list(heard[1:6]) == [0, 20, 0, 100, 0],
              str(list(heard)) if heard else "nothing")

        # Learning: the page waiting is told of the next control, and the synth does not act on it.
        await a.send(bytes([0x29, 0, 1]))
        await asyncio.sleep(0.2)
        await drain(a); await drain(b)
        await midi(0xB3, 20, 5)
        heard = await first(a, 0x95)
        check("while a page learns, it hears the control moved", heard is not None and list(heard[1:6]) == [0, 20, 3, 5, 1],
              str(list(heard)) if heard else "nothing")
        changes = await params_for(b, 0.4)
        check("and the mapping does not act on it", not changes, str(changes))
        await a.send(bytes([0x29, 0, 0]))
        await asyncio.sleep(0.2)
        await drain(b)
        await midi(0xB0, 20, 127)
        changes = await params_for(b)
        check("after learning, the mapping works again", (CH, {"cutoff": 0.6}) in changes, str(changes))

        # An action goes to the page that sent something last (a).
        await a.send(bytes([0x29, 0, 0]))
        await asyncio.sleep(0.2)
        await drain(a); await drain(b)
        await midi(0xB0, 23, 127)
        act = await first(a, 0x96)
        check("a CC button rising past 64 sends Record to the page last used", act is not None and act[1] == 1, str(list(act)) if act else "nothing")
        check("and not to the other page", await first(b, 0x96, 0.3) is None)
        await midi(0xB0, 23, 120)
        check("it does not fire again until it has gone below 64", await first(a, 0x96, 0.4) is None)
        await midi(0xB0, 23, 0); await midi(0xB0, 23, 127)
        check("then it does", await first(a, 0x96) is not None)

        # Saved on the board: it writes /midimap.txt once things have been quiet for 3 s.
        port.reset_input_buffer()
        text, end = b"", asyncio.get_event_loop().time() + 8
        while b"/midimap.txt" not in text and asyncio.get_event_loop().time() < end:
            await asyncio.sleep(0.25)
            text += port.read(4096)
        line = next((l for l in text.decode(errors="replace").splitlines() if "/midimap.txt" in l), "")
        check("the board saves the mappings to flash", "written" in line, line.strip())
    finally:
        port.close()
        await a.send(original)
        await a.send(setp(CH, **{k: before[CH][k] for k in ("cutoff", "reverbSend", "resonance", "drvOn")}))
        await asyncio.sleep(0.5)
        c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
        got = await first(c, 0x28, 5)
        await c.close()
        check("the board's mappings are put back", got == original)
