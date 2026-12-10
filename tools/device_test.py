"""Checks a running synth over the network. Silent: for as long as it runs, the board sends
silence to the amp while the engine works as usual, so nothing is heard and the figures are
the same as when it plays.

    python tools/device_test.py [host]              the checks (about a minute)
    python tools/device_test.py [host] --soak 600   then hold 24 three-oscillator voices for that
                                                    many seconds and report CPU and dropouts
    python tools/device_test.py [host] --seq-soak 600   then loop a pattern for that many seconds while
                                                    moving its notes every 5 s, and check its timing
    python tools/device_test.py [host] --song-soak 600   the same in Song mode: clips of a pattern on the
                                                    playlist, a clip moved every 5 s
    python tools/device_test.py [host] --loud       the same, out loud

host defaults to synth.local. Needs: pip install websockets numpy
The sound checks ask the board for a snapshot of its output and measure it.
"""
import asyncio, gzip, re, struct, sys, urllib.error, urllib.request
from pathlib import Path
import numpy as np
import websockets

args = [a for i, a in enumerate(sys.argv[1:], 1) if not a.startswith("--") and sys.argv[i - 1] not in ("--soak", "--seq-soak", "--song-soak")]
HOST = args[0] if args else "synth.local"
LOUD = "--loud" in sys.argv
SOAK = int(sys.argv[sys.argv.index("--soak") + 1]) if "--soak" in sys.argv else 0
SEQ_SOAK = int(sys.argv[sys.argv.index("--seq-soak") + 1]) if "--seq-soak" in sys.argv else 0
SONG_SOAK = int(sys.argv[sys.argv.index("--song-soak") + 1]) if "--song-soak" in sys.argv else 0
TRACK = 15                     # the playlist checks use track 16 and mute the others while they play
RATE = 44100
TPQ, BAR = 96, 384
PAT = 15                       # the sequencer checks use pattern 16 and put back what was in it
NAMES = re.findall(r"^[PMG]\(\s*(\w+)", (Path(__file__).resolve().parent.parent / "src/engine/param_list.h").read_text(), re.M)
ID = {n: i for i, n in enumerate(NAMES)}
CHANNELS = 8
failures = []


def check(what, ok, detail=""):
    print(("  ok    " if ok else "  FAIL  ") + what + (f"  ({detail})" if detail else ""))
    if not ok:
        failures.append(what)


async def recv_until(ws, typ, timeout=3):
    end = asyncio.get_event_loop().time() + timeout
    while True:
        left = end - asyncio.get_event_loop().time()
        if left <= 0:
            raise asyncio.TimeoutError()
        m = await asyncio.wait_for(ws.recv(), left)
        if m[0] == typ:
            return m


async def drain(ws):
    """Throw away what has piled up (the meter arrives 10 times a second), so the next read is fresh."""
    try:
        while True:
            await asyncio.wait_for(ws.recv(), 0.02)
    except asyncio.TimeoutError:
        pass


def meter(m):
    cpu, peak, pv, fx, v, mv, drop = struct.unpack("<HHHHBBI", m[1:15])
    ins, second = struct.unpack("<HH", m[15 + CHANNELS:19 + CHANNELS])
    return dict(cpu=cpu / 100, peak=peak / 100, perVoice=pv / 100, fx=fx / 100, voices=v, max=mv, drop=drop,
                levels=list(m[15:15 + CHANNELS]), inserts=ins / 100, second=second / 100)


async def avg_meter(ws, n=15):
    await drain(ws)
    ms = [meter(await recv_until(ws, 0x90)) for _ in range(n)][3:]
    a = {k: round(sum(m[k] for m in ms) / len(ms), 2) for k in ("cpu", "perVoice", "fx", "inserts", "second")}
    a["peak"] = max(m["peak"] for m in ms)
    a["voices"] = ms[-1]["voices"]
    a["drop"] = ms[-1]["drop"]
    return a


def setp(ch, **values):
    return bytes([3, ch]) + b"".join(bytes([ID[k]]) + struct.pack("<f", v) for k, v in values.items())


def params_in(m):
    return {NAMES[m[o]]: round(struct.unpack("<f", m[o + 1:o + 5])[0], 3) for o in range(2, len(m), 5)}


def state_of(m):
    return dict(zip(NAMES, (round(x, 3) for x in struct.unpack(f"<{len(NAMES)}f", m[2:]))))


# ---- sound checks: a snapshot of the board's output, and what is in it ----
DRY = dict(o1Wave=0, o1Oct=2, o1Semi=0.5, o1Fine=0.5, o1Width=0.5, o1Level=1, o2Level=0, o3Level=0, o2Sync=0,
           o2Wave=2, o2Oct=2, o2Semi=0.5, o2Fine=0.5, o2Width=0.5, o3Wave=2, o3Oct=2, o3Semi=0.5, o3Fine=0.5,
           ring=0, sub=0, noise=0, unison=0, attack=0, decay=0.5, sustain=1, release=0, filterType=0, cutoff=1,
           resonance=0, keyTrack=0, filterEnv=0.5, echoSend=0, reverbSend=0, level=0.8, modWheel=0,
           m1Src=0, m2Src=0, m3Src=0, mode=0,
           fmAlgo=0, fmFeedback=0, f1Ratio=1, f1Fine=0, f1Level=1, f1Attack=0, f1Sustain=1, f2Ratio=1, f2Fine=0, f2Level=0,
           f2Attack=0, f2Sustain=1, f3Level=0, f4Level=0, plDecay=0.9, plDamp=0, plTone=0.7, wtTable=0, wtPos=0,
           drvOn=0, eqOn=0, cpOn=0, choOn=0)


async def snapshot(ws, ch, note=69, vel=127, wait=0.25, **values):
    """Plays one note on a plain, dry patch changed by `values`; returns (samples, rate)."""
    await ws.send(setp(ch, **{**DRY, **values}))
    await asyncio.sleep(0.1)
    await ws.send(bytes([1, ch, note, vel]))
    await asyncio.sleep(wait)
    await ws.send(bytes([6]))
    m = await recv_until(ws, 0x91, 5)
    await ws.send(bytes([2, ch, note]))
    await asyncio.sleep(0.15)
    return np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, struct.unpack("<H", m[1:3])[0] * 10


def spectrum(x, rate):
    mag = np.abs(np.fft.rfft(x * np.hanning(len(x)))) / (len(x) / 4)
    return mag, rate / len(x)


def peaks(x, rate, floor=0.05):
    """(frequency, level) of each spectral peak above `floor` times the biggest, strongest first."""
    mag, hz = spectrum(x, rate)
    out = []
    for i in range(2, len(mag) - 1):
        if mag[i] > mag[i - 1] and mag[i] >= mag[i + 1] and mag[i] > floor * mag.max():
            a, b, c = np.log(mag[i - 1:i + 2] + 1e-12)
            out.append(((i + 0.5 * (a - c) / (a - 2 * b + c)) * hz, mag[i]))
    return sorted(out, key=lambda p: -p[1])


def harmonic(x, rate, f):
    mag, hz = spectrum(x, rate)
    i = int(round(f / hz))
    return mag[max(i - 2, 0):i + 3].max()


