"""What Live FX costs on the board: its window open, each effect held, all of them. Silent; puts the settings back.

    python tools/livefx_cost.py [host]

Holds two notes on each of the 8 channels and reads the page's CPU meter. Needs: pip install websockets numpy
"""
import asyncio
import websockets
from dt_common import CHANNELS, DRY, HOST, avg_meter, recv_until, setp, exact_state

NAMES = ["Chop", "Repeat", "Reverse", "Filter", "Tremolo", "Crush", "Reverb", "Echo", "Tape stop", "Drop", "Build-up",
         "Phaser", "Flanger", "Pitch up", "Pitch down", "Half speed"]      # LiveFx::Fx
STRIPS = 11


async def main():
    async with websockets.connect(f"ws://{HOST}:81/", max_size=None) as ws:
        before = {}
        while len(before) < STRIPS:
            m = await recv_until(ws, 0x81, 8)
            before[m[1]] = exact_state(m)
        live = lambda *b: ws.send(bytes([0x30, 0, *b]))
        await ws.send(bytes([7, 1]))           # silence
        try:
            async def read(label, wait=0.5):
                await asyncio.sleep(wait)
                m = await avg_meter(ws, 10)
                print(f"{label:24} {m['voices']:2} voices  cpu {m['cpu']:5.1f}%  peak {m['peak']:5.1f}%  late {m['drop']}", flush=True)
                return m

            await read("nothing played")
            await live(5, 1)
            await read("window opened", 0)
            await read("window open")
            await live(5, 0)
            for ch in range(CHANNELS):
                await ws.send(setp(ch, **{**DRY, "o1Wave": 2, "release": 0.2}))
                await asyncio.sleep(0.03)
            async def notes():                 # again before each: an overload takes voices away
                for i in range(2 * CHANNELS):
                    await ws.send(bytes([1, i % CHANNELS, 40 + 2 * i, 100]))

            await notes()
            await read("notes")
            await live(5, 1)
            await read("notes, window opened", 0)
            await read("notes, window open")
            for fx, name in enumerate(NAMES):
                await notes()
                await live(0, fx, 1)
                await read(name)
                await live(0, fx, 0)
                await asyncio.sleep(0.2)
            for held in ([1, 2, 6, 7], range(8), range(12), range(16)):
                await notes()
                for fx in held:
                    await live(0, fx, 1)
                m = await read(f"{len(held)} held")
                for fx in held:
                    await live(0, fx, 0)
                await asyncio.sleep(1)
                if m["cpu"] > 90:
                    print("stopped here: too near the limit")
                    break
        finally:
            await ws.send(bytes([5]))
            await live(5, 0)
            for strip, values in before.items():
                await ws.send(setp(strip, **values))
                await asyncio.sleep(0.05)
            await asyncio.sleep(0.5)
            await ws.send(bytes([7, 0]))


asyncio.run(main())
