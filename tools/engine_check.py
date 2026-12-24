"""Checks the engine's FM, Pluck and Wavetable sources, the insert effects and the two-thread
rendering on the PC: renders notes with tools/out/render.exe and measures the result. No board needed.

    python tools/engine_check.py

Builds render.exe first (python tools/build.py render). Needs: pip install numpy
"""
import subprocess, sys, wave
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tools" / "out"
EXE = OUT / ("render.exe" if sys.platform == "win32" else "render")
OUT = OUT / "_".join(sys.argv[1:])     # sections named on the command line can run at the same time as others
OUT.mkdir(parents=True, exist_ok=True)
RATE = 44100
failures = []
# A plain, dry patch: the filter wide open, no effects, full sustain.
DRY = dict(cutoff=1, resonance=0, filterEnv=0.5, keyTrack=0, echoSend=0, reverbSend=0, attack=0, sustain=1, release=0.2, m1Src=0)


FX_ON = dict(drvOn=1, eqOn=2, cpOn=3, choOn=4, echoOn=5, reverbOn=6, fltOn=7, phsOn=8, flgOn=9, crsOn=10, limOn=11, trmOn=12)


def chained(values):
    """The settings with the effects that are switched on in the chain, in their usual order, unless they say one."""
    if any(k.startswith("fx") for k in values):
        return values
    return {**values, **{f"fx{n}": FX_ON[k] for n, k in enumerate((k for k in FX_ON if values.get(k)), 1)}}


def check(what, ok, detail=""):
    print(("  ok    " if ok else "  FAIL  ") + what + (f"  ({detail})" if detail else ""))
    if not ok:
        failures.append(what)


def render(note=69, hold=1.5, seconds=2.0, vel=127, **values):
    path = OUT / "check.wav"
    args = [str(EXE), str(path), f"note={note}", f"hold={hold}", f"seconds={seconds}", f"vel={vel}"]
    args += [f"{k}={v}" for k, v in chained({**DRY, **values}).items()]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"render failed: {r.stderr.strip()}")
    with wave.open(str(path)) as w:
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2).mean(axis=1) / 32768


def render_phrase(**values):
    """The test phrase (an arpeggio, then a five-note chord on a second channel); returns (samples, what render printed)."""
    path = OUT / "check.wav"
    r = subprocess.run([str(EXE), str(path)] + [f"{k}={v}" for k, v in chained(values).items()], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"render failed: {r.stderr.strip()}")
    with wave.open(str(path)) as w:
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(float) / 32768, r.stdout


def part(x, start, length=0.37):
    return x[int(start * RATE):int((start + length) * RATE)]


def spectrum(x):
    n = 1 << 18
    return np.abs(np.fft.rfft(x * np.hanning(len(x)), n)) / (len(x) / 4), RATE / n


def loudest(x):
    mag, hz = spectrum(x)
    i = int(np.argmax(mag[20:])) + 20
    a, b, c = np.log(mag[i - 1:i + 2] + 1e-12)
    return (i + 0.5 * (a - c) / (a - 2 * b + c)) * hz


def at(x, f):
    mag, hz = spectrum(x)
    i = int(round(f / hz))
    return mag[i - 8:i + 9].max()


def rms(x):
    return float(np.sqrt(np.mean(x ** 2)))


def cents(got, want):
    return 1200 * np.log2(got / want)


def hz_of(note):
    return 440 * 2 ** ((note - 69) / 12)


def pluck():
    print("Pluck")
    worst = left = 0
    for note in (28, 40, 52, 64, 76, 88, 100):
        for damp in (0.0, 0.3, 1.0):
            x = render(note, mode=2, plDamp=damp, plDecay=0.9)
            # Measured over the first 25 cycles or so: a damped high string is gone after that.
            f = loudest(part(x, 0.02, min(0.6, max(0.1, 25 / hz_of(note)))))
            off = cents(f / max(round(f / hz_of(note)), 1), hz_of(note))
            worst = max(worst, abs(off))
            # Once it has faded there must be nothing left, in particular no steady offset.
            left = max(left, abs(float(np.mean(part(x, 1.2, 0.3)))))
    check("in tune from E1 to E7 at any damping", worst < 3, f"worst {worst:.1f} cents")
    check("no steady offset is left on the string", left < 0.0005, f"{left:.5f}")
    x = render(64, mode=2, o1Oct=3, o1Semi=0.5 + 7 / 24)
    f = loudest(part(x, 0.1, 0.6))
    check("oscillator 1's octave and semitone tune the string", abs(cents(f / round(f / hz_of(83)), hz_of(83))) < 3, f"{f:.1f} Hz")
    times = []
    for note in (40, 64, 88):
        x = render(note, hold=3.5, seconds=4, mode=2, plDecay=0.5, plDamp=0)       # 0.5 on the knob is 1 s
        env = np.array([rms(x[i:i + 2205]) for i in range(0, len(x) - 2205, 2205)])
        times.append(np.argmax(env < env[1] * 0.001) * 0.05)
    check("Decay sets the time to fade, the same for low and high notes", all(0.6 < t < 1.4 for t in times), " ".join(f"{t:.2f} s" for t in times))
    x = render(52, mode=2, plDamp=0.0, plDecay=0.8); y = render(52, mode=2, plDamp=1.0, plDecay=0.8)
    hi = lambda z: rms(np.diff(part(z, 0.5))) / rms(part(z, 0.5))
    check("Damping takes the high frequencies away faster", hi(y) < 0.5 * hi(x), f"brightness {hi(x):.3f} against {hi(y):.3f}")
    x = render(52, mode=2, plTone=1.0); y = render(52, mode=2, plTone=0.1)
    hi = lambda z: rms(np.diff(part(z, 0.0, 0.05))) / rms(part(z, 0.0, 0.05))
    check("Pick tone makes the pick duller", hi(y) < 0.5 * hi(x), f"{hi(x):.3f} against {hi(y):.3f}")
    check("the pick is about as loud at any tone", 0.5 < rms(part(y, 0, 0.05)) / rms(part(x, 0, 0.05)) < 2, f"{rms(part(y, 0, 0.05)) / rms(part(x, 0, 0.05)):.2f}")
    x = render(52, mode=2)
    check("level is in line with the other sources", 0.03 < np.abs(x).max() < 0.5, f"peak {np.abs(x).max():.3f}")
    x = render(52, hold=0.3, seconds=1.5, mode=2, release=0.2)
    check("letting go stops the string", rms(part(x, 1.0, 0.3)) < 0.001, f"{rms(part(x, 1.0, 0.3)):.5f}")


def fm():
    print("FM")
    A = 440.0
    one = dict(mode=1, fmAlgo=0, f2Level=0, f3Level=0, f4Level=0)
    x = part(render(**one), 0.5)
    f = loudest(x)
    others = max(at(x, A * h) for h in range(2, 9)) / at(x, A)
    check("one operator is a pure sine at the note", abs(cents(f, A)) < 1 and others < 0.003, f"{f:.2f} Hz, harmonics {others:.4f}")
    # Operator 2 at 4 times the pitch and level 50% swings the phase by 0.5 cycle = pi: the
    # harmonics 1, 3 and 5, 7 and 9 are then J0, J1, J2 of pi = 0.304, 0.285, 0.485.
    x = part(render(**{**one, "f2Ratio": 4, "f2Level": 0.5, "f2Sustain": 1}), 0.5)
    h = [at(x, A * n) / at(x, A) for n in (3, 5, 7, 9)]
    want = [0.2846 / 0.3042, 0.2846 / 0.3042, 0.4854 / 0.3042, 0.4854 / 0.3042]
    check("modulation gives the sidebands the arithmetic says", all(abs(a / b - 1) < 0.05 for a, b in zip(h, want)), " ".join(f"{v:.2f}" for v in h) + " want " + " ".join(f"{v:.2f}" for v in want))
    x = render(**{**one, "f2Ratio": 4, "f2Level": 0.5, "f2Sustain": 0, "f2Decay": 0.3})
    early, late = part(x, 0.0, 0.1), part(x, 1.0)
    check("an operator's envelope fades its modulation", at(early, 5 * A) > 0.3 * at(early, A) and at(late, 5 * A) < 0.01 * at(late, A),
          f"5th harmonic {at(early, 5 * A) / at(early, A):.2f} then {at(late, 5 * A) / at(late, A):.4f}")
    x = part(render(**{**one, "f1Fine": 0.5, "f1Ratio": 2}), 0.5)
    check("Ratio and Fine set an operator's pitch (2 x 1.5)", abs(cents(loudest(x), 3 * A)) < 1, f"{loudest(x):.2f} Hz")
    x = part(render(**{**one, "f1Ratio": 0}), 0.5)
    check("the first Ratio is a half", abs(cents(loudest(x), A / 2)) < 1, f"{loudest(x):.2f} Hz")
    x = part(render(mode=1, fmAlgo=7, f1Level=0, f2Level=0, f3Level=0, f4Level=1, fmFeedback=0.6), 0.5)
    h = [at(x, A * n) / at(x, A) for n in (2, 3, 4)]
    check("feedback turns operator 4 towards a saw", h[0] > 0.2 and h[0] > h[1] > h[2] > 0.02, " ".join(f"{v:.2f}" for v in h))
    # Every algorithm: who is heard. Operators at ratios 1, 2, 3, 4 and level 100%, no modulation depth
    # (FM amount -100% through the matrix), so only the carriers are in the output.
    heard = []
    for algo in range(8):
        x = part(render(mode=1, fmAlgo=algo, f1Ratio=1, f2Ratio=2, f3Ratio=3, f4Ratio=4, f2Level=1, f3Level=1, f4Level=1,
                        f2Sustain=1, f3Sustain=1, f4Sustain=1, m2Src=5, m2Dst=12, m2Amt=0), 0.5)
        top = max(at(x, A * n) for n in (1, 2, 3, 4))
        heard.append("".join(str(n) for n in (1, 2, 3, 4) if at(x, A * n) > 0.3 * top))
    check("each algorithm's carriers are the ones heard", heard == ["1", "1", "1", "1", "13", "123", "123", "1234"], " ".join(heard))
    # Who modulates whom: turn up one operator at a time and see whether the sound changes.
    routes = []
    for algo in range(8):
        base = dict(mode=1, fmAlgo=algo, f1Ratio=1, f2Ratio=1, f3Ratio=1, f4Ratio=1, f1Level=1, f2Level=1, f3Level=1, f4Level=1,
                    f2Sustain=1, f3Sustain=1, f4Sustain=1)
        full = part(render(**base), 0.5)
        r = ""
        for n in (2, 3, 4):
            without = part(render(**{**base, f"f{n}Level": 0}), 0.5)
            r += str(n) if rms(full - without) > 0.02 * rms(full) else "-"
        routes.append(r)
    check("every operator does something in every algorithm", all("-" not in r for r in routes), " ".join(routes))
    x = part(render(**{**one, "f2Ratio": 4, "f2Level": 0.5, "f2Sustain": 1, "m2Src": 5, "m2Dst": 12, "m2Amt": 0}), 0.5)
    check("the matrix can take the FM amount to nothing", at(x, 5 * A) < 0.01 * at(x, A), f"{at(x, 5 * A) / at(x, A):.4f}")
    x = render(**one)
    check("level is in line with the other sources", 0.03 < np.abs(x).max() < 0.5, f"peak {np.abs(x).max():.3f}")


def off_harmonics_db(x, f0):
    """Energy that is not on a harmonic of f0, against the whole (aliasing shows up here)."""
    mag = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    hz = RATE / len(x)
    keep = np.ones(len(mag), bool)
    keep[:4] = False
    for h in range(1, int(RATE / 2 / f0) + 1):
        i = int(round(h * f0 / hz))
        keep[max(i - 4, 0):i + 5] = False
    return 10 * np.log10(np.sum(mag[keep] ** 2) / np.sum(mag ** 2) + 1e-12)


