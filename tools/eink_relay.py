"""Development link between the e-ink terminal and the synth, through this computer:
the terminal on its USB serial port, the synth over its WebSocket. It gives the terminal the
synth's menus (from param_list.h) and passes changes both ways. For development only: the
synth is to speak this link itself, over a wire (PLAN.md, "E-ink terminal").

    tools/out/venv/bin/python tools/eink_relay.py 192.168.0.217 /dev/cu.usbserial-1130

Silent: it plays no notes. Play, Record and loading a patch or song happen only when the
user picks them on the terminal.
"""
import asyncio
import struct
import sys
from pathlib import Path

import websockets

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "eink" / "tools")]
from build import read_params   # noqa: E402
from eink_host import Host      # noqa: E402

PARAMS = read_params()
ID = {p["name"]: i for i, p in enumerate(PARAMS)}
CHANNELS = 8
KEYS = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


# ---- a parameter as the terminal sees it: a whole number 0..max and a text ----

def steps(p):
    if p["curve"] == "ENUM":
        return int(p["hi"])
    if p["unit"] in ("st", "key", "n", "bpm"):
        return int(round(p["hi"] - p["lo"]))
    return 200


def to_pos(p, v):
    return int(round(v)) if p["curve"] == "ENUM" else int(round(v * steps(p)))


def from_pos(p, pos):
    return float(pos) if p["curve"] == "ENUM" else pos / steps(p)