def off_harmonics_db(x, rate, f0):
    """Energy that is not on a harmonic of f0, against the whole (aliasing shows up here)."""
    mag, hz = spectrum(x, rate)
    keep = np.ones(len(mag), bool)
    keep[:4] = False
    for h in range(1, int(rate / 2 / f0) + 1):
        i = int(round(h * f0 / hz))
        keep[max(i - 4, 0):i + 5] = False
    return 10 * np.log10(np.sum(mag[keep] ** 2) / np.sum(mag ** 2) + 1e-12)


async def sound_checks(ws):
    ch = 7
    A = 440.0
    # Wait for the tails of the earlier sections (release, echo, reverb) to die away first.
    for _ in range(50):
        await ws.send(bytes([6]))
        m = await recv_until(ws, 0x91, 5)
        if np.abs(np.frombuffer(m[3:], dtype="<i2")).max() < 30:
            break
        await asyncio.sleep(0.2)
    near = lambda got, want, cents=12: abs(1200 * np.log2(got / want)) < cents

    x, rate = await snapshot(ws, ch)
    pk = peaks(x, rate)
    check("sine, A4: 440 Hz and nothing else", near(pk[0][0], A) and len(pk) == 1, f"{pk[0][0]:.1f} Hz, level {np.abs(x).max():.2f}, {len(pk)} peak(s)")
    x, rate = await snapshot(ws, ch, o1Oct=3, o1Semi=19 / 24, o1Fine=1.0)
    want = A * 2 ** (1 + 7 / 12 + 50 / 1200)
    f = peaks(x, rate)[0][0]
    check("octave +1, semitone +7, fine +50", near(f, want), f"{f:.1f} Hz, want {want:.1f}")

    x, rate = await snapshot(ws, ch, o1Wave=2)
    h = [harmonic(x, rate, A * n) for n in range(1, 6)]
    check("saw: harmonics fall as 1/n", all(abs(h[n - 1] / h[0] * n - 1) < 0.15 for n in range(2, 6)), " ".join(f"{v / h[0]:.2f}" for v in h))
    check("saw: no aliasing to speak of", off_harmonics_db(x, rate, A) < -45, f"{off_harmonics_db(x, rate, A):.0f} dB off the harmonics")
    x, rate = await snapshot(ws, ch, o1Wave=3)
    h = [harmonic(x, rate, A * n) for n in range(1, 6)]
    check("pulse at 50%: no even harmonics", h[1] < 0.03 * h[0] and h[3] < 0.03 * h[0] and abs(h[2] / h[0] * 3 - 1) < 0.15, " ".join(f"{v / h[0]:.2f}" for v in h))
    x, rate = await snapshot(ws, ch, o1Wave=3, o1Width=(25 - 5) / 90)
    h = [harmonic(x, rate, A * n) for n in range(1, 6)]
    check("pulse at 25%: the 4th harmonic is gone", h[3] < 0.03 * h[0] and h[1] > 0.5 * h[0], " ".join(f"{v / h[0]:.2f}" for v in h))
    x, rate = await snapshot(ws, ch, o1Wave=1)
    h = [harmonic(x, rate, A * n) for n in range(1, 6)]
    check("triangle: odd harmonics falling as 1/n^2", h[1] < 0.03 * h[0] and abs(h[2] / h[0] * 9 - 1) < 0.2, " ".join(f"{v / h[0]:.3f}" for v in h))

    x, rate = await snapshot(ws, ch, o1Level=0, sub=1)
    f = peaks(x, rate)[0][0]
    check("sub: one octave under oscillator 1", near(f, A / 2, 25), f"{f:.1f} Hz")
    x, rate = await snapshot(ws, ch, o1Level=0, noise=1)
    mag, hz = spectrum(x, rate)
    lo, hi = np.mean(mag[20:400] ** 2), np.mean(mag[500:880] ** 2)
    check("noise: about as much high as low", 0.4 < hi / lo < 2.5 and np.abs(x).max() > 0.05, f"high/low {hi / lo:.2f}")

    x, rate = await snapshot(ws, ch, o2Wave=0, o1Level=0, o2Level=0, o2Fine=0.5, o2Semi=19 / 24, ring=1)
    pk = sorted(f for f, _ in peaks(x, rate, 0.2)[:2])
    r = 2 ** (7 / 12)
    check("ring: the sum and the difference of the two pitches", len(pk) == 2 and near(pk[0], A * (r - 1), 30) and near(pk[1], A * (r + 1)),
          " and ".join(f"{f:.0f} Hz" for f in pk) + f", want {A * (r - 1):.0f} and {A * (r + 1):.0f}")

    for wave, name in ((2, "saw"), (3, "pulse"), (0, "sine")):
        x, rate = await snapshot(ws, ch, o1Level=0, o2Level=1, o2Wave=wave, o2Fine=0.5, o2Oct=3, o2Semi=17 / 24, o2Sync=1)
        f0 = min(f for f, _ in peaks(x, rate, 0.1))
        off = off_harmonics_db(x, rate, A)
        check(f"sync ({name}): repeats at oscillator 1's pitch, clean", near(f0, A, 25) and off < -35, f"lowest peak {f0:.0f} Hz, {off:.0f} dB off the harmonics")

    x, rate = await snapshot(ws, ch, o1Wave=2, unison=3, uniDetune=1.0)
    mag, hz = spectrum(x, rate)
    i = int(round(A / hz))
    width = np.sum(mag[i - 4:i + 5] > 0.3 * mag[i - 4:i + 5].max())
    check("unison 4, detune 50: the fundamental is spread out", width >= 4, f"{width} bins wide")

    x, rate = await snapshot(ws, ch, m2Src=5, m2Dst=1, m2Amt=0.75)        # velocity -> pitch, 50% = 1 octave
    f = peaks(x, rate)[0][0]
    check("matrix: velocity to pitch at 50% is one octave", near(f, 2 * A), f"{f:.1f} Hz")
    x, rate = await snapshot(ws, ch, modWheel=1.0, m2Src=6, m2Dst=1, m2Amt=0.25)   # wheel -> pitch, -50%
    f = peaks(x, rate)[0][0]
    check("matrix: mod wheel to pitch at -50% is one octave down", near(f, A / 2, 25), f"{f:.1f} Hz")
    x, rate = await snapshot(ws, ch, wait=0.5, e1Attack=0, e1Decay=0, e1Sustain=1, m2Src=3, m2Dst=2, m2Amt=0.75, o2Level=1, o2Fine=0.5, o1Level=0, o2Wave=0)
    f = peaks(x, rate)[0][0]
    check("matrix: envelope 1 to oscillator 2's pitch", near(f, 2 * A), f"{f:.1f} Hz")
    x, rate = await snapshot(ws, ch, l2Wave=3, l2Rate=0.94, l2Key=1, m2Src=2, m2Dst=7, m2Amt=1.0)   # square LFO, about 20 Hz -> volume
    rms = np.sqrt(np.mean(x[:4000].reshape(-1, 100) ** 2, axis=1))
    check("matrix: a square LFO on volume gates the sound", rms.min() < 0.05 * rms.max() and 0.3 < np.mean(rms > 0.5 * rms.max()) < 0.7,
          f"quietest {rms.min() / rms.max():.2f} of loudest, loud {np.mean(rms > 0.5 * rms.max()) * 100:.0f}% of the time")
    x, rate = await snapshot(ws, ch, o1Wave=2, cutoff=0.3, m2Src=5, m2Dst=5, m2Amt=1.0)   # velocity opens the filter
    y, rate = await snapshot(ws, ch, o1Wave=2, cutoff=0.3)
    check("matrix: velocity to cutoff opens the filter", harmonic(x, rate, 5 * A) > 5 * harmonic(y, rate, 5 * A), f"5th harmonic x{harmonic(x, rate, 5 * A) / harmonic(y, rate, 5 * A):.0f}")
    x, rate = await snapshot(ws, ch, o1Wave=3, m2Src=5, m2Dst=4, m2Amt=0.25)              # velocity -> width: 50% - 25% = 25%
    h = [harmonic(x, rate, A * n) for n in range(1, 6)]
    check("matrix: velocity to pulse width", h[3] < 0.05 * h[0] and h[1] > 0.5 * h[0], " ".join(f"{v / h[0]:.2f}" for v in h))


    # The other two sources (tools/engine_check.py checks them in full on the PC).
    x, rate = await snapshot(ws, ch, mode=1)
    pk = peaks(x, rate)
    check("FM, one operator: a sine at the note", near(pk[0][0], A) and len(pk) == 1, f"{pk[0][0]:.1f} Hz, level {np.abs(x).max():.2f}, {len(pk)} peak(s)")
    x, rate = await snapshot(ws, ch, mode=1, f2Ratio=4, f2Level=0.5)     # phase swing of pi: J1/J0 = 0.94, J2/J0 = 1.60
    h = [harmonic(x, rate, A * n) / harmonic(x, rate, A) for n in (3, 5, 7, 9)]
    check("FM, operator 2 on operator 1: the sidebands the arithmetic says", all(abs(a / b - 1) < 0.1 for a, b in zip(h, (0.94, 0.94, 1.6, 1.6))), " ".join(f"{v:.2f}" for v in h))
    x, rate = await snapshot(ws, ch, mode=2, wait=0.15)
    f = peaks(x, rate)[0][0]
    check("Pluck: a string in tune with the note", near(f / max(round(f / A), 1), A), f"{f:.1f} Hz, level {np.abs(x).max():.2f}")
    x, rate = await snapshot(ws, ch, mode=3)
    pk = peaks(x, rate)
    check("Wavetable, Basic at 0%: a sine at the note", near(pk[0][0], A) and len(pk) == 1, f"{pk[0][0]:.1f} Hz, level {np.abs(x).max():.2f}, {len(pk)} peak(s)")
    x, rate = await snapshot(ws, ch, mode=3, wtPos=1)
    h = [harmonic(x, rate, A * n) for n in range(1, 6)]
    check("Wavetable, Basic at 100%: a square", h[1] < 0.03 * h[0] and h[3] < 0.03 * h[0] and abs(h[2] / h[0] * 3 - 1) < 0.15, " ".join(f"{v / h[0]:.2f}" for v in h))
    x, rate = await snapshot(ws, ch, mode=3, wtTable=1, wtPos=1)
    check("Wavetable, Saw sweep at 100%: no aliasing to speak of", off_harmonics_db(x, rate, A) < -45, f"{off_harmonics_db(x, rate, A):.0f} dB off the harmonics")

    # Insert effects (the same ideas as engine_check.py, on the board's output).
    rms = lambda z: float(np.sqrt(np.mean(z ** 2)))
    x, rate = await snapshot(ws, ch, drvOn=1, drvAmt=1, drvTone=1)
    h = [harmonic(x, rate, A * n) for n in (1, 2, 3)]
    check("Drive at 100%: odd harmonics, no even ones", h[2] > 0.15 * h[0] and h[1] < 0.02 * h[0], " ".join(f"{v / h[0]:.3f}" for v in h))
    B5 = 987.77
    x, rate = await snapshot(ws, ch, note=83)
    y, rate = await snapshot(ws, ch, note=83, eqOn=1, eqMid=0)
    g = 20 * np.log10(harmonic(y, rate, B5) / harmonic(x, rate, B5))
    check("EQ mid at -15 dB: 15 dB less at its centre", abs(g + 15) < 1, f"{g:+.1f} dB")
    lv = {}
    for on in (0, 1):
        for vel in (127, 64):
            z, rate = await snapshot(ws, ch, vel=vel, cpOn=on, cpThresh=0)
            lv[on, vel] = 20 * np.log10(rms(z))
    apart, squeezed = lv[0, 127] - lv[0, 64], lv[1, 127] - lv[1, 64]
    check("Compressor at 4:1 leaves a quarter of a level difference", abs(apart / squeezed - 4) < 0.6, f"{apart:.1f} dB becomes {squeezed:.1f} dB")
    x, rate = await snapshot(ws, ch, choOn=1, choDepth=1, choMix=1, choRate=1)
    check("Chorus spreads a pure tone", off_harmonics_db(x, rate, A) > -30 and rms(x) > 0.02, f"{off_harmonics_db(x, rate, A):.0f} dB off the note, level {rms(x):.2f}")


