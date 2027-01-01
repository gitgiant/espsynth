#!/usr/bin/env python3
"""Build, flash and test the synth.

    python tools/build.py page       make page_gz.h and presets_gen.h from web/ and the parameter table
    python tools/build.py compile    page + compile the firmware into build/
    python tools/build.py usb        compile + flash over the COM port (default COM11, --port to change)
    python tools/build.py ota        compile + flash over Wi-Fi (default synth.local, --host to change)
    python tools/build.py render     build the PC version of the engine and render tools/out/out.wav
    python tools/build.py reccheck   build and run the PC checks of recording (tools/rec_check.cpp)
    python tools/build.py synccheck  the same for tempo sync and the drum kit (tools/sync_check.cpp)
    python tools/build.py linkcheck  the same for the messages to the matrix synth (tools/link_check.cpp)
    python tools/build.py enscheck   the same for ensemble mode, two engines and a bad network (tools/ensemble_check.cpp)
                                     (needs g++, clang++ or zig on the PC; extra args go to render)

Board settings come from sketch.yaml. Run it with the PC's own Python (not WSL's) so that
arduino-cli sees Windows paths.
"""
import argparse
import base64
import gzip
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import urllib.error
import urllib.request
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PARAM_LINE = re.compile(
    r'^([PMG])\(\s*(\w+)\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,\s*([-\d.]+)f?\s*,\s*(LIN|EXP|ENUM)\s*,'
    r'\s*([-\d.]+)f?\s*,\s*([-\d.]+)f?\s*,\s*"([^"]*)"\s*,\s*(SMOOTH|STEP)\s*,\s*(-?\d+)\s*\)\s*$')


def read_params():
    """The parameter table, read from the same file the firmware compiles."""
    params = []
    for n, line in enumerate((ROOT / "src/engine/param_list.h").read_text(encoding="utf-8").splitlines(), 1):
        if not re.match(r"[PMG]\(", line):
            continue
        m = PARAM_LINE.match(line)
        if not m:
            sys.exit(f"param_list.h line {n} is not in the expected form:\n  {line}")
        scope, name, label, group, default, curve, lo, hi, unit, _smooth, cc = m.groups()
        p = {"scope": scope, "name": name, "label": label, "group": group, "def": float(default), "curve": curve,
             "lo": float(lo), "hi": float(hi), "unit": unit, "cc": int(cc)}
        if curve == "ENUM":
            p["choices"] = unit.split("|")
            p["unit"] = ""
            if len(p["choices"]) != int(p["hi"]) + 1:
                sys.exit(f"param_list.h line {n}: {name} lists {len(p['choices'])} choices but hi is {hi}")
        params.append(p)
    if not params:
        sys.exit("no parameters found in param_list.h")
    return params


def protocol_version():
    return int(re.search(r"PROTOCOL_VERSION = (\d+)", (ROOT / "protocol.h").read_text(encoding="utf-8"))[1])


def read_presets():
    """The page's presets (PRESETS in web/app.js): the groups in the picker's order, and for each
    preset its group and its settings by parameter name."""
    text = (ROOT / "web" / "app.js").read_text(encoding="utf-8")
    groups = re.findall(r'"([^"]*)"', re.search(r"const PRESET_GROUPS = \[(.*?)\];", text).group(1))
    body = re.search(r"const PRESETS = \{(.*?)\n\};", text, re.S).group(1)
    out = {}
    for name, values in re.findall(r'^\s*"?([\w ]+?)"?:\s*\{(.*?)\}', body, re.S | re.M):
        group = re.search(r'group:\s*"([^"]*)"', values).group(1)
        values = re.sub(r'"[^"]*"', '""', values)          # the hint's text is not settings
        out[name] = (group, {k: eval(v) for k, v in re.findall(r"(\w+):\s*([-\d./]+)", values)})
    return groups, out


def read_drums():
    """The Drum kit's own drums (DRUMS in src/engine/drums.h): name, what tone and snap are, usual decay."""
    text = (ROOT / "src/engine/drums.h").read_text(encoding="utf-8")
    return re.findall(r'\{"(\w+)", "(\w+)", "(\w+)", (\d+), [\d.]+f\}', text)


