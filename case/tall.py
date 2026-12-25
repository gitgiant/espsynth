#!/usr/bin/env python3
"""The slim case with the e-ink upright (the user's pick, 2026-12-25): e-ink left, numpad right, no knobs.

    /tmp/cadvenv/bin/python case/tall.py          # writes case/out/tall_*

Built from slim.py's and onebox.py's parts; coordinates as there: mm, from the FRONT, x right, y up from the lower edge,
z into the case. The e-ink is turned a quarter to the left: its ports come out of the left side, its dial end is at the
bottom, its 2x10 header faces the numpad. Speaker, DAC (jack out of the top) and amp share the strip above the numpad.

The numpad slides in from below and ends at the case's lower edge (the user's pick, over M1 to M5 beside the screen).
Lips on both faces hold it, and clips at the pocket's lower end (CLIP, REAR), so there is no end cap. The back: rigid hooks into the right wall go in first, snaps hold the left edge (no room for screws there),
five M3 x 8 the rest. Nothing needs supports.
"""
import onebox as O
import panel as P
import slim as S
from manifold3d import Manifold
from onebox import FACE, K0, K0_HOLES, LIP, NFC, SKIN, WALL, k0_under
from panel import PARTS, box3, rect
from slim import BACK_IN, BACK_T, HEAD, KT, PAD_T, POST_R, PW, REACH, poly_x, poly_y

W, H = 174.0, 177.0
LEFT = 2.0                       # the left wall, by the ports: they sit 2.5 behind the outside
KY = 118.1                       # the numpad's opening ends here: its lower edge is 2 from the case's (the user, 2026-12-25)
UP = KY - PARTS["k0"]["win"][1] - WALL           # from onebox.py's place, where a wall is below it
CX = W - WALL - PW / 2
X0, X1 = CX - PW / 2, W - WALL
EC = (LEFT + 0.2 + O.CASE_H / 2, 4.0 + O.CASE_W / 2)      # the e-ink's middle
SPK_AT = (78.0, 151.0)
DAC_X = 131.6                    # right end of the DAC's holder
AMP_AT = (145.5, 129.1)          # board's middle x, lower edge of its plugs
SLIM = (63.15, 8.0)              # between the e-ink's bay and the left finger's slit: a thinner post
POSTS = [SLIM, (65.2, 121.0), (99.9, 134.3), (W - 6.7, H - 6.7), (W - 6.7, 134.3)]
HOOKS, HOOK_Z = (60.0, 104.0), 17.2
SNAPS = (20.0, 88.0, 157.0)      # y, on the left wall
SNAP = dict(t=1.2, low=11.0, nub=0.5, half=6.0)      # bends 0.5 over 7.4: about 1.6 %, across the layers
NFC_AT = (30.0, 52.0)
DIAL = (7.0, 16.8)               # half widths kept free for the dial and for its two buttons

_DAC = dict(O.layout(), size=(100.0, O.H))
_NUM = dict(O.layout(), size=(2 * CX, O.H))
_EINK = dict(O.layout(), ex=0.0)

def stepwise(solids, cuts):
    """The solids less the cuts, each step worked out at once (num_tri): worked out together, manifold3d 4.0.0 left
    parts of the back unjoined."""
    b = solids[0]
    for q in solids[1:]:
        b += q
        b.num_tri()
    for q in cuts:
        b -= q
        b.num_tri()
    return b

def eink(b):
    """From onebox.py's place (its middle at 0, EY) to here."""
    return b.translate([0, -O.EY, 0]).rotate([0, 0, 90]).translate([*EC, 0])

def dac(b):
    x = O.dac_holder(_DAC).bounding_box()[0]
    return b.rotate([0, 0, 180]).translate([DAC_X + x, H, 0])

def spk(b):
    return b.rotate([0, 0, 90]).translate([*SPK_AT, 0])

def post(x, y):
    top, d = BACK_IN - PAD_T, P.INSERT_DEEP
    r = 3.5 if (x, y) == SLIM else POST_R
    p = Manifold.cylinder(top - FACE + 0.1, r, r, 48).translate([x, y, FACE - 0.1])
    hole = Manifold.cylinder(d + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, top - d])
    return p, hole + pad(x, y, O.PAD_FIT).translate([0, 0, top])

