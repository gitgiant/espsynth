"""The device test's sound checks: snapshots of the board's output, measured. Part of tools/device_test.py (run that)."""
from dt_common import *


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
