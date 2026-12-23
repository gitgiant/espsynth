"""Restarts the panel's board (opening its port does), waits for the synth to start, then listens, playing 24 notes on it over serial MIDI if asked.
    python3 tools/one_board/full/watch.py SECONDS [notes] [stir] [shot] [--port /dev/ttyUSB0]
notes: a new chord of 24 every 4 s (3 on each channel). stir: keys pressed on the panel's menus
all the while. shot: at the end, what is on the panel, to tools/out/panel.pbm."""
import argparse, time, serial
ap = argparse.ArgumentParser()
ap.add_argument("seconds", type=float)
ap.add_argument("what", nargs="*")
ap.add_argument("--port", default="/dev/ttyUSB0")
a = ap.parse_args()
s = serial.Serial()
s.port, s.baudrate, s.timeout, s.dtr, s.rts = a.port, 115200, 0.2, False, False
s.open()
stop = time.time() + 25   # nothing sent before this is heard
while time.time() < stop and b"Free internal memory" not in s.readline(): pass
if "stir" in a.what: s.write(b"\xf9")
end, nxt, step = time.time() + a.seconds, 0, 0
off = b"".join(bytes([0xB0 | c, 123, 0]) for c in range(8))
while time.time() < end:
    if "notes" in a.what and time.time() > nxt:
        nxt = time.time() + 4
        s.write(off + b"".join(bytes([0x90 | i % 8, 36 + (3 * i + 5 * step) % 72, 100]) for i in range(24)))
        step += 1
    line = s.readline().decode(errors="replace").rstrip()
    if line: print(f"{a.seconds - end + time.time():5.1f} {line}", flush=True)
if "notes" in a.what: s.write(off)
if "stir" in a.what: s.write(b"\xf9")
if "shot" in a.what:
    s.write(b"\xfd")
    rows, stop = {}, time.time() + 12
    while len(rows) < 272 and time.time() < stop:
        f = s.readline().decode(errors="replace").split()
        if len(f) == 3 and f[0] == "SHOT" and len(f[2]) == 198: rows[int(f[1])] = bytes.fromhex(f[2])
    with open("tools/out/panel.pbm", "wb") as f:   # in a PBM a set bit is black
        f.write(b"P4\n792 272\n" + b"".join(bytes(255 - b for b in rows.get(y, bytes(99))) for y in range(272)))
    print("shot:", len(rows), "of 272 rows")
