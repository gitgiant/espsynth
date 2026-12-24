"""The synth's end: one short connection for each thing done, as a web page would make it (protocol.h)."""
import re
import struct
import time
from pathlib import Path

from websockets.sync.client import connect

from sound import DEFAULTS, PARAMS, PATCH

HEADER = (Path(__file__).resolve().parents[2] / "protocol.h").read_text(encoding="utf-8")
MSG = {name: int(value, 16) for name, value in re.findall(r"\bMSG_(\w+)\s*= (0x[0-9A-Fa-f]+)", HEADER)}
PROTOCOL = int(re.search(r"PROTOCOL_VERSION = (\d+)", HEADER)[1])
NAME_OK = re.compile(r"[A-Za-z0-9_-](?:[A-Za-z0-9 _-]{0,22}[A-Za-z0-9_-])?")


class SynthError(Exception):
    pass


class Synth:
    def __init__(self, host, port=81):
        self.url = f"ws://{host}:{port}/"

    def _open(self):
        try:
            return connect(self.url, open_timeout=6, max_size=None, compression=None, proxy=None)
        except Exception as e:   # refused, timed out, not a WebSocket: all the same to the player
            raise SynthError("The synth does not answer. Is it on, and on this Wi-Fi?") from e

    def _read(self, ws, channel):
        """The channel's settings and the saved sounds' names, from what the synth sends to a new page."""
        values = names = None
        end = time.monotonic() + 8
        while values is None or names is None:
            try:
                m = ws.recv(timeout=max(.01, end - time.monotonic()))
            except TimeoutError as e:
                raise SynthError("The synth answered, but did not send its settings.") from e
            if not isinstance(m, bytes) or not m:
                continue
            if m[0] == MSG["HELLO"] and (m[1], m[2]) != (PROTOCOL, len(PARAMS)):
                raise SynthError("The synth runs another version of the firmware than the helper's copy of the code. Pull espsynth on the VM and restart the helper.")
            if m[0] == MSG["STATE"] and m[1] == channel:
                all_values = struct.unpack(f"<{len(PARAMS)}f", m[2:2 + 4 * len(PARAMS)])
                values = {i: all_values[i] for i in PATCH}
            if m[0] == MSG["PATCH_LIST"]:
                names = [n for n in m[1:].decode("utf-8", "replace").split("\n") if n]
        return values, names

    def read(self, channel):
        with self._open() as ws:
            return self._read(ws, channel)

    def set(self, channel, values):
        """Sets the channel's sound, and reads it back on a second connection."""
        with self._open() as ws:
            self._read(ws, channel)
            ws.send(bytes([MSG["PARAMS"], channel]) + b"".join(struct.pack("<Bf", i, values[i]) for i in DEFAULTS))
            time.sleep(.2)
        now, _ = self.read(channel)
        off = [PARAMS[i]["name"] for i in PATCH if abs(now[i] - values[i]) > 1e-3]
        if off:
            raise SynthError(f"The synth did not take the sound ({', '.join(off[:4])}).")

    def save(self, channel, name):
        """Saves the channel's sound under a name that is still free, and returns that name."""
        with self._open() as ws:
            _, names = self._read(ws, channel)
            base, n = name, 1
            while name.lower() in (x.lower() for x in names):
                n += 1
                name = f"{base[:24 - len(str(n)) - 1].rstrip()} {n}"
            ws.send(bytes([MSG["PATCH_SAVE"], channel]) + name.encode())
            end = time.monotonic() + 8
            while time.monotonic() < end:
                try:
                    m = ws.recv(timeout=max(.01, end - time.monotonic()))
                except TimeoutError:
                    break
                if isinstance(m, bytes) and m and m[0] == MSG["PATCH_LIST"] and name in m[1:].decode("utf-8", "replace").split("\n"):
                    return name
        raise SynthError("The synth did not save the sound. Its memory may be full.")


def name_for(text):
    """Claude's name, made into one the synth can save."""
    clean = re.sub(r"\s+", " ", re.sub(r"[^A-Za-z0-9 _-]", "", text)).strip()[:24].strip()
    return clean if NAME_OK.fullmatch(clean) else "Claude sound"
