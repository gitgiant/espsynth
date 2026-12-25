"""What a voice costs on the board in each mode, to set `cost` in updateChannel (engine.cpp). Silent; puts the settings back.

    python tools/mode_cost.py [host]

Plays 8 and 16 notes over the 8 channels and reads the page's meter. Granular needs a sound in a sample
slot and is left out without one. Needs: pip install websockets numpy
"""
import asyncio
import time
import websockets
from dt_common import CHANNELS, DRY, HOST, avg_meter, setp, exact_state

STRIPS = 11
ONE = dict(o2Level=0, o3Level=0)
CASES = {"one saw": ONE, "three saws": dict(o3Level=1), "one saw, folded": dict(**ONE, fold=0.5), "FM, four operators": dict(mode=1, f2Level=.5, f3Level=.5, f4Level=.5),
         "Pluck": dict(mode=2, plDecay=1), "Formant, one saw": dict(**ONE, mode=6), "Formant, two saws, 2 voices": dict(mode=6, unison=1),
         "Modal Steel": dict(mode=7, moMat=1, moDecay=1), "Modal Bell": dict(mode=7, moMat=2, moDecay=1), "Voice": dict(mode=9, filterType=4)}


async def main():
    async with websockets.connect(f"ws://{HOST}:81/", max_size=None) as ws:
        before, slot = {}, None
        while len(before) < STRIPS or slot is None:
            m = await asyncio.wait_for(ws.recv(), 8)
            if m[0] == 0x81:
                before[m[1]] = exact_state(m)
            elif m[0] == 0x87:
                slot = m[5] if len(m) >= 15 else -1
        cases = dict(CASES)
        if slot >= 0:
            for name, density in (("Granular, 3.8 grains", 0.6), ("Granular, 6 grains", 1)):
                cases[name] = dict(mode=8, smpSlot=slot, grDensity=density, grSpray=0.5, grSize=0.6)
        else:
            print("no sound in any sample slot: Granular left out")
        await ws.send(bytes([7, 1]))           # silence
        try:
            for label, values in cases.items():
                for ch in range(CHANNELS):
                    await ws.send(setp(ch, **{**DRY, "o1Wave": 2, "release": 0.2, **{f"fx{i}": 0 for i in range(1, 7)}, **values}))
                    await asyncio.sleep(0.03)
                if values.get("mode") == 9:              # each channel's words are worked out first
                    since, ready = time.time(), set()
                    while len(ready) < CHANNELS and time.time() - since < 30:
                        m = await asyncio.wait_for(ws.recv(), 8)
                        if m[0] == 0x32 and m[2] == 0 and m[3]: ready.add(m[1])
                        if m[0] == 0x32 and m[2] == 2: break
                    print(f"words ready on {len(ready)} channels after {time.time() - since:.1f} s")
                sums, sounding = [], []
                for count in (8, 16):
                    for i in range(count):
                        await ws.send(bytes([1, i % CHANNELS, 40 + 3 * i, 100]))
                    await asyncio.sleep(0.5)
                    m = await avg_meter(ws, 13)
                    sums.append(m["cpu"] + m["second"])
                    sounding.append(m["voices"])
                    print(f"{label:28} {m['voices']:2} voices  cpu {m['cpu']:5.1f}%  second {m['second']:5.1f}%  peak {m['peak']:5.1f}%  late {m['drop']}", flush=True)
                    await ws.send(bytes([5]))
                    await asyncio.sleep(0.5)
                print(f"{'':28} {(sums[1] - sums[0]) / max(1, sounding[1] - sounding[0]):.2f}% of a core a voice", flush=True)
        finally:
            await ws.send(bytes([5]))
            for strip, values in before.items():
                await ws.send(setp(strip, **values))
                await asyncio.sleep(0.05)
            await asyncio.sleep(0.5)
            await ws.send(bytes([7, 0]))


asyncio.run(main())
