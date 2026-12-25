"""Copies WAV files off the synth's SD card, or onto it, over HTTP (card.cpp).

    python3 tools/card_get.py HOST list OUT           every folder's names into OUT/files.txt
    python3 tools/card_get.py HOST get OUT < PATHS    those files into OUT, their folders kept; what is there already is skipped
    python3 tools/card_get.py HOST put DIR            DIR's folders of WAV files into the card's /samples; what is there already is
                                                      skipped, nothing is replaced

One file at a time, waiting while the synth plays. OUT and DIR must lie outside the repository: the samples are not ours to share."""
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
    sys.exit("OUT and DIR must lie outside the repository")
if what != "put":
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


def put(path, data):
    """A file onto the card. Returns why not, or None."""
    edge = "card-put-7f3a91"
    body = (f'--{edge}\r\nContent-Disposition: form-data; name="file"; filename="a.wav"\r\nContent-Type: audio/wav\r\n\r\n').encode() + data + f"\r\n--{edge}--\r\n".encode()
    url = f"http://{host}/card.put?" + urllib.parse.urlencode({"path": path})
    start = urllib.request.Request(url, body, {"Content-Type": f"multipart/form-data; boundary={edge}"})
    since = time.time()
    while time.time() - since < 120:
        try:
            with urllib.request.urlopen(start or url, timeout=30) as r:
                if r.status == 200:
                    return None
            start = None                         # taken: from now on, ask whether it is written
        except urllib.error.HTTPError as e:
            if e.code != 503:
                return e.read(200).decode("utf-8", "replace")
        except OSError as e:
            return str(e)                        # maybe written: the next run looks at the card again
        time.sleep(0.05)
    return "took too long"


if what == "put":
    total, used = map(int, ask("/card.room").split())
    files = sorted(p for p in out.rglob("*") if p.suffix.lower() == ".wav")
    need = sum(p.stat().st_size for p in files) >> 10
    print(f"{len(files)} files, {need >> 10} MB; the card has {(total - used) >> 10} MB free of {total >> 10}", flush=True)
    if need * 1.1 > total - used:
        sys.exit("Not enough room")
    there, done, size, bad, start = {}, 0, 0, 0, time.time()
    for n, p in enumerate(files):
        folder = "/samples/" + p.parent.relative_to(out).as_posix()
        if folder not in there:
            up = folder.rsplit("/", 1)[0]
            if up not in there:
                there[up] = set((ask("/card", dir=up) or b"").decode("utf-8", "replace").lower().split("\n"))
            new = folder.rsplit("/", 1)[1].lower() + "/" not in there[up]
            there[folder] = set() if new else set((ask("/card", dir=folder) or b"").decode("utf-8", "replace").lower().split("\n"))
        if p.name.lower() in there[folder]:
            continue
        if done % 10 == 0:
            wait_for_silence()
        data = p.read_bytes()
        why = put(f"{folder}/{p.name}", data)
        if why:
            bad += 1
            print(p.relative_to(out), why, file=sys.stderr, flush=True)
            if bad > 10:
                sys.exit("Too many failures")
            continue
        done, size = done + 1, size + len(data)
        if done % 50 == 0:
            print(f"{done} written, {n + 1} of {len(files)} looked at, {size / 1024 / (time.time() - start):.0f} KB/s", flush=True)
    print(f"{done} written, {bad} failed, {size >> 20} MB")
elif what == "list":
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
