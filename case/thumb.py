#!/usr/bin/env python3
"""The smallest case, not a rectangle (the user, 2026-12-26: "a hand with a thumb"): e-ink lying above the numpad, sticking
out to the left, right edges flush; no speaker, no amp, no knob. A study beside tall.py, which stays the case in use.

    /tmp/cadvenv/bin/python case/thumb.py          # writes case/out/thumb_*

Coordinates as in tall.py: mm, from the FRONT, x right, y up from the lower edge, z into the case. The numpad's pocket, its
lips and its place are tall.py's (printed: "fits great"), only moved. The user's DAC board lies in a nest that is part of the
front (the user, 2026-12-26: "have the DAC be part of the front board, keep in mind there are pins that go up"), in the
crook under the thumb, where the case is deep enough for its pins; jack down, parts to the front. Pins are taken as
standard ones (2.5 of plastic, 6 of pin): straight ones fit bare, plugs only on pins bent flat (PINS, stand_ins()).
The back: hooks into the right wall go in first, then it closes on
snaps (tall.py's strong ones) and three M3 x 8. Nothing needs supports.
"""
import math
import onebox as O
import panel as P
import tall as T
from manifold3d import CrossSection, JoinType, Manifold
from onebox import FACE, K0, K0_HOLES, LIP, NFC, SKIN
from panel import box3
from tall import HEAD, HEAD_SKIN, KY, LOW, PAD_T, PW, SNAP, SOCKET, stepwise

IN, BACK_T = 18.0, 2.0          # the back's inside; its thickness
LEFT, WALL, RIGHT = 3.4, 2.0, 2.4          # by the e-ink: the dial reaches 2.3 past it on the left; the jack's nose is 2.4 long
BAY = (O.CASE_W + 2 * O.CLEAR, O.CASE_H + 2 * O.CLEAR)
STRIP = 17.8                    # from the numpad's pocket to the e-ink: tall.py's, where "the wires fit now"
W, EY0 = LEFT + BAY[0] + RIGHT, KY + STRIP
H = EY0 + BAY[1] + WALL
EC = (LEFT + BAY[0] / 2, EY0 + BAY[1] / 2)
X1 = W - O.WALL                 # the numpad's pocket
X0 = X1 - PW
DX = X0 - T.X0                  # from tall.py's place to here
SIDE = X0 - 2.4                 # the numpad's left wall, outside
WEB = 28.0                      # the round between thumb and hand
POSTS = [(70.6, 125.4), (129.0, 127.8), (W - 6.7, 127.8)]
HOOKS, LOW_Z = (22.0, 96.0), 14.4          # beside the numpad, whose back reaches 14.0 there
SNAPS = [(16.0, H - WALL, -90, SNAP["low"]), (84.0, H - WALL, -90, SNAP["low"]), (150.0, H - WALL, -90, SNAP["low"]),
         (18.0, EY0, 90, SNAP["low"]), (X0, 22.0, 0, LOW_Z), (X0, 80.0, 0, LOW_Z)]       # on a wall's inside, turned, from z
DAC_X, DAC_Y, DAC_Z = 63.6, EY0 - 2.0 - 0.3, 9.8        # the board's right end, its upper edge, its back: the jack 0.2 off the face
DAC_W, DAC_H = 32.0, 17.0
NOSE = 2.4                      # the jack past the board's edge: flush with the wall
PINS = (2.54, 6.0)              # a header's plastic and its pins, assumed
FIT = 0.3
NEST = (DAC_X - DAC_W - FIT - WALL, DAC_Y - DAC_H - NOSE)      # the outline's corner round the board
CROOK = 9.0                     # the rounds beside the nest
POST_TOP = IN - PAD_T - 0.1

def offs(c, d):
    return c.offset(d, JoinType.Round, 2, 128)

def outline():
    o = CrossSection([[(SIDE, 0), (W, 0), (W, H), (0, H), (0, EY0 - WALL), (NEST[0], EY0 - WALL), (NEST[0], NEST[1]), (SIDE, NEST[1])]])
    o = offs(offs(o, -4.0), 4.0)
    return offs(offs(o, CROOK), -CROOK)