def read_kits():
    """The kits of the page's presets, as text (kit_pads)."""
    text = (ROOT / "web" / "app.js").read_text(encoding="utf-8")
    return dict(re.findall(r'^  "([^"]+)": \{group:"[^"]*", hint:"[^"]*",[^{}"]*?kit:"([^"]*)"', text, re.M))


def kit_pads(text, pads=None):
    """A kit as text (see kitRead in web/kit.js) as 16 pads of 8 numbers, those of Engine::KitPad."""
    pads = [list(p) for p in pads or [[i, 0, 100, 0, 0, 50, 50, 0] for i in range(16)]]
    names = [d[0].lower() for d in read_drums()]
    for part in filter(None, map(str.strip, text.split(","))):
        pad, sound, *rest = part.split("@")[0].split()     # after @: a sound from the card (kit_hits)
        slot = 255 if sound == "-" else int(sound[1:]) - 1 if sound[0] == "#" else 32 + names.index(sound.lower())
        v = [float(x) for x in rest] + [0, 100, 0, 0, 50, 50, 0][len(rest):]
        if v[2]:
            v[2] = min(127, max(1, 1 + 126 * math.log(max(v[2], 0.01) / 0.01) / math.log(400)))
        pads[int(pad) - 1] = [slot] + [math.floor(x + 0.5) for x in v]
    return pads


def kit_hits(text):
    """The sounds from the SD card in such a text: {pad: the file under /samples, without .wav}."""
    hits = (part.split("@", 1) for part in text.split(",") if "@" in part)
    return {int(pad.split()[0]): (f.strip()[1:] if f.strip()[0] == "/" else "Retro Drums/" + f.strip()) for pad, f in hits}


def kit_arg(channel, text, pads=None):
    """The same for tools/render.cpp."""
    return f"kit{channel}=" + ";".join(",".join(map(str, p)) for p in kit_pads(text, pads))


def build_presets():
    """presets_gen.h: the page's presets as a table for the firmware (the e-ink terminal loads
    them), so that the page's list stays the only place they are written."""
    ids = {p["name"]: i for i, p in enumerate(read_params())}
    groups, presets = read_presets()
    values, rows, kits = [], [], read_kits()
    kit_names = [n for n in presets if n in kits]
    for g, group in enumerate(groups):
        for name, (its_group, settings) in presets.items():
            if its_group != group:
                continue
            unknown = [k for k in settings if k not in ids]
            if unknown:
                sys.exit(f"preset {name}: unknown parameter {', '.join(unknown)}")
            rows.append(f'  {{{json.dumps(name)}, {g}, {len(values)}, {len(settings)}, {kit_names.index(name) if name in kits else -1}}}')
            values += [f"{{{ids[k]}, {float(v)!r}f}}" for k, v in settings.items()]
    missing = [n for n, (g, _) in presets.items() if g not in groups]
    if missing:
        sys.exit(f"presets in no group of PRESET_GROUPS: {', '.join(missing)}")
    header = ("// Made by tools/build.py from PRESETS in web/app.js. Do not edit.\n"
              "#pragma once\n#include <stdint.h>\n"
              "struct PresetValue { uint8_t id; float v; };\n"
              "struct PresetInfo { const char *name; uint8_t group; uint16_t from, count; int8_t kit; };   // its settings: PRESET_VALUES[from .. from + count); PRESET_KITS, -1: none\n"
              f"static const int PRESET_GROUP_COUNT = {len(groups)}, PRESET_COUNT = {len(rows)};\n"
              "static const char *const PRESET_GROUPS[] = {" + ", ".join(json.dumps(g) for g in groups) + "};\n"
              "static const PresetValue PRESET_VALUES[] = {\n  " +
              ",\n  ".join(", ".join(values[i:i + 8]) for i in range(0, len(values), 8)) + "\n};\n"
              "static const uint8_t PRESET_KITS[][16][8] = {   // Engine::KitPad\n  " +
              ",\n  ".join("{" + ", ".join("{" + ", ".join(str(x & 255) for x in pad) + "}" for pad in kit_pads(kits[n])) + "}" for n in kit_names) + "\n};\n"
              "static const PresetInfo PRESETS[] = {\n" + ",\n".join(rows) + "\n};\n")
    out = ROOT / "presets_gen.h"
    if not out.exists() or out.read_text(encoding="utf-8") != header:
        out.write_text(header, encoding="utf-8", newline="\n")
    print(f"presets: {len(rows)} in {len(groups)} groups, {len(values)} settings")


