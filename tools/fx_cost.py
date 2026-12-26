"""What each effect costs on the board, and what a full mixer does to it. Silent; puts the settings back.

    python tools/fx_cost.py [host]

Plays one note on each of the 8 channels with an effect in every chain and reads the page's CPU meter.
Needs: pip install websockets numpy
"""
import asyncio
import websockets
from dt_common import CHANNELS, DRY, HOST, avg_meter, recv_until, setp, exact_state

STRIPS = 12
EFFECTS = ["drvOn", "eqOn", "cpOn", "choOn", "echoOn", "reverbOn", "fltOn", "phsOn", "flgOn", "crsOn", "limOn", "trmOn"]
NAMES = ["Distortion", "EQ", "Compressor", "Chorus", "Echo", "Reverb", "Filter", "Phaser", "Flanger", "Bitcrusher", "Limiter", "Tremolo"]
SENDS = dict(echoSend=0.3, reverbSend=0.3)
EMPTY = {f"fx{i}": 0 for i in range(1, 7)}


def chain(*effects):
    slots = {f"fx{i + 1}": e for i, e in enumerate(effects)}
    return {**EMPTY, **{name: 0 for name in EFFECTS}, **slots, **{EFFECTS[e - 1]: 1 for e in effects}, **SENDS}


async def main():
    async with websockets.connect(f"ws://{HOST}:81/", max_size=None) as ws:
        before = {}
        while len(before) < STRIPS:
            m = await recv_until(ws, 0x81, 8)
            before[m[1]] = exact_state(m)
        await ws.send(bytes([7, 1]))           # silence
        try:
            async def play(label, voices=8, fx=(), master=(), **values):
                for ch in range(CHANNELS):
                    await ws.send(setp(ch, **{**DRY, "o1Wave": 2, "release": 0.2, **chain(), **values}))
                    await asyncio.sleep(0.03)
                for strip in (9, 10):
                    await ws.send(setp(strip, **chain(*fx[strip - 9:strip - 8])))
                await ws.send(setp(10, **chain(*master)))
                for i in range(voices):
                    await ws.send(bytes([1, i % CHANNELS, 40 + 3 * i, 100]))
                await asyncio.sleep(0.6)
                m = await avg_meter(ws, 13)
                print(f"{label:34} {m['voices']:2} voices  cpu {m['cpu']:5.1f}%  peak {m['peak']:5.1f}%  second {m['second']:5.1f}%  effects {m['inserts']:5.1f}%  late {m['drop']}", flush=True)
                await ws.send(bytes([5]))
                await asyncio.sleep(0.4)

            await play("no effects")
            for n, name in enumerate(NAMES, 1):
                await play(f"{name} on 8 channels", **chain(n))
            await play("sends to echo and reverb on FX", fx=(5, 6), send1=0.5, send2=0.5)
            await play("Limiter on the master", master=(11,))
            await play("EQ, compressor, limiter on it", master=(2, 3, 11))
            for count in (2, 3, 4, 6):
                await play(f"{count} effects on 8 channels", voices=16, fx=(5, 6), send1=0.5, send2=0.5, **chain(*(1, 2, 3, 4, 8, 9)[:count]))
        finally:
            await ws.send(bytes([5]))
            for strip, values in before.items():
                await ws.send(setp(strip, **values))
                await asyncio.sleep(0.05)
            await asyncio.sleep(0.5)
            await ws.send(bytes([7, 0]))


asyncio.run(main())
