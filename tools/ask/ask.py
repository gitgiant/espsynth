#!/usr/bin/env python3
"""Ask Claude: a small web page to ask Claude for sounds in words, which go onto the synth at once.

    tools/out/ask-venv/bin/python tools/ask/ask.py [--synth 192.168.0.61] [--port 8088]

It runs on the VM, holds the API key there, and talks to the synth as a web page does, so it needs no firmware of its own.
Settings, from the environment (the service reads them from ~/.config/espsynth/ask.env, see setup.sh):
    ANTHROPIC_API_KEY   the key
    ASK_PASSWORD        what the page asks for once on each device
    ASK_LIMIT           dollars a month, 5 if not given. The spending is worked out from the tokens of each answer.
Answers and spending are kept in ~/.local/share/espsynth/ask.json. tools/ask/check.py tests it without a synth or a key.
"""
import argparse
import hashlib
import hmac
import json
import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from websockets.exceptions import WebSocketException

from brain import Brain, NoAnswer
from synth import name_for, Synth, SynthError

PAGE = Path(__file__).with_name("page.html")
KEEP = 30   # answers remembered


class Desk:
    """What was asked and what came of it. One thing at a time."""
    def __init__(self, synth, brain, path, limit):
        self.synth, self.brain, self.path, self.limit = synth, brain, path, limit
        self.lock, self.busy = threading.RLock(), None
        self.error = ""
        self.data = json.loads(path.read_text()) if path.exists() else {"next": 1, "spent": {}, "answers": []}
        for a in self.data["answers"]:
            for k in ("values", "was"):
                a[k] = {int(i): v for i, v in a[k].items()}

    def store(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.data))
        tmp.replace(self.path)

    def spent(self):
        return self.data["spent"].get(time.strftime("%Y-%m"), 0.0)

    def view(self):
        with self.lock:
            answers = [{k: a[k] for k in ("id", "channel", "text", "name", "about", "status")} for a in self.data["answers"]]
            return {"busy": self.busy, "error": self.error, "answers": answers, "spent": round(self.spent(), 3), "limit": self.limit}

    def start(self, busy, work):
        """Runs `work` on its own thread, unless something is still going on."""
        with self.lock:
            if self.busy:
                return False
            self.busy, self.error = busy, ""

        def run():
            error = ""
            try:
                work()
            except (SynthError, NoAnswer) as e:
                error = str(e)
                if getattr(e, "cost", 0):
                    self.pay(e.cost)
            except WebSocketException:
                error = "The connection to the synth broke off. Try again."
            except Exception as e:
                print("ask:", repr(e), file=sys.stderr, flush=True)
                error = "Something went wrong in the helper. Its log on the VM says what."
            with self.lock:
                self.busy, self.error = None, error
        threading.Thread(target=run, daemon=True).start()
        return True

    def pay(self, cost):
        with self.lock:
            month = time.strftime("%Y-%m")
            self.data["spent"][month] = self.data["spent"].get(month, 0.0) + cost
            self.store()

    def find(self, number):
        return next((a for a in self.data["answers"] if a["id"] == number), None)

    def on_channel(self, channel):
        return next((a for a in reversed(self.data["answers"]) if a["channel"] == channel and a["status"] == "on"), None)

    def ask(self, channel, text, other=None):
        if self.spent() >= self.limit:
            raise NoAnswer(f"This month's limit of ${self.limit:g} is used up. ASK_LIMIT on the VM changes it.")
        current, _ = self.synth.read(channel)
        before = [a for a in self.data["answers"] if a["channel"] == channel][-4:]
        # Another take starts from what was there before the first one.
        name, about, values, cost = self.brain.sound(text, other["was"] if other else current, before, other)
        self.pay(cost)
        self.synth.set(channel, values)
        with self.lock:
            last = self.on_channel(channel)
            if last:
                last["status"] = "replaced"
            self.data["answers"].append({"id": self.data["next"], "channel": channel, "text": text, "name": name_for(name), "about": about,
                                         "status": "on", "values": values, "was": other["was"] if other else current})
            self.data["next"] += 1
            del self.data["answers"][:-KEEP]
            self.store()

    def mark(self, a, status):
        with self.lock:
            a["status"] = status
            self.store()

    def keep(self, a):
        # Saved as it is on the channel now, with what the player has turned since.
        name = self.synth.save(a["channel"], a["name"])
        with self.lock:
            a["name"] = name
            self.mark(a, "kept")

    def undo(self, a):
        self.synth.set(a["channel"], a["was"])
        self.mark(a, "undone")

    def again(self, a):
        """An answer from before, back onto its channel."""
        was, _ = self.synth.read(a["channel"])
        self.synth.set(a["channel"], a["values"])
        with self.lock:
            last = self.on_channel(a["channel"])
            if last:
                last["status"] = "replaced"
            a["was"] = was
            self.mark(a, "on")

    def do(self, what, body):
        """A request from the page. Returns an HTTP status."""
        if what == "ask":
            channel, text = body.get("channel"), body.get("text")
            if type(channel) is not int or not 0 <= channel < 8 or not isinstance(text, str) or not text.strip() or len(text) > 1000:
                return 400
            text = text.strip()
            return 202 if self.start({"text": text, "channel": channel, "what": "ask"}, lambda: self.ask(channel, text)) else 409
        with self.lock:
            a = self.find(body.get("id"))
            allowed = {"keep": ("on",), "undo": ("on",), "another": ("on",), "again": ("undone", "replaced", "kept")}
            if a is None or what not in allowed:
                return 404
            if a["status"] not in allowed[what]:
                return 409
        work = {"keep": lambda: self.keep(a), "undo": lambda: self.undo(a), "again": lambda: self.again(a),
                "another": lambda: self.ask(a["channel"], a["text"], a)}[what]
        return 202 if self.start({"text": a["text"], "channel": a["channel"], "what": what, "id": a["id"]}, work) else 409


