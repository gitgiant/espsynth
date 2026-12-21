"""Development link between the e-ink terminal and the synth, through this computer: the
terminal on its USB serial port, the synth's terminal link on TCP port 82 (terminal.cpp). It only
carries frames from one to the other; the synth describes its own menus. For development only:
the two are to be joined by a cable (PLAN.md, "E-ink terminal").

    tools/out/venv/bin/python tools/eink_relay.py 192.168.0.217 /dev/cu.usbserial-1130

While it runs, eink/tools/eink_host.py presses keys and takes screenshots (key, shot, log).
Silent: it plays no notes. Play, Record and loading a patch or song happen only when they are
picked on the terminal.
"""
import asyncio
import json
import socket
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "eink" / "tools"))
from eink_host import CH_FILES, CH_UI, Host, frame, split_frames   # noqa: E402

PORT = 82


async def run(synth, port):
    writer = None

    def from_terminal(m):
        if writer and m.get("t") != "drawn":
            writer.write(frame(CH_UI, json.dumps(m, separators=(",", ":")).encode()))

    def frame_from_terminal(channel, payload):
        if writer and channel == CH_FILES:   # the SD card's replies (card.cpp)
            writer.write(frame(channel, payload))

    host = Host(port, from_terminal, frame_from_terminal)
    terminal = asyncio.create_task(host.run())
    while not terminal.done():
        try:
            reader, writer = await asyncio.open_connection(synth, PORT)
        except OSError:
            await asyncio.sleep(2)   # the synth is restarting
            continue
        # Notice within seconds when the synth restarts (it does not say goodbye).
        sock = writer.get_extra_info("socket")
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
        for name, value in (("TCP_KEEPALIVE", 3), ("TCP_KEEPIDLE", 3), ("TCP_KEEPINTVL", 2), ("TCP_KEEPCNT", 2)):
            if hasattr(socket, name):
                sock.setsockopt(socket.IPPROTO_TCP, getattr(socket, name), value)
        print(f"Joined the synth at {synth}; the terminal on {port}", flush=True)
        host.term.say(t="reset")     # the terminal asks for the menus again
        buf = b""
        while not terminal.done():
            try:
                data = await asyncio.wait_for(reader.read(65536), 1)
            except asyncio.TimeoutError:
                # A dead connection's keepalive also ends in a TimeoutError (the socket's own):
                # without this the loop spun on it for ever and never joined the synth again.
                if reader.exception() or reader.at_eof():
                    break
                continue
            except OSError:
                break
            if not data:
                break
            frames, buf, _ = split_frames(buf + data)
            for channel, payload in frames:
                host.term.send(channel, payload)
        print("The synth went away", flush=True)
        writer = None
    terminal.result()


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    asyncio.run(run(sys.argv[1], sys.argv[2]))