def eink(b):
    """tall.py's upright e-ink, turned back."""
    return b.translate([-T.EC[0], -T.EC[1], 0]).rotate([0, 0, -90]).translate([*EC, 0])

def dac():
    """The board with its jack: panel.py's, as T.dac() places it, turned so that the jack points down."""
    b = T.dac(O.dac_board(T._DAC)).rotate([0, 0, 180])
    q = b.bounding_box()
    return b.translate([DAC_X - q[3], DAC_Y - q[4], DAC_Z - q[5]])

def jack():
    """x and z of the jack's middle."""
    q = (dac() ^ box3(0, W, 0, DAC_Y - DAC_H - 0.3, 0, 40)).bounding_box()
    return (q[0] + q[3]) / 2, (q[2] + q[5]) / 2

def pins():
    """The nine along the upper edge and the six at the left end, upright; and plugs on them when bent flat: the six over the
    board, the nine up behind the e-ink."""
    (h, up), z, a, e = PINS, DAC_Z + 0.01, 1.27, Manifold()
    nine = [(DAC_X - 3.4 - 2.54 * k, DAC_Y - 1.5) for k in range(9)]
    six = [(DAC_X - DAC_W + 1.6, DAC_Y - 2.15 - 2.54 * k) for k in range(6)]
    out = {"pins": e, "plugs": e}
    for x, y in nine + six:
        out["pins"] += box3(x - a, x + a, y - a, y + a, z, z + h) + box3(x - 0.32, x + 0.32, y - 0.32, y + 0.32, z, z + h + up)
    for x, y in nine:
        out["plugs"] += box3(x - a, x + a, y + 1.0, y + 15.5, z + h + 0.1, z + h + 2.7)
    for x, y in six:
        out["plugs"] += box3(x + 1.0, x + 15.5, y - a, y + a, z + h + 0.1, z + h + 2.7)
    return out

def snap_nub(low, grow=0.0, nub=SNAP["nub"]):
    n, z, h = nub + grow, low + 1.6, SNAP["half"] - 1.0 + grow
    return Manifold.hull_points([(0.2 + dx, y, z + dz) for y in (-h, h)
                                 for dx, dz in ((0.1, -1.1 - grow), (0.1, 1.1 + grow), (-n - 0.2, -0.2), (-n - 0.2, 0.2))])

def snap(low):
    (wide, deep), h, x = SNAP["brace"], SNAP["half"], 0.2 + SNAP["t"]
    b = box3(0.2, x, -h, h, low, IN + 0.1) + snap_nub(low)
    for a in (-h, h - wide):
        b += Manifold.hull_points([(xx, y, z) for y in (a, a + wide) for xx, z in
                                   ((x - 0.1, low + 0.6), (x - 0.1, IN + 0.1), (x + deep, IN + 0.1))])
    return b

def hook_nubs(grow=0.0):
    n, z, out = 1.0 + grow, LOW_Z + 1.5, Manifold()
    for y in HOOKS:
        out += Manifold.hull_points([(X1 - 0.3 + dx, yy, z + dz) for yy in (y - 5 - grow, y + 5 + grow)
                                     for dx, dz in ((0, -1.3 - grow), (0, 1.3 + grow), (n + 0.3, -0.2), (n + 0.3, 0.2))])
    return out

