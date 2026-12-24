"""The synth's sounds as Claude reads and writes them: settings by name in their real units ("cutoff": "1200",
"o1Wave": "Saw"), turned to and from the knob positions the synth keeps (src/engine/param_list.h)."""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build import read_params, read_presets

PARAMS = read_params()
ID = {p["name"]: i for i, p in enumerate(PARAMS)}
# What a sound does not hold: as inPatchFile in store.cpp and NOT_IN_PATCH in web/app.js.
STRIP = {"level", "pan", "mute", "solo", "send1", "send2", "modWheel"}
PATCH = [i for i, p in enumerate(PARAMS) if p["scope"] == "P" or p["scope"] == "M" and p["name"] not in STRIP]
SLOTS = [ID[f"fx{n}"] for n in range(1, 7)]
SWITCH = {p["group"]: i for i, p in enumerate(PARAMS) if p["scope"] == "M" and p["label"] == "Effect"}
DEFAULTS = {i: PARAMS[i]["def"] for i in PATCH}


def to_text(i, v):
    p = PARAMS[i]
    if p["curve"] == "ENUM":
        return p["choices"][max(0, min(len(p["choices"]) - 1, round(v)))]
    if p["name"] == "glide" and v <= 0:
        return "0"
    real = p["lo"] * (p["hi"] / p["lo"]) ** v if p["curve"] == "EXP" else p["lo"] + (p["hi"] - p["lo"]) * v
    return f"{real:.4g}"


def from_text(i, text):
    """The knob position for a value in words or real units. ValueError if it is neither."""
    p, text = PARAMS[i], str(text).strip()
    if p["curve"] == "ENUM":
        names = [c.lower() for c in p["choices"]]
        if text.lower() not in names:
            raise ValueError(f"{p['name']} has no choice {text!r}; it has: {', '.join(p['choices'])}")
        return float(names.index(text.lower()))
    real = float(text)
    if not math.isfinite(real):
        raise ValueError(f"{p['name']}: {text!r} is not a number")
    if p["name"] == "glide" and real <= 0:
        return 0.0
    if p["curve"] == "EXP":
        x = math.log(max(real, p["lo"]) / p["lo"]) / math.log(p["hi"] / p["lo"])
    else:
        x = (real - p["lo"]) / (p["hi"] - p["lo"])
    return min(1.0, max(0.0, x))


def described(values):
    """A sound as text: what differs from the defaults."""
    return ", ".join(f"{PARAMS[i]['name']}={to_text(i, values[i])}" for i in PATCH if abs(values[i] - DEFAULTS[i]) > 1e-4)


def built(settings, base):
    """The whole sound from Claude's settings on top of `base`. Returns the values and what was wrong with the settings."""
    values, wrong = dict(base), []
    for s in settings:
        i = ID.get(s["name"])
        if i not in DEFAULTS:
            wrong.append(f"there is no setting {s['name']!r} in a sound")
            continue
        try:
            values[i] = from_text(i, s["value"])
        except ValueError as e:
            wrong.append(str(e))
    chain(values)
    return values, wrong


def chain(values):
    """An effect sounds only when it is in a slot and switched on: gives it whichever of the two is missing."""
    names = PARAMS[SLOTS[0]]["choices"]
    switch = lambda slot: SWITCH.get({"Filter": "Filter effect"}.get(names[round(values[slot])], names[round(values[slot])]))
    seen = set()
    for slot in SLOTS:
        on = switch(slot)
        if on in seen:
            values[slot] = 0.0
        elif on is not None:
            seen.add(on)
            values[on] = 1.0
    for group, on in SWITCH.items():
        if values[on] >= .5 and on not in seen:
            free = next((s for s in SLOTS if round(values[s]) == 0), None)
            if free is None:
                values[on] = 0.0
            else:
                values[free] = float(names.index("Filter" if group == "Filter effect" else group))


def guide():
    """The settings and the built-in sounds, for the prompt. The same text every time, so that it is cached."""
    lines, group = [], None
    for i in PATCH:
        p = PARAMS[i]
        if p["group"] != group:
            group = p["group"]
            lines.append(f"[{group}]")
        what = " | ".join(p["choices"]) if p["curve"] == "ENUM" else f"{p['lo']:g} to {p['hi']:g} {p['unit']}"
        lines.append(f"{p['name']} ({p['label']}): {what}; default {to_text(i, p['def'])}")
    sounds = []
    for name, (its_group, settings) in read_presets()[1].items():
        values = {**DEFAULTS, **{ID[k]: float(v) for k, v in settings.items() if ID.get(k) in DEFAULTS}}
        sounds.append(f"{name} ({its_group}): {described(values)}")
    return "\n".join(lines), "\n".join(sounds)