def check_mirrors(script):
    """The page writes some of the firmware's numbers and names itself. Stops the build where the two differ."""
    read = lambda name: (ROOT / name).read_text(encoding="utf-8")
    wrong = []

    def same(what, page, board):
        if page != board:
            wrong.append(f"{what}: the page has {page}, the firmware {board}")

    def constant(text, name):
        m = re.search(rf"\b{name} = (\d+)[,;]", text)
        return int(m[1]) if m else None

    same("PROTOCOL", constant(script, "PROTOCOL"), protocol_version())
    board = {name: int(value, 0) for name, value in re.findall(r"\bMSG_(\w+)\s*= (0x[0-9A-Fa-f]+)", read("protocol.h"))}
    page = re.findall(r"(\w+):(0x[0-9A-Fa-f]+|\d+)", re.search(r"const MSG = \{(.*?)\};", script, re.S)[1])
    for name, value in page:
        same("MSG." + name, int(value, 0), board.get(name))
    engine, song = read("src/engine/engine.h"), read("src/engine/song.h")
    same("CHANNELS", constant(script, "CHANNELS"), constant(engine, "NUM_CHANNELS"))
    same("DRUMS", [d[:3] for d in read_drums()], re.findall(r'\["(\w+)", "(\w+)", "(\w+)"\]', re.search(r"const DRUMS = \[(.*?)\];", script, re.S)[1]))
    same("KIT_PADS", constant(script, "KIT_PADS"), constant(engine, "KIT_PADS"))
    for name in ("STRIPS", "TRACKS", "MAX_CLIPS", "MAX_NOTES", "AUTOS", "MAX_POINTS"):
        same(name, constant(script, name), constant(song, name))
    names = read("k0_names.h")
    for name in ("SCALES", "CHORDS"):
        find = lambda text, start: re.findall(r'"([^"]*)"', re.search(start + r"(.*?)[\]}];", text, re.S)[1])
        same("K0_" + name, find(script, rf"const K0_{name} = \["), find(names, rf"{name}\[\] = \{{"))
    if wrong:
        sys.exit("web/ and the firmware disagree:\n  " + "\n  ".join(wrong))


def pack_header(name, gz):
    """A gzipped page as an array in flash, in <name>_gz.h."""
    rows = [", ".join(str(b) for b in gz[i:i + 24]) for i in range(0, len(gz), 24)]
    header = ("// Made by tools/build.py from web/ and src/engine/param_list.h. Do not edit.\n"
              "#pragma once\n#include <Arduino.h>\n"
              f"const size_t {name.upper()}_GZ_LEN = {len(gz)};\n"
              f"const uint8_t {name.upper()}_GZ[] PROGMEM = {{\n  " + ",\n  ".join(rows or ["0"]) + "\n};\n")
    out = ROOT / f"{name}_gz.h"
    if not out.exists() or out.read_text(encoding="utf-8") != header:
        out.write_text(header, encoding="utf-8", newline="\n")


def build_page():
    web = ROOT / "web"
    simulator = web / "simulator.html.gz"        # made by tools/simulator/build.sh web, and in git: it needs a compiler few have
    simulator = simulator.read_bytes() if simulator.exists() else b""   # the page knows it by its hash; it is on the synth's storage (tools/simulator/put.py)
    script = f'const SIMULATOR = "{hashlib.sha1(simulator).hexdigest()[:8] if simulator else ""}";\n' + "const PARAMS = " + json.dumps(read_params(), separators=(",", ":")) + ";\n" + \
        "\n".join((web / name).read_text(encoding="utf-8") for name in ("app.js", "windows.js", "roll.js", "roll_tools.js", "roll_view.js", "roll_pointer.js", "playlist.js", "playlist_view.js", "auto.js", "midifile.js", "files.js", "sampler.js", "kit.js", "words.js", "midimap.js", "listen.js", "pins.js", "k0.js", "extras.js", "away.js", "live.js", "rack.js", "claude.js", "skin.js", "start.js"))
    check_mirrors(script)
    script = re.sub(r"^[ \t]*//.*\n", "", script, flags=re.M)   # whole lines of comment stay off the board: 11 KB packed
    html = (web / "index.html").read_text(encoding="utf-8")
    html = html.replace("/*STYLE*/", (web / "style.css").read_text(encoding="utf-8"))
    html = html.replace("/*SCRIPT*/", script)
    packed = gzip.compress(html.encode("utf-8"), 9, mtime=0)
    pack_header("page", packed)
    print(f"page: {len(html) / 1024:.1f} KB, {len(packed) / 1024:.1f} KB gzipped")


