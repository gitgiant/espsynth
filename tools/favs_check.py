"""Checks the Favourites (favs.h) as a page sees them: every channel's nine on connect, a place set
and put back, the defaults following the engine (Mode), and a patch file keeping them. Works on
channel 8 and leaves it as it was (the patch it saves is deleted). Silent: it plays nothing.

    tools/out/venv/bin/python tools/favs_check.py [synth.local]
"""
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import protocol_version, read_params   # noqa: E402
from websockets.sync.client import connect   # noqa: E402

MSG_PARAMS, MSG_SILENT, MSG_PATCH_SAVE, MSG_PATCH_LOAD, MSG_PATCH_DELETE = 0x03, 0x07, 0x10, 0x11, 0x12
MSG_FAVS, MSG_HELLO, MSG_STATE = 0x2C, 0x80, 0x81
FAVS, CH, PATCH = 9, 7, "favcheck"
PROTOCOL = protocol_version()
ID = {p["name"]: i for i, p in enumerate(read_params())}

failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(("  ok  " if ok else "FAIL  ") + what)


def favs_of(m):
    """(channel, ids, flags) of a MSG_FAVS, or None."""
    if len(m) < 2 + 2 * FAVS or m[0] != MSG_FAVS:
        return None
    return m[1], list(m[2:2 + FAVS]), list(m[2 + FAVS:2 + 2 * FAVS])


def main(host):
    with connect(f"ws://{host}:81/", max_size=None) as ws:
        def wait_favs(why, until=lambda f: True, seconds=3):
            end = time.time() + seconds
            while time.time() < end:
                try:
                    m = ws.recv(timeout=0.3)
                except TimeoutError:
                    continue
                f = favs_of(m) if isinstance(m, bytes) else None
                if f and f[0] == CH and until(f):
                    return f
            print("      (nothing for: " + why + ")")
            return None

        hello, favs, mode = None, {}, None
        end = time.time() + 4
        while time.time() < end and (hello is None or len(favs) < 8 or mode is None):
            try:
                m = ws.recv(timeout=0.5)
            except TimeoutError:
                continue
            if not isinstance(m, bytes) or not m:
                continue
            if m[0] == MSG_HELLO:
                hello = m
            elif m[0] == MSG_STATE and m[1] == CH:
                mode = struct.unpack_from("<f", m, 2 + 4 * ID["mode"])[0]
            elif favs_of(m):
                favs[m[1]] = favs_of(m)
        check(hello is not None and hello[1] == PROTOCOL, f"protocol {PROTOCOL}")
        check(len(favs) == 8, "every channel's favourites on connect")
        if CH not in favs or mode is None:
            return
        _, ids, flags = favs[CH]
        check(all(i < len(ID) for i in ids) and len(set(ids)) == FAVS, f"channel 8: nine different parameters {ids}")
        check(not any(flags), "none set by the user (as the check expects to leave it)")
        check(ids[:3] == [ID["attack"], ID["decay"], ID["release"]], "pads 1-3: the amp envelope")

        ws.send(bytes([MSG_SILENT, 1]))
        try:
            ws.send(bytes([MSG_FAVS, CH, 4, ID["glide"]]))
            f = wait_favs("a place set", lambda f: f[2][4])
            check(bool(f) and f[1][4] == ID["glide"], "pad 5 set to Glide, and every page told")

            pluck = struct.pack("<Bf", ID["mode"], 2.0)
            ws.send(bytes([MSG_PARAMS, CH]) + pluck)
            f = wait_favs("Mode: Pluck", lambda f: f[1][6] == ID["plDecay"])
            check(bool(f) and f[1][6:9] == [ID["plDecay"], ID["plDamp"], ID["plTone"]], "Pluck: the top row its own")
            check(bool(f) and f[1][4] == ID["glide"], "the place set stays")
            ws.send(bytes([MSG_PARAMS, CH]) + struct.pack("<Bf", ID["mode"], mode))
            wait_favs("Mode back", lambda f: f[1][6] == ids[6])

            ws.send(bytes([MSG_PATCH_SAVE, CH]) + PATCH.encode())
            time.sleep(1.5)
            ws.send(bytes([MSG_FAVS, CH, 255, 255]))
            f = wait_favs("cleared", lambda f: not any(f[2]))
            check(bool(f) and f[1] == ids, "every place back to the engine's choice")
            ws.send(bytes([MSG_PATCH_LOAD, CH]) + PATCH.encode())
            f = wait_favs("the patch loaded", lambda f: f[2][4])
            check(bool(f) and f[1][4] == ID["glide"], "a patch file keeps its favourites")
        finally:
            ws.send(bytes([MSG_FAVS, CH, 255, 255]))
            f = wait_favs("put back", lambda f: not any(f[2]))
            check(bool(f) and f[1] == ids, "channel 8 as it was")
            ws.send(bytes([MSG_PATCH_DELETE, 0]) + PATCH.encode())
            time.sleep(0.5)
            ws.send(bytes([MSG_SILENT, 0]))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "synth.local")
    print("all passed" if not failed else f"{failed} failed")
    sys.exit(1 if failed else 0)
