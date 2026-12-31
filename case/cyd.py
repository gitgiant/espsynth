#!/usr/bin/env python3
"""The CYD synth's case with a headphone jack and no speaker (giant's pick, 2026-12-31), as slim as the parts allow.

    /tmp/cadvenv/bin/python case/cyd.py          # writes case/out/cyd_*

mm, from the FRONT, x right, y up from the lower edge, z into the case. The CYD on top (USB end right, SD edge down), the
Adafruit TLV320DAC3100 below it on the left with its jack in the left wall, the S3 along the lower edge with its USB-C in the
left wall, two knobs on the right. The S3's parts face the front; its angled pins lie on its back and point up, so their
plugs run behind the sound board. The sound board has no pins: its wires are soldered on, or the case gets thicker.
CYD sizes: ref/cyd_2432s028.md. The S3's room is that of the holder the user printed for it. Sound board: Adafruit's board
file. None of the three was measured here.
The back lies inside the front's walls: two tabs at the lower edge go in first, then three M3 x 8. The upper two pass through
the CYD's own holes. Nothing needs supports.
"""
import onebox as O
import panel as P
import tall as T
from manifold3d import CrossSection, JoinType, Manifold
from panel import box3, rect
from tall import HEAD, HEAD_SKIN, stepwise

FACE, WALL, IN, BACK_T, GAP = 2.0, 2.0, 15.0, 2.0, 0.3
D = IN + BACK_T
S3 = dict(at=(2.3, 2.3), size=(63.4, 28.2), pcb=1.6, parts=3.3, plug=2.6, usb=(-5.95, 5.95))
SB = dict(at=(2.1, 31.9), size=(31.75, 25.4), pcb=1.6, parts=5.5, nose=1.95, jack=8.57, holes=((2.54, 22.86), (29.21, 2.54), (2.54, 2.54)))
CYD = dict(at=(2.6, 63.4), size=(86.0, 50.0), pcb=1.6, glass=4.0, back=5.6, hole=4.0, lit=(40.8, 25.25), window=(57.6, 43.2))
W, H = 97.0, CYD["at"][1] + CYD["size"][1] + 0.3 + WALL
S3_Z = IN - 0.3 - S3["plug"] - S3["pcb"]          # its board's front side
SB_Z = FACE + 0.3 + SB["parts"]
CYD_Z = FACE + 0.1 + CYD["glass"]
JACK = (SB["at"][1] + SB["jack"], SB_Z - 2.5)      # y, z of the jack's middle
S3_Y = S3["at"][1] + S3["size"][1] / 2
# x, y, where the pins point, in degrees from down. The upper one's are 10 off sideways, so that a cap (18 teeth, 20 degrees
# apart) can go on with its line right; the marks have their gap at the bottom for both.
KNOBS = [(82.0, 47.0, -100.0), (82.0, 15.5, 180.0)]
MARKS = dict(n=11, turn=300.0, r=(10.5, 12.0, 13.0), wide=0.9, deep=0.6)
CORNERS = [(CYD["at"][0] + x, CYD["at"][1] + y) for x in (4.0, 82.0) for y in (4.0, 46.0)]
UP = [CORNERS[1], CORNERS[3]]                       # the two with screws
LOW, PAD = (91.6, 5.4), 2.5                        # the lower screw; the back's thicker spot under its head
SCREW = 8.0
UP_SEAT, LOW_SEAT = 11.0, D - HEAD[1]               # under the heads
INSERT3 = 3.7                                       # hole for an M3 x 3 insert, in the CYD's posts
BUTTONS = 2.8                                       # free of BOOT and RST, beside the upper left hole's middle: they start 3.4 to 4.3 off (photo, another's calipers)
TABS = (12.0, 44.0)
ROUND = 5.0

def outline(d=0.0):
    return rect(W - 2 * d, H - 2 * d, W / 2, H / 2, max(ROUND - d, 0.4))