def wavetable():
    print("Wavetable")
    A = 440.0
    one = dict(mode=3, o2Level=0, o3Level=0, wtTable=0, wtPos=0)
    harm = lambda x, f=A: [at(x, f * n) / at(x, f) for n in (2, 3, 4, 5)]
    x = part(render(**one), 0.5)
    check("Basic at 0%: a pure sine at the note", abs(cents(loudest(x), A)) < 1 and max(harm(x)) < 0.003, f"{loudest(x):.2f} Hz, harmonics {max(harm(x)):.4f}")
    x = part(render(**{**one, "wtPos": 1}), 0.5)
    h = harm(x)
    check("Basic at 100%: a square", h[0] < 0.01 and h[2] < 0.01 and abs(h[1] * 3 - 1) < 0.05 and abs(h[3] * 5 - 1) < 0.05, " ".join(f"{v:.3f}" for v in h))
    # Half way between two frames is half of each. Saw sweep's frames 3 and 4 are at 3/7 and 4/7.
    lo, mid, hi = (part(render(**{**one, "wtTable": 1, "wtPos": p}), 0.5) for p in (3 / 7, 3.5 / 7, 4 / 7))
    a, b, c = (at(z, 16 * A) / at(z, A) for z in (lo, mid, hi))
    check("between two frames the wave is a blend of both", min(a, c) < b < max(a, c) and c > 1.5 * a, f"16th harmonic {a:.3f} {b:.3f} {c:.3f}")
    x = part(render(**{**one, "wtTable": 1, "m2Src": 5, "m2Dst": 13, "m2Amt": 1}), 0.5)       # velocity moves 0% to 100%
    y = part(render(**{**one, "wtTable": 1, "wtPos": 1}), 0.5)
    check("the matrix moves the position", abs(at(x, 8 * A) / at(y, 8 * A) - 1) < 0.05, f"8th harmonic {at(x, 8 * A) / at(y, 8 * A):.2f} of the knob's")
    # A slow sweep through a whole table must not click: no step bigger than the wave's own.
    x = render(hold=1.9, **{**one, "wtTable": 3, "l2Rate": 0.2, "l2Wave": 1, "m2Src": 2, "m2Dst": 13, "m2Amt": 1, "wtPos": 0.5})
    step = lambda z: np.abs(np.diff(part(z, 0.2, 1.5))).max()
    rest = max(step(render(hold=1.9, **{**one, "wtTable": 3, "wtPos": f / 7})) for f in range(8))
    check("sweeping the position does not click", step(x) < 1.3 * rest, f"biggest step {step(x):.4f} against {rest:.4f} at rest")
    worst = -99
    for note in (33, 57, 81, 100, 112):
        for table, pos in ((0, 1), (1, 1), (3, 0.6)):
            x = part(render(note, hold=1.9, **{**one, "wtTable": table, "wtPos": pos}), 0.3, 1.4)
            worst = max(worst, off_harmonics_db(x, hz_of(note)))
    check("no aliasing from A1 to E8", worst < -45, f"{worst:.0f} dB off the harmonics at worst")
    quiet, loud, flat, names = 9, 0, 0, []
    for table in range(16):
        for frame in range(8):
            x = part(render(57, **{**one, "wtTable": table, "wtPos": frame / 7}), 0.5, 0.2)
            f = loudest(x)
            flat = max(flat, abs(cents(f / max(round(f / 220), 1), 220)))
            quiet, loud = min(quiet, rms(x)), max(loud, rms(x))
    check("all 16 tables x 8 frames: in tune", flat < 2, f"worst {flat:.1f} cents")
    check("all 16 tables x 8 frames: about equally loud", loud < 3 * quiet, f"quietest {quiet:.4f}, loudest {loud:.4f}")
    x = render(**one)
    check("level is in line with the other sources", 0.03 < np.abs(x).max() < 0.5, f"peak {np.abs(x).max():.3f}")
    x = part(render(**{**one, "o1Level": 0, "sub": 1}), 0.5)
    check("the sub oscillator still works here", abs(cents(loudest(x), A / 2)) < 2, f"{loudest(x):.1f} Hz")


def analog():
    print("Analog (unchanged by the new sources)")
    x = part(render(o1Wave=2, o2Level=0), 0.5)
    h = [at(x, 440 * n) / at(x, 440) for n in (2, 3, 4)]
    check("a saw still has harmonics 1/n", all(abs(v * n - 1) < 0.05 for v, n in zip(h, (2, 3, 4))), " ".join(f"{v:.3f}" for v in h))


def db(ratio):
    return 20 * np.log10(ratio + 1e-12)


