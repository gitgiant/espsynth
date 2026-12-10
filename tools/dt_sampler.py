"""The device test's Sampler checks (phase 3d). Part of tools/device_test.py (run that; --only samples
runs just these).

They use sample slot 16 and channel 8. Whatever slot 16 holds is downloaded first (kept in
tools/out/slot16_backup.wav too) and uploaded again at the end, also when a check fails half way."""
import io, time, wave
from dt_common import *
from dt_files import http_get

OUT = Path(__file__).resolve().parent / "out"
SLOT = 16
CH = 7


def wav_bytes(x, rate=44100, width=2, channels=1):
    x = np.repeat(np.asarray(x, float)[:, None], channels, axis=1)
    full = 2 ** (8 * width - 1) - 1
    v = np.clip(np.round(x * full), -full - 1, full).astype("<i4")
    data = v.astype("<i2").tobytes() if width == 2 else b"".join(int(s).to_bytes(4, "little", signed=True)[:width] for s in v.ravel())
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(channels); w.setsampwidth(width); w.setframerate(rate); w.writeframes(data)
    return buf.getvalue()


def put(data, name, slot=SLOT):
    return _post(f"/sample?slot={slot}&name={urllib.request.quote(name)}", data)


def _post(path, data=b"", form=True):
    body = (b"--xyzzy\r\nContent-Disposition: form-data; name=\"file\"; filename=\"s.wav\"\r\n"
            b"Content-Type: audio/wav\r\n\r\n" + data + b"\r\n--xyzzy--\r\n") if form else b""
    req = urllib.request.Request(f"http://{HOST}{path}", data=body, method="POST",
                                 headers={"Content-Type": "multipart/form-data; boundary=xyzzy"} if form else {})
    try:
        r = urllib.request.urlopen(req, timeout=60)
        return r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()


def sample_list(m):
    room = struct.unpack("<I", m[1:5])[0]
    out, o = {}, 5
    while o + 10 <= len(m):
        slot, length, rate, n = m[o], *struct.unpack("<II", m[o + 1:o + 9]), m[o + 9]
        out[slot + 1] = dict(len=length, rate=rate, name=m[o + 10:o + 10 + n].decode())
        o += 10 + n
    return room, out


def iter_entries(m):
    """Where each entry of a MSG_TABLE_LIST starts."""
    o = 1
    while o + 2 <= len(m):
        yield o
        o += 2 + m[o + 1]


def freq(x, rate):
    n = 1 << 18
    mag = np.abs(np.fft.rfft(x * np.hanning(len(x)), n))
    i = int(np.argmax(mag[10:])) + 10
    a, b, c = np.log(mag[i - 1:i + 2] + 1e-12)
    return (i + 0.5 * (a - c) / (a - 2 * b + c)) * rate / n


SMP = dict(mode=4, smpSlot=SLOT - 1, filterType=4, smpStart=0, smpEnd=1, smpLoop=0, smpLoopAt=0, smpPlay=0, o1Oct=2, o1Semi=0.5, o1Fine=0.5)


