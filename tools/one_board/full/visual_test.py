"""What the visualizer costs on the e-ink board: off, strip and whole screen, 12 s each, with 16 notes held and changed.
Nothing is heard: the amp gets silence meanwhile (so nobody can play for these 40 s). Changes no sound; puts the
visualizer back as it was.   python tools/one_board/full/visual_test.py [host]   Needs: pip install websockets"""
import asyncio, json, struct, sys, urllib.request
import websockets
HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.0.61"
SECONDS = 12


def visual(show=None):
    q = "" if show is None else f"?show={show}"
    return json.load(urllib.request.urlopen(f"http://{HOST}/visual{q}", timeout=5))


async def main():
    get = lambda *a: asyncio.get_event_loop().run_in_executor(None, visual, *a)
    before = (await get())["visual"]
    async with websockets.connect(f"ws://{HOST}:81/", max_size=None) as ws:
        await ws.send(bytes([7, 1]))
        try:
            for show, name in enumerate(["off", "strip", "whole screen"]):
                await get(show)
                await asyncio.sleep(1)
                a, cpu, peak, second, slowest = await get(), [], [], [], 0
                for step in range(SECONDS):
                    for i in range(16):
                        await ws.send(bytes([1, i % 8, 36 + 3 * i + step % 5, 100]))
                    end = asyncio.get_event_loop().time() + 0.9
                    while (left := end - asyncio.get_event_loop().time()) > 0:
                        try:
                            m = await asyncio.wait_for(ws.recv(), left)
                        except asyncio.TimeoutError:
                            break
                        if m[0] == 0x90:
                            c, p = struct.unpack("<HH", m[1:5])
                            cpu.append(c / 100); peak.append(p / 100); second.append(struct.unpack("<H", m[25:27])[0] / 100)
                    for i in range(16):
                        await ws.send(bytes([2, i % 8, 36 + 3 * i + step % 5]))
                    slowest = max(slowest, (await get())["slice_us"])
                b = await get()
                if show and b["slices"] == a["slices"]:
                    sys.exit(f"{name}: nothing was drawn. Is the panel on its home screen?")
                print(f"{name:13} cpu {sum(cpu) / len(cpu):5.1f}% (top {max(cpu):.1f}, block {max(peak):.1f})  second core {sum(second) / len(second):5.1f}%  "
                      f"dropouts {b['dropouts'] - a['dropouts']}  slices {b['slices'] - a['slices']}  slowest {slowest / 1000:.1f} ms  refreshes {a['refreshes']} to {b['refreshes']}")
        finally:
            await ws.send(bytes([5]))
            await asyncio.sleep(1)
            await ws.send(bytes([7, 0]))
            await get(before)

asyncio.run(main())
