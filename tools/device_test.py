"""Checks a running synth over the network: the page, the update password, that two open
pages stay in sync, and what the CPU meter reads for each wave. It plays notes out loud.

    python tools/device_test.py [host]        (default synth.local; needs: pip install websockets)
"""
import asyncio, struct, gzip, urllib.request, urllib.error, sys, websockets
HOST = sys.argv[1] if len(sys.argv) > 1 else "synth.local"
async def recv_until(ws, typ, timeout=3):
    end = asyncio.get_event_loop().time() + timeout
    while True:
        left = end - asyncio.get_event_loop().time()
        if left <= 0: raise asyncio.TimeoutError()
        m = await asyncio.wait_for(ws.recv(), left)
        if m[0] == typ: return m
def meter(m):
    cpu, peak, pv, fx, v, mv, drop = struct.unpack("<HHHHBBI", m[1:15])
    return dict(cpu=cpu/100, peak=peak/100, perVoice=pv/100, fx=fx/100, voices=v, max=mv, drop=drop)
async def avg_meter(ws, n=15):
    ms = [meter(await recv_until(ws, 0x90)) for _ in range(n)]
    ms = ms[3:]
    a = {k: round(sum(m[k] for m in ms)/len(ms), 2) for k in ("cpu","perVoice","fx")}
    a["peak"] = max(m["peak"] for m in ms); a["voices"] = ms[-1]["voices"]; a["drop"] = ms[-1]["drop"]
    return a
def setp(i, v): return bytes([3, 0, i]) + struct.pack("<f", v)
async def main():
    r = urllib.request.urlopen(f"http://{HOST}/", timeout=5)
    body = r.read(); print("page:", r.headers.get("Content-Encoding"), len(body), "bytes;", "PARAMS" in gzip.decompress(body).decode())
    try:
        req = urllib.request.Request(f"http://{HOST}/update", data=b"--x\r\nContent-Disposition: form-data; name=\"f\"; filename=\"a.bin\"\r\n\r\nzz\r\n--x--\r\n", headers={"Content-Type":"multipart/form-data; boundary=x","Authorization":"Basic c3ludGg6d3Jvbmc="})
        print("bad-password update:", urllib.request.urlopen(req, timeout=10).status)
    except urllib.error.HTTPError as e: print("bad-password update: HTTP", e.code)
    a = await websockets.connect(f"ws://{HOST}:81/"); b = await websockets.connect(f"ws://{HOST}:81/")
    for n, w in (("A", a), ("B", b)):
        h = await recv_until(w, 0x80); s = await recv_until(w, 0x81)
        print(n, "hello", list(h), "state", [round(x, 3) for x in struct.unpack("<15f", s[2:])])
    NP = h[2]
    await a.send(setp(7, 0.3) + setp(8, 5.0)[2:])   # cutoff 0.3, resonance 5 (must clamp to 1)
    m = await recv_until(b, 0x03); print("B got change:", [(m[o], round(struct.unpack('<f', m[o+1:o+5])[0], 3)) for o in range(2, len(m), 5)])
    try:
        await recv_until(a, 0x03, 1); print("A got an echo (BAD)")
    except asyncio.TimeoutError: print("A got no echo (good)")
    c = await websockets.connect(f"ws://{HOST}:81/"); await recv_until(c, 0x80); s = await recv_until(c, 0x81)
    print("C state cutoff/res:", [round(x, 3) for x in struct.unpack("<15f", s[2:])][7:9]); await c.close()
    await a.send(setp(7, 0.65) + setp(8, 0.3)[2:])
    print("meter (% of one core) idle:", await avg_meter(a))
    for wave in range(4):
        await a.send(setp(0, wave))
        for nv in (1, 6, 12):
            for i in range(nv): await a.send(bytes([1, 0, 40 + 3*i, 100]))
            await asyncio.sleep(0.3)
            print("wave", wave, "notes", nv, await avg_meter(a))
            await a.send(bytes([5])); await asyncio.sleep(0.2)
    await a.send(setp(0, 2))
    await a.close(); await b.close()
asyncio.run(main())
