"""Moves the songs saved in the synth's flash to its SD card, to make room in flash.

    python3 tools/to_card.py HOST            what is in flash
    python3 tools/to_card.py HOST BACKUP     move them, one at a time, waiting while the synth plays

Each song is first saved into the folder BACKUP. The synth takes it out of flash only once it has read the card's copy back
(store.cpp, storeSongToCard); then it is fetched once more, from the card, and compared with the one in BACKUP."""
import pathlib
import sys
import time
import urllib.error
import urllib.parse
import urllib.request


def ask(path, post=False, **args):
    url = f"http://{sys.argv[1]}{path}" + ("?" + urllib.parse.urlencode(args) if args else "")
    return urllib.request.urlopen(urllib.request.Request(url, b"" if post else None), timeout=120).read()


def storage():
    first, *rest = ask("/storage").decode().splitlines()
    used, total, card = map(int, first.split())
    files = [(int(size), path) for size, path in (line.split(" ", 1) for line in rest)]
    print(f"flash: {used // 1024} of {total // 1024} KB used, {'a' if card else 'NO'} card")
    return files


files = storage()
if len(sys.argv) < 3:
    for size, path in sorted(files, reverse=True):
        print(f"{size:8} {path}")
    sys.exit()
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
left = 0
for _, path in sorted(files):
    if not path.startswith("/songs/") or not path.endswith(".sng"):
        continue
    name = path[len("/songs/"):-len(".sng")]
    data = ask("/song.sng", name=name)
    (out / f"{name}.sng").write_bytes(data)
    while True:
        try:
            ask("/song.card", post=True, name=name)
        except urllib.error.HTTPError as e:
            if e.code == 503:                    # it is being played
                time.sleep(5)
                continue
            print(f"left in flash: {name}: {e.read().decode()}")
            left += 1
            break
        if ask("/song.sng", name=name) != data:
            sys.exit(f"WRONG: {name} is not the same on the card. It is in {out}; nothing more is moved")
        print("moved:", name)
        break
storage()
sys.exit(1 if left else 0)