async def sampler_checks(a, b, before):
    print(f"Sampler (sample slot {SLOT} and channel 8; what slot {SLOT} held is put back at the end)")
    code, backup = http_get(f"/sample.wav?slot={SLOT}")
    if code == 200:
        (OUT / "slot16_backup.wav").write_bytes(backup)
    await drain(a); await drain(b)
    old_name = None
    try:
        # The list as a new page gets it.
        ws, *_ = await connect()
        _, slots = sample_list(await recv_until(ws, 0x87, 5))
        await ws.close()
        old_name = slots.get(SLOT, {}).get("name")
        print(f"        slots in use: {sorted(slots)}; slot {SLOT}: {old_name or 'empty'}")

        rng = np.random.default_rng(3)
        noise = rng.uniform(-0.9, 0.9, 44100)
        sent = wav_bytes(noise)
        t0 = time.time()
        code, text = put(sent, "dt noise")
        took = time.time() - t0
        check("a 1 s 16-bit WAV file uploads into slot 16", code == 200, f"HTTP {code} {text}, {took:.1f} s")
        room, slots = sample_list(await recv_until(b, 0x87, 5))
        check("the other page hears about it", slots.get(SLOT) == dict(len=44100, rate=44100, name="dt noise"), str(slots.get(SLOT)))
        code, got = http_get(f"/sample.wav?slot={SLOT}")
        check("downloading it gives back the same samples", code == 200 and got[44:] == sent[44:] and len(got) == len(sent), f"HTTP {code}, {len(got)} bytes")
        code, pk = http_get(f"/sample.peaks?slot={SLOT}")
        pk = np.frombuffer(pk, dtype=np.int8) if code == 200 else np.zeros(2)
        check("its outline: 512 lowest/highest pairs near -0.9 and +0.9", code == 200 and len(pk) == 1024 and pk[0::2].min() < -100 and pk[1::2].max() > 100,
              f"HTTP {code}, {len(pk)} bytes")

        # Sample for sample: the snapshot is found inside the sound, and the difference after a gain is tiny.
        x, rate = await snapshot(a, CH, note=60, wait=0.3, **SMP, smpRoot=60 / 127)
        src = np.round(noise * 32767) / 32767
        corr = np.correlate(src, x[:512], "valid")
        at = int(np.argmax(np.abs(corr)))
        s = src[at:at + len(x)]
        g = float(np.dot(x, s) / np.dot(s, s))
        resid = 20 * np.log10(np.sqrt(np.mean((x - g * s) ** 2)) / np.sqrt(np.mean(x ** 2)))
        check("at the root key the output is the sound, sample for sample (scope snapshot)", resid < -55 and len(s) == len(x),
              f"residual {resid:.1f} dB, found at sample {at}")

        t = np.arange(48000) / 48000
        code, text = put(wav_bytes(0.5 * np.sin(2 * np.pi * 440 * t), 48000, 3, 2), "dt sine")
        check("a 24-bit stereo 48 kHz file uploads (and replaces the noise)", code == 200, f"HTTP {code} {text}")
        _, slots = sample_list(await recv_until(b, 0x87, 5))
        check("the list has the new sound", slots.get(SLOT) == dict(len=48000, rate=48000, name="dt sine"), str(slots.get(SLOT)))
        worst = 0
        for key in (57, 69, 76, 81):
            x, rate = await snapshot(a, CH, note=key, **{**SMP, "smpRoot": 69 / 127, "smpLoop": 1})
            f = freq(x, rate)
            worst = max(worst, abs(1200 * np.log2(f / (440 * 2 ** ((key - 69) / 12)))))
        check("in tune at A3, A4, E5 and A5 (within a cent)", worst < 1, f"worst {worst:.2f} cents")

        # Replacing a sound that is playing: its notes stop and nothing breaks.
        await a.send(setp(CH, **{**DRY, **SMP, "smpRoot": 69 / 127, "smpLoop": 1, "release": 0.5}))
        await asyncio.sleep(0.1)
        for k in (57, 64, 69):
            await a.send(bytes([1, CH, k, 100]))
        await asyncio.sleep(0.2)
        playing = await voices_now(a)
        code, _ = put(wav_bytes(0.3 * np.sin(2 * np.pi * 220 * t[:24000]), 48000), "dt sine2")
        await asyncio.sleep(0.2)
        after = await voices_now(a)
        check("replacing a sound while it plays stops its notes", code == 200 and playing == 3 and after == 0, f"{playing} voices, then {after}")
        for k in (57, 64, 69):
            await a.send(bytes([2, CH, k]))

        for what, data, path in (("a file that is not a WAV is refused", b"hello" * 100, f"/sample?slot={SLOT}&name=bad"),
                                 ("slot 17 is refused", sent, "/sample?slot=17&name=bad"),
                                 ("a bad name is refused", sent, f"/sample?slot={SLOT}&name=a%2Fb")):
            code, text = _post(path, data)
            check(what, code == 400, f"HTTP {code} {text}")

        # Cost: 24 voices on a looping sound against 24 one-saw analog voices.
        for ch in range(8):
            await a.send(setp(ch, **{**DRY, **SMP, "smpRoot": 69 / 127, "smpLoop": 1, "release": 0.2, "echoSend": 0, "reverbSend": 0}))
        await asyncio.sleep(0.1)
        for i in range(24):
            await a.send(bytes([1, i % 8, 40 + 2 * i, 100]))
        await asyncio.sleep(0.4)
        smp = await avg_meter(a)
        await a.send(bytes([5])); await asyncio.sleep(0.6)
        for ch in range(8):
            await a.send(setp(ch, **{**DRY, "o1Wave": 2, "release": 0.2, "echoSend": 0, "reverbSend": 0}))
        await asyncio.sleep(0.1)
        for i in range(24):
            await a.send(bytes([1, i % 8, 40 + 2 * i, 100]))
        await asyncio.sleep(0.4)
        saw = await avg_meter(a)
        await a.send(bytes([5])); await asyncio.sleep(0.6)
        print(f"        24 sampler voices: {smp['cpu']}% ({smp['perVoice']:.2f}% a voice), 24 one-saw voices: {saw['cpu']}% ({saw['perVoice']:.2f}% a voice)")
        check("a sampler voice costs less than a one-saw analog voice", smp["voices"] == 24 and smp["perVoice"] < saw["perVoice"],
              f"{smp['perVoice']:.2f}% against {saw['perVoice']:.2f}%")

        await drain(b)
        code, _ = _post(f"/sample.clear?slot={SLOT}", form=False)
        _, slots = sample_list(await recv_until(b, 0x87, 5))
        check("Clear empties the slot", code == 200 and SLOT not in slots, str(slots.get(SLOT)))
        x, rate = await snapshot(a, CH, note=69, **SMP, smpRoot=69 / 127)
        check("an empty slot plays nothing", np.abs(x).max() == 0, f"peak {np.abs(x).max():.5f}")

        # Imported wavetables, in User 4 (left alone if it already holds one: it cannot be downloaded to put back).
        ws, *_ = await connect()
        await recv_until(ws, 0x87, 5)
        m = await recv_until(ws, 0x88, 5)
        await ws.close()
        users = {m[o]: m[o + 2:o + 2 + m[o + 1]].decode() for o in iter_entries(m)}
        if 3 in users:
            print(f"        User 4 holds \"{users[3]}\": the imported table checks are left out")
        else:
            n = np.arange(2048)
            frames = np.concatenate([0.6 * np.sin(2 * np.pi * (j // 8 + 1) * n / 2048) for j in range(64)])
            await drain(b)
            code, text = _post(f"/table?n=4&name={urllib.request.quote('dt frames')}", wav_bytes(frames))
            check("a 64-frame wavetable file imports into User 4", code == 200, f"HTTP {code} {text}")
            await recv_until(b, 0x87, 5)
            m = await recv_until(b, 0x88, 5)
            users = {m[o]: m[o + 2:o + 2 + m[o + 1]].decode() for o in iter_entries(m)}
            check("the other page hears its name", users.get(3) == "dt frames", str(users))
            got = []
            for k in (0, 3, 7):
                x, rate = await snapshot(a, CH, note=69, mode=3, wtTable=19, wtPos=k / 7)
                got.append(round(freq(x, rate) / 440, 2))
            check("its 8 frames are the file's frames 0, 9 ... 63 (harmonics 1 to 8)", got == [1, 4, 8], str(got))
            code, text = _post("/table?n=4&name=bad", wav_bytes(np.zeros(5000)))
            check("a file that is neither one cycle nor 2048-sample cycles is refused", code == 400, f"HTTP {code} {text}")
            await drain(b)
            code, _ = _post("/table.clear?n=4", form=False)
            await recv_until(b, 0x87, 5)
            m = await recv_until(b, 0x88, 5)
            check("Clear empties User 4", code == 200 and 3 not in {m[o] for o in iter_entries(m)})
            x, rate = await snapshot(a, CH, note=69, mode=3, wtTable=19, wtPos=0)
            check("an empty table plays nothing", np.abs(x).max() == 0, f"peak {np.abs(x).max():.5f}")
    finally:
        for ch in range(8):
            await a.send(setp(ch, **before[ch]))
        if old_name:
            code, _ = put(backup, old_name)
            print(f"        slot {SLOT} put back: \"{old_name}\" (HTTP {code})")
        else:
            _post(f"/sample.clear?slot={SLOT}", form=False)
        await drain(a); await drain(b)