def front():
    o, cx = outline(), X0 + PW / 2
    x0, x1, y1 = LEFT, LEFT + BAY[0], EY0 + BAY[1]
    b = o.extrude(FACE) + (o - offs(o, -WALL)).extrude(IN)
    b += box3(WALL - 0.5, LEFT, EY0 - 0.5, H - 1.0, 0.1, IN) + box3(x1, W - 1.0, KY, H - 1.0, 0.1, IN)
    ww, wh = T.WINDOW
    wx = EC[0] - P.EINK_CLIP["win_x"]
    b -= box3(wx - ww / 2, wx + ww / 2, EC[1] - wh / 2, EC[1] + wh / 2, -1, FACE + 1)
    b += (box3(SIDE + 0.1, W - 0.1, 0.1, KY + 1.6, 0.1, IN) ^ o.extrude(IN))            # the pocket's walls
    g, (t, rz) = P.EP["header_gap"] / 2, O.RAIL
    b += box3(WALL, EC[0] - g, EY0 - t, EY0, 0.1, rz) + box3(EC[0] + g, W - 1.0, EY0 - t, EY0, 0.1, rz)
    b -= box3(x0, x1, EY0, y1, SKIN, IN + 1)
    b -= box3(x0 - 2.5, x0 + 1, EC[1] - T.DIAL[0], EC[1] + T.DIAL[0], SKIN + 2.3, IN + 1)
    b -= box3(x0 - 1.0, x0 + 1, EC[1] - T.DIAL[1], EC[1] + T.DIAL[1], SKIN + 2.7, IN + 1)
    for x, z, (hw, hh), r in ((O.USB_X, O.USB_Z, O.USB_HOLE, 2.0), (O.SD_X, O.SD_Z, O.SD_HOLE, 1.5), (O.BAT_X, O.BAT_Z, O.BAT_HOLE, 1.0)):
        b -= P.rect(hw, hh, x, 0, r).extrude(6.0).rotate([-90, 0, 0]).translate([EC[0], y1 - 0.5, z])
    for x, y in POSTS:
        top, d = IN - PAD_T, P.INSERT_DEEP
        b += Manifold.cylinder(top - FACE + 0.1, T.POST_R, T.POST_R, 48).translate([x, y, FACE - 0.1]) ^ o.extrude(IN)
        b -= Manifold.cylinder(d + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, top - d])
        b -= T.pad(x, y, O.PAD_FIT).translate([0, 0, top])
    b -= box3(X0, X1, LOW, KY - LIP["top"], -1, FACE + 0.1) + box3(X0, X1, LOW, KY, LIP["t"], IN + 1)
    for dx, wide in K0_HOLES:
        b -= box3(cx + dx - wide / 2, cx + dx + wide / 2, KY, KY + 2.1, FACE, IN + 1)
    lips = T.back_lips().translate([DX, 0, 0]) ^ box3(X0 - 1, X1 + 1, 0, KY + 1, 0, IN)
    for y in HOOKS:
        lips -= box3(X1 - 3.5, X1, y - 5.6, y + 5.6, LOW_Z - 0.3, IN + 1)
    for x, y, a, low in SNAPS:
        if a == 0:
            lips -= box3(X0, X0 + 3.6, y - 6.6, y + 6.6, low - 0.3, IN + 1)
    b += lips
    b -= box3(DAC_X - DAC_W - 0.2, DAC_X, DAC_Y - DAC_H - 0.1, DAC_Y, FACE, IN + 1)
    b += nest()
    jx, jz = jack()
    b -= box3(jx - 2.8, jx + 2.8, NEST[1] - 1, DAC_Y - DAC_H, jz, IN + 1)
    b -= Manifold.cylinder(NOSE + 1.4, 2.8, 2.8, 48).rotate([-90, 0, 0]).translate([jx, NEST[1] - 1, jz])
    for x, y, a, low in SNAPS:
        b -= snap_nub(low, 0.2, SOCKET).rotate([0, 0, a]).translate([x, y, 0])
    return b - hook_nubs(0.25)