def inserts():
    print("Insert effects")
    sine = dict(o1Wave=0, o2Level=0)
    tone = lambda note, **v: part(render(note, **{**sine, **v}), 0.5)
    gain = lambda note, **v: db(at(tone(note, **v), hz_of(note)) / at(tone(note), hz_of(note)))
    every = dict(drvOn=1, eqOn=1, cpOn=1, choOn=1)

    x, y = tone(69), tone(69, eqOn=1)
    check("EQ with every band at 0 dB changes nothing", rms(x - y) < 1e-4 * rms(x), f"{rms(x - y) / rms(x):.6f}")
    # A shelf is half way (7.5 of 15 dB) at its corner, 200 Hz and 4 kHz; G3 is 196 Hz, C8 4186 Hz.
    g = [gain(55, eqOn=1, eqLow=1), gain(55, eqOn=1, eqLow=0), gain(31, eqOn=1, eqLow=1), gain(91, eqOn=1, eqLow=1)]
    check("EQ low shelf: +/-7.5 dB at 200 Hz, nearly all 15 dB at 49 Hz, nothing at 1.6 kHz",
          abs(g[0] - 7.5) < 0.7 and abs(g[1] + 7.5) < 0.7 and 12.5 < g[2] < 15.2 and abs(g[3]) < 0.5, " ".join(f"{v:+.1f}" for v in g) + " dB")
    g = [gain(108, eqOn=1, eqHigh=1), gain(108, eqOn=1, eqHigh=0), gain(57, eqOn=1, eqHigh=1)]
    check("EQ high shelf: +/-7.5 dB at 4 kHz, nothing at 220 Hz", abs(g[0] - 7.5) < 0.8 and abs(g[1] + 7.5) < 0.8 and abs(g[2]) < 0.5, " ".join(f"{v:+.1f}" for v in g) + " dB")
    # The mid band's default centre is 989 Hz (B5 is 988 Hz); two octaves away it does little.
    g = [gain(83, eqOn=1, eqMid=1), gain(83, eqOn=1, eqMid=0), gain(59, eqOn=1, eqMid=1), gain(107, eqOn=1, eqMid=1)]
    check("EQ mid: +/-15 dB at its centre, little two octaves away", abs(g[0] - 15) < 0.5 and abs(g[1] + 15) < 0.5 and g[2] < 3 and g[3] < 3, " ".join(f"{v:+.1f}" for v in g) + " dB")
    g = [gain(59, eqOn=1, eqMid=1, eqMidHz=0.0613), gain(83, eqOn=1, eqMid=1, eqMidHz=0.0613)]   # centre at 246 Hz (B3)
    check("EQ mid: 'Mid at' moves the centre", abs(g[0] - 15) < 0.7 and g[1] < 3, " ".join(f"{v:+.1f}" for v in g) + " dB")

    harm = lambda z: [at(z, 440 * n) / at(z, 440) for n in (2, 3, 5)]
    x, low, mid, full, dull = tone(69), tone(69, drvOn=1, drvAmt=0, drvTone=1), tone(69, drvOn=1, drvAmt=0.5, drvTone=1), tone(69, drvOn=1, drvAmt=1, drvTone=1), tone(69, drvOn=1, drvAmt=1, drvTone=0)
    check("Drive at 0% is nearly clean", harm(low)[1] < 0.01, f"3rd harmonic {harm(low)[1]:.4f}")
    check("Drive adds odd harmonics, more as it is turned up", harm(full)[1] > harm(mid)[1] > 0.02 and harm(full)[1] > 0.15 and harm(full)[0] < 0.01,
          f"3rd harmonic {harm(mid)[1]:.3f} at 50%, {harm(full)[1]:.3f} at 100%; 2nd {harm(full)[0]:.4f}")
    check("Drive: Tone takes the top off", harm(dull)[2] < 0.5 * harm(full)[2], f"5th harmonic {harm(dull)[2]:.3f} against {harm(full)[2]:.3f}")
    r = [rms(z) / rms(x) for z in (low, mid, full)]
    check("Drive does not run away with the level", all(0.5 < v < 3.5 for v in r), "x" + " x".join(f"{v:.2f}" for v in r) + " of clean at 0, 50, 100%")

    # Two notes 7.1 dB apart (velocity 127 and 64), both far over the threshold: 4:1 leaves a quarter of that.
    level = lambda vel, **v: db(rms(part(render(69, vel=vel, **{**sine, **v}), 0.8)))
    apart = level(127) - level(64)
    squeezed = level(127, cpOn=1, cpThresh=0) - level(64, cpOn=1, cpThresh=0)
    check("Compressor at 4:1 leaves a quarter of a level difference", abs(apart / squeezed - 4) < 0.5, f"{apart:.1f} dB becomes {squeezed:.1f} dB")
    same = level(127, cpOn=1, cpThresh=0, cpRatio=0) - level(127)
    check("Compressor at 1:1 changes nothing", abs(same) < 0.05, f"{same:+.2f} dB")
    under = level(64, cpOn=1, cpThresh=1) - level(64)
    check("Compressor leaves alone what is under the threshold", abs(under) < 0.05, f"{under:+.2f} dB")
    up = level(64, cpOn=1, cpThresh=1, cpGain=0.5) - level(64)
    check("Compressor: Gain 12 dB is 12 dB", abs(up - 12) < 0.2, f"{up:+.1f} dB")
    z = render(69, **sine, cpOn=1, cpThresh=0, cpRatio=1, cpAttack=1)
    check("Compressor: a slow attack lets the start of the note through", rms(part(z, 0.0, 0.02)) > 2 * rms(part(z, 1.0, 0.2)), f"x{rms(part(z, 0.0, 0.02)) / rms(part(z, 1.0, 0.2)):.1f} of the settled level")

    spread = lambda z: off_harmonics_db(part(z, 0.3, 1.0), 440)
    x, y, still = render(69, **sine), render(69, **sine, choOn=1, choDepth=1, choMix=1, choRate=0.7), render(69, **sine, choOn=1, choDepth=0, choMix=1)
    check("Chorus spreads a pure tone; with Depth 0 it does not", spread(y) > -30 and spread(still) < -50 and spread(x) < -50, f"{spread(y):.0f} dB, {spread(still):.0f} dB, dry {spread(x):.0f} dB")
    z = render(69, **sine, choOn=1, choMix=0)
    check("Chorus at Mix 0 changes nothing", rms(z - x) < 1e-3 * rms(x), f"{rms(z - x) / rms(x):.5f}")
    check("Chorus is about as loud as dry", 0.5 < rms(part(y, 0.3, 1.0)) / rms(part(x, 0.3, 1.0)) < 1.6, f"x{rms(part(y, 0.3, 1.0)) / rms(part(x, 0.3, 1.0)):.2f}")
    # A channel's effects stop a moment after its last voice (they are not worked out for a silent
    # channel). The same note again must then sound exactly as it did the first time: nothing of
    # the first is left in the chorus. (Notes start on a 64-sample boundary.)
    z = render(69, hold=0.2, again=0.6, seconds=1.2, release=0, **sine, **every, choDepth=0, choMix=1, cpThresh=1)
    second = -(-int(np.float32(0.6) * RATE) // 64) * 64
    a, b = z[:4410], z[second:second + 4410]
    check("after a note the channel's effects come to rest", np.abs(part(z, 0.35, 0.2)).max() == 0 and rms(a) > 0.01, f"{np.abs(part(z, 0.35, 0.2)).max():.6f}")
    check("the same note again sounds the same: nothing is left in the chorus", rms(a - b) < 2e-4 * rms(a), f"difference {rms(a - b) / rms(a):.6f}")
    z = render(69, **{**sine, **every, "o1Wave": 2, "o2Level": 1, "drvAmt": 1, "eqLow": 1, "eqMid": 1, "eqHigh": 1, "cpGain": 1})
    check("everything turned up stays finite and inside full scale", np.all(np.isfinite(z)) and np.abs(z).max() <= 1.0, f"peak {np.abs(z).max():.3f}")

    # ---- the chain ----
    same = lambda a, b: rms(a - b) < 1e-4 * rms(a)
    dry = render(69, **sine)
    check("an effect that is on but in no slot does nothing", same(dry, render(69, **sine, drvOn=1, fx1=0)))
    check("one in a slot but off does nothing", same(dry, render(69, **sine, drvOn=0, fx1=1)))
    pair = dict(drvOn=1, drvAmt=0.8, fltOn=1, fltCut=0.45)
    a, b = render(69, **sine, **pair, fx1=1, fx2=7), render(69, **sine, **pair, fx1=7, fx2=1)
    check("the order counts: a filter after the distortion takes off its harmonics, before it does not",
          harm(part(b, 0.5))[1] > 3 * harm(part(a, 0.5))[1], f"{harm(part(a, 0.5))[1]:.3f} after, {harm(part(b, 0.5))[1]:.3f} before")
    check("empty slots and one named twice change nothing", same(a, render(69, **sine, **pair, fx2=1, fx4=7, fx6=1)))

    cut = lambda note, **v: gain(note, fltOn=1, fltRes=0.31, **v)     # Resonance 31% is flat (a Butterworth filter)
    mid = 0.5547                                                      # 975 Hz
    g = [cut(83, fltCut=mid), cut(107, fltCut=mid), cut(47, fltCut=mid)]
    check("Filter low-pass: -3 dB at its cutoff, 24 dB down two octaves over, flat under", abs(g[0] + 3) < 0.7 and -27 < g[1] < -22 and abs(g[2]) < 0.3, " ".join(f"{v:+.1f}" for v in g) + " dB")
    g = [cut(83, fltCut=mid, fltType=1), cut(59, fltCut=mid, fltType=1), cut(107, fltCut=mid, fltType=1)]
    check("Filter high-pass: the other way round", abs(g[0] + 3) < 0.7 and -27 < g[1] < -22 and abs(g[2]) < 0.6, " ".join(f"{v:+.1f}" for v in g) + " dB")
    g = [cut(83, fltCut=mid, fltType=2), cut(47, fltCut=mid, fltType=2), cut(83, fltCut=mid, fltType=3), cut(47, fltCut=mid, fltType=3)]
    check("Filter band-pass and notch", abs(g[0]) < 0.3 and g[1] < -12 and g[2] < -20 and abs(g[3]) < 0.6, " ".join(f"{v:+.1f}" for v in g) + " dB")

    env = lambda z, n=441: np.sqrt(np.mean(z[:len(z) // n * n].reshape(-1, n) ** 2, axis=1))
    dips = lambda **v: (lambda e: 20 * np.log10(e.max() / max(e.min(), 1e-6)))(env(part(render(83, seconds=3, hold=2.9, **sine, **v), 0.5, 2.3)))
    swing = [dips(), dips(phsOn=1, phsRate=0.7, phsDepth=1, phsFeed=0), dips(phsOn=1, phsRate=0.7, phsDepth=1, phsMix=0), dips(flgOn=1, flgRate=0.7, flgDepth=1), dips(flgOn=1, flgRate=0.7, flgDepth=1, flgMix=0)]
    check("Phaser and Flanger: notches pass over a tone; not at Mix 0", swing[0] < 0.5 and swing[1] > 12 and swing[2] < 0.5 and swing[3] > 6 and swing[4] < 0.5, " ".join(f"{v:.1f}" for v in swing) + " dB")
    for name, v in (("Phaser", dict(phsOn=1, phsFeed=1, phsDepth=1)), ("Flanger", dict(flgOn=1, flgFeed=1, flgDepth=1)), ("Filter", dict(fltOn=1, fltRes=1, fltCut=0.5))):
        z = render(45, seconds=6, hold=3, release=0, **v)
        check(f"{name} turned up: finite, and dies away after the note", np.all(np.isfinite(z)) and rms(part(z, 5.4, 0.5)) < 1e-3 * rms(part(z, 2, 0.5)), f"{rms(part(z, 5.4, 0.5)):.6f}")

    z = tone(69, crsOn=1, crsBits=0.0667, crsRate=1)                  # 2 bits: steps of a half
    check("Bitcrusher: fewer bits, fewer levels", len(np.unique(np.round(np.abs(render(69, vel=127, level=1, **sine, crsOn=1, crsBits=0.2, crsRate=1)[8820:17640]), 3))) < 12)
    a, b = tone(69, crsOn=1, crsBits=1, crsRate=1), tone(69, crsOn=1, crsBits=1, crsRate=0.4)
    check("Bitcrusher: 16 bits at the full rate is clean, a low rate is not", off_harmonics_db(a, 440) < -50 and rms(b - tone(69)) > 0.2 * rms(b), f"{off_harmonics_db(a, 440):.0f} dB")

    a = [np.abs(part(render(69, vel=v, **sine, limOn=1, limGain=1, limCeil=0.5), 0.0, 1.0)).max() for v in (30, 127)]
    check("Limiter: nothing passes the Ceiling, soft and loud notes come out alike", a[1] < 1.02 * a[0] and a[0] > 0.05, f"peaks {a[0]:.3f} {a[1]:.3f}")
    check("Limiter with no Gain leaves a quiet sound alone", same(dry, render(69, **sine, limOn=1, limGain=0, limCeil=1)))

    e = env(part(render(69, seconds=3, hold=2.9, **sine, trmOn=1, trmDepth=1, trmSync=10), 0.5, 2.0))   # 1/8 at 120: 4 a second
    turns = np.sum((e[1:-1] > e[:-2]) & (e[1:-1] >= e[2:]))
    check("Tremolo in sync at 1/8: four a second, down to silence", abs(turns - 8) <= 1 and e.min() < 0.02 * e.max(), f"{turns} in 2 s")
    x, _ = render_phrase(note=69, hold=2.9, seconds=3, **{**DRY, **sine}, trmOn=1, trmMode=1, trmDepth=1, trmRate=0.6)
    l, r = env(x[0::2][22050:]), env(x[1::2][22050:])
    check("Tremolo on Pan goes from side to side and keeps the sum", l.min() < 0.05 * l.max() and r.min() < 0.05 * r.max() and np.ptp((l + r)[:200]) < 0.05 * (l + r).max(), f"sum moves {np.ptp((l + r)[:200]) / (l + r).max():.3f}")

    z = render(69, hold=0.1, seconds=2, release=0, **sine, echoOn=1, echoSend=1, echoFeedback=0.5, echoSync=7)   # 1/4 at 120: half a second
    e = [rms(part(z, t, 0.08)) for t in (0.01, 0.3, 0.51, 0.8, 1.01, 1.51)]
    check("Echo: repeats half a second apart, each weaker, silence between", e[2] > 0.5 * e[0] and 0.3 < e[4] / e[2] < 0.55 and e[5] < e[4] and e[1] < 1e-3 and e[3] < 1e-3, " ".join(f"{v:.3f}" for v in e))
    z = render(69, hold=0.1, seconds=2, release=0, **sine, echoOn=1, echoSend=1, echoFeedback=0, echoSync=3)     # a whole note: two seconds
    check("Echo: nothing old comes out before the first repeat", rms(part(z, 0.3, 1.6)) == 0)
    a = render(69, hold=0.1, seconds=2, release=0, **sine, reverbOn=1, reverbSend=1)
    check("Reverb rings on after the note, and is quiet without its slot", rms(part(a, 0.4, 0.3)) > 1e-3 and rms(part(render(69, hold=0.1, seconds=2, release=0, **sine, reverbOn=1, reverbSend=1, fx1=0), 0.4, 0.3)) == 0)

    # ---- Mix: from the sound that goes in (0) to the effect alone (100%, the default) ----
    saws = dict(note=57, hold=0.5, seconds=0.6, o1Wave=2)
    plain = render(**saws)
    for name, mix, on in (("Distortion", "drvMix", dict(drvOn=1, drvAmt=1)), ("EQ", "eqMix", dict(eqOn=1, eqLow=0.65, eqHigh=0)), ("Compressor", "cpMix", dict(cpOn=1, cpThresh=0.3)),
                          ("Filter", "fltMix", dict(fltOn=1, fltCut=0.3)), ("Limiter", "limMix", dict(limOn=1, limCeil=0)), ("Tremolo", "trmMix", dict(trmOn=1, trmDepth=1))):
        wet, half, none = (render(**saws, **on, **{mix: v}) for v in (1, 0.5, 0))
        check(f"{name}'s Mix: 0 is the sound alone, 50% half way", same(none, plain) and rms(wet - plain) > 0.01 * rms(plain) and rms(half - (wet + plain) / 2) < 1e-3 * rms(plain),
              f"{rms(half - (wet + plain) / 2) / rms(plain):.5f}")

    # ---- the FX channels (strips 9 and 10): what the channels send them, through a chain of their own ----
    bus = lambda **v: {k.replace("fx1_", "9.").replace("fx2_", "10."): x for k, x in v.items()}
    note = dict(note=69, hold=0.1, seconds=2, release=0, **sine)
    base = render(**note)
    check("an FX channel that nothing is sent to is silent", same(base, render(**note, **bus(fx1_echoOn=1, fx1_echoSend=1, fx1_fx1=5))))
    z = render(**note, send1=1)
    check("with no effects it gives what it is sent: twice as loud", rms(z - 2 * base) < 0.02 * rms(z), f"{rms(z - 2 * base) / rms(z):.4f}")
    z = render(**note, send1=0.5, **bus(fx1_echoOn=1, fx1_echoSend=1, fx1_echoFeedback=0, fx1_echoSync=7, fx1_fx1=5)) - base
    e = [rms(part(z, t, 0.08)) for t in (0.01, 0.51, 1.01)]
    check("an echo there gives the echoes alone, as much as is sent", e[0] < 1e-3 and abs(e[1] / rms(part(base, 0.01, 0.08)) - 0.35) < 0.03 and e[2] < 1e-3, " ".join(f"{v:.4f}" for v in e))
    z = render(**note, send1=0.5, **bus(fx1_echoOn=1, fx1_echoSend=1, fx1_echoSync=7, fx1_fx1=5, fx1_mute=1))
    check("muted, it is not heard", same(base, z))
    wet = lambda **v: render(**note, send2=1, **bus(fx2_reverbOn=1, fx2_reverbSend=1, fx2_fx1=6, **v)) - base
    a, b, c = wet(), wet(fx2_level=0.4), wet(fx2_fltOn=1, fx2_fltCut=0.95, fx2_fltType=1, fx2_fx2=7)
    r = [rms(part(x, 0.3, 0.5)) for x in (a, b, c)]
    check("a reverb on FX 2 rings; that channel's level and the effects after it work on the reverb", r[0] > 1e-3 and abs(r[1] / r[0] - 0.25) < 0.02 and r[2] < 0.1 * r[0], " ".join(f"{v:.5f}" for v in r))
    one = render(**note, reverbOn=1, reverbSend=1, fx1=6) - base
    check("as loud as the same reverb on the channel itself", abs(db(rms(part(one, 0.3, 0.5)) / r[0])) < 0.5, f"{db(rms(part(one, 0.3, 0.5)) / r[0]):+.2f} dB")
    check("a muted channel sends nothing", np.abs(render(**note, send1=1, mute=1)).max() == 0)

    # ---- the master (strip 11): a chain for the whole mix, in stereo, before the master volume ----
    def sides(**v):
        render(**note, **{k.replace("m_", "11."): x for k, x in v.items()})
        with wave.open(str(OUT / "check.wav")) as w:
            x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2) / 32768
        return x[:, 0], x[:, 1]
    limit = dict(m_limOn=1, m_limGain=1, m_limCeil=0.5, m_fx1=11)      # 24 dB up, then no more than -12 dB
    top = 10 ** (-12 / 20) * 0.6 ** 2 * 1.4 * 30000 / 32768
    l, r = sides(pan=0.25, **limit)
    check("a limiter on the master holds the mix at its Ceiling", 0.9 * top < np.abs(l).max() < 1.02 * top, f"{np.abs(l).max():.4f} of {top:.4f}")
    check("and leaves the sound where it was panned", abs(rms(part(l, 0.02, 0.07)) / rms(part(r, 0.02, 0.07)) - 3) < 0.1, f"{rms(part(l, 0.02, 0.07)) / rms(part(r, 0.02, 0.07)):.2f} to 1")
    l, r = sides(pan=0, m_drvOn=1, m_drvAmt=1, m_choOn=1, m_fx1=1, m_fx2=4)
    check("its effects keep the sides apart", rms(l) > 0.01 and np.abs(r).max() == 0)
    z = render(**note, **{"11.echoOn": 1, "11.echoSend": 1, "11.echoFeedback": 0, "11.echoSync": 7, "11.fx1": 5})
    e = [rms(part(z, t, 0.08)) / rms(part(base, 0.01, 0.08)) for t in (0.01, 0.51, 1.01)]
    check("an echo on the master comes on top of the sound, also after the last note", abs(e[0] - 1) < 0.02 and abs(e[1] - 0.7) < 0.03 and e[2] < 1e-2, " ".join(f"{v:.3f}" for v in e))
    mast = {"11.reverbOn": 1, "11.reverbSend": 1, "11.fx1": 6}
    on = render(**note, **mast) - base
    chan = render(**note, reverbOn=1, reverbSend=1, fx1=6) - base
    check("a reverb on the master sounds as it does on the channel", rms(part(on, 0.3, 0.5)) > 1e-3 and abs(db(rms(on - chan) / rms(chan))) > 40, f"{db(rms(on - chan) / rms(chan)):.0f} dB apart")
    both = render(**note, reverbOn=1, reverbSend=1, fx1=6, **mast) - base
    check("with one on the channel too: the two sends added up, no feedback", rms(both - 2 * chan) < 0.02 * rms(both), f"{rms(both - 2 * chan) / rms(both):.4f}")
    busy = dict(send1=1, **{"9.reverbOn": 1, "9.reverbSend": 1, "9.fx1": 6}, **mast)
    alone = render(**note, send1=1, **{"9.reverbOn": 1, "9.reverbSend": 1, "9.fx1": 6}) - base
    z = render(**note, **busy) - base
    check("and with one on FX 1", rms(z - alone - chan) < 0.02 * rms(z), f"{rms(z - alone - chan) / rms(z):.4f}")
    z = render(**{**note, **busy, "9.level": 0.4}) - base
    check("FX 1's level then works on what it sends", rms(z - 0.25 * alone - chan) < 0.02 * rms(z), f"{rms(z - 0.25 * alone - chan) / rms(z):.4f}")
    two = lambda **v: render(**note, send1=1, send2=1, **{f"{n}.{k}": x for n in (9, 10) for k, x in dict(reverbOn=1, reverbSend=1, fx1=6).items()}, **v) - base
    z, m = two(), two(**{"9.mute": 1})
    check("a reverb on both FX channels: both are heard, and each still when the other is muted", rms(z - 2 * alone) < 0.02 * rms(z) and rms(m - alone) < 0.02 * rms(m), f"{rms(z - 2 * alone) / rms(z):.4f} {rms(m - alone) / rms(m):.4f}")
    x = render(69, hold=0.1, seconds=20, release=0, **sine, reverbSize=1, reverbType=6, reverbOn=1, reverbSend=1, fx1=6, **busy)
    check("the longest shimmer on all three dies away", rms(part(x, 18, 1.5)) < 0.5 * rms(part(x, 1, 1.5)), f"{rms(part(x, 1, 1.5)):.5f} then {rms(part(x, 18, 1.5)):.5f}")
    wet = lambda **v: render(**note, reverbOn=1, reverbSend=1, fx1=6, **v)
    a, b = wet(), wet(**{"11.fltOn": 1, "11.fltCut": 0.95, "11.fltType": 1, "11.fx1": 7})
    check("the reverb goes through the master's effects too", rms(part(b, 0.3, 0.5)) < 0.1 * rms(part(a, 0.3, 0.5)), f"{rms(part(a, 0.3, 0.5)):.5f} {rms(part(b, 0.3, 0.5)):.5f}")
    note = dict(note=69, hold=1.9, seconds=2, release=0, **sine)
    l, r = sides(m_trmOn=1, m_trmMode=1, m_trmDepth=1, m_trmRate=0.5, m_fx1=12)
    lr = [(rms(part(l, t, 0.05)), rms(part(r, t, 0.05))) for t in np.arange(0.05, 1.8, 0.05)]
    check("auto-pan on the master goes from side to side", max(a / (b + 1e-6) for a, b in lr) > 5 and max(b / (a + 1e-6) for a, b in lr) > 5)

    # The sends, and an FX channel's own settings, follow automation clips as any setting does.
    song = ["bars 1", "0 380 1 69 100", "clip 1 0 384 1", "auto 1 1 send1 384", "point 0 0", "point 384 1", "aclip 2 0 384 1"]
    x, _ = seq_render(song, 1.9)
    e = [rms(part(x, t, 0.05)) for t in (0.1, 1.0, 1.8)]
    check("a send follows an automation clip from 0 to 100%", abs(e[1] / e[0] - 1.5 / 1.06) < 0.06 and abs(e[2] / e[0] - 1.9 / 1.06) < 0.06, " ".join(f"{v:.4f}" for v in e))
    x, _ = seq_render(song[:3] + ["auto 1 9 level 384", "point 0 0", "point 384 0.8", "aclip 2 0 384 1"], 1.9, send1=1)
    e = [rms(part(x, t, 0.05)) for t in (0.05, 1.8)]
    check("and so does FX 1's own level", e[1] > 1.6 * e[0], " ".join(f"{v:.4f}" for v in e))

    # The compressor follows channel 2: it ducks while that one plays (a pattern: channel 1 holds, 2 hits at the second beat).
    duck = ["bars 1", "0 380 1 69 100", "96 48 2 33 127"]
    x, _ = seq_render(duck, 1.8, cpOn=1, cpKey=2, cpThresh=0, cpRatio=1, cpAttack=0, cpRelease=0.3)
    plain, _ = seq_render(duck, 1.8)
    e = [at(part(x, t, 0.2), 440) / at(part(plain, t, 0.2), 440) for t in (0.2, 0.52, 1.4)]
    check("Compressor following channel 2 ducks while it plays, and comes back", abs(e[0] - 1) < 0.05 and e[1] < 0.4 and e[2] > 0.9, " ".join(f"x{v:.2f}" for v in e))


def two_threads():
    print("Two threads")
    busy = dict(o3Level=1, unison=2, uniDetune=0.5, l2Wave=4, l2Key=1, l2Rate=0.9, m2Src=2, m2Dst=5, m2Amt=0.6, noise=0.2, sub=0.5)
    for name, patch in (("analog", busy), ("FM", dict(mode=1, f2Level=0.7, f3Level=0.5, f4Level=0.5, fmFeedback=0.4)), ("pluck", dict(mode=2)),
                        ("wavetable", dict(mode=3, wtTable=3, wtPos=0.4, o3Level=1))):
        one, _ = render_phrase(**patch)
        worst, share = 0, 0
        for _ in range(4):
            two, said = render_phrase(**patch, helper=1)
            worst = max(worst, float(np.abs(one - two).max()))
            share = max(share, float(said.split("second thread:")[1].split("%")[0]))
        check(f"{name}: two threads give the same sound as one", worst <= 2.5 / 32768, f"biggest difference {worst * 32768:.1f} steps of 16 bits")
        check(f"{name}: the second thread did some of the work", share > 1, f"{share:.0f}% of the voices")


def seq_render(pattern, seconds, edit=None, **values):
    """Plays a pattern (a list of lines, see render.cpp) with a dry sine; returns (samples, the "seq:" figures)."""
    (OUT / "pattern.txt").write_text("\n".join(pattern) + "\n")
    extra = []
    if edit:
        (OUT / "edit.txt").write_text("\n".join(edit) + "\n")
        extra.append(f"edit={OUT / 'edit.txt'}")
    patch = {**DRY, "o1Wave": 0, "o2Level": 0, "release": 0, "m1Src": 0, **values}
    x, said = render_phrase(**{f"pattern": OUT / "pattern.txt", "seconds": seconds}, **dict(e.split("=") for e in extra), **patch)
    figures = dict(kv.split("=") for kv in said.split("seq:")[1].split())
    return x.reshape(-1, 2).mean(axis=1), {k: int(v) for k, v in figures.items()}


def onsets(x, expected, level):
    """For each expected sample position, the first sample near it that is louder than `level`."""
    found = []
    for t in expected:
        w = np.abs(x[max(0, t - 300):t + 600])
        i = np.argmax(w > level)
        found.append(max(0, t - 300) + i if w[i] > level else None)
    return found


def sequencer():
    print("Sequencer")
    # A click on every beat at an awkward tempo (a beat is 19270.26 samples), for two minutes.
    bpm, seconds = 137.31, 120
    beat = 60 / bpm * RATE
    x, f = seq_render(["bars 1"] + [f"{b * 96} 24 1 81 127" for b in range(4)], seconds, bpm=bpm)
    beats = int((seconds - 0.2) * bpm / 60) + 1
    expected = [round(k * beat) for k in range(beats)]
    got = onsets(x, expected, 0.02 * np.abs(x).max())
    missing = sum(g is None for g in got)
    err = np.array([g - t for g, t in zip(got, expected) if g is not None], float)
    check("every beat of two minutes is there", missing == 0, f"{beats} beats, {missing} missing")
    if len(err) > 10:
        drift = np.polyfit(np.array(expected[:len(err)], float) / RATE, err, 1)[0] * seconds
        check("notes land within a block of where they belong", err.max() - err.min() <= 40, f"{err.min():+.0f} to {err.max():+.0f} samples from the exact time (a block is 32)")
        check("no drift over two minutes", abs(drift) < 2, f"{drift:+.2f} samples over {seconds} s")
    check("the sequencer counted every note it started", f["notes"] == int(seconds * bpm / 60) + 1, f"{f['notes']} notes")
    want = f["samples"] * bpm * 96 / 60 / RATE
    check("its clock: ticks played match samples played", abs(f["ticks"] - want) < 1.01, f"{f['ticks']} ticks against {want:.2f}")

    # A note longer than the pattern is cut at the end and starts again with the loop (120 bpm: a bar is 2 s).
    x, _ = seq_render(["bars 1", "192 1000 1 81 127"], 4.5, bpm=120)
    on, off = rms(part(x, 3.1, 0.8)), rms(part(x, 2.2, 0.7))
    check("a note past the pattern's end is cut there", on > 0.01 and off < on / 300, f"level {on:.3f} while on, {20 * np.log10(off / on + 1e-9):.0f} dB while it should be off")

    # Edits while playing: at 2 s the four A5 beats are deleted and four E5 off-beats added; stopping at 4 s
    # leaves nothing sounding.
    x, f = seq_render(["bars 1"] + [f"{b * 96} 24 1 81 127" for b in range(4)], 5,
                      edit=[f"- {b * 96} 1 81" for b in range(4)] + [f"+ {b * 96 + 48} 24 1 76 127" for b in range(4)],
                      bpm=120, edit_at=2.0, stop_at=4.0)
    before, after = part(x, 0.0, 1.95), part(x, 2.3, 1.6)
    check("before the edit: A5 on the beats", at(before, hz_of(81)) > 10 * at(before, hz_of(76)))
    check("after the edit: E5, and no A5 left", at(after, hz_of(76)) > 30 * at(after, hz_of(81)),
          f"A5 {20 * np.log10(at(after, hz_of(81)) / at(after, hz_of(76)) + 1e-12):.0f} dB under E5")
    e5 = onsets(x, [round((2.25 + 0.5 * k) * RATE) for k in range(3)], 0.02 * np.abs(x).max())
    check("the new notes come on the off-beats", all(g is not None and -32 <= g - round((2.25 + 0.5 * k) * RATE) < 40 for k, g in enumerate(e5)), str(e5))
    check("stop leaves nothing sounding", rms(part(x, 4.2, 0.7)) < 1e-4, f"{rms(part(x, 4.2, 0.7)):.6f}")
    check("the stopped sequencer says so", f["playing"] == 0)


def pitch_at(x, start, length=0.3):
    return loudest(part(x, start, length))


def glide_knob(seconds):
    return np.log(seconds / 0.01) / np.log(200)       # the Glide knob is 10 ms to 2 s, exponential


def notes():
    """Phase 2b: a note's fine pitch, slide notes, glide, and the Mono and Legato play modes. 120 bpm:
    a beat (96 ticks) is 0.5 s."""
    print("Notes: fine pitch, slides, glide, mono, legato")
    x, _ = seq_render(["bars 1", "0 192 1 69 127 0 0 50", "192 192 1 69 127 0 0 -100"], 1.9, bpm=120)
    a, b = pitch_at(x, 0.1, 0.8), pitch_at(x, 1.1, 0.7)
    check("fine pitch +50 cents", abs(cents(a, 440 * 2 ** (50 / 1200))) < 1, f"{cents(a, 440):+.1f} cents from A4")
    check("fine pitch -100 cents is G#4", abs(cents(b, hz_of(68))) < 1, f"{cents(b, 440):+.1f} cents from A4")

    # A slide note from the second beat to the third bends A4 up to A5 and stays there.
    x, f = seq_render(["bars 1", "0 384 1 69 127", "96 96 1 81 127 1"], 1.9, bpm=120)
    p0, mid, p1 = pitch_at(x, 0.1, 0.35), pitch_at(x, 0.73, 0.04), pitch_at(x, 1.1, 0.7)
    check("before the slide: A4", abs(cents(p0, 440)) < 2, f"{p0:.1f} Hz")
    check("half way through the slide: half way in pitch (D#5)", abs(cents(mid, hz_of(75))) < 60, f"{mid:.1f} Hz, {cents(mid, hz_of(75)):+.0f} cents from D#5")
    check("after the slide: A5, still the same note", abs(cents(p1, 880)) < 2 and f["notes"] == 1, f"{p1:.1f} Hz, {f['notes']} note started")
    x, f = seq_render(["bars 1", "0 96 1 81 127 1"], 1.0, bpm=120)
    check("a slide note on its own plays nothing", rms(x) < 1e-4 and f["notes"] == 0, f"level {rms(x):.5f}")
    x, f = seq_render(["bars 1", "0 96 1 69 127 2", "96 96 1 72 127"], 1.2, bpm=120)
    check("a muted note plays nothing (phase 4d)", f["notes"] == 1 and rms(part(x, 0.05, 0.4)) < 1e-4 and abs(cents(pitch_at(x, 0.6, 0.35), hz_of(72))) < 2,
          f"{f['notes']} notes started")
    x, f = seq_render(["bars 1", "0 384 1 69 127", "96 96 1 81 127 3"], 1.9, bpm=120)
    check("a muted slide note bends nothing (phase 4d)", abs(cents(pitch_at(x, 1.1, 0.7), 440)) < 2, f"{pitch_at(x, 1.1, 0.7):.1f} Hz")
    x, _ = seq_render(["bars 1", "0 384 1 69 127", "0 384 1 76 127", "96 48 1 74 127 1"], 1.9, bpm=120)
    seg = part(x, 1.0, 0.8)
    check("a chord slides together: A4 + E5 to G4 + D5", at(seg, hz_of(67)) > 10 * at(seg, 440) and at(seg, hz_of(74)) > 10 * at(seg, hz_of(76)),
          f"G4 {at(seg, hz_of(67)):.3f}, D5 {at(seg, hz_of(74)):.3f}, A4 {at(seg, 440):.4f}, E5 {at(seg, hz_of(76)):.4f}")

    # A held key that turns into another (the numpad's bass): one note glides, the chord's stay.
    for play, name in ((0, "Poly"), (2, "Legato")):
        x = render(note=57, slide=64, seconds=2.0, hold=1.5, play=play, o1Wave=0, o2Level=0)
        a, mid, b, end = pitch_at(x, 0.1, 0.35), pitch_at(x, 0.535, 0.05), pitch_at(x, 0.7, 0.7), rms(part(x, 1.8, 0.1))
        check(f"a key slides to another ({name}): from A3, through between, to E4",
              abs(cents(a, 220)) < 3 and 230 < mid < 320 and abs(cents(b, hz_of(64))) < 3, f"{a:.1f}, {mid:.1f}, {b:.1f} Hz")
        check(f"and ends with the new key ({name})", end < 1e-3, f"level {end:.5f}")
    x = render(note=57, slide=59, seconds=2.0, hold=1.5, o1Wave=0, o2Level=0, **{"with": 76})
    seg = part(x, 0.8, 0.6)
    check("the other note of the chord stays put", at(seg, hz_of(76)) > 10 * at(seg, hz_of(78)) and at(seg, hz_of(59)) > 10 * at(seg, 220),
          f"E5 {at(seg, hz_of(76)):.3f}, F#5 {at(seg, hz_of(78)):.4f}, B3 {at(seg, hz_of(59)):.3f}, A3 {at(seg, 220):.4f}")

    # Glide (0.2 s): Poly glides from the last note even after a gap; the first note starts on its own pitch.
    g = glide_knob(0.2)
    two = ["bars 1", "0 96 1 69 127", "192 96 1 81 127"]
    x, _ = seq_render(two, 1.5, bpm=120, glide=g)
    check("glide: the first note starts on its own pitch", abs(cents(pitch_at(x, 0.02, 0.1), 440)) < 5, f"{pitch_at(x, 0.02, 0.1):.1f} Hz")
    mid = pitch_at(x, 1.08, 0.04)
    check("glide (Poly): half way after 0.1 s", abs(cents(mid, hz_of(75))) < 60, f"{mid:.1f} Hz, {cents(mid, hz_of(75)):+.0f} cents from D#5")
    check("glide (Poly): there after 0.2 s", abs(cents(pitch_at(x, 1.22, 0.25), 880)) < 2, f"{pitch_at(x, 1.22, 0.25):.1f} Hz")
    x, _ = seq_render(two, 1.5, bpm=120, glide=g, play=2)
    check("Legato does not glide after a gap", abs(cents(pitch_at(x, 1.01, 0.06), 880)) < 15, f"{pitch_at(x, 1.01, 0.06):.1f} Hz")
    x, _ = seq_render(["bars 1", "0 192 1 69 127", "96 96 1 81 127"], 1.5, bpm=120, glide=g, play=2)
    check("Legato glides between held keys", abs(cents(pitch_at(x, 0.58, 0.04), hz_of(75))) < 60 and abs(cents(pitch_at(x, 0.75, 0.2), 880)) < 2,
          f"{pitch_at(x, 0.58, 0.04):.1f} Hz after 0.1 s, then {pitch_at(x, 0.75, 0.2):.1f} Hz")

    # Mono: one voice. A second key takes it over; letting go of it goes back to the first key.
    over = ["bars 1", "0 288 1 69 127", "96 96 1 76 127"]
    x, _ = seq_render(over, 1.5, bpm=120)
    seg = part(x, 0.6, 0.3)
    check("Poly: two keys held, both sound", at(seg, 440) > 0.3 * at(seg, hz_of(76)))
    x, _ = seq_render(over, 1.5, bpm=120, play=1)
    seg = part(x, 0.6, 0.3)
    check("Mono: the second key takes the voice over", at(seg, 440) < 0.01 * at(seg, hz_of(76)), f"A4 {20 * np.log10(at(seg, 440) / at(seg, hz_of(76)) + 1e-12):.0f} dB under E5")
    check("Mono: letting go goes back to the key still held", abs(cents(pitch_at(x, 1.1, 0.3), 440)) < 2, f"{pitch_at(x, 1.1, 0.3):.1f} Hz")
    # Mono starts the envelope again on each key; Legato does not (it has decayed to its sustain, 30%).
    env = dict(decay=0.3, sustain=0.3)
    x, _ = seq_render(over, 1.5, bpm=120, play=1, **env)
    mono = rms(part(x, 0.505, 0.03)) / rms(part(x, 0.8, 0.1))
    x, _ = seq_render(over, 1.5, bpm=120, play=2, **env)
    legato = rms(part(x, 0.505, 0.03)) / rms(part(x, 0.8, 0.1))
    check("Mono starts the envelope again", mono > 2, f"{mono:.2f} x the sustain level just after the second key")
    check("Legato carries the envelope on", abs(legato - 1) < 0.15, f"{legato:.2f} x the sustain level")
    x, _ = seq_render(over, 1.7, bpm=120, play=2, **env)
    check("Legato: the note ends when the last key comes up", rms(part(x, 1.55, 0.1)) < 1e-4, f"{rms(part(x, 1.55, 0.1)):.6f}")


if not EXE.exists() or EXE.stat().st_mtime < max(p.stat().st_mtime for p in [*(ROOT / "src" / "engine").iterdir(), ROOT / "tools" / "render.cpp"]):
    if subprocess.run([sys.executable, str(ROOT / "tools" / "build.py"), "render"]).returncode:
        sys.exit(1)
def expand(pats, clips, mute=0):
    """What a song should play, as one pattern: the clips' notes written out where they sound, cut at
    the clip's end and where the pattern repeats. pats: {pattern: (bars, [(start, len, ch, key, vel)])};
    clips: [(track, start, len, pattern, offset, muted)], tracks and patterns from 1."""
    notes = []
    for track, start, length, p, offset, muted in clips:
        if muted or mute >> (track - 1) & 1:
            continue
        bars, pn = pats[p]
        L = bars * 384
        for k in range(offset // L, (offset + length) // L + 1):
            base = start - offset + k * L
            for ns, nl, ch, key, vel in pn:
                t = base + ns
                if start <= t < start + length:
                    notes.append((t, min(t + nl, start + length, base + L) - t, ch, key, vel))
    end = -(-max(c[1] + c[2] for c in clips) // 384) * 384
    return [f"bars {end // 384}"] + [" ".join(map(str, n)) for n in sorted(notes)]


def song_lines(pats, clips, mute=0):
    lines = []
    for p, (bars, pn) in pats.items():
        lines += [f"pattern {p}", f"bars {bars}"] + [" ".join(map(str, n)) for n in pn]
    lines += [f"clip {t} {s} {l} {p} {o} {m}" for t, s, l, p, o, m in clips]
    return lines + ([f"mute {mute}"] if mute else [])


def song():
    print("Song mode (the playlist)")
    pats = {1: (1, [(0, 96, 1, 69, 127), (96, 48, 1, 72, 100), (192, 300, 1, 76, 127), (288, 48, 1, 79, 90)]),
            2: (2, [(0, 200, 2, 57, 127), (150, 100, 2, 60, 127), (400, 96, 2, 64, 110), (700, 200, 2, 67, 127)]),
            3: (1, [(0, 384, 3, 84, 127)])}
    clips = [(1, 0, 1536, 1, 0, 0),           # a 1-bar pattern repeated over 4 bars
             (2, 384, 900, 2, 100, 0),        # from part-way into a 2-bar pattern, repeating, over track 1
             (3, 0, 384, 1, 0, 1),            # a muted clip
             (4, 96, 384, 3, 0, 0)]           # on a muted track
    dry = dict(bpm=240, o1Wave=0)
    want, _ = seq_render(expand(pats, clips, mute=8), 9, **dry)
    got, f = seq_render(song_lines(pats, clips, mute=8), 9, **dry)
    diff = np.abs(got - want).max()
    check("a song of clips plays what the same notes in one pattern play", diff < 1e-3 and np.abs(want).max() > 0.05,
          f"largest difference {diff:.5f} (level {np.abs(want).max():.2f}), over two loops of the song")
    check("it loops at the song's end and counts its notes", f["playing"] == 1 and f["notes"] > 30, f"{f['notes']} notes")
    # Moving a clip while the song plays (before the clip has started).
    moved = [c for c in clips if c[0] != 2] + [(2, 1152, 900, 2, 100, 0)]
    want, _ = seq_render(expand(pats, moved, mute=8), 5, **dry)
    got, _ = seq_render(song_lines(pats, clips, mute=8), 5, edit=["-clip 2 384", "clip 2 1152 900 2 100"], edit_at=0.1, **dry)
    diff = np.abs(got - want).max()
    check("a clip moved while playing plays at its new place", diff < 1e-3, f"largest difference {diff:.5f}")
    # Unmuting the track: its clip is heard.
    want, _ = seq_render(expand(pats, clips), 3, **dry)
    got, _ = seq_render(song_lines(pats, clips), 3, **dry)
    diff = np.abs(got - want).max()
    check("an unmuted track's clip plays", diff < 1e-3, f"largest difference {diff:.5f}")


def automation():
    """Automation clips: a cutoff line on the playlist, read back block by block (render's watch=)."""
    print("\nAutomation clips")
    pts = [(0, 0.2), (384, 0.2), (768, 0.8), (1152, 0.8), (1536, 0.5)]   # 4 bars: flat, up, flat, down
    START, LEN, ALEN = 384, 2304, 1536                                    # from bar 2 for 6 bars: it repeats once

    def line(t):
        return float(np.interp(t, [p for p, _ in pts], [v for _, v in pts]))

    lines = ["pattern 2", "bars 1", "auto 1 1 cutoff 1536"] + [f"point {t} {v}" for t, v in pts] + \
            [f"aclip 1 {START} {LEN} 1", "clip 2 0 3840 2"]          # an empty pattern clip: the song runs 10 bars
    (OUT / "pattern.txt").write_text("\n".join(lines) + "\n")
    _, said = render_phrase(pattern=OUT / "pattern.txt", seconds=19.5, watch="cutoff", cutoff=0.65)
    w = np.array([[float(v) for v in l.split()[1:]] for l in said.splitlines() if l.startswith("watch ")])
    tick, target, now = w[:, 0] / 256, w[:, 1], w[:, 2]
    before = tick < START
    check("before its clip the parameter is left alone", np.all(target[before] == 0.65), f"{np.unique(target[before])[:4]}")
    inside = (tick >= START) & (tick < START + LEN)
    want = np.array([line((t - START) % ALEN) for t in tick[inside]])
    err = np.abs(target[inside] - want).max()
    check("inside the clip the target follows the line (within 1%)", err < 0.01, f"largest error {err:.5f}")
    for t, v in pts[1:]:
        for rep in (0, ALEN):
            at = START + rep + t - 1                                   # the smoothed value, just before the point
            if at >= START + LEN:
                continue
            i = np.searchsorted(tick, at)
            check(f"the knob lands on point ({t}, {v}){' the second time round' if rep else ''} (within 1%)",
                  abs(now[i] - line(t)) < 0.01, f"{now[i]:.4f} at tick {tick[i]:.0f}, want {line(t):.4f}")
    after = tick >= START + LEN + 8
    held = np.unique(target[after])
    end_value = line(LEN % ALEN or ALEN)                               # the line where the clip stops
    check("after the clip ends the parameter stays where the clip left it", len(held) == 1 and abs(held[0] - end_value) < 0.001,
          f"{held[:4]}, the line ends at {end_value:.4f}")
    check("the song loops: the parameter is not reset at the loop", tick.max() < 3840 and target[-1] == target[after][0] if after.any() else False)

    # The line between two points, bent: 0 to 1 over 4 bars, read at each quarter.
    for name, tension, shape, want in (("curve, tension 50", 50, 0, [.0595, .1824, .4481]), ("curve, tension -50", -50, 0, [.5555, .8176, .9405]),
                                       ("double curve", 50, 1, [.0912, .5, .9088]), ("hold", 0, 2, [0, 0, 0]), ("stairs of 4", 0, 3, [1 / 3, 2 / 3, 1])):
        (OUT / "pattern.txt").write_text(f"pattern 2\nbars 1\nauto 1 1 cutoff 1536\npoint 0 0 {tension} {shape}\npoint 1536 1\naclip 1 0 1536 1\nclip 2 0 1536 2\n")
        _, said = render_phrase(pattern=OUT / "pattern.txt", seconds=8, watch="cutoff", cutoff=0.65)
        w = np.array([[float(v) for v in l.split()[1:]] for l in said.splitlines() if l.startswith("watch ")])
        got = [w[np.searchsorted(w[:, 0] / 256, t + 2), 1] for t in (384, 768, 1152)]
        check(f"between points: {name}", all(abs(g - v) < 0.01 for g, v in zip(got, want)), " ".join(f"{g:.3f}" for g in got))


def write_wav(path, x, rate=RATE, width=2, channels=1, as_float=False):
    """x in -1..1 (one column per channel, or one column copied to each)."""
    x = np.asarray(x, dtype=float)
    if x.ndim == 1:
        x = np.repeat(x[:, None], channels, axis=1)
    if as_float:                                   # format 3: written by hand, the wave module only does PCM
        data = x.astype("<f4").tobytes()
        fmt = (3).to_bytes(2, "little") + channels.to_bytes(2, "little") + rate.to_bytes(4, "little") + \
            (rate * 4 * channels).to_bytes(4, "little") + (4 * channels).to_bytes(2, "little") + (32).to_bytes(2, "little")
        body = b"WAVE" + b"fmt " + (16).to_bytes(4, "little") + fmt + b"data" + len(data).to_bytes(4, "little") + data
        Path(path).write_bytes(b"RIFF" + len(body).to_bytes(4, "little") + body)
        return
    if width == 1:
        data = np.clip(np.round(x * 127 + 128), 0, 255).astype(np.uint8).tobytes()
    elif width == 2:
        data = np.clip(np.round(x * 32767), -32768, 32767).astype("<i2").tobytes()
    else:
        v = np.clip(np.round(x * (2 ** (8 * width - 1) - 1)), -2 ** (8 * width - 1), 2 ** (8 * width - 1) - 1).astype("<i4")
        data = b"".join(int(s).to_bytes(4, "little", signed=True)[:width] for s in v.ravel())
    with wave.open(str(path), "wb") as w:
        w.setnchannels(channels); w.setsampwidth(width); w.setframerate(rate); w.writeframes(data)


SMP = dict(mode=4, filterType=4, o2Level=0, o3Level=0)    # the Sampler with its filter off


def key_knob(k):
    return k / 127


def sampler():
    print("Sampler")
    rng = np.random.default_rng(7)
    noise = rng.uniform(-0.9, 0.9, RATE)                   # 1 s of loud noise (the output's 16 bits limit the check)
    write_wav(OUT / "s_noise.wav", noise)
    src = np.round(noise * 32767) / 32768
    x = render(60, hold=1.5, seconds=1.2, sample=OUT / "s_noise.wav", smpRoot=key_knob(60), **SMP)
    lag = int(np.argmax(np.abs(np.correlate(x[:3000], src[:500], "valid"))))
    seg = slice(2000, 40000)                               # after the 2 ms attack
    y, s = x[lag:][seg], src[seg]
    g = float(np.dot(y, s) / np.dot(s, s))
    resid = db(rms(y - g * s) / rms(y))
    check("at the root key the sound comes out sample for sample (after the attack)", resid < -60, f"residual {resid:.1f} dB, {lag} samples late")

    t = np.arange(RATE) / RATE
    sine = 0.5 * np.sin(2 * np.pi * 440 * t)
    write_wav(OUT / "s_sine.wav", sine)
    worst = 0
    for key in (45, 57, 69, 76, 81, 93):
        f = loudest(part(render(key, sample=OUT / "s_sine.wav", smpRoot=key_knob(69), **SMP), 0.1, 0.5))
        worst = max(worst, abs(cents(f, hz_of(key))))
    check("other keys are in tune within a cent (A2 to A6)", worst < 1, f"worst {worst:.2f} cents")
    for rate, width, ch, flt, what in ((48000, 2, 1, False, "48 kHz"), (22050, 2, 2, False, "22.05 kHz stereo"),
                                        (44100, 3, 2, False, "24-bit stereo"), (44100, 1, 1, False, "8-bit"),
                                        (44100, 4, 1, False, "32-bit"), (96000, 4, 2, True, "96 kHz float stereo")):
        tt = np.arange(rate) / rate
        write_wav(OUT / "s_fmt.wav", 0.5 * np.sin(2 * np.pi * 440 * tt), rate, width, ch, flt)
        x = render(69, sample=OUT / "s_fmt.wav", smpRoot=key_knob(69), **SMP)
        f = loudest(part(x, 0.1, 0.5))
        lvl = rms(part(x, 0.1, 0.5))
        check(f"a {what} file plays at its own pitch and level", abs(cents(f, 440)) < 1 and abs(db(lvl / 0.0240)) < 0.5, f"{f:.2f} Hz, level {lvl:.3f}")
    ref = rms(part(render(69, sample=OUT / "s_sine.wav", smpRoot=key_knob(69), **SMP), 0.1, 0.5))
    check("a stereo file is as loud as the same sound in mono", abs(db(lvl / ref)) < 0.5, f"{db(lvl / ref):+.2f} dB")
    x = render(57, sample=OUT / "s_sine.wav", smpRoot=key_knob(69), o1Semi=0.5 + 12 / 24, **SMP)
    check("oscillator 1's semitones tune the sample", abs(cents(loudest(part(x, 0.1, 0.4)), 440)) < 1, f"{loudest(part(x, 0.1, 0.4)):.2f} Hz")

    short = 0.4 * np.sin(2 * np.pi * 440 * t[:RATE * 3 // 10])                  # 0.3 s
    write_wav(OUT / "s_short.wav", short)
    one = dict(sample=OUT / "s_short.wav", smpRoot=key_knob(69), release=0.05, **SMP)
    x = render(69, hold=1.0, seconds=1.2, **one)
    check("without Loop the sound stops at its end", rms(part(x, 0.35, 0.3)) < 1e-4 and rms(part(x, 0.1, 0.1)) > 0.01,
          f"{rms(part(x, 0.1, 0.1)):.4f} then {rms(part(x, 0.35, 0.3)):.6f}")
    x = render(69, hold=1.0, seconds=1.4, smpLoop=1, smpLoopAt=0.5, **one)
    check("with Loop it goes on while the key is held", rms(part(x, 0.8, 0.15)) > 0.5 * rms(part(x, 0.1, 0.1)), f"{rms(part(x, 0.8, 0.15)):.4f}")
    check("and stops once it is let go", rms(part(x, 1.2, 0.15)) < 1e-4, f"{rms(part(x, 1.2, 0.15)):.6f}")
    f = loudest(part(x, 0.5, 0.4))
    check("the loop keeps the pitch", abs(cents(f, 440)) < 3, f"{f:.2f} Hz")
    x = render(69, hold=0.1, seconds=0.6, **one)
    y = render(69, hold=0.1, seconds=0.6, smpPlay=1, **one)
    check("While held: letting go stops it", rms(part(x, 0.2, 0.05)) < 1e-4, f"{rms(part(x, 0.2, 0.05)):.6f}")
    check("To the end: it plays on after the key comes up, to its end", rms(part(y, 0.2, 0.05)) > 0.01 and rms(part(y, 0.36, 0.2)) < 1e-4,
          f"{rms(part(y, 0.2, 0.05)):.4f} then {rms(part(y, 0.36, 0.2)):.6f}")
    ramp = np.linspace(-0.5, 0.5, RATE)
    write_wav(OUT / "s_ramp.wav", ramp)
    x = render(60, hold=0.3, seconds=0.4, sample=OUT / "s_ramp.wav", smpRoot=key_knob(60), smpStart=0.5, attack=0, **SMP)
    first = x[np.argmax(np.abs(x) > 1e-5) + 200]           # 200 samples in: the level is near 0 there
    check("Start 50% starts half way into the sound", abs(first) < 0.002, f"{first:.5f}")
    x = render(60, hold=0.3, seconds=0.5, sample=OUT / "s_ramp.wav", smpRoot=key_knob(60), smpStart=0.2, smpEnd=0.3, **SMP)
    on = np.nonzero(np.abs(x) > 1e-4)[0]
    check("Start 20%, End 30%: plays 0.1 s", abs((on[-1] - on[0]) / RATE - 0.1) < 0.01, f"{(on[-1] - on[0]) / RATE:.3f} s")
    x = render(69, sample=OUT / "s_sine.wav", smpRoot=key_knob(69), **{**SMP, "filterType": 0, "cutoff": 0.15})
    check("the filter works on a sample", rms(part(x, 0.1, 0.5)) < 0.3 * ref, f"{db(rms(part(x, 0.1, 0.5)) / ref):+.1f} dB")
    x = render(69, smpRoot=key_knob(69), **SMP)
    check("an empty slot is silent", rms(x) == 0)


def drum_loop(bpm, beats, seed=1):
    """A drum loop, exactly `beats` long, a hit on every eighth at least."""
    rng, n, t = np.random.default_rng(seed), round(beats * 60 / bpm * RATE), np.arange(RATE // 2) / RATE
    x = np.zeros(n + RATE)
    kick = np.sin(2 * np.pi * (50 * t + 10 * (1 - np.exp(-t * 30)))) * np.exp(-t * 12)
    snare, hat = rng.normal(size=len(t)) * np.exp(-t * 25) * 0.35, np.diff(rng.normal(size=len(t) + 1)) * np.exp(-t * 90) * 0.15
    for i in range(beats * 4):
        at_ = round(i * 15 / bpm * RATE)
        for on, hit in ((i % 16 in (0, 6, 10), kick), (i % 16 in (4, 12), snare), (i % 2 == 0, hat)):
            if on:
                x[at_:at_ + len(t)] += 0.6 * hit
    return x[:n]


def hits(x):
    """When the hits of a drum loop start, in seconds, to a millisecond."""
    d = np.diff(x)
    e = np.array([np.mean(d[i * 44:i * 44 + 44] ** 2) for i in range(len(d) // 44)])
    lv, out = 10 * np.log10(e / e.max() + 1e-6), []
    for i in range(6, len(lv)):
        if lv[i] > -30 and lv[i] - lv[i - 6:i - 1].max() > 8 and (not out or i - out[-1] > 40):
            out.append(i)
    return np.array(out) * 44 / RATE


def loops():
    print("Loops")
    own = dict(SMP, attack=0, smpRoot=key_knob(60))
    f = OUT / "l_drums.wav"
    for bpm in (140, 100, 174):
        write_wav(f, drum_loop(bpm, 16))
        worst = []
        for song in (bpm, 120, 85, 170):
            for fit in (1, 2):
                t = hits(render(60, hold=11.9, seconds=12, sample=f, bpm=song, smpFit=fit, **own))
                late = (t - t[0]) / (15 / song)
                worst.append(np.abs(late - np.round(late)).max() * 15 / song * 1000 if len(t) > 30 else 99)
        check(f"a drum loop at {bpm} bpm: tempo found, every hit on the grid for 12 s at 4 tempos, stretched or sped up", max(worst) < 2, f"worst {max(worst):.1f} ms")
    write_wav(f, drum_loop(140, 16))
    x = render(60, hold=6, seconds=6, sample=f, bpm=140, **own)
    y = render(60, hold=6, seconds=6, sample=f, smpFit=0, smpLoop=0, **own)
    check("at its own tempo a stretched loop comes out untouched", rms(x[:-RATE] - y[:-RATE]) < 1e-4, f"{rms(x[:-RATE] - y[:-RATE]):.6f}")
    x = render(67, hold=11.9, seconds=12, sample=f, bpm=120, **own)
    t = hits(x)
    late = [np.abs(t - t[0] - beat).min() * 1000 for beat in np.arange(0, 11.5, 0.5)]
    check("a fifth higher it still keeps time", max(late) < 3, f"worst {max(late):.1f} ms")
    # Clicks: how sharply the sound bends anywhere, against how sharply the sine in it does.
    t = np.arange(RATE) / RATE
    write_wav(f, 0.5 * np.sin(2 * np.pi * 220.3 * t + 1))
    bend = lambda x: np.abs(np.diff(x, 2)).max()
    base = dict(SMP, sample=f, smpRoot=key_knob(60), hold=2, seconds=2.2)
    calm = bend(render(60, **{**base, "hold": 0.8, "seconds": 0.7}))
    for what, v in (("a loop from the start", dict(smpLoop=1)), ("a loop from the middle", dict(smpLoop=1, smpLoopAt=0.4137)),
                    ("back and forth", dict(smpLoop=2, smpLoopAt=0.4137)), ("Start and End inside the sound", dict(smpLoop=0, smpStart=0.2131, smpEnd=0.6173))):
        raw, soft = bend(render(60, **{**base, **v, "smpFade": 0})) / calm, bend(render(60, **{**base, **v})) / calm
        check(f"no click: {what}", soft < 5 or soft < raw / 8, f"{soft:.1f} times the sound's own sharpness; without Fade {raw:.1f}")
    # Odd settings: nothing breaks.
    rng = np.random.default_rng(3)
    write_wav(f, drum_loop(131, 8))
    top = 0
    for _ in range(60):
        v = dict(smpStart=rng.random(), smpEnd=rng.random(), smpLoopAt=rng.random(), smpFade=rng.random(), smpLoop=rng.integers(4), smpFit=rng.integers(3),
                 smpBeats=rng.integers(14), smpPlay=rng.integers(2), bpm=rng.integers(20, 300))
        x = render(int(rng.integers(20, 110)), hold=1.2, seconds=1.5, sample=f, smpRoot=key_knob(60), again=0.4, **SMP, **v)
        top = max(top, np.abs(x).max())
    check("60 random settings stay within the sound's level", 0 < top < 0.25, f"{top:.3f}")


def slices():
    print("Slices")
    own = dict(SMP, attack=0, mode=4, smpRoot=key_knob(60), o1Wave=0, o2Level=0)
    f, bpm = OUT / "l_drums.wav", 140
    x = drum_loop(bpm, 16)
    write_wav(f, x)
    steps = sorted({i for i in range(64) if i % 16 in (0, 6, 10, 4, 12) or i % 2 == 0})      # where drum_loop's hits are
    lay = lambda steps, order=None: ["bars 4"] + [f"{at_ * 24} 20 1 {60 + (order[k] if order else k)} 127" for k, at_ in enumerate(steps)]
    y, n = seq_render(lay(steps), 6.8, sample=f, bpm=bpm, smpSlice=1, **own)
    check("cut at its hits, a slice on each key: all of them play", n["notes"] == len(steps) and len(hits(y)) >= len(steps) - 2, f"{len(hits(y))} heard of {len(steps)}")
    t = hits(y)
    late = (t - t[0]) / (15 / bpm)
    check("played in order the loop is back, each hit in its place", np.abs(late - np.round(late)).max() * 15 / bpm < 0.003, f"worst {np.abs(late - np.round(late)).max() * 15000 / bpm:.1f} ms")
    y, _ = seq_render(lay(steps), 9.9, sample=f, bpm=100, smpSlice=1, **own)
    t = hits(y)
    late = (t - t[0]) / (15 / 100)
    check("and at 100 bpm", len(t) >= len(steps) - 2 and np.abs(late - np.round(late)).max() * 150 < 3, f"worst {np.abs(late - np.round(late)).max() * 150:.1f} ms")
    for how, parts in ((2, 16), (3, 32), (4, 64)):
        last, past = (render(60 + k, hold=0.05, seconds=0.6, sample=f, smpSlice=how, **own) for k in (parts - 1, parts))
        if parts < 64:
            check(f"16 beats in {parts} slices: a key for each, none after them", rms(last) > 0 and rms(past) == 0)
        a = render(60 + 4, hold=0.05, seconds=2, sample=f, smpSlice=how, **own)
        long = np.nonzero(np.abs(a) > 1e-5)[0].max() / RATE
        check(f"a slice plays to its end, however short the key: {16 * 60 / bpm / parts:.3f} s", long < 16 * 60 / bpm / parts + 0.02, f"{long:.3f} s")
    a, b = render(60, hold=1.5, seconds=2, sample=f, smpSlice=2, smpLoop=1, **own), render(60, hold=1.5, seconds=2, sample=f, smpSlice=2, **own)
    check("with Loop on it repeats while the key is held", rms(part(a, 1.0, 0.4)) > 0 and rms(part(b, 1.0, 0.4)) == 0)
    rng = np.random.default_rng(5)
    top = 0
    for _ in range(60):
        v = dict(smpSlice=rng.integers(1, 5), smpDetail=rng.random(), smpFade=rng.random(), smpLoop=rng.integers(4), smpFit=rng.integers(3), smpBeats=rng.integers(14),
                 smpLoopAt=rng.random(), smpPlay=rng.integers(2), play=rng.integers(3), glide=rng.random(), bpm=rng.integers(20, 300))
        x = render(int(rng.integers(58, 90)), hold=1.2, seconds=1.5, sample=f, again=0.4, **own, **v)
        top = max(top, np.abs(x).max())
    check("60 random settings stay within the sound's level", 0 < top < 0.25, f"{top:.3f}")


def movement():
    print("FM from oscillator 2, LFO 1's fade-in, Key and Random in the matrix")
    two = dict(o1Wave=0, o2Wave=0, o2Oct=3, o2Fine=0.5, o2Level=0)
    # sin(wt + b sin 2wt), b = 2 pi 0.4^2: J0+J1 at the note, J1-J2 at three times it, J2+J3 at five times.
    x = part(render(**two, o1Bend=0.4), 0.5)
    h = [at(x, 440 * n) / at(x, 440) for n in (2, 3, 5)]
    check("a sine bent by a sine an octave up: the overtones the arithmetic gives", h[0] < 0.01 and abs(h[1] - 0.271) < 0.02 and abs(h[2] - 0.112) < 0.02, " ".join(f"{v:.3f}" for v in h) + " want 0 0.271 0.112")
    check("FM from 2 at 0 changes nothing", np.array_equal(render(**two, o1Bend=0), render(**two)))
    worst = max(off_harmonics_db(part(render(n, hold=1.9, **{**two, "o1Wave": w}, o1Bend=0.5), 0.3, 1.4), hz_of(n)) for n in (45, 69) for w in range(4))
    check("bending hardly aliases up to A4, on every wave", worst < -30, f"{worst:.0f} dB")
    x = render(57, hold=1.9, **two, o1Bend=0.5, l2Rate=0.3, l2Wave=1, m2Src=2, m2Dst=12, m2Amt=1)
    step = lambda z: np.abs(np.diff(part(z, 0.2, 1.5))).max()
    rest = step(render(57, hold=1.9, **two, o1Bend=0.71))
    check("the matrix's FM amount moves it without a click", step(x) < 1.3 * rest, f"{step(x):.4f} against {rest:.4f}")

    sine = dict(o1Wave=0, o2Level=0)
    trem = dict(**sine, l1Rate=0.8, l1Key=1, m1Src=1, m1Dst=7, m1Amt=1)
    x = render(hold=1.9, **trem, l1Fade=0.5)          # 2 s
    swing = lambda t: (lambda e: (e.max() - e.min()) / (e.max() + e.min()))(np.array([np.abs(part(x, t + 0.01 * i, 0.01)).max() for i in range(25)]))
    s = [swing(t) for t in (0.05, 0.8, 1.6)]
    check("LFO 1 comes in slowly with Fade-in", s[0] < 0.15 and s[0] < s[1] < s[2] and s[2] > 0.6, " ".join(f"{v:.2f}" for v in s))

    lv = [rms(part(render(n, **sine, m1Src=8, m1Dst=7, m1Amt=1), 0.5)) for n in (42, 60, 78)]
    check("Key: half as loud 18 keys under C4, half as loud again over it", abs(lv[0] / lv[1] - 0.5) < 0.03 and abs(lv[2] / lv[1] - 1.5) < 0.05, f"x{lv[0] / lv[1]:.2f} x{lv[2] / lv[1]:.2f}")
    x = render(hold=0.4, seconds=2, again=0.8, **sine, m1Src=9, m1Dst=7, m1Amt=1)
    a, a2, b = rms(part(x, 0.1, 0.1)), rms(part(x, 0.25, 0.1)), rms(part(x, 0.95, 0.1))
    check("Random: steady within a note, another number for the next", abs(a - a2) < 0.02 * max(a, a2, 1e-6) and abs(a - b) > 0.05 * max(a, b), f"{a:.4f} {a2:.4f} {b:.4f}")


def modes():
    print("Fold, Formant, Modal and Granular")
    A = 440.0
    harm = lambda x, f=A: [at(x, f * n) / at(x, f) for n in (2, 3, 4, 5)]
    sine = dict(o1Wave=0, o2Level=0)
    # Fold: sin(g sin) has the odd overtones the arithmetic gives, J3/J1 and J5/J1 of g = 2^(4 Fold).
    x = part(render(**sine, fold=0.5), 0.5)
    h = harm(x)
    check("Fold 50% on a sine: the odd overtones of sin(4 sin)", max(h[0], h[2]) < 0.01 and abs(h[1] - 0.4302 / 0.0660) < 0.3 and abs(h[3] - 0.1321 / 0.0660) < 0.15,
          " ".join(f"{v:.2f}" for v in h) + " want 0 6.52 0 2.00")
    h = harm(part(render(**sine, fold=0.3, foldSide=0.6), 0.5))
    check("Fold offset brings even overtones", h[0] > 0.1, f"2nd {h[0]:.2f}")
    worst = max(off_harmonics_db(part(render(n, hold=1.9, **sine, fold=0.6), 0.3, 1.4), hz_of(n)) for n in (45, 69, 81))
    check("folding hardly aliases up to A5", worst < -40, f"{worst:.0f} dB")
    step = lambda z: np.abs(np.diff(part(z, 0.2, 1.5))).max()
    x = render(57, hold=1.9, **sine, l2Rate=0.3, l2Wave=1, m2Src=2, m2Dst=14, m2Amt=1)
    rest = step(render(57, hold=1.9, **sine, fold=1))
    check("the matrix moves Fold, up from nothing, without a click", step(x) < 1.2 * rest and max(harm(part(x, 0.5, 0.3), 220)) > 0.1, f"{step(x):.4f} against {rest:.4f}")
    x = render(57, hold=1.5, seconds=2, **sine, fold=0.3, foldSide=1)
    check("no steady part is left", abs(float(np.mean(part(x, 0.5, 0.5)))) < 0.001, f"{np.mean(part(x, 0.5, 0.5)):.5f}")

    # Formant: the loudest regions of the spectrum lie at the vowel's resonances.
    for name, pos, f1, f2 in (("A", 0, 700, 1150), ("I", 0.5, 300, 2100), ("U", 1, 330, 700)):
        x = part(render(33, mode=6, voVowel=pos, o2Level=0, noise=0), 0.5, 0.9)
        band = lambda f: max(at(x, 55 * n) * n for n in range(1, 80) if abs(55 * n - f) < 60)   # times n: a saw's own slope
        gap = (f1 * f2) ** 0.5
        check(f"vowel {name}: peaks at {f1} and {f2} Hz", band(f1) > 1.5 * band(gap) and band(f2) > 1.15 * band(gap) or name == "U" and band(f1) > 1.3 * band(gap), f"{band(f1):.3f} {band(gap):.3f} {band(f2):.3f}")
    x = render(57, hold=1.9, mode=6, l2Rate=0.4, l2Wave=1, m2Src=2, m2Dst=13, m2Amt=1, voVowel=0.5)
    rest = max(step(render(57, hold=1.9, mode=6, voVowel=p)) for p in (0, .25, .5, .75, 1))
    check("moving through the vowels does not click", step(x) < 1.4 * rest, f"{step(x):.4f} against {rest:.4f}")
    lv = [rms(part(render(n, mode=6, voVowel=p, voShift=s), 0.5)) for n in (36, 48, 60, 72, 84) for p in (0, .25, .5, .75, 1) for s in (0.2, 0.5, 0.8)]
    check("vowels are in line in level across the keys", max(lv) < 0.2 and min(lv) > 0.004, f"{min(lv):.4f} to {max(lv):.4f}")

    # Modal
    worst = 0
    for mat in range(6):
        for n in (28, 57, 84):
            x = part(render(n, hold=1.9, mode=7, moMat=mat, moDecay=0.8, moDamp=0, moHard=0.4), 0.05, 1.4)
            mag, hz = spectrum(x)
            i = int(hz_of(n) / hz * 0.94) + int(np.argmax(mag[int(hz_of(n) / hz * 0.94):int(hz_of(n) / hz * 1.06)]))
            p, q, r = np.log(mag[i - 1:i + 2] + 1e-12)
            worst = max(worst, abs(cents((i + 0.5 * (p - r) / (p - 2 * q + r)) * hz, hz_of(n))))
    check("every material rings at the key, E1 to C6", worst < 3, f"within {worst:.1f} cents")
    x = part(render(57, mode=7, moMat=1, moDecay=0.8, moDamp=0), 0.05, 1)
    check("Steel's second partial is at 2.756", at(x, 220 * 2.756) > 0.1 * at(x, 220) > 20 * at(x, 220 * 2.4), f"{at(x, 220 * 2.756) / at(x, 220):.2f}")
    times = []
    for n in (40, 64, 88):
        x = render(n, hold=3.5, seconds=4, mode=7, moDecay=0.5, moDamp=0)       # 0.5 on the knob is 1 s
        env = np.array([rms(x[i:i + 2205]) for i in range(0, len(x) - 2205, 2205)])
        times.append(np.argmax(env < env[1] * 0.0015) * 0.05)
    check("Decay sets the time to ring out, the same for all keys", all(0.75 < t < 1.25 for t in times), " ".join(f"{t:.2f} s" for t in times))
    hi = lambda z, a=0.0, n=0.1: rms(np.diff(part(z, a, n))) / rms(part(z, a, n))
    a, b, c = (hi(render(52, mode=7, moHard=h, vel=v)) for h, v in ((0.1, 100), (0.8, 100), (0.8, 30)))
    check("a hard mallet and a hard blow are brighter", b > 1.5 * a and b > 1.1 * c, f"{a:.3f} {b:.3f}, soft blow {c:.3f}")
    a, b = (hi(render(52, mode=7, moMat=1, moDamp=d, moDecay=0.7), 0.3, 0.3) for d in (0, 1))
    check("Damping takes the high partials away sooner", b < 0.7 * a, f"{a:.3f} {b:.3f}")
    pk = [np.abs(render(n, mode=7, moMat=m, moHard=h)).max() for m in range(6) for n in (36, 60, 84) for h in (0, 0.5, 1)]
    check("materials and mallets are in line in level", 0.03 < min(pk) and max(pk) < 0.5, f"{min(pk):.3f} to {max(pk):.3f}")
    x = render(60, again=0.6, mode=7, moDecay=0.8, hold=1.5)
    check("striking a ringing key again adds to it, within bounds", np.abs(x).max() < 0.6, f"{np.abs(x).max():.3f}")

    # Granular
    t = np.arange(RATE) / RATE
    write_wav(OUT / "g_sine.wav", 0.5 * np.sin(2 * np.pi * 440 * t))
    write_wav(OUT / "g_two.wav", 0.5 * np.sin(2 * np.pi * np.where(t < 0.5, 440, 1000) * t))
    gr = dict(mode=8, filterType=4, smpRoot=key_knob(69), sample=OUT / "g_sine.wav")
    for n in (57, 69, 81):
        x = part(render(n, **gr, grSpeed=0.5, grSize=0.9), 0.3, 1.1)
        near = np.array([at(x, hz_of(n) * 2 ** (c / 1200)) for c in range(-30, 31, 5)])
        check(f"key {n}: grains keep the key's pitch", at(x, hz_of(n)) > 0.3 * near.max() and near.max() > 0.002, f"{near.max():.4f}")
    two = {**gr, "sample": OUT / "g_two.wav", "grSpeed": 0.5, "grSpray": 0, "grSize": 0.4}
    lo, hi2 = (part(render(69, **{**two, "grPos": p}), 0.3, 1) for p in (0.1, 0.8))
    f = lambda x, a, b: np.sqrt(np.sum(spectrum(x)[0][int(a / spectrum(x)[1]):int(b / spectrum(x)[1])] ** 2))
    check("Position picks the place, and it stays there at Speed 0", f(lo, 380, 500) > 10 * f(lo, 900, 1100) and f(hi2, 900, 1100) > 10 * f(hi2, 380, 500))
    x = render(69, hold=1.9, **{**two, "grSpeed": 0.75, "grPos": 0})
    check("Speed 100% goes through the sound in its own time", f(part(x, 0.1, 0.25), 380, 500) > 5 * f(part(x, 0.1, 0.25), 900, 1100) and f(part(x, 0.65, 0.2), 900, 1100) > 5 * f(part(x, 0.65, 0.2), 380, 500))
    lv = [rms(part(render(n, **{**gr, "grSize": s, "grDensity": d, "grSpray": 0.5}), 0.4, 1)) for n in (45, 69, 93) for s in (0, 0.5, 1) for d in (0.1, 0.5, 1)]
    check("sizes and densities are in line in level", min(lv) > 0.004 and max(lv) < 0.08, f"{min(lv):.4f} to {max(lv):.4f}")
    write_wav(OUT / "g_tiny.wav", 0.5 * np.sin(2 * np.pi * 440 * t[:300]))
    x = render(93, **{**gr, "sample": OUT / "g_tiny.wav", "grSize": 1, "grDensity": 1})
    check("a very short sound is safe", np.isfinite(x).all() and np.abs(x).max() < 0.6)
    check("an empty slot is silent", rms(render(69, mode=8)) == 0)


def imported():
    print("Imported wavetables")
    A = 440.0
    one = dict(mode=3, o2Level=0, o3Level=0, wtTable=16, wtPos=0)
    n = np.arange(2048)
    write_wav(OUT / "t_saw.wav", 0.8 * (1 - 2 * n / 2048))                 # one cycle of a saw, harmonics without end
    x = part(render(table1=OUT / "t_saw.wav", **one), 0.5)
    h = [at(x, A * k) / at(x, A) for k in (2, 3, 4, 5)]
    check("a single 2048-sample cycle of a saw plays as a saw at the note", abs(cents(loudest(x), A)) < 1 and all(abs(h[k - 2] * k - 1) < 0.05 for k in (2, 3, 4, 5)),
          f"{loudest(x):.2f} Hz, harmonics x n: " + " ".join(f"{h[k - 2] * k:.3f}" for k in (2, 3, 4, 5)))
    saw = rms(x)
    basic = rms(part(render(**{**one, "wtTable": 0, "wtPos": 2 / 3}), 0.5))
    check("about as loud as the built-in saw", abs(db(saw / basic)) < 3, f"{db(saw / basic):+.1f} dB")
    hi = part(render(100, table1=OUT / "t_saw.wav", **one), 0.5)
    check("a high note has nothing between its harmonics (no aliasing)", off_harmonics_db(hi, hz_of(100)) < -45, f"{off_harmonics_db(hi, hz_of(100)):.1f} dB")
    write_wav(OUT / "t_sine600.wav", 0.7 * np.sin(2 * np.pi * np.arange(600) / 600))   # a cycle of any length
    x = part(render(table1=OUT / "t_sine600.wav", **one), 0.5)
    h = max(at(x, A * k) / at(x, A) for k in (2, 3, 4, 5))
    check("a single cycle of 600 samples (a sine) plays a pure sine", abs(cents(loudest(x), A)) < 1 and h < 0.003, f"{loudest(x):.2f} Hz, harmonics {h:.4f}")
    # 64 frames of 2048: frame j is harmonic j // 8 + 1. The 8 frames picked (0, 9, 18 ... 63) are harmonics 1 to 8.
    write_wav(OUT / "t_frames.wav", np.concatenate([0.6 * np.sin(2 * np.pi * (j // 8 + 1) * n / 2048) for j in range(64)]))
    got = []
    for k in range(8):
        x = part(render(table1=OUT / "t_frames.wav", **{**one, "wtPos": k / 7}), 0.5)
        got.append(float(round(loudest(x) / A, 2)))
    check("64 frames of 2048: 8 evenly spaced ones become the table's frames", got == [1, 2, 3, 4, 5, 6, 7, 8], str(got))
    x = part(render(table2=OUT / "t_saw.wav", **one), 0.5)
    check("an empty imported table is silent", rms(x) == 0, f"{rms(x):.5f}")


def record():
    print("\nRecording (tools/rec_check.cpp)")
    r = subprocess.run([sys.executable, str(ROOT / "tools" / "build.py"), "reccheck"], capture_output=True, text=True)
    lines = [l for l in r.stdout.splitlines() if l.startswith("  ") or "notice" in l]
    print("\n".join(lines))
    for l in lines:
        if l.startswith("  FAIL"):
            failures.append(l[8:])
    if r.returncode and not any(l.startswith("  FAIL") for l in lines):
        check("rec_check builds and runs", False, (r.stderr or r.stdout)[-400:])


def sync():
    print("\nTempo sync and the drum kit (tools/sync_check.cpp)")
    r = subprocess.run([sys.executable, str(ROOT / "tools" / "build.py"), "synccheck"], capture_output=True, text=True)
    lines = [l for l in r.stdout.splitlines() if l.startswith("  ")]
    print("\n".join(lines))
    for l in lines:
        if l.startswith("  FAIL"):
            failures.append(l[8:])
    if r.returncode and not any(l.startswith("  FAIL") for l in lines):
        check("sync_check builds and runs", False, (r.stderr or r.stdout)[-400:])


# A section's name on the command line runs only that section (e.g. engine_check.py sequencer).
for section in (analog, pluck, fm, wavetable, imported, sampler, loops, slices, modes, movement, inserts, two_threads, sequencer, notes, song, automation, record, sync):
    if len(sys.argv) < 2 or section.__name__ in sys.argv[1:]:
        section()
print("\nAll engine checks passed." if not failures else f"\n{len(failures)} FAILED: " + "; ".join(failures))
sys.exit(1 if failures else 0)
