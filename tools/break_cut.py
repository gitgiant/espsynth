"""Cuts a drum loop into slices for a kit's pads, as small 32 kHz WAVs, at the song's tempo (played faster or slower, as on an old sampler).

    python3 tools/break_cut.py LOOP.wav BEATS TEMPO OUT_FOLDER NAME AT,AT,... [LENGTH]     (BEATS: the loop's; AT and LENGTH in beats)

Prints what each slice holds. levels() gives the pad levels that keep the loop's own balance (the synth makes every pad equally loud)."""
import math
import pathlib
import re
import sys
import wave

import numpy as np

RATE = 32000


def read(path):
    with wave.open(str(path)) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, w.getnchannels()).mean(1)
        return x / 32768, w.getframerate()


def resample(x, n):                                       # to n samples, through the spectrum
    X, half = np.fft.rfft(x), n // 2 + 1
    Y = np.zeros(half, complex)
    k = min(half, len(X))
    Y[:k] = X[:k]
    return np.fft.irfft(Y, n) * n / len(x)


def loudness(x):                                          # as Engine::setHit measures it
    k, win, low, total, top = 1 - math.exp(-6.2832 * 500 / RATE), int(0.05 * RATE), 0.0, 0.0, 1e-9
    for i, v in enumerate(x):
        low += k * (v - low)
        total += (v - low) ** 2
        top = max(top, total)
        if (i + 1) % (win // 2) == 0:
            total *= 0.5
    return math.sqrt(top / win)


def cut(loop, beats, tempo, folder, name, at, length=1.25):
    x, _ = read(loop)
    beat = 60 / tempo * RATE
    x = resample(x, round(beats * beat))
    x = np.concatenate([x, x[:int(2 * beat)]])
    spectrum = lambda s: np.abs(np.fft.rfft(s * np.hanning(len(s)))) ** 2
    out = []
    for i, b in enumerate(at, 1):
        c = int(b * beat)
        # The hit itself may come a little before or after the grid: begin where the sound rises most.
        lo, step = max(0, c - int(0.018 * RATE)), 64
        e = [np.sum(x[j:j + 256] ** 2) + 1e-7 for j in range(lo, c + int(0.022 * RATE), step)]
        rise = [e[j + 2] / e[j] for j in range(len(e) - 2)]
        j = int(np.argmax(rise))
        c = max(0, lo + (j + 2) * step - 32) if rise[j] > 2.5 else c
        s = x[c:c + int(length * beat)].copy()
        fade = int(0.012 * RATE)
        s[-fade:] *= np.linspace(1, 0, fade)
        head = s[:int(0.09 * RATE)]
        f, p = np.fft.rfftfreq(len(head), 1 / RATE), spectrum(head)
        bands = [10 * math.log10(p[(f >= a) & (f < z)].sum() + 1e-9) for a, z in ((30, 130), (130, 1200), (1200, 6000), (6000, 16000))]
        out.append([b, s, loudness(s), np.abs(s).max(), bands])
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    told = []
    for i, (b, s, l, p, bands) in enumerate(out, 1):
        told.append((float(p), float(l / p * 0.95)))
        with wave.open(str(folder / f"{name} {i}.wav"), "wb") as w:
            w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
            w.writeframes((s / p * 0.95 * 32767).astype("<i2").tobytes())
        print(f"{name} {i}: beat {b:g}  {2 * len(s) // 1024} KB  low/body/snap/air " + " ".join(f"{v:.0f}" for v in bands) + f"  peak {p:.2f}")
    return told                                           # each slice's peak in the loop, and its loudness in its own file (levels)


def levels(told, drums, most=100):                        # the pads' levels that keep the loop's own balance; drums: what plays without the card
    loud = {n.lower(): float(l) for n, l in re.findall(r'\{"(\w+)", "\w+", "\w+", \d+, ([\d.]+)f\}', (pathlib.Path(__file__).parents[1] / "src/engine/drums.h").read_text())}
    want = [p / min(7 / 0.95, 0.1 / l * loud[d.lower()]) for (p, l), d in zip(told, drums)]
    return [round(most * math.sqrt(w / max(want))) for w in want]


if __name__ == "__main__":
    a = sys.argv
    cut(a[1], float(a[2]), float(a[3]), a[4], a[5], [float(v) for v in a[6].split(",")], float(a[7]) if len(a) > 7 else 1.25)
