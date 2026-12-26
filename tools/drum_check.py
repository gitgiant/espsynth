"""Strikes every drum of every kit of the Drum synth (src/engine/drum_kits.h) on this computer and measures it, so that no
drum is silent, too loud or endless, and so that the same drum is about as loud in every kit.

    python3 tools/drum_check.py [--level] [--out FOLDER]     --level: writes the level column anew; --out: keeps the WAVs"""
import concurrent.futures
import pathlib
import re
import subprocess
import sys
import tempfile
import wave

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent
TABLE = ROOT / "src/engine/drum_kits.h"
DRUMS = re.findall(r'"([^"]*)"', re.search(r"DRUM_NAMES\[[^\]]*\] = \{(.*?)\}", (ROOT / "src/engine/drums.cpp").read_text())[1])
KITS = re.search(r'P\(drumKit,.*?"([^"]*\|[^"]*)"', (ROOT / "src/engine/param_list.h").read_text())[1].split("|")
# How loud each is meant to be (dB: the loudest 50 ms as the ear weighs it), and the highest peak it may have.
WANTED = dict(zip(DRUMS, (-16, -20, -15, -17, -20, -16, -27, -16, -27, -16, -24, -21)))
PEAK = dict(zip(DRUMS, (-6, -8, -5, -7, -11, -7, -11, -7, -13, -7, -11, -9)))
db = lambda x: 20 * np.log10(max(x, 1e-6))


def loud(x):
    """The loudest 50 ms, after the K weighting of ITU-R BS.1770 (as a filter on the spectrum)."""
    f = np.fft.rfftfreq(len(x), 1 / 44100)
    s = 1j * f
    high = s * s / (s * s + s * 38.1 / 0.5 + 38.1 ** 2)
    shelf = 1 + 0.585 * f ** 2 / (f ** 2 + 1700 ** 2)
    y = np.fft.irfft(np.fft.rfft(x) * high * shelf, len(x))
    n = 2205
    return db(np.sqrt(max(np.mean(y[i:i + n] ** 2) for i in range(0, len(y) - n, n // 4))))


def main():
    keep = pathlib.Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else None
    text, rows, bad = TABLE.read_text(), [], 0
    with tempfile.TemporaryDirectory() as tmp:
        exe = pathlib.Path(tmp) / "render"
        subprocess.run(["g++", "-O2", "-std=c++17", "-o", str(exe), str(ROOT / "tools/render.cpp"), "-lpthread"], check=True)
        folder = lambda k, d: (keep or pathlib.Path(tmp)) / f"{KITS[k]} {d + 1:02d} {DRUMS[d]}.wav"
        strike = lambda k, d: subprocess.run([str(exe), str(folder(k, d)), f"note={36 + d}", "vel=115", "seconds=5", "mode=10", f"drumKit={k}", "filterType=4", "volume=1"], check=True, stdout=subprocess.DEVNULL)
        with concurrent.futures.ThreadPoolExecutor() as pool:
            list(pool.map(lambda i: strike(*divmod(i, len(DRUMS))), range(len(KITS) * len(DRUMS))))
        for k, kit in enumerate(KITS):
            line = []
            for d, drum in enumerate(DRUMS):
                path = folder(k, d)
                with wave.open(str(path)) as w:
                    x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2).mean(axis=1) / 32768
                peak, level = db(np.abs(x).max()), loud(x)
                heard = np.nonzero(np.abs(x) > np.abs(x).max() / 100)[0]
                rows.append(min(WANTED[drum] - level, PEAK[drum] - peak))
                off = abs(rows[-1]) > 1.5 or np.abs(x[-4410:]).max() > 0.001
                bad += off
                line.append(f"{level:.0f}/{peak:.0f}/{heard[-1] / 44.1:.0f}ms" + ("!" if off else ""))
            print(f"{kit:11s}", " ".join(line))
    if "--level" in sys.argv:
        at = iter(rows)
        new = re.sub(r"(D\((?:[^,()]+, *){18})(\d+)\)", lambda m: f"{m[1]}{max(1, min(255, round(int(m[2]) * 10 ** (next(at) / 20))))})", text)
        TABLE.write_text(new)
        print("levels written: run it again to see")
    elif bad:
        sys.exit(f"{bad} drums are not as loud as they should be, or do not end (marked !)")


main()
