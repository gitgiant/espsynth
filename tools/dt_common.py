"""Shared by the device test: arguments, the message helpers, sound analysis, sequencer and playlist wire formats, connecting. Part of tools/device_test.py (run that)."""
import asyncio, gzip, re, struct, sys, urllib.error, urllib.request
from pathlib import Path
import numpy as np
import websockets

args = [a for i, a in enumerate(sys.argv[1:], 1) if not a.startswith("--") and sys.argv[i - 1] not in ("--soak", "--seq-soak", "--song-soak", "--only", "--port", "--rec-soak")]
HOST = args[0] if args else "synth.local"
LOUD = "--loud" in sys.argv
SOAK = int(sys.argv[sys.argv.index("--soak") + 1]) if "--soak" in sys.argv else 0
SEQ_SOAK = int(sys.argv[sys.argv.index("--seq-soak") + 1]) if "--seq-soak" in sys.argv else 0
ONLY = sys.argv[sys.argv.index("--only") + 1] if "--only" in sys.argv else ""   # "files": connect, then only that section
SONG_SOAK = int(sys.argv[sys.argv.index("--song-soak") + 1]) if "--song-soak" in sys.argv else 0
TRACK = 15                     # the playlist checks use track 16 and mute the others while they play
RATE = 44100
TPQ, BAR = 96, 384
PAT = 15                       # the sequencer checks use pattern 16 and put back what was in it
NAMES = re.findall(r"^[PMG]\(\s*(\w+)", (Path(__file__).resolve().parent.parent / "src/engine/param_list.h").read_text(), re.M)
ID = {n: i for i, n in enumerate(NAMES)}
CHANNELS = 8
failures = []


def check(what, ok, detail=""):
    print(("  ok    " if ok else "  FAIL  ") + what + (f"  ({detail})" if detail else ""))
    if not ok:
        failures.append(what)


async def recv_until(ws, typ, timeout=3):
    end = asyncio.get_event_loop().time() + timeout
    while True:
        left = end - asyncio.get_event_loop().time()
        if left <= 0:
            raise asyncio.TimeoutError()
        m = await asyncio.wait_for(ws.recv(), left)
        if m[0] == typ:
            return m


async def drain(ws):
    """Throw away what has piled up (the meter arrives 10 times a second), so the next read is fresh."""
    try:
        while True:
            await asyncio.wait_for(ws.recv(), 0.02)
    except asyncio.TimeoutError:
        pass


def meter(m):
    cpu, peak, pv, fx, v, mv, drop = struct.unpack("<HHHHBBI", m[1:15])
    ins, second = struct.unpack("<HH", m[15 + CHANNELS:19 + CHANNELS])
    return dict(cpu=cpu / 100, peak=peak / 100, perVoice=pv / 100, fx=fx / 100, voices=v, max=mv, drop=drop,
                levels=list(m[15:15 + CHANNELS]), inserts=ins / 100, second=second / 100)


async def avg_meter(ws, n=15):
    await drain(ws)
    ms = [meter(await recv_until(ws, 0x90)) for _ in range(n)][3:]
    a = {k: round(sum(m[k] for m in ms) / len(ms), 2) for k in ("cpu", "perVoice", "fx", "inserts", "second")}
    a["peak"] = max(m["peak"] for m in ms)
    a["voices"] = ms[-1]["voices"]
    a["drop"] = ms[-1]["drop"]
    return a


def setp(ch, **values):
    return bytes([3, ch]) + b"".join(bytes([ID[k]]) + struct.pack("<f", v) for k, v in values.items())


def params_in(m):
    return {NAMES[m[o]]: round(struct.unpack("<f", m[o + 1:o + 5])[0], 3) for o in range(2, len(m), 5)}


def state_of(m):
    return dict(zip(NAMES, (round(x, 3) for x in struct.unpack(f"<{len(NAMES)}f", m[2:]))))


def exact_state(m):
    """Not rounded: for putting a player's settings back."""
    return dict(zip(NAMES, struct.unpack(f"<{len(NAMES)}f", m[2:])))