def pad(x, y, grow=0.0):
    r = grow + (3.9 if (x, y) == SLIM else O.PAD_R)  # 0.8 or more stays round the screw head's hole
    return Manifold.cylinder(PAD_T + 0.1, r, r, 48).translate([x, y, 0])

def hook_nubs(grow=0.0):
    n, out = 1.0 + grow, Manifold()
    for y in HOOKS:
        out += Manifold.hull_points([(X1 - 0.3 + dx, yy, HOOK_Z + dz) for yy in (y - 5 - grow, y + 5 + grow)
                                     for dx, dz in ((0, -1.3 - grow), (0, 1.3 + grow), (n + 0.3, -0.2), (n + 0.3, 0.2))])
    return out

def snap_nubs(grow=0.0):
    """45 degrees both ways, so that the back's left edge clicks in and pulls out again."""
    n, z, out = SNAP["nub"] + grow, SNAP["low"] + 1.6, Manifold()
    x, h = LEFT + 0.2, SNAP["half"] - 1.0 + grow
    for y in SNAPS:
        out += Manifold.hull_points([(x + dx, yy, z + dz) for yy in (y - h, y + h)
                                     for dx, dz in ((0.1, -1.1 - grow), (0.1, 1.1 + grow), (-n - 0.2, -0.2), (-n - 0.2, 0.2))])
    return out

# The numpad's hold (the user, 2026-12-25): it slides in past "some very short notches" at the opening's lower end, which
# keep it from sliding back out. No separate spring, "wrong idea". So the pocket's two side walls end in free fingers, a
# bump on each, which end up at the numpad's round lower corners. First tried as an enclosure() of its own, one piece.
# Printed: "test fitting is good but its only bottom lip need top lip": a lip on the rear face too. The numpad's lower end
# is 5 thinner than its upper one, which goes in first, so a stiff lip there can't be close to it: the fingers carry it
# (REAR) and spring in behind the numpad with the click. For that they are longer, and thicker to click as firmly
# (24 by 1.6 as printed). Both lips slope underneath, so they need no supports.
CLIP = dict(out=1.2, free=34.0, t=2.4, y=-0.7, high=17.5, flange=12.0)
REAR = dict(out=2.0, y=(3.2, 8.6), z=9.85, rise=0.58)       # z: its underside at the wall; rise: per mm out, 30 degrees

def bump(out, high):
    """On a wall at x 0, into the opening (+x); y 0 to 5: a long slope on the way in, a steeper one against falling out."""
    return Manifold.hull_points([(x, y, z) for z in (0.0, high) for x, y in ((-0.5, 0.0), (0.0, 0.0), (out, 2.8), (out, 3.4), (0.0, 3.4 + 1.1 * out), (-0.5, 5.0))])

OY = UP + WALL                   # where CLIP's y starts in the case
RIGHT = 45.0                     # the right finger is the case's own wall, 3.2 thick: longer, to bend as easily
SLIT = 2.3                       # beside the left finger, through the face: it bends 1.8 outwards

def grip(free, high):
    """On a wall at x 0, into the pocket (+x), y from the opening's lower end: bump and rear lip of the finger; above it
    the front and rear lips."""
    h, (y0, y1), r = PARTS["k0"]["win"][1], REAR["y"], REAR
    tilt = (K0["thick"][1] - K0["thick"][0]) / K0["size"][1]                               # follows the numpad's rear face
    b = box3(-0.1, REACH["side"], free, h + 0.1, 0, LIP["t"])
    b += poly_y([(-0.1, 14.9), (1.4, 16.4), (1.4, high), (-0.1, high)], free, h + 0.1)
    b += Manifold.hull_points([(x, y, z) for x, y in ((-0.1, y0 - 3.4), (r["out"], y0), (r["out"], y1), (-0.1, y1 + 2.0))
                               for z in (r["z"] + r["rise"] * max(x, 0) + tilt * y, high)])
    return b + bump(CLIP["out"], high).translate([0, CLIP["y"], 0])

def upper_lips(high):
    h = PARTS["k0"]["win"][1]
    return (box3(-0.1, PW + 0.1, h - REACH["top"], h + 0.1, 0, LIP["t"])
            + Manifold.hull_points([(x, h + 0.1 - q, z) for x in (0.0, PW) for q, z in ((0, 14.9), (1.5, 16.4), (1.5, high), (0, high))]))

