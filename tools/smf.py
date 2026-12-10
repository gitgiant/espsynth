"""A small Standard MIDI File reader, written apart from the page's (web/midifile.js) to check it:
notes with their times in beats, and the tempo changes."""
import struct


def read(data):
    """-> (division, [(beat, track, channel, key, velocity, length in beats)], [(tick, microseconds a beat)])."""
    assert data[:4] == b"MThd"
    hl = struct.unpack(">I", data[4:8])[0]
    fmt, ntrks, div = struct.unpack(">HHH", data[8:14])
    at = 8 + hl
    events, tempos = [], []                     # (tick, track, kind, ...)
    tr = 0
    while at + 8 <= len(data) and tr < ntrks:
        cid, ln = data[at:at + 4], struct.unpack(">I", data[at + 4:at + 8])[0]
        at += 8
        end = at + ln
        if cid != b"MTrk":
            at = end
            continue
        t, status = 0, 0
        while at < end:
            v = 0
            while True:
                c = data[at]; at += 1; v = v * 128 + (c & 127)
                if not c & 128:
                    break
            t += v
            s = data[at]
            if s & 128:
                at += 1
            else:
                s = status
            if s == 0xFF:
                typ = data[at]; at += 1
                n = 0
                while True:
                    c = data[at]; at += 1; n = n * 128 + (c & 127)
                    if not c & 128:
                        break
                if typ == 0x51:
                    tempos.append((t, data[at] << 16 | data[at + 1] << 8 | data[at + 2]))
                at += n
                continue
            if s in (0xF0, 0xF7):
                n = 0
                while True:
                    c = data[at]; at += 1; n = n * 128 + (c & 127)
                    if not c & 128:
                        break
                at += n
                continue
            status = s
            k = s >> 4
            d = data[at:at + (1 if k in (0xC, 0xD) else 2)]
            at += len(d)
            if k == 9 and d[1]:
                events.append((t, tr, s & 15, d[0], d[1], True))
            elif k in (8, 9):
                events.append((t, tr, s & 15, d[0], 0, False))
        at = end
        tr += 1
    tempos.sort()
    opened, notes = {}, []
    for t, tr, ch, key, vel, on in sorted(events, key=lambda e: (e[0], e[5])):
        k = (tr, ch, key)
        if on:
            opened.setdefault(k, []).append((t, vel))
        elif opened.get(k):
            t0, v = opened[k].pop(0)
            notes.append((t0 / div, tr, ch, key, v, (t - t0) / div))
    return div, sorted(notes), tempos