def cyl(x, y, r, z0, z1, n=48):
    return Manifold.cylinder(z1 - z0, r, r, n).translate([x, y, z0])

def marks():
    m, out = MARKS, Manifold()
    for i in range(m["n"]):
        far = m["r"][2 if i % (m["n"] // 2) == 0 else 1]
        out += box3(-m["wide"] / 2, m["wide"] / 2, m["r"][0], far, -0.1, m["deep"]).rotate([0, 0, m["turn"] * (0.5 - i / (m["n"] - 1))])
    return out

def tab(x, grow=0.0):
    """In the lower wall: slanted at the back, so that it prints without support."""
    g, y = grow, WALL
    pts = [(y + 1.0, IN - g), (y - 1.0 - g, IN - g), (y - 1.0 - g, IN + 0.6), (y + 0.1, IN + 1.7 + g), (y + 1.0, IN + 1.7 + g)]
    return Manifold.hull_points([(xx, *q) for xx in (x - 6 - g, x + 6 + g) for q in pts])

def front():
    c, s, b = CYD, S3, SB
    f = Manifold.hull_points([(*p, z) for d, z in ((0.9, 0.0), (0.0, 0.9)) for poly in outline(d).to_polygons() for p in poly])
    f += outline().extrude(D - 0.8).translate([0, 0, 0.8])
    f -= outline(WALL).extrude(D).translate([0, 0, FACE])
    # the CYD: window, posts under its corners, ribs at its edges
    x0, y0 = c["at"]
    wx, wy, (ww, wh) = x0 + c["lit"][0], y0 + c["lit"][1], c["window"]
    f -= Manifold.hull_points([(wx + i * (ww / 2 + e), wy + j * (wh / 2 + e), z) for e, z in ((1.3, -0.1), (0.0, 1.2)) for i in (-1, 1) for j in (-1, 1)])
    f -= box3(wx - ww / 2, wx + ww / 2, wy - wh / 2, wy + wh / 2, -1, FACE + 1)
    for x, y in CORNERS:
        f += cyl(x, y, 3.6, FACE - 0.1, CYD_Z)
    top, x1 = CYD_Z + c["pcb"], x0 + c["size"][0]
    for y in (y0 + 0.5, y0 + 44.5):                                       # right end; the left end is at the wall
        f += box3(x1 + 0.3, x1 + 1.7, y, y + 5.0, FACE - 0.1, top)
    for x in (x0 + 4.0, x1 - 9.0):
        f += box3(x, x + 5.0, y0 - 1.7, y0 - 0.3, FACE - 0.1, top)
    f += box3(WALL - 0.5, x0 - 0.3, y0 + 5, y0 + 45, FACE - 0.1, top)
    for x, y in UP:
        f -= cyl(x, y, P.INSERT[0] / 2, CYD_Z - INSERT3, CYD_Z + 1, 32)
    # the S3: posts under its corners, a stop at its far end and above it
    (x0, y0), (sx, sy) = s["at"], s["size"]
    f -= box3(x0 - 0.1, x0 + 3, y0 - 0.1, y0 + 3, FACE, D + 1)             # its corner in the case's round corner
    for x in (x0 - 0.8, x0 + sx - 3.2):
        for y in (y0 - 0.8, y0 + sy - 3.0):
            f += box3(x, x + 4.0, y, y + 3.8, FACE - 0.1, S3_Z)
    rim = S3_Z + s["pcb"]
    f += box3(x0 + sx, x0 + sx + 1.6, y0 - 0.8, y0 + 6.0, FACE - 0.1, rim) + box3(x0 + sx, x0 + sx + 1.6, y0 + sy - 6.0, y0 + sy + 1.2, FACE - 0.1, rim)
    f += box3(x0 + sx - 3.2, x0 + sx + 1.6, y0 + sy, y0 + sy + 1.2, FACE - 0.1, rim) + box3(x0 - 0.8, x0 + 3.2, y0 + sy, y0 + sy + 1.2, FACE - 0.1, rim)
    z = S3_Z - 1.6
    pit = [(x, S3_Y + i * (11.8 + e), z + j * (3.3 + e)) for x, e in ((1.2, 0.0), (-0.1, 1.3)) for i in (-1, 1) for j in (-1, 1)]
    f -= Manifold.hull_points(pit)                  # for the plugs' bodies; slanted, so its roof prints
    for d in s["usb"]:
        f -= rect(9.8, 4.0, S3_Y + d, 0, 1.5).extrude(6).rotate([90, 0, 90]).translate([-3, 0, z])
    # the sound board: posts with pegs, a springy hook at its right end, the jack's hole
    (x0, y0), (sx, sy) = b["at"], b["size"]
    for i, (dx, dy) in enumerate(b["holes"]):
        x, y = x0 + dx, y0 + dy
        f += cyl(x, y, 2.3, FACE - 0.1, SB_Z)
        if i < 2:
            f += cyl(x, y, 1.0, SB_Z - 0.1, SB_Z + 0.5) + Manifold.cylinder(0.7, 1.0, 0.6, 48).translate([x, y, SB_Z + 0.5])
    x, zt = x0 + sx + 0.2, SB_Z + b["pcb"]
    hook = CrossSection([[(x, FACE - 0.1), (x + 1.3, FACE - 0.1), (x + 1.3, zt + 1.4), (x + 0.3, zt + 1.4), (x - 0.7, zt + 0.5), (x - 0.7, zt + 0.25), (x, zt - 0.45)]])
    f += hook.extrude(7.0).rotate([90, 0, 0]).translate([0, y0 + 16.0, 0])
    f -= cyl(0, 0, 3.0, -1, WALL + 0.05).rotate([0, 90, 0]).translate([0, *JACK])
    # knobs
    along, across = P.TAB_SLOT
    for x, y, a in KNOBS:
        q = cyl(0, 0, P.POT_HOLE / 2, -0.5, FACE + 0.5, 64)
        for k in (-1, 1):
            q += box3(k * P.TAB_R - along / 2, k * P.TAB_R + along / 2, -across / 2, across / 2, FACE - 1.5, FACE + 0.5)
        f -= (q.rotate([0, 0, a]) + marks()).translate([x, y, 0])
    # the lower screw's post, and the tabs' grooves
    x, y = LOW
    f += box3(x - 3.1, W - 1, 1, y + 3.1, FACE - 0.1, IN - PAD - 0.05) ^ outline().extrude(D)
    f -= cyl(x, y, P.INSERT[0] / 2, IN - PAD - 7.0, IN + 1, 32)
    for x in TABS:
        f -= tab(x, 0.2)
    return f

def back(skin=HEAD_SKIN):
    solid, cut = [outline(WALL + GAP).extrude(BACK_T).translate([0, 0, IN])], []
    room = outline(WALL + GAP).extrude(D)
    solid += [tab(x) for x in TABS]
    zc = CYD_Z + CYD["pcb"] + 0.1
    for i, (x, y) in enumerate(CORNERS):
        if (x, y) in UP:
            q = cyl(x, y, 3.0, zc, IN + 0.1) + cyl(x, y, 4.3, UP_SEAT - 1.6, IN + 0.1)
            if x < W / 2:
                q -= box3(x + BUTTONS, x + 9, y - 9, y + 9, 0, IN - 1.5)
            cut += [cyl(x, y, O.POST["screw"] / 2, zc - 1, UP_SEAT - skin, 32), cyl(x, y, HEAD[0] / 2, UP_SEAT, D + 1)]
        else:
            q = cyl(x, y, 3.0, zc, IN + 0.1)
        solid.append(q ^ room)
    cut += [cyl(*LOW, O.POST["screw"] / 2, IN - PAD - 1, LOW_SEAT - skin, 32), cyl(*LOW, HEAD[0] / 2, LOW_SEAT, D + 1)]
    solid.append(cyl(*LOW, 4.2, IN - PAD, IN + 0.1) ^ room)
    (x0, y0), (sx, sy), z = S3["at"], S3["size"], S3_Z + S3["pcb"] + 0.1
    for x in (x0 + 0.6, x0 + sx - 3.0):
        for y in (y0 + 0.6, y0 + sy - 3.0):
            solid.append(box3(x, x + 2.4, y, y + 2.4, z, IN + 0.1))
    x, y = (SB["at"][k] + SB["holes"][0][k] for k in (0, 1))
    solid.append(box3(x - 1.6, x + 1.6, y - 2.0, y + 2.0, SB_Z + SB["pcb"] + 0.15, IN + 0.1) - cyl(x, y, 1.4, 0, SB_Z + SB["pcb"] + 1.4))
    return stepwise(solid, cut)

def stand_ins():
    c, s, b, out = CYD, S3, SB, {}
    (x, y), (sx, sy) = c["at"], c["size"]
    z = CYD_Z + c["pcb"]
    q = rect(sx, sy, x + sx / 2, y + sy / 2, 4.0).extrude(c["pcb"]).translate([0, 0, CYD_Z])
    q += box3(x + 9, x + 78, y, y + sy, FACE + 0.1, CYD_Z)
    q += box3(x + 8.7, x + sx - 8.7, y + 0.1, y + sy, z, z + c["back"])            # parts behind, clear of the corners
    q += box3(x, x + sx, y + 9, y + 41, z, z + c["back"]) + box3(x + 4 + BUTTONS + 0.2, x + 14, y + 41, y + sy - 1, z, z + 4)
    q -= sum((cyl(*p, 1.6, 0, 20) for p in CORNERS), Manifold())
    out["CYD"] = q
    out["plug P1"] = box3(x + sx, x + sx + 6, y + 30, y + 42, z, z + 4)
    out["plug CN1"] = box3(x + 23, x + 36, y - 5.8, y, z, z + 4)
    (x, y), (sx, sy) = s["at"], s["size"]
    z = S3_Z + s["pcb"]
    out["S3"] = (box3(x + 0.05, x + sx - 0.05, y + 0.05, y + sy - 0.05, S3_Z + 0.01, z) + box3(x + 4.2, x + sx - 3.4, y + 0.1, y + sy - 0.1, S3_Z - 1.0, z)
                 + box3(x + 5, x + sx - 0.1, y + 5, y + 23.2, S3_Z - s["parts"], z) + sum((box3(x - 1.0, x + 6.5, S3_Y + d - 4.5, S3_Y + d + 4.5, S3_Z - 3.2, S3_Z + 0.1) for d in s["usb"]), Manifold()))
    out["S3 pins and plugs"] = box3(x + 3.6, x + sx - 3.6, y + 0.2, y + 2.8, z, z + 2.55) + box3(x + 3.6, x + sx - 3.6, y + sy - 2.8, y + sy + 16.5, z, z + 2.55)
    (x, y), (sx, sy) = b["at"], b["size"]
    q = box3(x, x + sx, y, y + sy, SB_Z, SB_Z + b["pcb"])
    q -= sum((cyl(x + a, y + e, 1.25, 0, 20) for a, e in b["holes"]), Manifold())
    q += box3(x, x + 14, y + 5.3, y + 11.8, SB_Z - 5.0, SB_Z) + cyl(0, 0, 2.5, -b["nose"], 0.1).rotate([0, 90, 0]).translate([x, *JACK])
    q += box3(x + 5.5, x + 26, y + 5.0, y + 20.0, SB_Z - 3.5, SB_Z)
    out["sound board"] = q
    out["its solder"] = box3(x + 5, x + 27.0, y + 1, y + 4, SB_Z + 1.6, SB_Z + 3.4) + box3(x + 7, x + sx - 1, y + 21.4, y + 24.4, SB_Z + 1.6, SB_Z + 3.4) + box3(x + 4.5, x + 14, y + 5, y + 12, SB_Z + 1.6, SB_Z + 3.2)
    pot = cyl(0, 0, P.POT_BODY / 2, 0, 10) + box3(-7, 7, -21, -7, 6, 8)
    for i, (x, y, a) in enumerate(KNOBS):
        out[f"pot {i + 1}"] = pot.rotate([0, 0, a]).translate([x, y, FACE + 0.01])
    return out

def screws():
    out = {}
    for n, (x, y), z in (("up left", UP[0], UP_SEAT), ("up right", UP[1], UP_SEAT), ("low", LOW, LOW_SEAT)):
        out["screw " + n] = cyl(x, y, 1.5, z - SCREW, z) + cyl(x, y, 2.75, z, z + 3.0)
    return out

def paths(f):
    """Ways in, step by step: the sound board (nose first, tilted) into the front; the back (tabs first) onto all of it."""
    s, bad = stand_ins(), []
    y, z = JACK
    for a in range(0, 25, 2):                       # degrees; the board moves right while it is tilted
        t = a / 24
        q = s["sound board"].translate([-SB["at"][0], -y, -z]).rotate([0, -a, 0]).translate([SB["at"][0] + 1.75 * t ** 0.8, y, z])
        v = (q ^ f)
        if v.volume() > 0.6 and a not in (2, 4):    # there the hook bends
            bad.append(f"sound board at {a} degrees: {v.volume():.1f} at " + " ".join(f"{k:.1f}" for k in v.bounding_box()))
    whole = f + sum((s[n] for n in s), Manifold())
    b = back(0.0)
    for a in (0.5, 1, 2, 4, 6, 9, 12, 16, 20):
        q = b.translate([0, -WALL, -IN]).rotate([a, 0, 0]).translate([0, WALL + 0.04 * a, IN + 0.02 * a])
        v = q ^ whole
        if v.volume() > 0.6:
            bad.append(f"back at {a} degrees: {v.volume():.1f} at " + " ".join(f"{k:.1f}" for k in v.bounding_box()))
    return bad

def check(f, b):
    s, bad = {**stand_ins(), **screws(), "front": f, "back": b}, []
    n = list(s)
    for i, a in enumerate(n):
        for c in n[i + 1:]:
            v = s[a] ^ s[c]
            if v.volume() > 0.3:
                bad.append(f"{a} / {c}: {v.volume():.1f} at " + " ".join(f"{k:.1f}" for k in v.bounding_box()))
    return bad + paths(f)

def test_slice(f):
    """The CYD's end of the front, as deep as its board: window, screw posts, edges."""
    return f ^ box3(-1, W + 1, CYD["at"][1] - 2.5, H + 1, -1, CYD_Z + CYD["pcb"])

def main():
    f, b = front(), back()
    for line in check(f, back(0.0)):
        print("  !", line)
    print(f"  {W:.1f} x {H:.1f} x {D:.1f}, pieces:", *(len(q.decompose()) for q in (f, b)))
    s = stand_ins()
    n = [k for k in s if k != "CYD"]
    for a, c in (("sound board", "CYD"), ("sound board", "S3"), ("its solder", "S3 pins and plugs"), ("S3 pins and plugs", "CYD"), ("pot 1", "CYD"), ("pot 1", "pot 2"), ("pot 2", "S3")):
        print(f"    {a} to {c}: {s[a].min_gap(s[c], 20):.1f}")
    out = {"front": O.front_down(f), "back": O.back_down(b), "test": O.front_down(test_slice(f))}
    for k, q in out.items():
        a = q.bounding_box()
        q = q.translate([128 - (a[0] + a[3]) / 2, 128 - (a[1] + a[4]) / 2, -a[2]])
        P.save(q, f"cyd_{k}")
        P.save_3mf([(k, q, 0, 0)], f"cyd_{k}", support=False, brim={"back": 8})
    return f, b

if __name__ == "__main__":
    main()