# ---- sound checks: a snapshot of the board's output, and what is in it ----
DRY = dict(o1Wave=0, o1Oct=2, o1Semi=0.5, o1Fine=0.5, o1Width=0.5, o1Level=1, o2Level=0, o3Level=0, o2Sync=0,
           o2Wave=2, o2Oct=2, o2Semi=0.5, o2Fine=0.5, o2Width=0.5, o3Wave=2, o3Oct=2, o3Semi=0.5, o3Fine=0.5,
           ring=0, sub=0, noise=0, unison=0, attack=0, decay=0.5, sustain=1, release=0, filterType=0, cutoff=1,
           resonance=0, keyTrack=0, filterEnv=0.5, echoSend=0, reverbSend=0, level=0.8, modWheel=0,
           m1Src=0, m2Src=0, m3Src=0, mode=0, play=0,
           fmAlgo=0, fmFeedback=0, f1Ratio=1, f1Fine=0, f1Level=1, f1Attack=0, f1Sustain=1, f2Ratio=1, f2Fine=0, f2Level=0,
           f2Attack=0, f2Sustain=1, f3Level=0, f4Level=0, plDecay=0.9, plDamp=0, plTone=0.7, wtTable=0, wtPos=0,
           drvOn=0, eqOn=0, cpOn=0, choOn=0, fx1=1, fx2=2, fx3=3, fx4=4, fx5=0, fx6=0, send1=0, send2=0)   # the four are in the chain, switched off


async def snapshot(ws, ch, note=69, vel=127, wait=0.25, **values):
    """Plays one note on a plain, dry patch changed by `values`; returns (samples, rate)."""
    await ws.send(setp(ch, **{**DRY, **values}))
    await asyncio.sleep(0.1)
    await ws.send(bytes([1, ch, note, vel]))
    await asyncio.sleep(wait)
    await ws.send(bytes([6]))
    m = await recv_until(ws, 0x91, 5)
    await ws.send(bytes([2, ch, note]))
    await asyncio.sleep(0.15)
    return np.frombuffer(m[3:], dtype="<i2").astype(float) / 30000, struct.unpack("<H", m[1:3])[0] * 10


def spectrum(x, rate):
    mag = np.abs(np.fft.rfft(x * np.hanning(len(x)))) / (len(x) / 4)
    return mag, rate / len(x)


def peaks(x, rate, floor=0.05):
    """(frequency, level) of each spectral peak above `floor` times the biggest, strongest first."""
    mag, hz = spectrum(x, rate)
    out = []
    for i in range(2, len(mag) - 1):
        if mag[i] > mag[i - 1] and mag[i] >= mag[i + 1] and mag[i] > floor * mag.max():
            a, b, c = np.log(mag[i - 1:i + 2] + 1e-12)
            out.append(((i + 0.5 * (a - c) / (a - 2 * b + c)) * hz, mag[i]))
    return sorted(out, key=lambda p: -p[1])


def harmonic(x, rate, f):
    mag, hz = spectrum(x, rate)
    i = int(round(f / hz))
    return mag[max(i - 2, 0):i + 3].max()


def off_harmonics_db(x, rate, f0):
    """Energy that is not on a harmonic of f0, against the whole (aliasing shows up here)."""
    mag, hz = spectrum(x, rate)
    keep = np.ones(len(mag), bool)
    keep[:4] = False
    for h in range(1, int(rate / 2 / f0) + 1):
        i = int(round(h * f0 / hz))
        keep[max(i - 4, 0):i + 5] = False
    return 10 * np.log10(np.sum(mag[keep] ** 2) / np.sum(mag ** 2) + 1e-12)



# ---- sequencer ----
def note_bytes(start, length, ch, key, vel=100, flags=0, pan=0, fine=0):
    return struct.pack("<HHBBBBbb", start, length, ch, key, vel, flags, pan, fine)


def seq_edit(pattern, adds=(), deletes=()):
    """MSG_SEQ_EDIT: deletes (start, ch, key) first, then adds (start, length, ch, key[, vel, flags, pan, fine])."""
    body = b"".join(b"\x00" + note_bytes(st, 1, ch, key) for st, ch, key in deletes)
    body += b"".join(b"\x01" + note_bytes(*n) for n in adds)
    return bytes([0x20, pattern]) + body


def notes_in(m):
    return [struct.unpack("<HHBBBBbb", m[o:o + 10]) for o in range(5, len(m) - 9, 10)]


def playhead(m):
    on, pat, pos8, ticks, samples, notes, song = struct.unpack("<BBIIIIB", m[1:20])
    return dict(on=on, pattern=pat, tick=pos8 / 256, ticks=ticks, samples=samples, notes=notes, song=song)


def clip_bytes(start, length, pattern, track=TRACK, offset=0, flags=0):
    return struct.pack("<IHHBBBB", start, length, offset, track, 0, pattern, flags)


