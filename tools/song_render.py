"""Renders a song from songs/ on this computer and tells how loud each channel is, so that it can be balanced in silence.

    python3 tools/song_render.py SONG.json OUT.wav [sample1=FILE.wav ...] [--solo]     (--solo: each channel by itself, too)"""
import json
import math
import pathlib
import subprocess
import sys
import wave

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from build import ROOT, espeak, read_params, read_presets

args = [a for a in sys.argv[1:] if a != "--solo"]
song, out, samples = json.loads(pathlib.Path(args[0]).read_text(encoding="utf-8")), pathlib.Path(args[1]), args[2:]
params, presets = {p["name"]: p for p in read_params()}, read_presets()[1]
TPQ, BAR = 96, 384
DRUM_NAMES = ["Kick", "Rim", "Snare", "Clap", "Cowbell", "Low tom", "Closed hat", "Mid tom", "Shaker", "High tom", "Open hat", "Cymbal"]
FX_ON = ["", "drvOn", "eqOn", "cpOn", "choOn", "echoOn", "reverbOn", "fltOn", "phsOn", "flgOn", "crsOn", "limOn", "trmOn"]   # by the choices of fx1


def position(name, text):
    p = params[name]
    if p["curve"] == "ENUM":
        return p["choices"].index(text)
    x = float(text)
    return math.log(max(x, p["lo"]) / p["lo"]) / math.log(p["hi"] / p["lo"]) if p["curve"] == "EXP" else (x - p["lo"]) / (p["hi"] - p["lo"])


settings = []
for c in song["channels"]:
    v = dict(presets[c["start"]][1]) if c["start"] in presets else {}
    v.update({s["name"]: position(s["name"], s["value"]) for s in c["settings"]})
    for slot in range(1, 7):                              # as the page does (claude.js, clChain): an effect in a slot is switched on
        n = round(v.get(f"fx{slot}", 0))
        if n:
            v[FX_ON[n]] = 1
    settings += [f"{c['channel']}.{k}={x:g}" for k, x in v.items()]
    for d in c.get("drums", []):                          # the Drum synth's drums that differ from the kit
        kit = params["drumKit"]["choices"].index(d["kit"]) + 1 if d["kit"] else 0
        settings.append(f"{c['channel']}.drum{DRUM_NAMES.index(d['drum']) + 1}=" + ",".join(str(d.get(k, 100 if k == "level" else 0)) if k != "kit" else str(kit) for k in ("kit", "tune", "decay", "tone", "snap", "level")))
exe = ROOT / "tools/out/song_render"
exe.parent.mkdir(parents=True, exist_ok=True)
words = {c["channel"]: c["words"] for c in song["channels"] if c.get("words")}
if words:                                                 # what the channels in Voice mode sing
    samples.append(f"voice={ROOT / 'tools/voice/voice.bin'}")
    for ch, text in words.items():
        out.with_suffix(f".words{ch}").write_text(text)
        samples.append(f"words{ch}={out.with_suffix(f'.words{ch}')}")
subprocess.run(["g++", "-O2", "-std=c++17", "-o", str(exe), str(ROOT / "tools/render.cpp"), *(espeak() if words else []), "-lpthread"], check=True)
bars = max(c["bar"] - 1 + c["bars"] for c in song["playlist"]["clips"])
seconds = bars * 4 * 60 / song["tempo"]


def render(only=None):
    lines = []
    for p in song["patterns"]:
        lines += [f"pattern {p['pattern']}", f"bars {p['bars']}"]
        for part in p["parts"]:
            if only and part["channel"] != only:
                continue
            for again in range(0, p["bars"], part["loop_bars"]):
                for n in part["notes"].split():
                    beat, length, key, vel = map(float, n.split("/"))
                    lines.append(f"{round(beat * TPQ) + again * BAR} {max(1, round(length * TPQ))} {part['channel']} {key:.0f} {vel:.0f}")
    lines += [f"clip {c['track']} {(c['bar'] - 1) * BAR} {c['bars'] * BAR} {c['pattern']}" for c in song["playlist"]["clips"]]
    text = out.with_suffix(".txt")
    text.write_text("\n".join(lines) + "\n")
    subprocess.run([str(exe), str(out), f"pattern={text}", f"bpm={song['tempo']}", f"seconds={seconds:.2f}", *samples, *settings], check=True, stdout=subprocess.DEVNULL)
    text.unlink()
    with wave.open(str(out)) as w:
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2) / 32768


db = lambda x: 20 * math.log10(x + 1e-9)


def tell(what, x):
    n = int(4 * 240 / song["tempo"] * 44100)              # four bars at a time
    loud = [db(np.sqrt(np.mean(x[i:i + n] ** 2))) for i in range(0, len(x) - n // 2, n)]
    print(f"{what:16s} peak {db(np.abs(x).max()):6.1f}  loudest four bars {max(loud):6.1f}  each: " + " ".join(f"{v:.0f}" if v > -90 else "-" for v in loud))


if "--solo" in sys.argv:
    for c in song["channels"]:
        tell(c["name"], render(c["channel"]))
tell("all", render())
