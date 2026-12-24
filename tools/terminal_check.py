"""Checks the synth's end of the e-ink terminal link (terminal.cpp) with no terminal: it joins
the development port as a terminal would, asks for the menus, turns one value and puts it
back, and loads one preset on channel 8 and puts the channel back as it was (it watches that
as a page, over the WebSocket). It plays the terminal's SD card too (card.cpp): a card with no
WAV files, a made-up folder, and a load that finds no file, so no sample slot is changed. Silent:
it plays nothing and loads no song.

    tools/out/venv/bin/python tools/terminal_check.py [synth.local]
"""
import json
import socket
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "eink" / "tools"))
from eink_host import CH_FILES, CH_UI, frame, split_frames   # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import read_params, read_presets   # noqa: E402
from websockets.sync.client import connect   # noqa: E402

MSG_PARAMS, MSG_STATE = 0x03, 0x81
NOT_IN_PATCH = ("level", "pan", "mute", "solo", "send1", "send2", "modWheel", "ensCh")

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
        self.files = []      # requests for the SD card (channel 1)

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
            self.files += [p for c, p in frames if c == CH_FILES]
            if until and any(m["t"] == until for m in got):
                break
        return got


def card(t, nodes, ready):
    """The Samples menu over a made-up SD card: the synth asks for files, this answers."""
    samples = next((i for i, m in nodes.items() if m.get("n") == "Samples" and m.get("p") == ready.get("menu")), None)
    kids = [m for m in nodes.values() if m.get("p") == samples]
    check([m["n"] for m in kids] == ["Card", "Save to card"], f"Samples: {', '.join(m['n'] for m in kids)}")
    browser = next((m for m in kids if m["n"] == "Card"), {})
    into = next((m for m in nodes.values() if m.get("p") == browser.get("id")), {})
    save = next((m for m in kids if m["n"] == "Save to card"), {})
    check(browser.get("k") == "l" and browser.get("stay") == 1 and into.get("k") == "l", "Card is a list that stays open, with the slot list under it")
    slots = {m["id"]: m["i"] for m in t.tree if m["t"] == "l"}.get(save.get("id"), [])
    check(len(slots) == 16 and all(x.split()[0] == str(n + 1) for n, x in enumerate(slots)), f"Save to card lists the 16 slots ({slots[0] if slots else '?'}, ...)")

    def request(op):
        end = time.time() + 2
        while time.time() < end and not t.files:
            t.read(0.1)
        r = t.files.pop(0) if t.files else b"\0\0"   # the next one asked (it may have come with a reply)
        check(r[:1] == op.encode(), f"the synth asks the card: {chr(r[0]) if r[0] else 'nothing'} {r[2:]!r}"[:90])
        return r

    def answer(r, status, body=b""):
        t.s.sendall(frame(CH_FILES, bytes([r[0] | 0x80, r[1], status]) + body))
        return t.read(1)

    def entry(name, folder=False, size=1000):
        return bytes([1 if folder else 0]) + struct.pack("<I", size) + bytes([len(name)]) + name.encode()

    def items(got):
        """The browser's items: the last list sent, with the parts added to it."""
        out = None
        for m in got:
            if m["t"] == "l" and m["id"] == browser["id"]:
                out = (out or []) + m["i"] if m.get("add") else list(m["i"])
        return out

    t.say(t="open", id=browser.get("id"))
    r = request("L")
    got = answer(r, 1)   # no card
    check(items(got) == ["No SD card in the terminal"], f"no card: {items(got)}")
    t.say(t="open", id=browser.get("id"))
    r = request("L")
    body = struct.pack("<HB", 0, 0) + entry("b.wav") + entry(".hidden.wav") + entry("kicks", True) + entry("notes.txt") + entry("A.WAV")
    got = answer(r, 0, body)
    check(r[2:] == struct.pack("<H", 0) + b"\x08/samples" and items(got) == ["kicks/", "A.WAV", "b.wav"],
          f"/samples: folders first, WAV files only, by name: {items(got)}")
    t.say(t="p", id=browser["id"], i=0)
    r = request("L")
    got = answer(r, 0, struct.pack("<HB", 0, 0) + entry("k.wav"))
    title = [m.get("n") for m in got if m["t"] == "v" and m["id"] == browser["id"]]
    check(b"/samples/kicks" in r and items(got) == [".. (up)", "k.wav"] and title == ["Card: kicks"], f"into kicks/: {title} {items(got)}")
    # A big folder: the card answers in parts, the synth asks on, and the panel gets every name.
    t.say(t="p", id=browser["id"], i=0)   # up
    r = request("L")
    answer(r, 0, body)
    t.say(t="p", id=browser["id"], i=0)   # into kicks/ again, which is big now
    names = [f"Hit {n:03d}.wav" for n in range(600, 0, -1)]
    got, asked = [], []
    for part in range(0, 600, 150):
        r = request("L")
        asked.append(struct.unpack("<H", r[2:4])[0])
        more = 1 if part + 150 < 600 else 0
        got += answer(r, 0, struct.pack("<HB", part, more) + b"".join(entry(x) for x in names[part:part + 150]))
    got += t.read(1)
    parts = [m for m in got if m["t"] == "l" and m["id"] == browser["id"]]
    want = [".. (up)"] + sorted(names, key=str.lower)
    check(asked == [0, 150, 300, 450] and items(got) == want and len(parts) > 1 and all(m.get("more") for m in parts[:-1]) and not parts[-1].get("more"),
          f"a folder of 600: asked from {asked}, {len(items(got) or [])} items in {len(parts)} parts, in order")
    t.say(t="p", id=browser["id"], i=1)
    got = t.read(1)
    check(any(m["t"] == "go" and m["id"] == into.get("id") for m in got), "picking a file opens the slot list")
    t.say(t="p", id=into.get("id"), i=15)
    r = request("R")
    got = answer(r, 2)   # not found: no slot is changed
    bars = [m["x"] for m in got if m["t"] == "bar"]
    check(b"/samples/kicks/Hit 001.wav" in r and bars and bars[-1].startswith("Not on the card"), f"a load that fails says so: {bars[-1] if bars else '?'}")
    t.say(t="p", id=browser["id"], i=0)   # up again, for the next run's sake
    answer(request("L"), 1)