def handler(desk, password):
    token = hmac.new(password.encode(), b"espsynth ask", hashlib.sha256).hexdigest()
    turn = threading.Lock()   # wrong passwords wait for each other

    class Handler(BaseHTTPRequestHandler):
        server_version, sys_version = "ask", ""
        timeout = 30

        def log_message(self, *a):
            pass

        def reply(self, status, body=b"", kind="application/json", cookie=None):
            if not isinstance(body, bytes):
                body = json.dumps(body).encode()
            self.send_response(status)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Frame-Options", "DENY")
            if cookie:
                self.send_header("Set-Cookie", f"ask={cookie}; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict")
            self.end_headers()
            self.wfile.write(body)

        def known(self):
            cookies = dict(c.strip().split("=", 1) for c in self.headers.get("Cookie", "").split(";") if "=" in c)
            return hmac.compare_digest(cookies.get("ask", "").encode(), token.encode())

        def do_GET(self):
            if self.path == "/":
                self.reply(200, PAGE.read_bytes(), "text/html; charset=utf-8")
            elif self.path == "/state":
                self.reply(200, desk.view()) if self.known() else self.reply(401, {})
            else:
                self.reply(404, {})

        def do_POST(self):
            # JSON only: another site's form cannot send that.
            size = self.headers.get("Content-Length", "")
            if self.headers.get("Content-Type", "").split(";")[0] != "application/json" or not size.isdigit() or int(size) > 8000:
                self.close_connection = True
                return self.reply(400, {})
            try:
                body = json.loads(self.rfile.read(int(size)))
            except ValueError:
                body = None
            if not isinstance(body, dict):
                return self.reply(400, {})
            if self.path == "/login":
                if hmac.compare_digest(str(body.get("password", "")).encode(), password.encode()):
                    return self.reply(200, {}, cookie=token)
                with turn:
                    time.sleep(1)
                return self.reply(401, {})
            if not self.known():
                return self.reply(401, {})
            self.reply(desk.do(self.path[1:], body), {})
    return Handler


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--synth", default="192.168.0.61")
    p.add_argument("--port", type=int, default=8088)
    p.add_argument("--data", type=Path, default=Path.home() / ".local/share/espsynth/ask.json")
    a = p.parse_args()
    password = os.environ.get("ASK_PASSWORD", "")
    if len(password) < 8:
        sys.exit("ASK_PASSWORD is not set, or is shorter than 8 characters")
    if not os.environ.get("ANTHROPIC_API_KEY"):
        print("ANTHROPIC_API_KEY is not set: the page opens, but asking will fail", flush=True)
    desk = Desk(Synth(a.synth), Brain(), a.data, float(os.environ.get("ASK_LIMIT") or 5))
    print(f"Ask Claude on port {a.port}, for the synth at {a.synth}", flush=True)
    ThreadingHTTPServer(("", a.port), handler(desk, password)).serve_forever()


if __name__ == "__main__":
    main()