def arduino_cli(*args):
    exe = shutil.which("arduino-cli") or shutil.which("arduino-cli.exe")
    if not exe:
        sys.exit("arduino-cli is not on PATH")
    cmd = [exe, *args]
    print(">", " ".join(str(c) for c in cmd), flush=True)
    if subprocess.run(cmd).returncode:
        sys.exit(1)


def sketch_dir():
    """The folder to hand arduino-cli. It wants a sketch's folder named after its .ino file, and a
    port that exists; where this checkout is not like that (another folder name, or sketch.yaml's
    COM port on a Mac or Linux), the sketch is copied to tools/out/esp32synth and built there."""
    com_port_elsewhere = sys.platform != "win32"
    if ROOT.name == "esp32synth" and not com_port_elsewhere:
        return ROOT
    stage = ROOT / "tools" / "out" / "esp32synth"
    wanted = {}
    for f in ROOT.iterdir():
        if f.is_file() and f.suffix in (".ino", ".cpp", ".h", ".csv", ".yaml"):
            wanted[f.name] = f
    for f in (ROOT / "src").rglob("*"):
        if f.is_file():
            wanted[str(f.relative_to(ROOT))] = f
    for name, f in wanted.items():
        data = f.read_bytes()
        if name == "sketch.yaml" and com_port_elsewhere:
            data = b"".join(line for line in data.splitlines(True) if not line.startswith(b"default_port: COM"))
        to = stage / name
        if not to.exists() or to.read_bytes() != data:   # untouched files keep their time, so they are not recompiled
            to.parent.mkdir(parents=True, exist_ok=True)
            to.write_bytes(data)
    for f in list(stage.rglob("*")):
        if f.is_file() and str(f.relative_to(stage)) not in wanted:
            f.unlink()
    return stage


def default_port():
    """The board's serial port where sketch.yaml's COM port means nothing: the only USB serial port,
    or with several plugged in (the e-ink terminal's CH340 is a usbserial / ttyUSB port) the only
    one of the kind the synth's CH343 shows up as (usbmodem / ttyACM)."""
    if sys.platform == "win32":
        return None
    ports = [str(p) for pattern in ("cu.usbmodem*", "cu.wchusbserial*", "cu.usbserial*", "ttyACM*", "ttyUSB*") for p in Path("/dev").glob(pattern)]
    synth_kind = [p for p in ports if "usbmodem" in p or "ttyACM" in p]
    if len(ports) != 1 and len(synth_kind) == 1:
        return synth_kind[0]
    if len(ports) != 1:
        sys.exit("Give the board's port with --port. Found: " + (", ".join(ports) or "none"))
    return ports[0]


def compile_firmware():
    build_page()
    build_presets()
    arduino_cli("compile", "--output-dir", str(ROOT / "build"), str(sketch_dir()))


def flash_ota(host, bin_path=ROOT / "build" / "esp32synth.ino.bin"):
    text = (ROOT / "secrets.h").read_text(encoding="utf-8")
    m = re.search(r'^\s*#define\s+OTA_PASSWORD\s+"([^"]+)"', text, re.M)
    if not m:
        sys.exit("secrets.h has no OTA_PASSWORD, so Wi-Fi updates are off. Flash over USB instead.")
    firmware = Path(bin_path).read_bytes()
    boundary = uuid.uuid4().hex
    body = (f'--{boundary}\r\nContent-Disposition: form-data; name="firmware"; filename="esp32synth.ino.bin"\r\n'
            "Content-Type: application/octet-stream\r\n\r\n").encode() + firmware + f"\r\n--{boundary}--\r\n".encode()
    request = urllib.request.Request(f"http://{host}/update", data=body, method="POST", headers={
        "Content-Type": f"multipart/form-data; boundary={boundary}",
        "Authorization": "Basic " + base64.b64encode(b"synth:" + m.group(1).encode()).decode(),
    })
    print(f"sending {len(firmware) / 1024:.0f} KB to http://{host}/update ...", flush=True)
    try:
        with urllib.request.urlopen(request, timeout=120) as reply:
            print(reply.read().decode().strip())
    except urllib.error.HTTPError as e:
        sys.exit(f"the synth refused the update: HTTP {e.code} {e.read().decode().strip()}")
    except OSError as e:
        sys.exit(f"could not reach the synth at {host}: {e}")