# ---- sequencer ----
def note_bytes(start, length, ch, key, vel=100, flags=0, pan=0, fine=0):
    return struct.pack("<HHBBBBbb", start, length, ch, key, vel, flags, pan, fine)


def seq_edit(pattern, adds=(), deletes=()):
    """MSG_SEQ_EDIT: deletes (start, ch, key) first, then adds (start, length, ch, key[, vel, flags, pan, fine])."""
    body = b"".join(b"\x00" + note_bytes(st, 1, ch, key) for st, ch, key in deletes)
    body += b"".join(b"\x01" + note_bytes(*n) for n in adds)
    return bytes([0x20, pattern]) + body


def notes_in(m):
    return [struct.unpack("<HHBBBBbb", m[o:o + 10]) for o in range(5, len(m) - 9, 10)]


def playhead(m):
    on, pat, pos8, ticks, samples, notes, song = struct.unpack("<BBIIIIB", m[1:20])
    return dict(on=on, pattern=pat, tick=pos8 / 256, ticks=ticks, samples=samples, notes=notes, song=song)


def clip_bytes(start, length, pattern, track=TRACK, offset=0, flags=0):
    return struct.pack("<IHHBBBB", start, length, offset, track, 0, pattern, flags)


def pl_edit(adds=(), deletes=()):
    """MSG_PL_EDIT: deletes (track, start) first, then adds (start, length, pattern[, track, offset, flags])."""
    body = b"".join(b"\x00" + clip_bytes(st, 1, 0, track=t) for t, st in deletes)
    body += b"".join(b"\x01" + clip_bytes(*c) for c in adds)
    return bytes([0x23, 0]) + body


async def read_playlist(ws):
    """The playlist a new page is sent: (muted tracks, [(start, len, offset, track, kind, pattern, flags)])."""
    clips = []
    while True:
        m = await recv_until(ws, 0x85, 5)
        if m[1] & 1:
            clips = []
        clips += [struct.unpack("<IHHBBBB", m[o:o + 12]) for o in range(4, len(m) - 11, 12)]
        if m[1] & 2:
            return struct.unpack("<H", m[2:4])[0], clips


async def new_page_playlist():
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    got = await read_playlist(c)
    await c.close()
    return got


def mute_msg(mask):
    return bytes([0x24]) + struct.pack("<H", mask)


def song_play(tick):
    return bytes([0x22, 3, 0]) + struct.pack("<I", tick)


