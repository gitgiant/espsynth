#!/usr/bin/env python3
"""Tests Ask Claude with a stand-in synth and a stand-in Claude: no board, no key, nothing spent.
    tools/out/ask-venv/bin/python tools/ask/check.py [--serve PORT]   serve: leaves the page up, password "stand-in"
"""
import json
import struct
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer
from pathlib import Path
from types import SimpleNamespace as NS

from websockets.exceptions import ConnectionClosed
from websockets.sync.server import serve

from ask import Desk, handler
from brain import Brain
from sound import built, DEFAULTS, from_text, ID, PARAMS, PATCH, read_presets, to_text
from synth import MSG, PROTOCOL, Synth

failures = 0


def check(what, ok, detail=""):
    global failures
    failures += not ok
    print(("  ok    " if ok else "  FAIL  ") + what + (f"  ({detail})" if detail and not ok else ""))


class Board:
    """Answers as web.cpp does, as far as the helper uses it."""
    def __init__(self):
        self.values = [[p["def"] for p in PARAMS] for _ in range(8)]
        self.saved, self.params = ["Warm Pad"], len(PARAMS)
        self.server = serve(self.page, "127.0.0.1", 0, compression=None)
        self.port = self.server.socket.getsockname()[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def names(self):
        return bytes([MSG["PATCH_LIST"]]) + "\n".join(self.saved).encode()

    def page(self, ws):
        ws.send(bytes([MSG["HELLO"], PROTOCOL, self.params, 8]))
        for c in range(8):
            ws.send(bytes([MSG["STATE"], c]) + struct.pack(f"<{len(PARAMS)}f", *self.values[c]))
        ws.send(self.names())
        while True:
            try:
                m = ws.recv()
            except ConnectionClosed:
                return
            if m[0] == MSG["PARAMS"]:
                for at in range(2, len(m), 5):
                    i, v = struct.unpack("<Bf", m[at:at + 5])
                    self.values[m[1]][i] = v
            if m[0] == MSG["PATCH_SAVE"]:
                self.saved.append(m[2:].decode())
                ws.send(self.names())


class Claude:
    """Gives the answers it was handed, one a call, and keeps what it was asked."""
    api_key, auth_token = "stand-in", None

    def __init__(self):
        self.answers, self.asked, self.wait = [], [], 0
        self.beta = NS(messages=NS(create=self.create))

    def create(self, **request):
        self.asked.append(json.loads(json.dumps(request, default=str)))
        time.sleep(self.wait)
        a = self.answers.pop(0)
        stop, a = (a, {}) if isinstance(a, str) else ("end_turn", a)
        return NS(stop_reason=stop, content=[NS(type="text", text=json.dumps(a))],
                  usage=NS(input_tokens=1000, output_tokens=500, cache_creation_input_tokens=0, cache_read_input_tokens=0))


def sound(name, start="defaults", **settings):
    return {"name": name, "about": f"This is {name}.", "start": start, "settings": [{"name": k, "value": str(v)} for k, v in settings.items()]}


def main():
    print("settings")
    worst = max(abs(from_text(i, to_text(i, x)) - x) for i in PATCH if PARAMS[i]["curve"] != "ENUM" for x in (0, .1, .37, .5, .92, 1))
    check("a value comes back from its text", worst < 2e-3, worst)
    for name, (_, given) in read_presets()[1].items():
        v = {**DEFAULTS, **{ID[k]: float(x) for k, x in given.items() if ID[k] in DEFAULTS}}
        back, wrong = built([{"name": PARAMS[i]["name"], "value": to_text(i, v[i])} for i in PATCH], DEFAULTS)
        if wrong or any(abs(back[i] - v[i]) > 2e-3 for i in PATCH):
            check(f"the preset {name} survives being written as text", False, wrong)
    v, wrong = built([{"name": "choOn", "value": "On"}, {"name": "fx1", "value": "Reverb"}], DEFAULTS)
    check("an effect gets its slot and its switch", not wrong and v[ID["fx2"]] == 4 and v[ID["reverbOn"]] == 1)
    check("out of range is held at the end", from_text(ID["cutoff"], "99999") == 1 and from_text(ID["cutoff"], "-5") == 0)
    check("what is not a setting is named", len(built([{"name": "level", "value": "3"}, {"name": "o1Wave", "value": "Blob"}, {"name": "cutoff", "value": "nan"}], DEFAULTS)[1]) == 3)

    board, claude = Board(), Claude()
    data = Path(tempfile.mkdtemp()) / "ask.json"
    desk = Desk(Synth("127.0.0.1", board.port), Brain(claude), data, 5)
    serving = "--serve" in sys.argv
    http = ThreadingHTTPServer(("127.0.0.1", int(sys.argv[sys.argv.index("--serve") + 1]) if serving else 0), handler(desk, "stand-in"))
    threading.Thread(target=http.serve_forever, daemon=True).start()
    root, cookie = f"http://127.0.0.1:{http.server_port}", {}

    def call(path, body=None, kind="application/json"):
        r = urllib.request.Request(root + path, None if body is None else json.dumps(body).encode(), {"Content-Type": kind, **cookie})
        try:
            with urllib.request.urlopen(r) as a:
                if a.headers.get("Set-Cookie"):
                    cookie["Cookie"] = a.headers["Set-Cookie"].split(";")[0]
                return a.status, a.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def done():
        while (s := json.loads(call("/state")[1]))["busy"]:
            time.sleep(.02)
        return s

    def do(path, body, *answers):
        claude.answers = list(answers)
        status = call(path, body)[0]
        return status, done()

    value = lambda ch, name: board.values[ch][ID[name]]
    print("password")
    check("nothing without it", call("/state")[0] == 401 and call("/ask", {"channel": 0, "text": "x"})[0] == 401)
    check("a wrong one is refused", call("/login", {"password": "wrong"})[0] == 401 and not cookie)
    check("the right one opens", call("/login", {"password": "stand-in"})[0] == 200 and call("/state")[0] == 200)
    check("a form from another site is refused", call("/ask", {"channel": 0, "text": "x"}, "text/plain")[0] == 400)
    check("a bad channel or no words is refused", [call("/ask", b)[0] for b in ({"channel": 8, "text": "x"}, {"channel": True, "text": "x"}, {"channel": 0, "text": " "}, [])] == [400] * 4)

    print("sounds")
    board.values[2][ID["cutoff"]] = .25
    board.values[2][ID["level"]] = .5
    _, s = do("/ask", {"channel": 2, "text": "a warm pad"}, sound("Warm Pad!", cutoff=900, attack=.8, fx1="Chorus"))
    a = s["answers"][-1]
    check("it is on the channel", not s["error"] and a["status"] == "on" and abs(value(2, "cutoff") - from_text(ID["cutoff"], "900")) < 1e-3 and value(2, "choOn") == 1, s)
    check("the mixer's level is left alone", value(2, "level") == .5)
    check("the other channels are left alone", board.values[1] == [p["def"] for p in PARAMS])
    check("the spending is counted", abs(s["spent"] - .014) < 1e-6, s["spent"])
    _, s = do("/another", {"id": a["id"]}, sound("Other Pad", cutoff=2000))
    check("Another takes its place, told what to differ from", [x["status"] for x in s["answers"]] == ["replaced", "on"] and "clearly different" in claude.asked[-1]["messages"][0]["content"])
    _, s = do("/undo", {"id": s["answers"][-1]["id"]})
    check("Undo goes back to before the first one", value(2, "cutoff") == .25 and s["answers"][-1]["status"] == "undone", value(2, "cutoff"))
    _, s = do("/again", {"id": a["id"]})
    check("an old one can be put back on", s["answers"][0]["status"] == "on" and value(2, "choOn") == 1)
    _, s = do("/keep", {"id": a["id"]})
    check("Keep saves it, under a name that is free", board.saved == ["Warm Pad", "Warm Pad 2"] and s["answers"][0]["name"] == "Warm Pad 2", board.saved)
    check("a kept one is not undone", call("/undo", {"id": a["id"]})[0] == 409)
    _, s = do("/ask", {"channel": 2, "text": "darker"}, sound("Dark Pad", "current", cutoff=300))
    check("a change keeps the rest", value(2, "choOn") == 1 and abs(value(2, "attack") - from_text(ID["attack"], ".8")) < 1e-3)
    _, s = do("/ask", {"channel": 0, "text": "odd"}, sound("Odd", wobble=3), sound("Better", cutoff=500))
    check("a wrong setting is sent back once", s["answers"][-1]["name"] == "Better" and "wobble" in claude.asked[-1]["messages"][-1]["content"])

    print("when it goes wrong")
    before, count = list(board.values[0]), len(s["answers"])
    for what, answers in (("declined", ["refusal"]), ("unusable", ["schema_enforcement_failed"]), ("wrong twice", [sound("A", nope=1)] * 2)):
        spent = done()["spent"]
        _, s = do("/ask", {"channel": 0, "text": "x"}, *answers)
        check(f"{what}: said so, paid for, the synth as it was", s["error"] and s["spent"] > spent and board.values[0] == before and len(s["answers"]) == count, s["error"])
    board.params = 3
    _, s = do("/ask", {"channel": 0, "text": "x"})
    check("other firmware: refused before asking", "version" in s["error"], s["error"])
    board.params = len(PARAMS)
    desk.limit = .01
    asked = len(claude.asked)
    _, s = do("/ask", {"channel": 0, "text": "x"}, sound("A"))
    check("past the limit: Claude is not asked", "limit" in s["error"] and len(claude.asked) == asked, s["error"])
    desk.limit = 5
    claude.wait, claude.answers = .5, [sound("Slow")]
    check("one at a time", [call("/ask", {"channel": 0, "text": "x"})[0], call("/ask", {"channel": 1, "text": "y"})[0]] == [202, 409])
    done()
    again = Desk(desk.synth, desk.brain, data, 5)
    check("answers and spending last through a restart", again.data == desk.data)
    good, desk.synth = desk.synth, Synth("127.0.0.1", 1)
    _, s = do("/ask", {"channel": 0, "text": "x"})
    check("no synth: said so", "does not answer" in s["error"], s["error"])
    desk.synth = good

    print("all passed" if not failures else f"{failures} failed")
    if serving:
        desk.data["answers"].clear()
        desk.error = ""
        claude.wait = 2
        names = iter(("Warm Tape Pad", "Darker Tape Pad", "Glass Bell") * 50)
        claude.create = lambda **k: (claude.answers.append(sound(next(names), cutoff=900, attack=.6, fx1="Chorus")), Claude.create(claude, **k))[1]
        claude.beta.messages.create = claude.create
        print("the page:", root, flush=True)
        threading.Event().wait()
    sys.exit(bool(failures))


if __name__ == "__main__":
    main()
