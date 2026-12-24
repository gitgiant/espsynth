"""Copies WAV files off the synth's SD card, read-only, over HTTP (card.cpp), for tests such as tools/loop_find.cpp.

    python3 tools/card_get.py HOST list OUT           every folder's names into OUT/files.txt
    python3 tools/card_get.py HOST get OUT < PATHS    those files into OUT, their folders kept; what is there already is skipped

Reads one file at a time and waits while the synth plays. OUT must lie outside the repository: the samples are not ours to share."""
import json
import pathlib
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
host, what, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
if ROOT in out.parents or out == ROOT:
    sys.exit("OUT must lie outside the repository")
out.mkdir(parents=True, exist_ok=True)


def ask(path, /, **args):
    """The answer's bytes, or None if the card has no such thing. 202: it is being read, ask again."""
    url = f"http://{host}{path}" + ("?" + urllib.parse.urlencode(args) if args else "")
    bad, since = 0, time.time()
    while time.time() - since < 120:
        try:
            with urllib.request.urlopen(url, timeout=30) as r:
                if r.status == 200:
                    return r.read()
        except urllib.error.HTTPError as e:
            print(url, e.code, e.read(200).decode("utf-8", "replace"), file=sys.stderr)
            return None
        except OSError:
            bad += 1
            if bad > 20:
                sys.exit("The synth does not answer")
            time.sleep(2)
        time.sleep(0.03)
    print(url, "took too long", file=sys.stderr)
    return None


def wait_for_silence():
    while json.loads(ask("/board") or b"{}").get("playing"):
        time.sleep(20)


if what == "list":
    todo, files = ["/samples"], []
    while todo:
        folder = todo.pop()
        for name in (ask("/card", dir=folder) or b"").decode("utf-8", "replace").split("\n"):
            if name.endswith("/"):
                todo.append(f"{folder}/{name[:-1]}")
            elif name:
                files.append(f"{folder}/{name}")
    (out / "files.txt").write_text("\n".join(sorted(files)) + "\n", encoding="utf-8")
    print(len(files), "files")
else:
    got = size = 0
    start = time.time()
    for path in filter(None, (line.rstrip("\n") for line in sys.stdin)):
        to = out / path.lstrip("/")
        if to.exists():
            continue
        if got % 10 == 0:
            wait_for_silence()
        data = ask("/card.wav", path=path)
        if data is None:
            continue
        to.parent.mkdir(parents=True, exist_ok=True)
        part = to.with_name(to.name + ".part")
        part.write_bytes(data)
        part.rename(to)
        got, size = got + 1, size + len(data)
        if got % 50 == 0:
            print(f"{got} files, {size >> 20} MB, {size / 1024 / (time.time() - start):.0f} KB/s", flush=True)
    print(f"{got} files, {size >> 20} MB")
