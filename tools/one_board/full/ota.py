"""Sends the e-ink board's built firmware over Wi-Fi, once the synth has been quiet for a while, and checks that the
new build is what starts. build.sh with an address in place of a port builds and then runs this.
    tools/out/venv/bin/python tools/one_board/full/ota.py HOST [--quiet 60] [--wait 3600]
quiet: seconds without a note, play or recording before it is sent. wait: how long to wait for that.
The board has to answer as the e-ink synth; synth.local, the older board, is refused. The password is secrets.h's.
If a build does not start, the way back is USB: build.sh /dev/ttyUSB0."""
import argparse, asyncio, json, re, sys, time, urllib.error, urllib.request
from pathlib import Path
import websockets

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
from build import flash_ota

NAME = "eink-synth"
BIN = ROOT / "tools/out/one_board_full_build/one_board_full.ino.bin"
BOARD_H = ROOT / "tools/out/one_board_full/board.h"


def get(host, path, timeout=5):
    with urllib.request.urlopen(f"http://{host}{path}", timeout=timeout) as r:
        return json.load(r)


def board(host):
    """What /board says, or None from a firmware before it had that."""
    try:
        return get(host, "/board")
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise


def busy(m):
    """Whether a meter or playhead message shows sound or a running song; None for other messages."""
    if m[0] == 0x90:
        return m[9] > 0
    if m[0] == 0x92:
        return bool(m[1]) or bool(m[20] & 6)   # playing; counting in or recording
    return None


async def wait_quiet(host, quiet, wait):
    start = last = time.monotonic()
    async with websockets.connect(f"ws://{host}:81/", max_queue=None) as ws:
        meters = 0
        while time.monotonic() - last < quiet or not meters:
            m = await asyncio.wait_for(ws.recv(), 10)
            if not isinstance(m, bytes) or not m:
                continue
            meters += m[0] == 0x90
            if busy(m):
                last = time.monotonic()
            if time.monotonic() - start > wait:
                sys.exit(f"still being played after {wait:.0f} s; nothing sent")
    print(f"quiet for {quiet:.0f} s", flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("host")
    ap.add_argument("--quiet", type=float, default=60)
    ap.add_argument("--wait", type=float, default=3600)
    a = ap.parse_args()
    text = BOARD_H.read_text()
    want = re.search(r'#define BUILD_ID "(.*)"', text).group(1)
    if f'#define BOARD_NAME "{NAME}"' not in text or b"/board" not in BIN.read_bytes() or want.encode() not in BIN.read_bytes():
        sys.exit("the built firmware is not the one that board.h describes: run build.sh")
    was = board(a.host)
    if was is None:   # an older firmware: the e-ink board has the DAC's mute on pin 18, the older one on 12
        if not any(u["part"] == "DAC" and u["gpio"] == 18 for u in get(a.host, "/pins")["uses"]):
            sys.exit(f"{a.host} does not look like the e-ink board; nothing sent")
    elif was["name"] != NAME:
        sys.exit(f"{a.host} is {was['name']}, not {NAME}; nothing sent")
    print(f"{a.host} runs {was or 'a build before /board'}; sending {want}", flush=True)
    asyncio.run(wait_quiet(a.host, a.quiet, a.wait))
    t = time.monotonic()
    flash_ota(a.host, BIN)
    print(f"sent in {time.monotonic() - t:.0f} s, restarting at {time.strftime('%H:%M:%S')}", flush=True)
    t = time.monotonic()
    while time.monotonic() - t < 120:
        time.sleep(1)
        try:
            now = board(a.host)
        except (OSError, ValueError):
            continue
        if now and now["build"] == want:
            print(f"back after {time.monotonic() - t:.0f} s: {now}")
            return
    sys.exit("the new build did not answer within 2 minutes")


if __name__ == "__main__":
    main()