def text(p, v):
    """The value as the web page writes it (valueText in web/app.js)."""
    if p["curve"] == "ENUM":
        return p["choices"][max(0, min(int(round(v)), len(p["choices"]) - 1))]
    x = p["lo"] * (p["hi"] / p["lo"]) ** v if p["curve"] == "EXP" else p["lo"] + (p["hi"] - p["lo"]) * v
    u = p["unit"]
    if p["name"] == "glide" and v == 0:
        return "Off"
    if u == "s":
        return f"{round(x * 1000)} ms" if x < 1 else f"{x:.2f} s"
    if u == "Hz":
        return f"{x:.2f} Hz" if x < 10 else f"{round(x)} Hz" if x < 1000 else f"{x / 1000:.1f} kHz"
    if u == "st":
        return f"{'+' if x > 0 else ''}{round(x)} st"
    if u == "n":
        return str(round(x))
    if u == "key":
        return KEYS[round(x) % 12] + str(round(x) // 12 - 1)
    if u == "%":
        return f"{round(x)}%"
    if u == "x":
        return f"x {x:.3f}"
    if u == "dB":
        return f"{'+' if x > 0.05 else ''}{x:.1f} dB"
    if u == ":1":
        return f"{x:.1f}:1" if x < 10 else f"{x:.0f}:1"
    if u == "pan":
        return "C" if abs(x) < 1 else ("L" if x < 0 else "R") + str(round(abs(x)))
    return f"{x:.1f} {u}".strip()


class Relay:
    def __init__(self, synth, port):
        self.synth = synth
        self.host = Host(port, self.from_terminal)
        self.term = self.host.term
        self.ws = None
        self.values = [[p["def"] for p in PARAMS] for _ in range(CHANNELS)]
        self.ch = 0
        self.patches, self.songs, self.song = [], [], ""
        self.playing = self.song_mode = self.rec = 0
        self.pattern = 0
        self.nodes = {}       # node id -> (parameter id, channel or "cur")
        self.by_param = {}    # (parameter id, channel or "cur") -> node ids
        self.ids = {}         # names of the other nodes -> id
        self.next_id = 1

    # ---- the tree ----

    def node(self, name=None, **fields):
        i = self.next_id
        self.next_id += 1
        if name:
            self.ids[name] = i
        self.term.say(t="n", id=i, **fields)
        return i

    def param_node(self, parent, pid, ch):
        p = PARAMS[pid]
        v = self.values[0 if p["scope"] == "G" else self.ch if ch == "cur" else ch][pid]
        i = self.node(p=parent, k="v", n=p["label"], max=steps(p), v=to_pos(p, v), x=text(p, v))
        self.nodes[i] = (pid, ch)
        self.by_param.setdefault((pid, ch), []).append(i)

    def group_menus(self, parent, pids, ch):
        groups = {}
        for pid in pids:
            groups.setdefault(PARAMS[pid]["group"], []).append(pid)
        for group, members in groups.items():
            g = self.node(p=parent, k="m", n=group)
            for pid in members:
                self.param_node(g, pid, ch)

    def send_tree(self):
        self.nodes, self.by_param, self.ids, self.next_id = {}, {}, {}, 1
        t = self.term
        t.say(t="reset")
        home = self.node("home", k="p", n="Home")
        self.node("h_song", p=home, k="t", px=16, py=50, f=3)
        self.node("h_channel", p=home, k="t", px=16, py=104, f=2)
        self.node("h_play", p=home, k="t", px=16, py=150, f=1)
        self.node("h_tempo", p=home, k="t", px=560, py=104, f=2)
        self.node(p=home, k="t", px=16, py=256, f=0, x="Dial: channel      Press: play / stop      Menu: all settings")
        menu = self.node("menu", k="m", n="Menu")
        self.node("channel", p=menu, k="v", n="Channel", max=CHANNELS - 1)
        tr = self.node(p=menu, k="m", n="Transport")
        self.node("play", p=tr, k="a", n="Play / Stop")
        self.node("record", p=tr, k="a", n="Record")
        self.node("mode", p=tr, k="v", n="Plays", max=1)
        self.node("pattern", p=tr, k="v", n="Pattern", max=15)
        self.param_node(tr, ID["tempo"], 0)
        self.node("patches", p=menu, k="l", n="Load patch")
        self.node("songs", p=menu, k="l", n="Load song")
        self.group_menus(self.node(p=menu, k="m", n="Sound"), [i for i, p in enumerate(PARAMS) if p["scope"] == "P"], "cur")
        self.group_menus(self.node(p=menu, k="m", n="Channel effects"),
                         [i for i, p in enumerate(PARAMS) if p["scope"] == "M" and p["group"] != "Mixer"], "cur")
        mixer = self.node(p=menu, k="m", n="Mixer")
        for ch in range(CHANNELS):
            strip = self.node(p=mixer, k="m", n=f"Channel {ch + 1}")
            for i, p in enumerate(PARAMS):
                if p["scope"] == "M" and p["group"] == "Mixer":
                    self.param_node(strip, i, ch)
        self.group_menus(self.node(p=menu, k="m", n="Global"),
                         [i for i, p in enumerate(PARAMS) if p["scope"] == "G" and p["group"] != "Transport"], 0)
        # The home page's dial turns the channel, its press plays and stops.
        hc = self.node("home_channel", p=home, k="v", max=CHANNELS - 1)
        t.say(t="page", id=home, dial=hc, ok=self.ids["play"])
        self.lists()
        self.status()
        t.say(t="ready", home=home, menu=menu)

    def lists(self):
        if "patches" in self.ids:
            self.term.say(t="l", id=self.ids["patches"], i=self.patches, sel=-1)
            self.term.say(t="l", id=self.ids["songs"], i=self.songs, sel=self.songs.index(self.song) if self.song in self.songs else -1)

    def status(self):
        """The home page and the other things that are not parameters."""
        if "home" not in self.ids:
            return
        mode = PARAMS[ID["mode"]]
        tempo = PARAMS[ID["tempo"]]
        state = ("Recording" if self.rec & 4 else "Counting in" if self.rec & 2 else "Playing") if self.playing else "Stopped"
        if self.rec & 1 and not self.playing:
            state += ", Record is on"
        where = "the song" if self.song_mode else f"pattern {self.pattern + 1}"
        say = self.term.say
        say(t="vs", s=[
            [self.ids["h_song"], None, self.song or "Unsaved song"],
            [self.ids["h_channel"], None, f"Channel {self.ch + 1}: {text(mode, self.values[self.ch][ID['mode']])}"],
            [self.ids["h_play"], None, f"{state}  ({where})"],
            [self.ids["h_tempo"], None, text(tempo, self.values[0][ID['tempo']])],
            [self.ids["channel"], self.ch, str(self.ch + 1)],
            [self.ids["home_channel"], self.ch, ""],
            [self.ids["mode"], self.song_mode, "The song" if self.song_mode else "The pattern"],
            [self.ids["pattern"], self.pattern, str(self.pattern + 1)],
        ])
        say(t="bar", x=f"Ch {self.ch + 1}   {text(tempo, self.values[0][ID['tempo']])}")

    def show_params(self, changed):
        """Tell the terminal about parameters that changed: [(parameter id, channel)]."""
        out = []
        for pid, ch in changed:
            p = PARAMS[pid]
            row = 0 if p["scope"] == "G" else ch
            v = self.values[row][pid]
            keys = [(pid, row)] + ([(pid, "cur")] if p["scope"] != "G" and ch == self.ch else [])
            for key in keys:
                out += [[i, to_pos(p, v), text(p, v)] for i in self.by_param.get(key, [])]
        for i in range(0, len(out), 30):
            self.term.say(t="vs", s=out[i:i + 30])

    # ---- from the terminal ----

    async def from_terminal(self, m):
        t = m.get("t")
        if t == "hello":
            self.send_tree()
        elif t == "v" and m["id"] in self.nodes:
            pid, ch = self.nodes[m["id"]]
            p = PARAMS[pid]
            row = 0 if p["scope"] == "G" else self.ch if ch == "cur" else ch
            v = from_pos(p, m["v"])
            self.values[row][pid] = v
            await self.ws.send(bytes([3, row, pid]) + struct.pack("<f", v))
            self.term.say(t="v", id=m["id"], x=text(p, v))
            if p["name"] in ("tempo", "mode"):
                self.status()
        elif t == "v" and m["id"] in (self.ids.get("channel"), self.ids.get("home_channel")):
            self.ch = m["v"]
            self.status()
            self.show_params([(i, self.ch) for i, p in enumerate(PARAMS) if p["scope"] != "G"])
        elif t == "v" and m["id"] == self.ids.get("mode"):
            self.song_mode = m["v"]
            self.status()
        elif t == "v" and m["id"] == self.ids.get("pattern"):
            self.pattern = m["v"]
            await self.ws.send(bytes([0x22, 2, self.pattern, 0, 0]))
            self.status()
        elif t == "a" and m["id"] == self.ids.get("play"):
            if self.playing:
                await self.ws.send(bytes([0x22, 0, self.pattern, 0, 0]))
            elif self.song_mode:
                await self.ws.send(bytes([0x22, 3, self.pattern, 0, 0, 0, 0]))
            else:
                await self.ws.send(bytes([0x22, 1, self.pattern, 0, 0]))
        elif t == "a" and m["id"] == self.ids.get("record"):
            await self.ws.send(bytes([0x26, 0, 0 if self.rec & 1 else 1]))
        elif t == "p" and m["id"] == self.ids.get("patches") and m["i"] < len(self.patches):
            await self.ws.send(bytes([0x11, self.ch]) + self.patches[m["i"]].encode())
        elif t == "p" and m["id"] == self.ids.get("songs") and m["i"] < len(self.songs):
            await self.ws.send(bytes([0x14, 0]) + self.songs[m["i"]].encode())

    # ---- from the synth ----

    def from_synth(self, m):
        kind = m[0]
        if kind == 0x81:      # a channel's settings
            ch = m[1]
            self.values[ch] = list(struct.unpack(f"<{len(PARAMS)}f", m[2:2 + 4 * len(PARAMS)]))
            self.show_params([(i, ch) for i in range(len(PARAMS))])
            self.status()
        elif kind == 0x03:    # changed on a page or by a MIDI controller
            ch, changed = m[1], []
            for o in range(2, len(m) - 4, 5):
                self.values[0 if PARAMS[m[o]]["scope"] == "G" else ch][m[o]] = struct.unpack("<f", m[o + 1:o + 5])[0]
                changed.append((m[o], ch))
            self.show_params(changed)
            if any(PARAMS[i]["name"] in ("tempo", "mode") for i, _ in changed):
                self.status()
        elif kind == 0x82:
            self.patches = [n for n in m[1:].decode(errors="replace").split("\n") if n]
            self.lists()
        elif kind == 0x86:
            names = m[1:].decode(errors="replace").split("\n")
            self.song, self.songs = names[0], [n for n in names[1:] if n]
            self.lists()
            self.status()
        elif kind == 0x92 and len(m) >= 21:
            before = (self.playing, self.pattern, self.song_mode, self.rec)
            self.playing, self.rec = m[1], m[20]
            if m[1]:
                self.song_mode = m[19]   # stopped, the choice made on the terminal stands
            if not m[19]:
                self.pattern = m[2]
            if before != (self.playing, self.pattern, self.song_mode, self.rec):
                self.status()

    async def run(self):
        async with websockets.connect(f"ws://{self.synth}:81/", max_queue=None) as self.ws:
            print(f"Joined the synth at {self.synth}; the terminal on {self.term.s.port}", flush=True)
            terminal = asyncio.create_task(self.host.run())
            async for m in self.ws:
                if isinstance(m, bytes) and m:
                    self.from_synth(m)
                if terminal.done():
                    terminal.result()


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    asyncio.run(Relay(sys.argv[1], sys.argv[2]).run())