def pocket_lips():
    high = BACK_IN - 0.3
    return (grip(CLIP["free"], high) + grip(RIGHT, high).mirror([1, 0, 0]).translate([PW, 0, 0]) + upper_lips(high)).translate([X0, OY, 0])

def clips_in(b):
    """Frees the two fingers: the left one by a slit through the face, both from the back panel."""
    t, y0, y1 = CLIP["t"], OY + CLIP["y"], OY + CLIP["free"]
    b += box3(X0 - t - SLIT - 1.6, X0, y1, y1 + 5.0, 0, BACK_IN)                             # the finger's root
    b -= box3(X0 - t - SLIT, X0 - t, y0 - 0.4, y1, -1, BACK_IN + 1) + box3(X0 - t - 0.1, X0 + 0.01, y0 - 0.4, y0, -1, BACK_IN + 1)
    b += box3(X0 - t, X0, y0, y1 + 0.1, 0, BACK_IN - 0.3)
    return b - box3(X0 - t - 0.1, X0 + 0.1, y0, y1, BACK_IN - 0.3, BACK_IN + 1) - box3(X1 - 0.1, W + 1, -1, OY + RIGHT, BACK_IN - 0.3, BACK_IN + 1)

def front():
    outline = rect(W, H, W / 2, H / 2, P.CORNER)
    x0, y0, x1, y1, t, rz = LEFT, EC[1] - O.CASE_W / 2 - O.CLEAR, EC[0] + O.CASE_H / 2 + O.CLEAR, EC[1] + O.CASE_W / 2 + O.CLEAR, *O.RAIL
    ww, wh = P.EINK_CLIP["win"]
    window = eink(rect(ww, wh, -P.EINK_CLIP["win_x"], O.EY).extrude(FACE + 1).translate([0, 0, -0.5]))
    b = outline.extrude(FACE) - window
    b += (outline - rect(W - LEFT - WALL, H - 2 * WALL, (LEFT + W - WALL) / 2, H / 2, 1.0)).extrude(BACK_IN)
    b += (rect(PW + 2 * KT, KY + KT, CX, (KY + KT) / 2, 2.0) ^ outline).extrude(BACK_IN)
    b -= box3(X0, X1, -1, KY, -1, BACK_IN + 1)
    for dx, wide in K0_HOLES:
        b -= box3(CX + dx - wide / 2, CX + dx + wide / 2, KY, KY + KT + 0.5, FACE, BACK_IN + 1)
    # the e-ink's bay: the walls carry its ends, a rail its side towards the numpad
    b += box3(x0 - 0.5, x1, WALL - 0.5, y0, 0.1, rz) + box3(x0 - 0.5, x1, y1, H - WALL + 0.5, 0.1, rz)
    g = P.EP["header_gap"] / 2
    b += box3(x1, x1 + t, y0 - 0.5, EC[1] - g, 0.1, rz) + box3(x1, x1 + t, EC[1] + g, y1 + 0.5, 0.1, rz)
    b -= box3(x0, x1, y0, y1, SKIN, BACK_IN + 1)
    b -= box3(EC[0] - DIAL[0], EC[0] + DIAL[0], y0 - 2.5, y0 + 1, SKIN + 2.3, BACK_IN + 1)
    b -= box3(EC[0] - DIAL[1], EC[0] + DIAL[1], y0 - 1.0, y0 + 1, SKIN + 2.7, BACK_IN + 1)
    for x, z, (hw, hh), r in ((O.USB_X, O.USB_Z, O.USB_HOLE, 2.0), (O.SD_X, O.SD_Z, O.SD_HOLE, 1.5), (O.BAT_X, O.BAT_Z, O.BAT_HOLE, 1.0)):
        b -= eink(rect(hw, hh, x, 0, r).extrude(6.0).rotate([-90, 0, 0]).translate([0, O.EY + O.CASE_H / 2 - 0.5, z]))
    mount, cuts = P.spk_mount((0.0, 0.0), S.SPK_INSERT)
    inside = box3(LEFT, W - WALL + 1, KY + 0.5, H - 1.0, 0, BACK_IN)
    b += spk(mount) ^ inside
    for c in cuts:
        b -= spk(c)
    b += dac(O.dac_holder(_DAC))
    for c in O.dac_cuts(_DAC):
        b -= dac(c)
    for x, y in POSTS:
        p, hole = post(x, y)
        b = b + (p ^ outline.extrude(BACK_IN)) - hole
    b -= box3(X0, X1, -1, KY, FACE, BACK_IN + 1)      # nothing of a post in the numpad's way
    lips = pocket_lips()
    for y in HOOKS:                                 # the back's hooks go through the rear lip
        lips -= box3(X1 - 2.9, X1, y - 5.5, y + 5.5, FACE, BACK_IN + 1)
    for dx, wide in K0_HOLES:
        lips -= box3(CX + dx - wide / 2, CX + dx + wide / 2, KY - 2.0, KY + 0.2, FACE, BACK_IN + 1)
    b = clips_in(b) + (lips ^ outline.extrude(BACK_IN))
    return b - hook_nubs(0.25) - snap_nubs(0.2)