def nest():
    """Holds the DAC board: its upper edge goes under two fixed lips, then its jack drops into the slot and its right end
    under a springy one. The closed back keeps it down for good (dac_keeper)."""
    x0, x1, y0, y1, z0, f = DAC_X - DAC_W, DAC_X, DAC_Y - DAC_H, DAC_Y, DAC_Z - 1.6, FACE - 0.1
    b = box3(NEST[0] + 1, x1 + 0.5, EY0 - 2.0, EY0, f, DAC_Z + 1.4)                        # takes the push of a plug
    for d0, d1 in ((0.0, 1.8), (25.3, 28.1)):       # over spots without joints (panel.py's key had them too); sloped below, to print in the air
        b += Manifold.hull_points([(x, y, z) for x in (x1 - d1, x1 - d0) for y, z in
                                   ((y1 + 0.4, DAC_Z - 0.25), (y1 - 0.8, DAC_Z + 0.95), (y1 - 0.8, DAC_Z + 1.2), (y1 + 0.4, DAC_Z + 1.4))])
    for d0, d1, g0, g1 in ((0, 1.9, 13.2, 17), (0, 1.9, 4, 8.5), (25.3, 28.1, 14.8, 17), (26.3, 28.5, 0, 1.3)):     # bare spots, as printed
        b += box3(x1 - d1, x1 - d0, y0 + g0, y0 + g1, f, z0)
    b += box3(x1 - 30.0, x1 - 26.0, NEST[1] + 1, y0 - 0.2, f, DAC_Z) + box3(x1 - 14.0, x1 - 10.0, NEST[1] + 1, y0 - 0.2, f, DAC_Z)
    c = [(x1 + FIT, f), (x1 + FIT + 1.1, f), (x1 + FIT + 1.1, DAC_Z + 1.8), (x1 + FIT, DAC_Z + 1.8), (x1 - 0.45, DAC_Z + 0.9),
         (x1 - 0.45, DAC_Z + 0.6), (x1 + FIT, DAC_Z - 0.15)]
    return b + CrossSection([c]).extrude(4.5).rotate([90, 0, 0]).translate([0, y0 + 5.0, 0])

def dac_keeper():
    """On the back: (what closes the jack's slot and rests on the board, the recess for its pins' tips)."""
    x0, x1, y0, y1 = DAC_X - DAC_W, DAC_X, DAC_Y - DAC_H, DAC_Y
    jx, jz = jack()
    b = box3(jx - 2.5, jx + 2.5, NEST[1], NEST[1] + NOSE - 0.3, jz + 2.8, IN + 0.1)
    b += box3(x1 - 14.0, x1 - 10.0, y0 - 0.1, y0 + 1.2, DAC_Z + 0.15, IN + 0.1)
    return b, box3(x0 + 0.3, x1 - 1.0, y1 - 2.4, y1 - 0.5, IN - 0.01, IN + 0.8) + box3(x0 + 0.6, x0 + 2.6, y0 + 1.2, y1 - 0.5, IN - 0.01, IN + 0.8)

def back(skin=HEAD_SKIN):
    z1 = IN + BACK_T
    ribs, room = dac_keeper()
    solid, cut = [outline().extrude(BACK_T).translate([0, 0, IN]), ribs], [room]
    top = SKIN + O.EINK_T + 1.0                     # 1 of foam between pillar and e-ink
    for x in (EC[0] - 70.0, 142.0):
        for s in (-1, 1):
            solid.append(Manifold.cylinder(IN - top + 0.1, 4.0, 5.0, 32).translate([x, EC[1] + s * 17.0, top]))
    for s, tall_ in ((-1, 2.4), (1, 4.0)):           # stiffen it behind the e-ink; the lower one leaves room for the wires
        solid.append(box3(EC[0] - 70.0, 142.0, EC[1] + s * 17.0 - 0.8, EC[1] + s * 17.0 + 0.8, IN - tall_, IN + 0.1))
    cut.append(Manifold.cylinder(NFC[3] + 1.0, NFC[2] / 2, NFC[2] / 2, 96).translate([80.0, EC[1], IN - 1.0]))
    for y in HOOKS:
        solid.append(box3(X1 - 2.5, X1 - 0.3, y - 5.0, y + 5.0, LOW_Z, IN + 0.1))
    solid.append(hook_nubs())
    for x, y, a, low in SNAPS:
        solid.append(snap(low).rotate([0, 0, a]).translate([x, y, 0]))
    for x, y in POSTS:
        solid.append(T.pad(x, y).translate([0, 0, IN - PAD_T]))
        cut.append(Manifold.cylinder(12 - HEAD[1] - skin, O.POST["screw"] / 2, O.POST["screw"] / 2, 32).translate([x, y, z1 - 12]))
        cut.append(Manifold.cylinder(HEAD[1] + 0.1, HEAD[0] / 2, HEAD[0] / 2, 48).translate([x, y, z1 - HEAD[1]]))
    return stepwise(solid, cut)