async def read_patterns(ws):
    """Every pattern a new page is sent: {pattern: (length, notes)}."""
    pats = {}
    while len(pats) < 16 or not all(done for _, _, done in pats.values()):
        m = await recv_until(ws, 0x84, 5)
        length, flags = struct.unpack("<HB", m[2:5])
        old = pats.get(m[1], (0, [], False))[1] if not flags & 1 else []
        pats[m[1]] = (length, old + notes_in(m), bool(flags & 2))
    return {p: (length, notes) for p, (length, notes, _) in pats.items()}


async def head_now(ws):
    await drain(ws)
    return playhead(await recv_until(ws, 0x92))


def tempo_knob(bpm):
    return (bpm - 20) / 280


async def sequencer_checks(a, b, before):
    print("Sequencer (pattern 16, channel 8, silent patch)")
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    pats = await read_patterns(c)
    await c.close()
    check("a new page gets all 16 patterns", len(pats) == 16 and all(length % BAR == 0 for length, _ in pats.values()),
          f"{sum(len(n) for _, n in pats.values())} notes in all")
    was_len, was_notes = pats[PAT]
    tempo_was = before[0]["tempo"]
    pattern_was = (await head_now(a))["pattern"]
    ch = 7
    await a.send(setp(ch, **{**DRY, "release": 0, "decay": 0.5, "sustain": 1, "mute": 0, "solo": 0}))
    # Start from an empty pattern 16, one bar long.
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in was_notes]))
    await a.send(bytes([0x21, PAT, 1]))
    await drain(b)
    # Four quarter notes, A4 C5 E5 A5.
    four = [(i * TPQ, TPQ - 8, ch, k) for i, k in enumerate((69, 72, 76, 81))]
    msg = seq_edit(PAT, adds=four)
    await a.send(msg)
    got = await recv_until(b, 0x20)
    check("an edit reaches the other page as it was sent", got == msg)
    await a.send(bytes([0x21, PAT, 2]))
    got = await recv_until(b, 0x21)
    check("a length change reaches the other page", got[1:3] == bytes([PAT, 2]))
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    pats = await read_patterns(c)
    await c.close()
    check("a new page gets the edited pattern", pats[PAT][0] == 2 * BAR and sorted(n[:4] for n in pats[PAT][1]) == sorted(four), str(pats[PAT]))

    # Play it at 150 bpm (a beat is 0.4 s).
    bpm = 150
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    await asyncio.sleep(0.1)
    await a.send(bytes([0x22, 1, PAT]))
    t0 = asyncio.get_event_loop().time()
    await asyncio.sleep(0.2)
    h = await head_now(a)
    check("play: the board says it plays pattern 16", h["on"] == 1 and h["pattern"] == PAT, str(h))
    # A snapshot inside the second beat hears C5.
    while (await head_now(a))["tick"] % (2 * BAR) > TPQ + 20:
        await asyncio.sleep(0.05)
    while not TPQ + 5 < (h := await head_now(a))["tick"] < TPQ + 35:   # the meter comes every 24 ticks
        await asyncio.sleep(0.01)
    await a.send(bytes([6]))
    m = await recv_until(a, 0x91, 5)
    x = np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000
    f = peaks(x, RATE)
    check("the second beat sounds C5", len(f) >= 1 and abs(f[0][0] - 523.25) < 3, f"{[round(p[0], 1) for p in f[:3]]} Hz")
    await asyncio.sleep(3)
    h = await head_now(a)
    wall = asyncio.get_event_loop().time() - t0
    want = h["samples"] * bpm * TPQ / 60 / RATE
    check("its clock: ticks played match samples played", abs(h["ticks"] - want) < 1.01, f"{h['ticks']} ticks against {want:.2f}")
    check("the position in the pattern agrees with the ticks played", abs((h["ticks"] % (2 * BAR)) - h["tick"]) < 1.01, f"{h['tick']:.2f}")
    check("its samples keep time with this PC", abs(h["samples"] / RATE - wall) < 0.35, f"{h['samples'] / RATE:.2f} s against {wall:.2f} s")
    loops = h["ticks"] // (2 * BAR)
    played = 4 * loops + sum(1 for n in four if n[0] <= h["ticks"] % (2 * BAR))
    check("every note was played, once", abs(h["notes"] - played) <= 1, f"{h['notes']} notes, want {played}")

    # Edits while it plays: move every note half a beat later, then make them all longer than the
    # pattern (each is cut at the end); then stop. Nothing must be left sounding.
    moved = [(st + 48, ln, c_, k) for st, ln, c_, k in four]
    await a.send(seq_edit(PAT, adds=moved, deletes=[(st, c_, k) for st, _, c_, k in four]))
    await asyncio.sleep(1.5)
    await a.send(seq_edit(PAT, adds=[(st, 3000, c_, k) for st, _, c_, k in moved]))
    await asyncio.sleep(1.5)
    while not BAR + 50 < (await head_now(a))["tick"] < 2 * BAR - 150:   # in the second bar all four sound
        await asyncio.sleep(0.05)
    v = await voices_now(a)
    check("long notes overlap while playing", v == 4, f"{v} voices")
    await a.send(bytes([0x22, 0, PAT]))
    await asyncio.sleep(0.3)
    h = await head_now(a)
    check("stop: the board says it stopped", h["on"] == 0)
    check("stop: nothing is left sounding", await voices_now(a) == 0)

    # A user's own note is not cut by Stop.
    await a.send(bytes([0x22, 1, PAT]))
    await asyncio.sleep(0.5)
    await a.send(bytes([1, 6, 60, 100]))
    await asyncio.sleep(0.2)
    await a.send(bytes([0x22, 0, PAT]))
    await asyncio.sleep(0.3)
    check("stop leaves a note played by hand alone", await voices_now(a) == 1)
    await a.send(bytes([2, 6, 60]))

    # Phase 2b. A note's slide flag, pan and fine pitch reach a new page; then on the board a slide
    # note bends A4 to A5 in bar 1, and C5 with a fine pitch of +50 cents plays in bar 2.
    await a.send(seq_edit(PAT, deletes=[(st, c_, k) for st, _, c_, k in moved]))
    lane = [(0, BAR - 8, ch, 69), (TPQ, TPQ, ch, 81, 100, 1, -40, 0), (BAR, BAR - 8, ch, 72, 90, 0, 30, 50)]
    await a.send(seq_edit(PAT, adds=lane))
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    pats = await read_patterns(c)
    await c.close()
    got = sorted(pats[PAT][1])
    check("a new page gets each note's slide flag, pan and fine pitch", got == sorted((*n, 100, 0, 0, 0)[:8] for n in lane), str(got))

    async def snap_at(lo, hi):
        while lo - 60 < (await head_now(a))["tick"] < hi:
            await asyncio.sleep(0.05)
        while not lo < (await head_now(a))["tick"] < hi:
            await asyncio.sleep(0.01)
        await a.send(bytes([6]))
        m = await recv_until(a, 0x91, 5)
        return peaks(np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, RATE)

    await a.send(bytes([0x22, 1, PAT]))
    f = await snap_at(220, 260)
    check("a slide note bends A4 up to A5", len(f) >= 1 and abs(f[0][0] - 880) < 4, f"{[round(p[0], 1) for p in f[:3]]} Hz")
    f = await snap_at(BAR + 100, BAR + 140)
    want = 523.25 * 2 ** (50 / 1200)
    check("a note's fine pitch is played (C5 + 50 cents)", len(f) >= 1 and abs(f[0][0] - want) < 2.5, f"{[round(p[0], 1) for p in f[:3]]} Hz, want {want:.1f}")
    h = await head_now(a)
    await a.send(bytes([0x22, 0, PAT]))
    check("a slide note starts no voice", h["notes"] <= 2 * (h["ticks"] // (2 * BAR) + 1), f"{h['notes']} notes in {h['ticks'] / (2 * BAR):.1f} loops")
    await asyncio.sleep(0.3)
    await a.send(seq_edit(PAT, deletes=[(n_[0], n_[2], n_[3]) for n_ in lane]))
    # Mono: two keys held on the channel share one voice.
    await a.send(setp(ch, play=1))
    await asyncio.sleep(0.1)
    await a.send(bytes([1, ch, 60, 100]))
    await a.send(bytes([1, ch, 64, 100]))
    await asyncio.sleep(0.2)
    v = await voices_now(a)
    await a.send(bytes([2, ch, 64]))
    await a.send(bytes([2, ch, 60]))
    await a.send(setp(ch, play=0))
    check("Mono: two keys held, one voice", v == 1, f"{v} voices")
    await asyncio.sleep(0.3)

    # A full pattern: the board refuses the edit that goes past 2048 notes and sends the pattern back.
    await drain(a)
    many = [(i % 1024 * 12, 6, ch, 20 + i // 1024) for i in range(2100)]
    await a.send(seq_edit(PAT, adds=many[:1050]))
    await a.send(seq_edit(PAT, adds=many[1050:]))
    n = await recv_until(a, 0x83, 5)
    check("an edit past 2048 notes is refused", n[1] == 1 and b"full" in n[2:], n[2:].decode())
    m = await recv_until(a, 0x84, 5)
    check("... and the pattern comes back as it is", m[1] == PAT and m[4] & 1)

    # Put pattern 16 and the tempo back.
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    now = (await read_patterns(c))[PAT][1]
    await c.close()
    for i in range(0, len(now), 1000):
        await a.send(seq_edit(PAT, deletes=[(n_[0], n_[2], n_[3]) for n_ in now[i:i + 1000]]))
    await a.send(seq_edit(PAT, adds=[n_[:5] for n_ in was_notes]))
    await a.send(bytes([0x21, PAT, was_len // BAR]))
    await a.send(bytes([0x22, 2, pattern_was]))
    await a.send(setp(0, tempo=tempo_was))
    await a.send(setp(ch, **before[ch]))


async def playlist_checks(a, b, before):
    print("Playlist (track 16, pattern 16, channel 8, silent patch; the other tracks muted while it plays)")
    mute_was, clips_was = await new_page_playlist()
    check("a new page gets the playlist", True, f"{len(clips_was)} clips, muted tracks {mute_was:#06x}")
    ch = 7
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    was_len, was_notes = (await read_patterns(c))[PAT]
    await c.close()
    pattern_was = (await head_now(a))["pattern"]
    await a.send(setp(ch, **{**DRY, "release": 0, "decay": 0.5, "sustain": 1, "mute": 0, "solo": 0}))
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in was_notes]))
    await a.send(bytes([0x21, PAT, 1]))
    four = [(i * TPQ, TPQ - 8, ch, k) for i, k in enumerate((69, 72, 76, 81))]
    await a.send(seq_edit(PAT, adds=four))
    # Our clip goes after everything already in the song: 4 bars of the 1-bar pattern.
    S = -(-max([cl[0] + cl[1] for cl in clips_was] + [0]) // BAR) * BAR
    await drain(b)
    msg = pl_edit(adds=[(S, 4 * BAR, PAT)])
    await a.send(msg)
    got = await recv_until(b, 0x23)
    check("a clip edit reaches the other page as it was sent", got == msg)
    await a.send(mute_msg(0xFFFF & ~(1 << TRACK)))
    got = await recv_until(b, 0x24)
    check("track mutes reach the other page", got == mute_msg(0xFFFF & ~(1 << TRACK)))
    mute, clips = await new_page_playlist()
    check("a new page gets the new clip and the mutes", (S, 4 * BAR, 0, TRACK, 0, PAT, 0) in clips and mute == 0xFFFF & ~(1 << TRACK))

    bpm = 150
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    await asyncio.sleep(0.1)
    await a.send(song_play(S))
    t0 = asyncio.get_event_loop().time()
    await asyncio.sleep(0.3)
    h = await head_now(a)
    check("Song play: the board says it plays the song, from the clip", h["on"] == 1 and h["song"] == 1 and S <= h["tick"] < S + BAR, str(h))
    # Inside the second beat of the clip's second bar (the pattern repeated) C5 sounds.
    lo, hi = S + BAR + TPQ + 5, S + BAR + TPQ + 35
    while not lo < (h := await head_now(a))["tick"] < hi:
        await asyncio.sleep(0.01)
    await a.send(bytes([6]))
    m = await recv_until(a, 0x91, 5)
    f = peaks(np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, RATE)
    check("the pattern repeats in its clip: bar 2, beat 2 sounds C5", len(f) >= 1 and abs(f[0][0] - 523.25) < 3, f"{[round(p[0], 1) for p in f[:3]]} Hz")
    await asyncio.sleep(1.5)
    h = await head_now(a)
    want = h["samples"] * bpm * TPQ / 60 / RATE
    check("Song mode clock: ticks played match samples played", abs(h["ticks"] - want) < 1.01, f"{h['ticks']} ticks against {want:.2f}")
    check("the position in the song agrees with the ticks played", abs(S + h["ticks"] - h["tick"]) < 1.01, f"{h['tick']:.2f}")
    played = h["ticks"] // TPQ + 1
    check("every note of the clip was played, once", abs(h["notes"] - played) <= 1, f"{h['notes']} notes, want {played}")
    # Muting the clip's track while it plays: nothing more starts.
    await a.send(mute_msg(0xFFFF))
    await asyncio.sleep(0.2)
    n0 = (await head_now(a))["notes"]
    await asyncio.sleep(1.0)
    n1 = (await head_now(a))["notes"]
    check("muting the track stops its notes", n1 == n0, f"{n1 - n0} notes started while muted")
    await a.send(bytes([0x22, 0, PAT]))
    await asyncio.sleep(0.3)
    check("stop: nothing is left sounding", await voices_now(a) == 0)

    # A full playlist is refused, and the board sends it back.
    await drain(a)
    await a.send(pl_edit(adds=[(S + BAR * (i // 16), BAR, PAT, i % 16) for i in range(4, 520)]))
    n = await recv_until(a, 0x83, 5)
    check("an edit past 512 clips is refused", n[1] == 1 and b"full" in n[2:], n[2:].decode())
    m = await recv_until(a, 0x85, 5)
    check("... and the playlist comes back as it is", m[1] & 1)

    # Put it all back.
    _, now = await new_page_playlist()
    gone = [(cl[3], cl[0]) for cl in now if (cl[3], cl[0]) not in {(o[3], o[0]) for o in clips_was}]
    await a.send(pl_edit(deletes=gone))
    await a.send(mute_msg(mute_was))
    mute, clips = await new_page_playlist()
    check("the playlist is put back as it was", sorted(clips) == sorted(clips_was) and mute == mute_was, f"{len(clips)} clips")
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in four]))
    await a.send(seq_edit(PAT, adds=[n_[:5] for n_ in was_notes]))
    await a.send(bytes([0x21, PAT, was_len // BAR]))
    await a.send(bytes([0x22, 2, pattern_was]))
    await a.send(setp(0, tempo=before[0]["tempo"]))
    await a.send(setp(ch, **before[ch]))


async def seq_soak(a, seconds, before, song=False):
    """Loops a two-bar pattern on four channels for `seconds`, moving a note every 5 s, and checks that
    the sequencer's clock and the samples it played agree to the tick, with no dropouts. With song, the
    pattern plays from four clips on track 16 (after the song's own clips, the other tracks muted), and
    every 5 s a clip moves instead."""
    if song:
        print(f"Song soak: four clips of a 2-bar pattern (4 channels) at 133 bpm for {seconds} s, a clip moved every 5 s")
    else:
        print(f"Sequencer soak: a 2-bar pattern on 4 channels at 133 bpm for {seconds} s, a note moved every 5 s")
    bpm = 133
    await a.send(setp(0, tempo=tempo_knob(bpm)))
    for ch in range(4):
        await a.send(setp(ch, **{**DRY, "release": 0.1, "decay": 0.3, "sustain": 0.3, "o1Wave": 2, "o2Level": 1, "o2Wave": 2, "o2Fine": 0.57, "mute": 0, "solo": 0}))
    notes = [(i * 48, 40, i % 4, 48 + (7 * i) % 24, 100) for i in range(16)]
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    old = (await read_patterns(c))[PAT]
    await c.close()
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in old[1]]))
    await a.send(bytes([0x21, PAT, 2]))
    await a.send(seq_edit(PAT, adds=notes))
    pattern_was = (await head_now(a))["pattern"]
    if song:
        mute_was, clips_was = await new_page_playlist()
        S = -(-max([cl[0] + cl[1] for cl in clips_was] + [0]) // BAR) * BAR
        slots = [S, S + 2 * BAR, S + 4 * BAR, S + 6 * BAR]
        await a.send(pl_edit(adds=[(st, 2 * BAR, PAT) for st in slots]))
        await a.send(mute_msg(0xFFFF & ~(1 << TRACK)))
    await drain(a)
    drops0 = meter(await recv_until(a, 0x90))["drop"]
    await a.send(song_play(S) if song else bytes([0x22, 1, PAT]))
    t0 = asyncio.get_event_loop().time()
    end = t0 + seconds
    edits, worst, cpus = 0, 0.0, []
    while asyncio.get_event_loop().time() < end:
        if song:                               # the second clip moves between bars 3 and 4 (the song stays 8 bars)
            old_st = slots[1]
            slots[1] = S + (3 if old_st == S + 2 * BAR else 2) * BAR
            await a.send(pl_edit(adds=[(slots[1], 2 * BAR, PAT)], deletes=[(TRACK, old_st)]))
        else:
            i = edits % len(notes)
            st, ln, ch, k, v = notes[i]
            new = ((st + 24) % (2 * BAR), ln, ch, k, v)
            await a.send(seq_edit(PAT, adds=[new], deletes=[(st, ch, k)]))
            notes[i] = new
        edits += 1
        for _ in range(50):
            m = await recv_until(a, 0x90, 3)
            cpus.append(meter(m)["cpu"])
            h = playhead(await recv_until(a, 0x92, 3))
            worst = max(worst, abs(h["ticks"] - h["samples"] * bpm * TPQ / 60 / RATE))
    h = await head_now(a)
    wall = asyncio.get_event_loop().time() - t0
    drops = meter(await recv_until(a, 0x90))["drop"] - drops0
    await a.send(bytes([0x22, 0, PAT]))
    expect = h["ticks"] * 16 / (2 * BAR)
    print(f"        {h['ticks']} ticks in {h['samples']} samples ({h['samples'] / RATE:.1f} s; this PC counted {wall:.1f} s), "
          f"{h['notes']} notes, {edits} edits, CPU average {sum(cpus) / len(cpus):.1f}%, dropouts {drops}")
    check("seq soak: ticks and samples agree all along", worst < 1.01, f"largest difference {worst:.2f} ticks")
    if song:   # four clips of 16 notes in a song of S + 8 bars (a moved clip can be cut short or played twice)
        expect = h["ticks"] * 64 / (S + 8 * BAR)
        check("seq soak: Song mode all along", h["song"] == 1)
        check("seq soak: about the notes the clips hold", abs(h["notes"] - expect) <= 8 * edits + 64, f"{h['notes']} against {expect:.0f}")
    else:
        check("seq soak: the notes played are the notes in the pattern", abs(h["notes"] - expect) <= edits + 1, f"{h['notes']} against {expect:.0f}")
    check("seq soak: the board's clock keeps time with this PC", abs(h["samples"] / RATE - wall) / wall < 0.002, f"{(h['samples'] / RATE / wall - 1) * 1e6:+.0f} ppm")
    check("seq soak: no dropouts", drops == 0, str(drops))
    await asyncio.sleep(0.5)
    if song:
        await a.send(pl_edit(deletes=[(TRACK, st) for st in slots]))
        await a.send(mute_msg(mute_was))
    await a.send(seq_edit(PAT, deletes=[(n[0], n[2], n[3]) for n in notes]))
    await a.send(seq_edit(PAT, adds=[n[:5] for n in old[1]]))
    await a.send(bytes([0x21, PAT, old[0] // BAR]))
    await a.send(bytes([0x22, 2, pattern_was]))
    await a.send(setp(0, tempo=before[0]["tempo"]))
    for ch in range(4):
        await a.send(setp(ch, **before[ch]))


async def connect():
    ws = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    hello = await recv_until(ws, 0x80)
    states = [state_of(await recv_until(ws, 0x81)) for _ in range(CHANNELS)]
    patches = (await recv_until(ws, 0x82))[1:].decode().split("\n")
    return ws, hello, states, [p for p in patches if p]


async def voices_now(ws):
    await drain(ws)
    for _ in range(3):
        m = meter(await recv_until(ws, 0x90))
    return m["voices"]


async def main():
    print("Page and update endpoint")
    r = urllib.request.urlopen(f"http://{HOST}/", timeout=5)
    body = r.read()
    check("page is served gzipped with the parameter table", r.headers.get("Content-Encoding") == "gzip" and "PARAMS" in gzip.decompress(body).decode(), f"{len(body)} bytes")
    try:
        req = urllib.request.Request(f"http://{HOST}/update", data=b"--x\r\nContent-Disposition: form-data; name=\"f\"; filename=\"a.bin\"\r\n\r\nzz\r\n--x--\r\n",
                                     headers={"Content-Type": "multipart/form-data; boundary=x", "Authorization": "Basic c3ludGg6d3Jvbmc="})
        code = urllib.request.urlopen(req, timeout=10).status
    except urllib.error.HTTPError as e:
        code = e.code
    check("update with a wrong password is refused", code == 401, f"HTTP {code}")

    print("Connect")
    a, hello, states, patches = await connect()
    if not LOUD:
        # Before any note. The silence belongs to connection A and ends when this script does,
        # even if it is stopped half way.
        if hello[1] < 3:
            sys.exit("This board's firmware is too old to test silently. Flash it first, or add --loud.")
        await a.send(bytes([7, 1]))
        await recv_until(a, 0x83)
        print("        silent: the amp gets nothing until this script ends")
    b, _, _, _ = await connect()
    check("hello: protocol 6, parameter count, 8 channels", list(hello[1:4]) == [6, len(NAMES), CHANNELS], str(list(hello)))
    print("        channel 1:", states[0])
    print("        saved patches:", patches)
    before = states

    print("Two pages stay in sync")
    await a.send(setp(3, cutoff=0.3, resonance=5.0))             # resonance must clamp to 1
    got = await recv_until(b, 0x03)
    check("B hears A's change on channel 4, clamped", got[1] == 3 and params_in(got) == {"cutoff": 0.3, "resonance": 1.0}, f"ch {got[1]} {params_in(got)}")
    try:
        await recv_until(a, 0x03, 1)
        check("A gets no echo of its own change", False)
    except asyncio.TimeoutError:
        check("A gets no echo of its own change", True)
    await a.send(setp(5, reverbSize=0.9))                        # a global parameter, sent "on channel 6"
    await recv_until(b, 0x03)
    c, _, cs, _ = await connect()
    check("a new page gets the changed values", cs[3]["cutoff"] == 0.3 and cs[3]["resonance"] == 1.0 and cs[2]["cutoff"] == before[2]["cutoff"])
    check("a global parameter is the same on every channel", all(s["reverbSize"] == 0.9 for s in cs))
    await a.send(setp(3, cutoff=before[3]["cutoff"], resonance=before[3]["resonance"]) + setp(0, reverbSize=before[0]["reverbSize"])[2:])

    print("Notes belong to the page that plays them")
    await a.send(bytes([1, 0, 60, 100]))
    await c.send(bytes([1, 1, 64, 100]))
    await asyncio.sleep(0.3)
    check("two notes sound", await voices_now(a) == 2)
    await c.close()
    await asyncio.sleep(0.5)
    release = max(before[1]["release"], 0.01)
    await a.send(setp(1, release=0.0))
    await asyncio.sleep(0.5)
    check("closing one page releases only its own note", await voices_now(a) == 1)
    await a.send(bytes([5]) + b"")
    await a.send(setp(1, release=release))
    await asyncio.sleep(0.3)

    print("Patches")
    name = b"device test"
    await a.send(setp(2, o1Wave=3, cutoff=0.22, filterType=1, fDecay=0.6, m8Dst=5, level=0.5))
    await a.send(bytes([0x10, 2]) + name)
    lst = (await recv_until(b, 0x82, 5))[1:].decode().split("\n")
    check("saving a patch puts it in everyone's list", "device test" in lst, str(lst))
    await a.send(setp(2, o1Wave=0, cutoff=0.9, filterType=0, fDecay=0.1, m8Dst=0))
    await a.send(bytes([0x11, 6]) + name)                         # load it into channel 7
    st = await recv_until(b, 0x81, 5)
    s = state_of(st)
    check("loading it into channel 7 restores the patch", st[1] == 6 and (s["o1Wave"], s["cutoff"], s["filterType"], s["fDecay"], s["m8Dst"]) == (3, 0.22, 1, 0.6, 5), f"ch {st[1]}")
    check("loading a patch leaves the mixer alone", s["level"] == before[6]["level"])
    await drain(a)
    await a.send(bytes([0x11, 2]) + b"../state")
    n = await recv_until(a, 0x83, 3)
    check("a bad patch name is refused", n[1] == 1, n[2:].decode())
    await a.send(bytes([0x12, 0]) + name)
    lst = (await recv_until(b, 0x82, 5))[1:].decode().split("\n")
    check("deleting removes it from the list", "device test" not in lst)
    for ch in (2, 6):   # put both channels back
        await a.send(setp(ch, **{k: v for k, v in before[ch].items()}))

    await sequencer_checks(a, b, before)
    await playlist_checks(a, b, before)

    print("Sound (measured from snapshots of the output, on channel 8)")
    await sound_checks(a)
    await a.send(setp(7, **before[7]))

    print("CPU meter (% of one core)")
    await asyncio.sleep(1.5)
    print("        idle:", await avg_meter(a))
    saved = [dict(s) for s in before]

    async def play(label, voices=16, limit=60, each=None, **values):
        """Sets every channel to a plain patch changed by `values` (and by each(channel), if given),
        plays `voices` notes and reads the meter."""
        for ch in range(CHANNELS):
            own = each(ch) if each else {}
            await a.send(setp(ch, **{**DRY, "echoSend": saved[ch]["echoSend"], "reverbSend": saved[ch]["reverbSend"], "release": 0.2, **values, **own}))
        await asyncio.sleep(0.1)
        for i in range(voices):
            await a.send(bytes([1, i % CHANNELS, 36 + 3 * i, 100]))
        await asyncio.sleep(0.4)
        m = await avg_meter(a)
        print(f"        {label:42} {m['voices']:2} voices  {m['cpu']:5.1f}%  peak {m['peak']:5.1f}%  second core {m['second']:5.1f}%  "
              f"per voice {m['perVoice']:.2f}%  inserts {m['inserts']:4.1f}%  dropouts {m['drop']}")
        await a.send(bytes([5]))
        await asyncio.sleep(0.8)
        if limit:
            check(f"{label}: under {limit}% CPU", m["cpu"] < limit, f"{m['cpu']}%")
        return m

    two = dict(o2Level=1, o2Fine=0.57)
    three = dict(o2Level=1, o2Fine=0.57, o3Level=1, o3Fine=0.43)
    for wave, name in enumerate(["sine", "triangle", "saw", "pulse"]):
        await play(f"1 voice, 2 x {name}", voices=1, limit=0, o1Wave=wave, o2Wave=wave, **two)
    for wave, name in enumerate(["sine", "triangle", "saw", "pulse"]):
        await play(f"16 voices, 2 x {name}", o1Wave=wave, o2Wave=wave, **two)
    m = await play("16 voices, 3 x saw", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three)
    check("16 three-saw voices all sound", m["voices"] == 16, str(m["voices"]))
    m = await play("24 voices, 3 x saw", voices=24, limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three)
    check("24 three-saw voices all sound", m["voices"] == 24, str(m["voices"]))
    check("the second core takes a good share of 24 voices", m["second"] > 10, f"{m['second']}%")
    await play("3 x pulse", limit=70, o1Wave=3, o2Wave=3, o3Wave=3, **three)
    await play("3 x saw, unison 4", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, unison=3, uniDetune=0.5, **three)
    m = await play("3 x pulse, unison 4 (budget trims the voices)", limit=70, o1Wave=3, o2Wave=3, o3Wave=3, unison=3, uniDetune=0.5, **three)
    check("three-pulse unison-4 voices are held to the budget", 3 <= m["voices"] < 16, str(m["voices"]))
    await play("saw + synced saw", limit=70, o1Wave=2, o2Wave=2, o2Sync=1, o2Semi=19 / 24, **two)
    await play("2 x saw + ring", limit=70, o1Wave=2, o2Wave=2, ring=1, **two)
    await play("3 x saw + sub + noise", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, sub=1, noise=0.5, **three)
    await play("3 x saw, 24 dB filter", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, filterType=1, **three)
    busy = dict(l1Key=1, l2Key=1, modWheel=0.5)
    for n, (src, dst) in enumerate([(1, 1), (2, 4), (3, 5), (4, 6), (5, 7), (6, 2), (7, 3), (2, 8)], 1):
        busy.update({f"m{n}Src": src, f"m{n}Dst": dst, f"m{n}Amt": 0.56})
    await play("3 x saw, all 8 matrix slots in use", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three, **busy)
    fm = dict(mode=1, f2Level=1, f2Ratio=2)
    await play("FM, 2 operators", limit=70, **fm)
    await play("FM, 4 operators in a row, feedback", limit=70, **fm, f3Level=1, f3Ratio=3, f3Sustain=1, f4Level=1, f4Sustain=1, fmFeedback=0.5)
    await play("FM, 4 carriers", limit=70, **fm, fmAlgo=7, f3Level=1, f3Ratio=3, f3Sustain=1, f4Level=1, f4Sustain=1)
    m = await play("Pluck", limit=70, mode=2, plDecay=1)
    every = dict(drvOn=1, drvAmt=0.5, eqOn=1, eqLow=0.7, eqMid=0.3, eqHigh=0.6, cpOn=1, choOn=1)
    m = await play("3 x saw, all 4 inserts on 8 channels", limit=70, o1Wave=2, o2Wave=2, o3Wave=2, **three, **every)
    check("all 4 inserts on 8 channels: all 16 voices sound", m["voices"] == 16, str(m["voices"]))

    # Voice stealing by the clock: with the CPU limit at 40% a heavy patch must lose voices until
    # the audio core is near 40%; with the limit back, the voices come back.
    limit_was = saved[0]["cpuLimit"]
    fm4 = dict(mode=1, f2Level=1, f2Ratio=2, f3Level=1, f3Ratio=3, f3Sustain=1, f4Level=1, f4Sustain=1, fmFeedback=0.5)
    await a.send(setp(0, cpuLimit=0))
    await asyncio.sleep(0.2)
    low = await play("FM 4 in a row, 24 notes, CPU limit 40%", voices=24, limit=0, **fm4)
    await a.send(setp(0, cpuLimit=limit_was))
    await asyncio.sleep(3)
    high = await play(f"the same, CPU limit back at {40 + 60 * limit_was:.0f}%", voices=24, limit=0, **fm4)
    check("CPU limit 40%: voices are taken away and the load settles near it", low["voices"] < high["voices"] and 28 < low["cpu"] < 45,
          f"{low['voices']} voices at {low['cpu']}%, against {high['voices']} at {high['cpu']}%")
    check("16 plucked strings all sound", m["voices"] == 16, str(m["voices"]))
    # A preset arriving while 24 voices play: every envelope of a channel changes in one block.
    for ch in range(CHANNELS):
        await a.send(setp(ch, **{**DRY, "release": 0.2, "o1Wave": 2, "o2Wave": 2, "o3Wave": 2, **three}))
    await asyncio.sleep(0.1)
    for i in range(24):
        await a.send(bytes([1, i % CHANNELS, 36 + 2 * i, 100]))
    await asyncio.sleep(0.5)
    await drain(a)
    drops, top = meter(await recv_until(a, 0x90))["drop"], 0
    envs = [f"{e}{k}" for e in ("f", "e1", "e2", "f1", "f2", "f3", "f4") for k in ("Attack", "Decay", "Sustain", "Release")]
    for n in range(10):
        await a.send(setp(n % CHANNELS, decay=0.3 + 0.03 * n, l1Rate=0.3 + 0.03 * n, l2Rate=0.3 + 0.03 * n, plDecay=0.3 + 0.03 * n,
                          **{k: 0.3 + 0.03 * n for k in envs}))
        for _ in range(3):
            m = meter(await recv_until(a, 0x90))
            top = max(top, m["peak"])
    await a.send(bytes([5]))
    await asyncio.sleep(0.8)
    print(f"        a preset change with 24 voices playing: worst block {top:.1f}%, dropouts {m['drop'] - drops}")
    check("a preset change with 24 voices playing causes no dropout", m["drop"] == drops, f"worst block {top:.1f}%")

    # Wavetable. The tables are in PSRAM, which is only fast for what its small cache holds, so the
    # cost depends on how many different waves are being read at once: one table at rest is the
    # least, 8 channels each sweeping through a table of its own the most.
    wt = dict(mode=3, **three)
    await play("Wavetable, 3 oscillators, at rest", limit=70, **wt, wtTable=1, wtPos=1)
    await play("Wavetable, 3 oscillators, between frames", limit=70, **wt, wtTable=1, wtPos=0.5)
    await play("Wavetable, 8 tables, all sweeping", limit=70, **wt, wtPos=0.5, m2Src=1, m2Dst=13, m2Amt=1,
               each=lambda ch: dict(wtTable=2 * ch, l1Rate=0.5 + 0.05 * ch))
    for ch in range(CHANNELS):
        await a.send(setp(ch, **saved[ch]))

    if SOAK:
        print(f"Soak: 24 three-saw voices on 8 channels for {SOAK} s, vibrato and a filter LFO running")
        soak = dict(DRY, o1Wave=2, o2Wave=2, o3Wave=2, **three, release=0.3, cutoff=0.6, modWheel=0.5,
                    m1Src=7, m1Dst=1, m1Amt=0.55, m2Src=2, m2Dst=5, m2Amt=0.6)
        for ch in range(CHANNELS):
            await a.send(setp(ch, **{**soak, "echoSend": saved[ch]["echoSend"], "reverbSend": saved[ch]["reverbSend"]}))
        await drain(a)
        start = meter(await recv_until(a, 0x90))["drop"]
        end = asyncio.get_event_loop().time() + SOAK
        top_cpu = top_peak = 0
        cpus = []
        step = 0
        while asyncio.get_event_loop().time() < end:
            # retrigger a different chord every 4 s so envelopes, stealing and tails all run
            await a.send(bytes([5]))
            for i in range(24):
                await a.send(bytes([1, i % CHANNELS, 36 + (2 * i + 5 * step) % 48, 100]))
            step += 1
            for _ in range(40):
                m = meter(await recv_until(a, 0x90))
                cpus.append(m["cpu"]); top_cpu = max(top_cpu, m["cpu"]); top_peak = max(top_peak, m["peak"])
        drops = m["drop"] - start
        await a.send(bytes([5]))
        for ch in range(CHANNELS):
            await a.send(setp(ch, **saved[ch]))
        print(f"        CPU average {sum(cpus) / len(cpus):.1f}%, highest 0.1 s average {top_cpu:.1f}%, worst single block {top_peak:.1f}%")
        check("soak: CPU stayed under 70%", top_cpu < 70, f"{top_cpu:.1f}%")
        check("soak: no dropouts", drops == 0, f"{drops}")

    if SEQ_SOAK:
        await seq_soak(a, SEQ_SOAK, before)
    if SONG_SOAK:
        await seq_soak(a, SONG_SOAK, before, song=True)

    await a.close()
    await b.close()
    print("\nAll checks passed." if not failures else f"\n{len(failures)} FAILED: " + "; ".join(failures))
    sys.exit(1 if failures else 0)


asyncio.run(main())