def pl_edit(adds=(), deletes=()):
    """MSG_PL_EDIT: deletes (track, start) first, then adds (start, length, pattern[, track, offset, flags])."""
    body = b"".join(b"\x00" + clip_bytes(st, 1, 0, track=t) for t, st in deletes)
    body += b"".join(b"\x01" + clip_bytes(*c) for c in adds)
    return bytes([0x23, 0]) + body


async def read_playlist(ws):
    """The playlist a new page is sent: (muted tracks, [(start, len, offset, track, kind, pattern, flags)])."""
    clips = []
    while True:
        m = await recv_until(ws, 0x85, 5)
        if m[1] & 1:
            clips = []
        clips += [struct.unpack("<IHHBBBB", m[o:o + 12]) for o in range(4, len(m) - 11, 12)]
        if m[1] & 2:
            return struct.unpack("<H", m[2:4])[0], clips


async def new_page_playlist():
    c = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    got = await read_playlist(c)
    await c.close()
    return got


def mute_msg(mask):
    return bytes([0x24]) + struct.pack("<H", mask)


def song_play(tick):
    return bytes([0x22, 3, 0]) + struct.pack("<I", tick)


async def read_patterns(ws):
    """Every pattern a new page is sent: {pattern: (length, notes)}."""
    pats = {}
    while len(pats) < 16 or not all(done for _, _, done in pats.values()):
        m = await recv_until(ws, 0x84, 5)
        length, flags = struct.unpack("<HB", m[2:5])
        old = pats.get(m[1], (0, [], False))[1] if not flags & 1 else []
        pats[m[1]] = (length, old + notes_in(m), bool(flags & 2))
    return {p: (length, notes) for p, (length, notes, _) in pats.items()}


async def head_now(ws):
    await drain(ws)
    return playhead(await recv_until(ws, 0x92))


def tempo_knob(bpm):
    return (bpm - 20) / 280



class QuietPort:
    """The board's COM port on a Mac or Linux, opened without resetting the board: pyserial drops DTR
    before RTS as it opens, and DTR off with RTS on is the board's reset. Here both go off at once.
    Tried on a Mac on 2026-12-20: the board was not reset, but no byte got through either way
    (cause not found), so on a Mac the checks that need the port only run when --port names it."""
    def __init__(self, name, baud=115200):
        import fcntl, os, termios
        self.os, self.termios = os, termios
        self.fd = os.open(name, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        off = lambda: fcntl.ioctl(self.fd, termios.TIOCMSET, struct.pack("i", 0))
        off()
        attrs = termios.tcgetattr(self.fd)
        attrs[0] = attrs[1] = attrs[3] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL      # no HUPCL, no flow control
        attrs[4] = attrs[5] = getattr(termios, f"B{baud}")
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        off()

    def write(self, data):
        self.os.write(self.fd, bytes(data))

    def flush(self):
        pass

    def read(self, n, timeout=0.2):
        import select
        if not select.select([self.fd], [], [], timeout)[0]:
            return b""
        try:
            return self.os.read(self.fd, n)
        except BlockingIOError:
            return b""

    def reset_input_buffer(self):
        self.termios.tcflush(self.fd, self.termios.TCIFLUSH)

    def close(self):
        self.os.close(self.fd)


def midi_port(windows_default):
    """The board's COM port, open for MIDI bytes (as midi_bridge.py sends them): --port NAME, or
    `windows_default` on Windows. Raises OSError when there is none or it is in use."""
    name = sys.argv[sys.argv.index("--port") + 1] if "--port" in sys.argv else None
    if sys.platform == "win32":
        import serial
        port = serial.Serial()
        port.port, port.baudrate, port.dtr, port.rts, port.timeout = name or windows_default, 115200, False, False, 0.2
        port.open()
        return port
    if not name:
        raise OSError("give the board's port with --port")
    return QuietPort(name)


async def connect():
    ws = await websockets.connect(f"ws://{HOST}:81/", max_queue=None)
    hello = await recv_until(ws, 0x80)
    states = [state_of(await recv_until(ws, 0x81)) for _ in range(CHANNELS)]
    patches = (await recv_until(ws, 0x82))[1:].decode().split("\n")
    return ws, hello, states, [p for p in patches if p]


async def voices_now(ws):
    await drain(ws)
    for _ in range(3):
        m = meter(await recv_until(ws, 0x90))
    return m["voices"]