def amp(z0=0.0):
    return O.amp().translate([AMP_AT[0] - O.AMP_AT[0], AMP_AT[1] - O.amp().bounding_box()[1], BACK_IN - S.AMP_STAND - O.BACK_IN + O.AMP_STAND])

def amp_holes():
    pitch, end = P.AMP["holes"]
    y = AMP_AT[1] + O.AMP_AT[1] - O.amp().bounding_box()[1]                 # the board's own lower edge
    return y, [(AMP_AT[0] + d * pitch / 2, y + P.AMP["pcb"][1] - end) for d in (-1, 1)]

def back():
    z1 = BACK_IN + BACK_T
    solid, cut = [rect(W, H, W / 2, H / 2, P.CORNER).extrude(BACK_T).translate([0, 0, BACK_IN])], []
    top = SKIN + O.EINK_T + 1.0                     # 1 of foam between pillar and e-ink
    for sx in (-1, 1):
        for sy in (-1, 1):
            solid.append(Manifold.cylinder(BACK_IN - top + 0.1, 4.0, 5.0, 32).translate([EC[0] + sx * 17.0, EC[1] + sy * 70.0, top]))
    for x in (EC[0] - 17.0, EC[0] + 17.0):          # stiffens the wide free part behind the e-ink
        solid.append(box3(x - 0.8, x + 0.8, EC[1] - 70.0, EC[1] + 70.0, BACK_IN - 4.0, BACK_IN + 0.1))
    ay, holes = amp_holes()
    for x, y in holes:
        solid.append(Manifold.cylinder(S.AMP_STAND + 0.1, 4.0, 4.0, 48).translate([x, y, BACK_IN - S.AMP_STAND]))
        cut.append(Manifold.cylinder(O.AMP_INSERT + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, BACK_IN - S.AMP_STAND - 0.1]))
    solid.append(box3(AMP_AT[0] - 3.0, AMP_AT[0] - 0.5, ay + 9.0, ay + 13.0, BACK_IN - S.AMP_STAND, BACK_IN + 0.1))
    cut.append(Manifold.cylinder(NFC[3] + 1.0, NFC[2] / 2, NFC[2] / 2, 96).translate([*NFC_AT, BACK_IN - 1.0]))
    for y in HOOKS:
        solid.append(box3(X1 - 2.5, X1 - 0.3, y - 5.0, y + 5.0, HOOK_Z - 1.7, BACK_IN + 0.1))
    for y in SNAPS:
        solid.append(box3(LEFT + 0.2, LEFT + 0.2 + SNAP["t"], y - SNAP["half"], y + SNAP["half"], SNAP["low"], BACK_IN + 0.1))
    solid += [hook_nubs(), snap_nubs()]
    for x, y in POSTS:
        solid.append(pad(x, y).translate([0, 0, BACK_IN - PAD_T]))
        cut.append(Manifold.cylinder(20, O.POST["screw"] / 2, O.POST["screw"] / 2, 32).translate([x, y, z1 - 12]))
        cut.append(Manifold.cylinder(HEAD[1] + 0.1, HEAD[0] / 2, HEAD[0] / 2, 48).translate([x, y, z1 - HEAD[1]]))
    return stepwise(solid, cut)

