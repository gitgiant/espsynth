"""Checks the synth's end of the e-ink terminal link (terminal.cpp) with no terminal: it joins
the development port as a terminal would, asks for the menus, and turns one value and puts it
back. Silent: it plays nothing and loads nothing.

    tools/out/venv/bin/python tools/terminal_check.py [synth.local]
"""
import json
import socket
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "eink" / "tools"))
from eink_host import CH_UI, frame, split_frames   # noqa: E402

failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(("  ok  " if ok else "FAIL  ") + what)


class Fake:
    def __init__(self, host):
        self.s = socket.create_connection((host, 82), timeout=5)
        self.buf = b""
        self.bad = 0

    def say(self, **m):
        self.s.sendall(frame(CH_UI, json.dumps(m, separators=(",", ":")).encode()))

    def read(self, seconds, until=None):
        """Messages that arrive in `seconds`, or up to the first one of type `until`."""
        got, end = [], time.time() + seconds
        while time.time() < end:
            self.s.settimeout(max(0.01, end - time.time()))
            try:
                data = self.s.recv(65536)
            except socket.timeout:
                break
            if not data:
                break
            frames, self.buf, bad = split_frames(self.buf + data)
            self.bad += bad
            got += [json.loads(p) for c, p in frames if c == CH_UI]
            if until and any(m["t"] == until for m in got):
                break
        return got


def main():
    t = Fake(sys.argv[1] if len(sys.argv) > 1 else "synth.local")
    t.say(t="key", k="up", r=0)
    check([m["t"] for m in t.read(1)] == ["reset"], "a terminal it has not met is told to ask again")
    t.say(t="hello", w=792, h=272)
    tree = t.read(6, "ready")
    kinds = [m["t"] for m in tree]
    check(kinds[:1] == ["reset"] and kinds[-1:] == ["ready"], f"hello is answered with the menus ({len(tree)} messages)")
    nodes = {m["id"]: m for m in tree if m["t"] == "n"}
    ids = [m["id"] for m in tree if m["t"] == "n"]
    check(ids == list(range(1, len(ids) + 1)) and len(ids) > 100, f"{len(ids)} nodes, numbered in order")
    check(all(m.get("p") in nodes for m in nodes.values() if "p" in m), "every node's parent is a node")
    ready = tree[-1] if tree else {}
    check(nodes.get(ready.get("home"), {}).get("k") == "p" and nodes.get(ready.get("menu"), {}).get("k") == "m", "home is a page and the menu a menu")
    top = [m["n"] for m in nodes.values() if m.get("p") == ready.get("menu")]
    check(top == ["Channel", "Transport", "Load patch", "Load song", "Sound", "Channel effects", "Mixer", "Global"], f"the menu: {', '.join(top)}")
    values = [m for m in nodes.values() if m["k"] == "v" and "x" in m]
    check(all(0 <= m["v"] <= m["max"] and m["x"] for m in values), f"{len(values)} values in range, each with its text")
    check(sum(m["t"] == "l" for m in tree) == 2, "the patch and song lists came")
    texts = {}
    for m in tree:
        for row in m.get("s", []) if m["t"] == "vs" else []:
            texts[row[0]] = row[2]
    home_texts = [texts.get(i, "") for i, m in nodes.items() if m.get("p") == ready.get("home") and m["k"] == "t" and not m.get("x")]
    check(len(home_texts) == 4 and all(home_texts), f"the home page: {' | '.join(home_texts)}")
    check(t.bad == 0, "no damaged frames")

    # Turn one value (Drive Tone of the channel it is on) and put it back.
    tone = next((m for m in values if m["n"] == "Tone" and nodes[m["p"]]["n"] == "Drive"), None) or values[-1]
    was, to = tone["v"], tone["v"] + (3 if tone["v"] + 3 <= tone["max"] else -3)
    t.say(t="open", id=tone["p"])
    rows = [row[0] for m in t.read(1) if m["t"] == "vs" for row in m["s"]]
    check(sorted(rows) == sorted(m["id"] for m in values if m["p"] == tone["p"]), f"opening a menu brings its {len(rows)} values, and no others")
    t.say(t="v", id=tone["id"], v=to)
    back = [row for m in t.read(1) if m["t"] == "vs" for row in m["s"] if row[0] == tone["id"]]
    check(bool(back) and back[-1][2] != tone["x"], f"{nodes[tone['p']]['n']} {tone['n']} {tone['x']} -> {back[-1][2] if back else '?'}")
    t.say(t="hello", w=792, h=272)
    again = {m["id"]: m for m in t.read(6, "ready") if m["t"] == "n"}
    check(again.get(tone["id"], {}).get("v") == to, "the synth kept it (asked for the menus again)")
    t.say(t="v", id=tone["id"], v=was)
    back = [row for m in t.read(1) if m["t"] == "vs" for row in m["s"] if row[0] == tone["id"]]
    check(bool(back) and back[-1][2] == tone["x"], f"put back: {back[-1][2] if back else '?'}")

    # The channel: the home page and "this channel's" values follow.
    channel = next(m for m in nodes.values() if m.get("n") == "Channel" and m.get("p") == ready.get("menu"))
    t.say(t="open", id=tone["p"])
    t.read(1)
    t.say(t="v", id=channel["id"], v=1)
    got = t.read(1)
    rows = [row for m in got if m["t"] == "vs" for row in m["s"]]
    check(any(str(r[2]).startswith("Channel 2:") for r in rows), "channel 2 picked: the home page says so")
    check(any(r[0] == tone["id"] for r in rows) and len(rows) < 30, f"and the open menu's values were sent again ({len(rows)} rows)")
    t.say(t="v", id=channel["id"], v=0)
    t.read(1)
    print("All passed" if not failed else f"{failed} FAILED")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
