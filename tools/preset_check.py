"""Renders every preset of the page on the PC and measures it, so a preset that is silent,
far too loud, out of tune or never ends is caught without listening.

    python tools/preset_check.py

Builds tools/out/render.exe first (python tools/build.py render) if it is missing.
Leaves one WAV per preset in tools/out/presets/ to listen to. Needs: pip install numpy
"""
import re, subprocess, sys, wave
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tools" / "out"
EXE = OUT / ("render.exe" if sys.platform == "win32" else "render")
RATE = 44100
DRUM_GROUP = "Drums & Perc"                    # measured at the page's first key, as a hit
# Tuned, but the loudest partial is not the note (or the pitch moves on purpose).
PITCHED_OFF = {"Bell", "Gong", "Sync", "Chime", "Tubular", "Robot", "Riser", "Zap", "Wind", "Comb Drone", "Harmonics"}


def test_sample(path):
    """Granular and the Sampler play sample slot 1: two seconds of a plain C4 with a few harmonics."""
    t = np.arange(2 * RATE) / RATE
    x = sum(np.sin(2 * np.pi * 261.6256 * h * t) / h for h in (1, 2, 3, 4)) * 0.3
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes((x * 32000).astype("<i2").tobytes())


def presets():
    sys.path.insert(0, str(ROOT / "tools"))
    global read_kits, kit_arg
    from build import read_presets, read_kits, kit_arg
    return read_presets()[1]


def render(path, note, hold, seconds, values, kit=None):
    # The preset's insert effects play; its sends are left out (the echo and reverb tails would
    # hide how the sound itself ends).
    args = [str(EXE), str(path), f"note={note}", f"hold={hold}", f"seconds={seconds}"]
    args += [f"{k}={v}" for k, v in values.items()] + ["echoSend=0", "reverbSend=0"]
    if kit: args.append(kit_arg(1, kit))
    if values.get("mode", 0) in (4, 8): args.append(f"sample={OUT / 'presets' / 'test sample.wav'}")
    if values.get("mode", 0) == 9:
        (OUT / "presets" / "words.txt").write_text("la")
        args += [f"voice={ROOT / 'tools/voice/voice.bin'}", f"words1={OUT / 'presets' / 'words.txt'}"]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"render failed: {r.stderr.strip()}")
    with wave.open(str(path)) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2).mean(axis=1) / 32768
    return x


def db(x):
    return 20 * np.log10(max(x, 1e-6))


def loudest_hz(x):
    x = x * np.hanning(len(x))
    s = np.abs(np.fft.rfft(x, 1 << 17))
    i = int(np.argmax(s[5:])) + 5
    a, b, c = s[i - 1], s[i], s[i + 1]
    return (i + 0.5 * (a - c) / (a - 2 * b + c)) * RATE / (1 << 17)


def main():
    if not EXE.exists():
        if subprocess.run([sys.executable, str(ROOT / "tools" / "build.py"), "render"]).returncode:
            sys.exit(1)
    (OUT / "presets").mkdir(parents=True, exist_ok=True)
    test_sample(OUT / "presets" / "test sample.wav")
    names = set(re.findall(r"^[PMG]\(\s*(\w+)", (ROOT / "src/engine/param_list.h").read_text(), re.M))
    failed, sounds = [], presets()
    kits = read_kits()
    print(f"{'preset':11} {'note':>4} {'peak':>7} {'held':>7} {'loudest':>9} {'bright':>8} {'rise':>7} {'tail':>7}")
    for name, (group, values) in sounds.items():
        problems = [f"unknown parameter {k}" for k in values if k not in names]
        values = {k: v for k, v in values.items() if k in names}
        kit = kits.get(name)
        drum = group == DRUM_GROUP or kit is not None
        note = 36 if kit else 60                    # a kit: its kick
        hold, seconds = (0.1, 2.0) if drum else (1.5, 6.0)
        x = render(OUT / "presets" / f"{name}.wav", note, hold, seconds, values, kit)
        n_hold = int(hold * RATE)
        peak = np.abs(x).max()
        held = np.sqrt(np.mean(x[n_hold - 8192:n_hold] ** 2)) if not drum else 0   # level just before the key is let go
        env = np.array([np.abs(x[i:i + 441]).max() for i in range(0, len(x) - 441, 441)])   # 10 ms steps
        rise = np.argmax(env >= 0.5 * env.max()) * 0.01
        after = env[int(hold * 100):]
        quiet = np.nonzero(after > 0.01 * peak)[0]
        tail = (quiet[-1] + 1) * 0.01 if len(quiet) else 0.0
        spec = np.abs(np.fft.rfft(x[:n_hold] * np.hanning(n_hold)))
        bright = float((spec * np.fft.rfftfreq(n_hold, 1 / RATE)).sum() / max(spec.sum(), 1e-9))
        f = loudest_hz(x[:n_hold]) if not drum else loudest_hz(x[:int(0.3 * RATE)])
        want = 440 * 2 ** ((note - 69) / 12)

        if peak < 0.05: problems.append("nearly silent")
        if peak > 0.98: problems.append("hits full scale")
        fades = values.get("mode", 0) in (2, 7)      # a plucked string and a struck bar fade by themselves
        if not drum and not fades and held < 0.01 and values.get("sustain", 0.7) > 0: problems.append("dies while held")
        if after[-1] > 0.01 * peak: problems.append(f"still sounding {seconds - hold:.1f} s after release")
        if not drum and not fades and name not in PITCHED_OFF:      # (a string's tuning is checked by engine_check.py)
            ratio = f / want
            octaves = np.log2(ratio)
            harmonic = values.get("mode", 0) in (3, 9) and abs(ratio - round(ratio)) < 0.03      # a wavetable's or a voice's loudest harmonic can be any
            if abs(octaves - round(octaves)) > 0.035 and abs(ratio - 1.5) > 0.03 and not harmonic: problems.append(f"loudest partial {f:.0f} Hz is not the note ({want:.0f} Hz)")
        if drum and tail > 1.0: problems.append("drum rings over a second")
        print(f"{name:11} {note:4d} {db(peak):6.1f}dB {db(held) if not drum else float('nan'):6.1f}dB {f:7.0f}Hz {bright:6.0f}Hz {rise * 1000:5.0f}ms {tail:6.2f}s"
              + ("   <-- " + "; ".join(problems) if problems else ""))
        if problems:
            failed.append(name)
    print(f"\nWAV files: {OUT / 'presets'}")
    print("PRESET CHECK FAILED: " + ", ".join(failed) if failed else "preset check passed")
    sys.exit(1 if failed else 0)


main()