def channel_state(host, ch):
    """A channel's settings as a new page is sent them."""
    with connect(f"ws://{host}:81/", max_size=None) as ws:
        end = time.time() + 5
        while time.time() < end:
            m = ws.recv(timeout=5)
            if isinstance(m, bytes) and m[:2] == bytes([MSG_STATE, ch]):
                return list(struct.unpack(f"<{(len(m) - 2) // 4}f", m[2:]))
    return []


def presets(t, host, nodes, channel):
    """Loads one preset on channel 8 through the Presets menu, and puts the channel back."""
    params = read_params()
    groups, table = read_presets()
    menu = next((i for i, m in nodes.items() if m.get("n") == "Presets"), None)
    lists = {m["n"]: i for i, m in nodes.items() if m.get("p") == menu and m["k"] == "l"}
    check(list(lists) == groups, f"Presets has a list for each of the page's {len(groups)} groups")
    names = {m["id"]: m["i"] for m in t.tree if m["t"] == "l"}
    check(all(names.get(lists.get(g)) == [n for n, (its, _) in table.items() if its == g] for g in groups),
          f"each list holds the page's presets of its group ({sum(len(names.get(i, [])) for i in lists.values())} in all)")
    ch, group, index = 7, "Keys", 1
    name, wanted = [(n, v) for n, (its, v) in table.items() if its == group][index]
    in_patch = [i for i, p in enumerate(params) if p["scope"] == "P" or (p["scope"] == "M" and p["name"] not in NOT_IN_PATCH)]
    before = channel_state(host, ch)
    check(len(before) == len(params), f"channel {ch + 1} as it is now: {len(before)} settings")
    if len(before) != len(params):
        return
    t.say(t="v", id=channel["id"], v=ch)
    t.read(0.5)
    with connect(f"ws://{host}:81/", max_size=None) as ws:
        time.sleep(1)                      # past what a new page is sent
        end = time.time() + 0.5
        while time.time() < end:           # meters keep coming: read for a while, not until quiet
            try:
                ws.recv(timeout=0.1)
            except TimeoutError:
                pass
        t.say(t="p", id=lists[group], i=index)
        got, end = {}, time.time() + 2
        while time.time() < end and not got:
            try:
                m = ws.recv(timeout=0.5)
            except TimeoutError:
                continue
            if isinstance(m, bytes) and m[:2] == bytes([MSG_PARAMS, ch]) and len(m) > 7:
                got = {m[o]: struct.unpack_from("<f", m, o + 1)[0] for o in range(2, len(m) - 4, 5)}
        want = {i: float(wanted.get(params[i]["name"], params[i]["def"])) for i in in_patch}
        off = [params[i]["name"] for i in want if i not in got or abs(got[i] - want[i]) > 1e-4]
        check(sorted(got) == in_patch and not off, f"{name} on channel {ch + 1}: a page is told its {len(got)} settings, the preset's or the default" + (f" (wrong: {', '.join(off[:6])})" if off else ""))
        status = [row[2] for m in t.read(0.5) if m["t"] == "vs" for row in m["s"]]
        check(any(str(x).startswith(f"Channel {ch + 1}:") for x in status), "the home page is drawn again")
        ws.send(bytes([MSG_PARAMS, ch]) + b"".join(bytes([i]) + struct.pack("<f", before[i]) for i in in_patch))
        time.sleep(0.5)
    after = channel_state(host, ch)
    check(len(after) == len(before) and all(abs(a - b) < 1e-5 for a, b in zip(after, before)), f"channel {ch + 1} put back as it was")
    t.say(t="v", id=channel["id"], v=0)
    t.read(0.5)


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else "synth.local"
    t = Fake(host)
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
    check(top == ["Channel", "Favourites", "Transport", "Presets", "Samples", "Load patch", "Load song", "Sound", "Channel effects", "Mixer", "Display", "Number pad", "Global"], f"the menu: {', '.join(top)}")
    under = lambda name: [m["n"] for m in nodes.values() if nodes.get(m.get("p"), {}).get("n") == name and nodes[m["p"]].get("p") == ready.get("menu")]
    check(under("Display") == list(dict.fromkeys(p["group"] for p in read_params() if p["name"].startswith("dsp"))) and not set(under("Display")) & set(under("Global")),
          f"Display holds the displays' groups, Global does not ({', '.join(under('Display'))} / {', '.join(under('Global'))})")
    values = [m for m in nodes.values() if m["k"] == "v" and "x" in m]
    check(all(0 <= m["v"] <= m["max"] and m["x"] for m in values), f"{len(values)} values in range, each with its text")
    check(sum(m["t"] == "l" for m in tree) == 5 + len(read_presets()[0]), "the preset, patch, song, sample and card lists came")
    texts = {}
    for m in tree:
        for row in m.get("s", []) if m["t"] == "vs" else []:
            texts[row[0]] = row[2]
    home_texts = [texts.get(i, "") for i, m in nodes.items() if m.get("p") == ready.get("home") and m["k"] == "t" and not m.get("x")]
    check(len(home_texts) == 4 and all(home_texts), f"the home page: {' | '.join(home_texts)}")
    check(t.bad == 0, "no damaged frames")

    # Turn one value (Distortion Tone of the channel it is on) and put it back.
    tone = next((m for m in values if m["n"] == "Tone" and nodes[m["p"]]["n"] == "Distortion"), None) or values[-1]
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

    # The number pad on the USB port: its menu, and its settings when the menu is opened. Nothing
    # is changed here: with a numpad plugged in they are what it says, with none they say so.
    pad = next((i for i, m in nodes.items() if m.get("n") == "Number pad" and m.get("p") == ready.get("menu")), None)
    kids = [m for m in nodes.values() if m.get("p") == pad]
    check([m["n"] for m in kids] == ["Profile", "Layout", "Scale", "Root", "Octave", "MIDI channel", "Keys", "Latch", "Chords", "All notes off", "Save profile"],
          f"Number pad: {', '.join(m['n'] for m in kids)}")
    chords = next((m["id"] for m in kids if m["n"] == "Chords"), None)
    in_chords = [m for m in nodes.values() if m.get("p") == chords]
    check([m["n"] for m in in_chords] == ["Layout", "Chord", "Quality", "7th", "9th", "11th", "13th", "Sub bass", "Bass note"],
          f"Chords: {', '.join(m['n'] for m in in_chords)}")
    absent = True
    for menu_id, its, name in ((pad, [m for m in kids if m["k"] == "v"], "Number pad"), (chords, in_chords, "Chords")):
        t.say(t="open", id=menu_id)
        rows = {row[0]: row for m in t.read(1) if m["t"] == "vs" for row in m["s"]}
        shown = [rows.get(m["id"]) for m in its]
        check(len(rows) == len(its) and all(r and r[2] and 0 <= r[1] <= m["max"] for r, m in zip(shown, its)),
              f"opening {name} brings its {len(its)} settings, and no others: " + ", ".join(str(r[2]) for r in shown if r))
        absent = absent and all(r and r[2] == "Not plugged in" for r in shown)
    print("      (" + ("no numpad is plugged in" if absent else "a numpad is plugged in") + ")")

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
    t.tree = tree
    card(t, nodes, ready)
    presets(t, host, nodes, channel)
    print("All passed" if not failed else f"{failed} FAILED")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