def compiler_cmd():
    compiler = next((c for c in (["g++"], ["clang++"], ["zig", "c++"]) if shutil.which(c[0])), None)
    if not compiler:
        # winget puts zig here; a shell opened before the install does not have it on PATH yet
        zig = Path(os.environ.get("LOCALAPPDATA", "")) / "Microsoft" / "WinGet" / "Links" / "zig.exe"
        if zig.is_file():
            compiler = [str(zig), "c++"]
    if not compiler:
        sys.exit("No C++ compiler found on this PC (looked for g++, clang++ and zig).")
    return compiler


def espeak():
    """eSpeak NG (src/espeak, the Voice mode's words) for the PC: what to add to a tool's compiler command."""
    files, out = sorted((ROOT / "src/espeak").glob("*.c")), ROOT / "tools/out/espeak"
    out.mkdir(parents=True, exist_ok=True)
    newest = max(f.stat().st_mtime for f in (ROOT / "src/espeak").iterdir())
    objects = [out / (f.stem + ".o") for f in files]
    if any(not o.exists() or o.stat().st_mtime < newest for o in objects):
        c = {"g++": ["gcc"], "clang++": ["clang"]}.get(compiler_cmd()[0], [compiler_cmd()[0], "cc"])
        if any([p.wait() for p in [subprocess.Popen([*c, "-O2", "-w", "-c", str(f), "-o", str(o)]) for f, o in zip(files, objects)]]):
            sys.exit(1)
    return ["-DWORDS", *map(str, objects)]


def build_tool(name):
    """Compiles tools/<name>.cpp (the engine built for the PC) into tools/out; returns the program."""
    out = ROOT / "tools" / "out"
    out.mkdir(exist_ok=True)
    exe = out / (name + ".exe" if sys.platform == "win32" else name)
    cmd = [*compiler_cmd(), "-O2", "-std=c++17", "-Wall", "-o", str(exe), str(ROOT / "tools" / (name + ".cpp")), *(espeak() if name == "render" else [])]
    print(">", " ".join(cmd), flush=True)
    if subprocess.run(cmd).returncode:
        sys.exit(1)
    return exe


def render(extra):
    exe = build_tool("render")
    if subprocess.run([str(exe), str(ROOT / "tools" / "out" / "out.wav"), *extra]).returncode:
        sys.exit(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["page", "compile", "usb", "ota", "render", "reccheck", "synccheck", "linkcheck", "enscheck", "fxcheck"])
    ap.add_argument("--port", default=None, help="COM port for usb (default: sketch.yaml's default_port)")
    ap.add_argument("--host", default="synth.local", help="name or IP address for ota")
    args, extra = ap.parse_known_args()
    if args.command == "page":
        build_page()
        build_presets()
    elif args.command == "compile":
        compile_firmware()
    elif args.command == "usb":
        compile_firmware()
        port = args.port or default_port()
        arduino_cli("upload", "--input-dir", str(ROOT / "build"), *(["-p", port] if port else []), str(sketch_dir()))
    elif args.command == "ota":
        compile_firmware()
        flash_ota(args.host)
    elif args.command == "render":
        render(extra)
    elif args.command == "reccheck":
        sys.exit(subprocess.run([str(build_tool("rec_check"))]).returncode)
    elif args.command == "synccheck":
        sys.exit(subprocess.run([str(build_tool("sync_check"))]).returncode)
    elif args.command == "enscheck":
        sys.exit(subprocess.run([str(build_tool("ensemble_check"))]).returncode)
    elif args.command == "fxcheck":
        sys.exit(subprocess.run([str(build_tool("livefx_check"))]).returncode)
    elif args.command == "linkcheck":
        sys.exit(subprocess.run([str(build_tool("link_check"))]).returncode)


if __name__ == "__main__":
    main()