def stand_ins():
    s = O.stand_ins(dict(_EINK, size=(181.0, O.H)))
    out = {n: eink(b) for n, b in s.items() if n in ("e-ink", "dial", "USB-C plug", "SD card", "battery plug", "header plugs")}
    out["DAC board"], out["DAC clamp"] = dac(O.dac_board(_DAC)), dac(O.dac_clamp(_DAC))
    out["numpad"] = O.numpad(_NUM).translate([0, UP + 0.5, 0])                  # clicked in
    sp, z = P.SPK, P.spk_z(S.SPK_INSERT)[0]
    (bw, bh), e2 = sp["opening"], sp["ears"] / 2
    out["speaker"] = spk(box3(-bw / 2, bw / 2, -bh / 2, bh / 2, z, z + sp["deep"])
                         + box3(-e2, e2, -4, 4, z + sp["ear_z"], z + sp["ear_z"] + sp["ear_t"]))
    out["amp"] = amp()
    return out

def snap_test(f, b):
    """One snap and its piece of the left wall, cut from the real parts. In the case the right wall's hooks keep the back
    from moving away from the snap; here a second wall and a stiff tab against it do."""
    y0, y1 = SNAPS[1] - 12.0, SNAPS[1] + 12.0
    box = (f ^ box3(0, LEFT, y0, y1, 0, BACK_IN)) + box3(0, 24.0, y0, y1, 0, 3.0) + box3(21.0, 24.0, y0, y1, 0, BACK_IN)
    lid = (b ^ box3(0, LEFT + 2.0, y0, y1, 0, BACK_IN + BACK_T)) + box3(1.0, 24.0, y0, y1, BACK_IN, BACK_IN + BACK_T)
    lid += box3(17.8, 20.8, y0 + 2, y1 - 2, SNAP["low"], BACK_IN + 0.1)
    return box, lid

def enclosure():
    """x from the opening's left wall, y from its lower end, z from the front. The lip lies on the bed. Small ledges at the
    rear (45 degrees underneath) keep the numpad's thick end from falling out behind; its thin end has 5 of room there."""
    c, w, h = CLIP, PW, PARTS["k0"]["win"][1]
    high, free, t = c["high"], c["free"], c["t"]
    side = box3(-t, 0, c["y"], h + t, 0, high) + box3(-c["flange"], 0.1, free, h + t, 0, 3.0)
    side += grip(free, high)
    b = side + side.mirror([1, 0, 0]).translate([w, 0, 0])
    b += box3(-c["flange"], w + c["flange"], h, h + 6.0, 0, 3.0) + box3(-t, w + t, h, h + t, 0, high)
    b += upper_lips(high)
    for dx, wide in K0_HOLES:
        b -= box3(w / 2 + dx - wide / 2, w / 2 + dx + wide / 2, h - 2.0, h + t + 0.1, 3.0, high + 1)
    return b

def enclosure_check():
    """Slides the numpad in; what each finger has to bend, and what else it meets."""
    b, h, (kw, kd) = enclosure(), PARTS["k0"]["win"][1], K0["size"]
    pad = O.numpad(_NUM).translate([PW / 2 - CX, -WALL - 0.6, 0])                         # its lower edge at y 0
    fingers = box3(-9, PW + 9, -3, CLIP["free"] - 0.1, -1, 30)
    for k in range(0, 129, 4):
        v = pad.translate([0, h - kd - k, 0]) ^ b
        if (v - fingers).volume() > 0.1:
            print(f"  ! enclosure, numpad {k} out: {(v - fingers).volume():.1f}")
    for up in (0.0, 0.2, 0.4, 0.6, 0.8, 1.0, 1.4):
        print(f"    {up} below the upper wall: overlap with the bumps {(pad.translate([0, h - kd - up, 0]) ^ b).volume():.2f}")
    seat, part = pad.translate([0, h - kd - 0.1, 0]), lambda y0, y1: box3(-9, PW + 9, y0, y1, 5.0, 30)
    for n, y0, y1 in (("lower", 0.0, 12.0), ("upper", h - 30.0, h + 3.0)):                # how far back until a lip holds it
        k = next(k for k in range(60) if ((seat.translate([0, 0, k * 0.05]) ^ part(y0, y1)) ^ b).volume() > 0.02)
        print(f"    {n} end: {k * 0.05:.2f} of play front to back, and {LIP['gap']} at the front lip")
    return b