def stand_ins():
    s = T.stand_ins()
    out = {n: eink(s[n]) for n in ("e-ink", "dial", "USB-C plug", "SD card", "battery plug", "header plugs")}
    out["numpad"] = s["numpad"].translate([DX, 0, 0])
    out["DAC board"] = dac()
    out.update({"DAC " + n: q for n, q in pins().items()})
    return out

def check(f, b):
    bad, s = [], stand_ins()
    ways = {"e-ink from the back": box3(LEFT, LEFT + BAY[0], EY0, EY0 + BAY[1], SKIN + 0.01, IN + 1),
            "dial from the back": box3(LEFT - 2.2, LEFT, EC[1] - 6.7, EC[1] + 6.7, SKIN + 2.5, IN + 1)}
    for n, v in ways.items():
        if (v ^ f).volume() > 0.3:
            bad.append(f"{n}: {(v ^ f).volume():.1f} at " + " ".join(f"{k:.1f}" for k in (v ^ f).bounding_box()))
    s.update({"front": f, "back": back(0.0)})
    for x, y in POSTS:
        s[f"screw {x:.0f}"] = (Manifold.cylinder(8.0, 1.5, 1.5, 32).translate([x, y, IN + BACK_T - HEAD[1] - 8.0])
                               + Manifold.cylinder(3.0, 2.75, 2.75, 32).translate([x, y, IN + BACK_T - HEAD[1]]))
    n = list(s)
    for i, a in enumerate(n):
        for c in n[i + 1:]:
            if a.startswith("DAC") and c.startswith("DAC"):
                continue
            v = s[a] ^ s[c]
            if v.volume() > 0.3:
                bad.append(f"{a} / {c}: {v.volume():.1f} at " + " ".join(f"{k:.1f}" for k in v.bounding_box()))
    for a, v, dy, dz in T.drop_in((f + b).translate([-DX, 0, 0])):
        if v > 0.3:
            bad.append(f"numpad tilted {a}: {v}")
    return bad

def main():
    f, b = front(), back()
    for n, q in (("front", f), ("back", b)):
        cut = sum(q.slice(0.05 + k * 0.1).area() for k in range(200)) * 0.1
        if abs(cut - q.volume()) > 0.004 * cut:
            print(f"  ! {n}: volume {q.volume():.0f}, by slices {cut:.0f}")
    for line in check(f, b):
        print("  !", line)
    d = dac()
    print(f"  {W:.1f} x {H:.1f} x {IN + BACK_T:.0f}, pieces:", *(len(q.decompose()) for q in (f, b)), " DAC to e-ink, front:",
          round(d.min_gap(stand_ins()["e-ink"], 9), 2), round(d.min_gap(f, 9), 2), " jack x, z:", *(round(k, 1) for k in jack()))
    printed = dict(front=O.front_down(f), back=O.back_down(b))
    for n, q in printed.items():
        P.save(q, "thumb_" + {"front": "front_v3", "back": "back_v3"}[n])
    def at(q, x):
        a = q.bounding_box()
        return q.translate([x - (a[0] + a[3]) / 2, 128 - (a[1] + a[4]) / 2, -a[2]])
    P.save_3mf([("front", at(printed["front"], 128), 0, 0)], "thumb_front_v3", support=False)
    P.save_3mf([("back", at(printed["back"], 128), 0, 0)], "thumb_back_v3", support=False)
    return f, b, printed

if __name__ == "__main__":
    main()
