"""Sorts tidal-drum-machines and the MusicRadar 303 pack into folders for the synth's card, as 16-bit mono WAV.
    python3 tools/card_kits.py TDM_CLONE EXTRACTED_303_FOLDER OUT      """
import array, collections, pathlib, re, struct, sys
from concurrent.futures import ProcessPoolExecutor
tdm, acid, out = map(pathlib.Path, sys.argv[1:4])
KIND = dict(bd="Kick", sd="Snare", rim="Rim", cp="Clap", hh="Hat closed", oh="Hat open", cr="Crash", rd="Ride", sh="Shaker",
            ht="Tom high", mt="Tom mid", lt="Tom low", cb="Cowbell", tb="Tambourine", perc="Perc", misc="Misc", fx="FX")
FULL = {"RolandCompurhythm78": "Roland CR-78", "RolandCompurhythm1000": "Roland CR-1000", "RolandCompurhythm8000": "Roland CR-8000",
        "AlesisHR16": "Alesis HR-16", "AlesisSR16": "Alesis SR-16", "EmuSP12": "E-mu SP-12", "EmuDrumulator": "E-mu Drumulator",
        "EmuModular": "E-mu Modular", "LinnDrum": "LinnDrum", "LinnLM1": "Linn LM-1", "LinnLM2": "Linn LM-2", "Linn9000": "Linn 9000",
        "AkaiLinn": "Akai Linn", "MPC1000": "Akai MPC1000", "MFB512": "MFB-512", "AJKPercusyn": "AJK Percusyn",
        "SequentialCircuitsDrumtracks": "Sequential Drumtraks", "SequentialCircuitsTom": "Sequential Tom",
        "MoogConcertMateMG1": "Moog MG-1", "UnivoxMicroRhythmer12": "Univox MicroRhythmer 12", "RhodesPolaris": "Rhodes Polaris",
        "KorgMinipops": "Korg Mini Pops", "RhythmAce": "Rhythm Ace", "SakataDPM48": "Sakata DPM-48", "SergeModular": "Serge Modular"}
def full(m):
    if m in FULL: return FULL[m]
    s = re.sub(r"(?<=[a-z])(?=[A-Z])", " ", m)
    return re.sub(r"\b(TR|MC|SH|DR|RZ|SK|VL|SDS|MT|JD|RX|RY|RM|TG|DDM|KPR|KR|DDR|MS)(\d)", r"\1-\2", re.sub(r"(?<=[a-z])(?=(?:DR|TR)\d)", " ", s))
def short(m):
    s = "Univox" if m.startswith("Univox") else full(m).split(" ", 1)[-1].replace("TR-", "")
    return s[:12].strip()
jobs, per = [], collections.Counter()
for m in sorted((tdm / "machines").iterdir()):
    kinds = collections.defaultdict(list)
    for k in sorted(p for p in m.iterdir() if p.is_dir()):
        kinds[KIND.get(k.name.rsplit("-", 1)[-1], "Misc")] += sorted((p for p in k.rglob("*") if p.suffix.lower() == ".wav" and p.is_file() and not p.is_symlink()), key=lambda p: p.name.lower())
    for kind, files in kinds.items():
        for i, p in enumerate(files, 1):
            jobs.append((p, out / "Retro Drums" / full(m.name) / f"{short(m.name)} {kind} {i:0{len(str(len(files)))}d}.wav"))
            per[full(m.name)] += 1
for p in sorted(acid.rglob("*")):
    if p.suffix.lower() == ".wav" and p.is_file() and not p.is_symlink() and not p.name.startswith(".") and "__MACOSX" not in p.parts:
        folder = p.parent.parent.name + " " + p.parent.name.replace("bpm", "")     # Basslines/120bpm: "Basslines 120"
        folder = re.sub(r"[^\w -]", "_", folder).strip()
        name = re.sub(r"^AM_(.*)_(\d+)([A-G]#?)$", r"\1 \3 \2bpm", p.stem)          # the tempo as the Sampler reads it
        jobs.append((p, out / "TB-303" / folder / (re.sub(r"[^\w .#-]", "_", name) + ".wav")))
        per["TB-303/" + folder] += 1
assert len({str(b).lower() for _, b in jobs}) == len(jobs), "two files with one name"
def mono16(b):
    """A WAV file's bytes as (rate, 16-bit mono samples): PCM of 8 to 32 bits or 32-bit float."""
    if b[:4] != b"RIFF" or b[8:12] != b"WAVE":
        raise ValueError("not a WAV file")
    at, fmt, data = 12, None, None
    while at + 8 <= len(b):
        kind, n = b[at:at + 4], struct.unpack_from("<I", b, at + 4)[0]
        if kind == b"fmt ":
            fmt = b[at + 8:at + 8 + n]
        elif kind == b"data":
            data = b[at + 8:at + 8 + n]
            break
        at += 8 + n + (n & 1)
    if not fmt or not data:
        raise ValueError("no sound in it")
    tag, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", fmt)
    if tag == 0xFFFE:
        tag = struct.unpack_from("<H", fmt, 24)[0]
    w = bits // 8
    data = data[:len(data) // (w * ch) * (w * ch)]
    if tag == 1 and w == 1:
        x = array.array("h", ((v - 128) << 8 for v in data))
    elif tag == 1 and w in (2, 3, 4):
        x = array.array("h", bytes(v for pair in zip(data[w - 2::w], data[w - 1::w]) for v in pair))
    elif tag == 3 and w == 4:
        x = array.array("h", (max(-32768, min(32767, round(v * 32767))) for v in array.array("f", data)))
    else:
        raise ValueError(f"format {tag}, {bits} bits")
    if ch > 1:
        x = array.array("h", (sum(f) // ch for f in zip(*(x[c::ch] for c in range(ch)))))
    if not len(x) or max(map(abs, x)) < 30:
        raise ValueError("silent")
    return rate, x
def conv(j):
    a, b = j
    try:
        rate, x = mono16(a.read_bytes())
    except (ValueError, struct.error) as e:
        return f"{a.name}: {e}"
    b.parent.mkdir(parents=True, exist_ok=True)
    n = 2 * len(x)
    b.write_bytes(b"RIFF" + struct.pack("<I", 36 + n) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", n) + x.tobytes())
with ProcessPoolExecutor() as ex:
    bad = [x for x in ex.map(conv, jobs, chunksize=32) if x]
size = sum(p.stat().st_size for p in out.rglob("*.wav"))
print(len(jobs) - len(bad), "files", size >> 20, "MB;", len(bad), "failed", bad[:5])
print(", ".join(f"{k} {v}" for k, v in per.items()))