def key_rows():
    """Middles of the numpad's six rows, down from the visible screen's upper edge, and the screen's height."""
    # its lower edge 1.1 above the opening's, the keys 1.4 in, 19.05 apart
    upper = EC[1] - P.EINK_CLIP["win_x"] + 69.5
    top = UP + WALL + 1.1 + K0["size"][1] - 1.4
    return [round(upper - (top - (k + 0.5) * 19.03 + 0.475), 1) for k in range(6)]

def check(f, b):
    bad, s = [], stand_ins()
    x0, y0, x1, y1 = EC[0] - O.CASE_H / 2, EC[1] - O.CASE_W / 2, EC[0] + O.CASE_H / 2, EC[1] + O.CASE_W / 2
    ways = {"e-ink from the back": box3(x0, x1, y0, y1, SKIN + 0.01, BACK_IN + 1),
            "dial from the back": box3(EC[0] - 6.7, EC[0] + 6.7, y0 - 2.4, y0, SKIN + 2.5, BACK_IN + 1)}
    for n, v in ways.items():
        if (v ^ f).volume() > 0.3:
            bad.append(f"{n}: {(v ^ f).volume():.1f}")
    s.update({"front": f, "back": b})
    z1 = BACK_IN + BACK_T
    for x, y in POSTS:
        s[f"screw {x:.0f},{y:.0f}"] = (Manifold.cylinder(8.0, 1.5, 1.5, 32).translate([x, y, z1 - HEAD[1] - 8.0])
                                       + Manifold.cylinder(3.0, 2.75, 2.75, 32).translate([x, y, z1 - HEAD[1]]))
    n = list(s)
    for i, a in enumerate(n):
        for q in n[i + 1:]:
            v = s[a] ^ s[q]
            if v.volume() > 0.3:
                bad.append(f"{a} / {q}: {v.volume():.1f} at " + " ".join(f"{k:.1f}" for k in v.bounding_box()))
    side = (PW - K0["size"][0]) / 2 - 0.05
    for k in range(0, 133, 4):
        for dx in (-side, side):
            v = s["numpad"].translate([dx, -k, 0.0])
            if k:                                   # the fingers are meant to be touched on the way
                v -= box3(0, W, -1, OY + REAR["y"][1] + 2.1, -1, BACK_IN)
            for q in ("front", "back"):
                if (v ^ s[q]).volume() > 0.3:
                    bad.append(f"numpad {k} out, {dx:.2f} aside / {q}: {(v ^ s[q]).volume():.1f}")
    return bad

def main():
    f, b = front(), back()
    for n, q in (("front", f), ("back", b)):    # parts left unjoined count twice in the volume
        cut = sum(q.slice(0.05 + k * 0.1).area() for k in range(225)) * 0.1
        if abs(cut - q.volume()) > 0.004 * cut:
            print(f"  ! {n}: volume {q.volume():.0f}, by slices {cut:.0f}")
    for line in check(f, b):
        print("  !", line)
    print("  pieces:", *(len(q.decompose()) for q in (f, b)), " knob, M1-M5 below the screen's upper edge:", key_rows())
    printed = dict(front=O.front_down(f), back=O.back_down(b), dac_clamp=O.clamp_down(_DAC))
    for n, q in printed.items():
        P.save(q, "tall_" + n)
    box, lid = snap_test(f, b)
    print("  snap test:", len(box.decompose()), len(lid.decompose()), f"overlap {(box ^ lid).volume():.2f}")
    box, lid = O.front_down(box), O.back_down(lid)
    for n, q in (("box", box), ("lid", lid)):
        P.save(q, "tall_test_snap_" + n)
    def at(q, x):
        a = q.bounding_box()
        return q.translate([x - (a[0] + a[3]) / 2, 128 - (a[1] + a[4]) / 2, -a[2]])
    q = enclosure_check()
    q = q.mirror([1, 0, 0])
    print("  enclosure:", len(q.decompose()))
    P.save(q, "tall_enclosure_lips")
    P.save_3mf([("numpad_enclosure", at(q, 128), 0, 0)], "tall_enclosure_lips", support=False)
    P.save_3mf([("snap_box", at(box, 111), 0, 0), ("snap_lid", at(lid, 145), 0, 0)], "tall_test_snap", support=False)
    return f, b, printed

if __name__ == "__main__":
    main()
