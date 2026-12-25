#!/usr/bin/env python3
"""The slim case with the e-ink upright (the user's pick, 2026-12-25): e-ink left, numpad right, no knobs.

    /tmp/cadvenv/bin/python case/tall.py          # writes case/out/tall_*

Built from slim.py's and onebox.py's parts; coordinates as there: mm, from the FRONT, x right, y up from the lower edge,
z into the case. The e-ink is turned a quarter to the left: its ports come out of the left side, its dial end is at the
bottom, its 2x10 header faces the numpad. Speaker, DAC (jack out of the top) and amp share the strip above the numpad.

The numpad slides in from below, high enough that M1 to M5 stand beside the visible screen; the cap below it is as much
taller. The back: rigid hooks into the right wall go in first, snaps hold the left edge (no room for screws there),
five M3 x 8 the rest. Nothing needs supports.
"""
import onebox as O
import panel as P
import slim as S
from manifold3d import Manifold
from onebox import FACE, K0, K0_HOLES, LIP, NFC, SKIN, WALL, k0_under
from panel import PARTS, box3, rect
from slim import BACK_IN, BACK_T, CAP, HEAD, KT, PAD_T, POST_R, PW, REACH, poly_x, poly_y

W, H = 174.0, 177.0
LEFT = 2.0                       # the left wall, by the ports: they sit 2.5 behind the outside
KY = 127.0                       # the numpad's opening ends here
UP = KY - PARTS["k0"]["win"][1] - WALL           # how much higher than in slim.py, where the cap is only WALL tall
CX = W - WALL - PW / 2
X0, X1 = CX - PW / 2, W - WALL
EC = (LEFT + 0.2 + O.CASE_H / 2, 4.0 + O.CASE_W / 2)      # the e-ink's middle
SPK_AT = (78.0, 151.0)
DAC_X = 131.6                    # right end of the DAC's holder
AMP_AT = (145.5, 129.1)          # board's middle x, lower edge of its plugs
POSTS = [(63.4, 10.5), (65.2, 121.0), (99.9, 134.3), (W - 6.7, H - 6.7), (W - 6.7, 134.3)]
HOOKS, HOOK_Z = (38.0, 104.0), 17.2
SLIM, SLIM_R = (63.4, 10.5), 3.7   # this post is thinner: the click's spring bends towards it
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
    top, d, r = BACK_IN - PAD_T, P.INSERT_DEEP, SLIM_R if (x, y) == SLIM else POST_R
    p = Manifold.cylinder(top - FACE + 0.1, r, r, 48).translate([x, y, FACE - 0.1])
    hole = Manifold.cylinder(d + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, top - d])
    return p, hole + pad(x, y, O.PAD_FIT).translate([0, 0, top])

def pad(x, y, grow=0.0):
    r = grow + O.PAD_R                              # not less: 1.1 is left round the screw head's hole
    return Manifold.cylinder(PAD_T + 0.1, r, r, 48).translate([x, y, 0])

# The user's idea (2026-12-25): the numpad clicks past two short bumps and stays. It does not give itself, so the left
# bump sits on a spring, a part of its own put in from the back (as a tongue of the wall it would need supports or a slit
# in the front); the right one is fixed. They end up at the numpad's round lower corners and push it against the pocket's
# upper wall. The numpad's lower end is 5 thinner than its upper one, which has to pass there, so the back's ribs cannot
# reach it: the cap still props it, or it rocks when a low key is pressed.
CLICK = dict(tongue=1.4, fixed=0.6)
BUMP_Y = KY - K0["size"][1] - 1.7                # 1.9 would just touch
SPRING = dict(t=1.6, root=33.0, end=47.0, x=65.8, z=(FACE + 0.15, BACK_IN - 0.2), gap=0.15)

def bump(out, high):
    """On a wall at x 0, into the opening (+x); y 0 to 5: a long slope on the way in, a steeper one against falling out."""
    return Manifold.hull_points([(x, y, z) for z in (0.0, high) for x, y in ((-0.5, 0.0), (0.0, 0.0), (out, 2.8), (out, 3.4), (0.0, 3.4 + 1.1 * out), (-0.5, 5.0))])

def spring(t=None):
    """In its place: an arm in a window of the pocket's left wall, its root held between that wall and a rib."""
    c, (za, zb) = SPRING, SPRING["z"]
    t, g, high = t or c["t"], c["gap"], zb - za
    b = box3(X0 - t, X0, BUMP_Y, c["root"] + 1, za, zb) + bump(CLICK["tongue"], high).translate([X0, BUMP_Y, za])
    b += box3(X0 - KT - 0.5, X0, c["root"], c["end"] - 5.0 - g, za, zb)                   # fills the window
    b += box3(c["x"] + g, X0 - KT - g, c["root"], c["end"], za, zb)                       # behind the wall
    return b

def cap_nubs(grow=0.0):
    """Right: on slim.py's arm. Left, where the spring is in the way of an arm: low on the cap's side, on a tongue."""
    (a, b), n = CAP["z"], CAP["nub"] + grow
    right, left, y = X1 - CAP["play"], X0 + CAP["play"], UP + CAP["arm"] - 2.0
    return (Manifold.hull_points([(right + dx, y + dy, z) for z in (a - grow, b + grow)
                                  for dx, dy in ((-0.1, -1.6 - grow), (-0.1, 1.6 + grow), (n, -0.4), (n, 0.4))])
            + Manifold.hull_points([(left - dx, 2.2 + dy, z) for z in (3.0 - grow, b + grow)
                                    for dx, dy in ((-0.1, -1.2 - grow), (-0.1, 1.2 + grow), (n - 0.2, -0.3), (n - 0.2, 0.3))]))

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

def front():
    outline = rect(W, H, W / 2, H / 2, P.CORNER)
    x0, y0, x1, y1, t, rz = LEFT, EC[1] - O.CASE_W / 2 - O.CLEAR, EC[0] + O.CASE_H / 2 + O.CLEAR, EC[1] + O.CASE_W / 2 + O.CLEAR, *O.RAIL
    ww, wh = P.EINK_CLIP["win"]
    window = eink(rect(ww, wh, -P.EINK_CLIP["win_x"], O.EY).extrude(FACE + 1).translate([0, 0, -0.5]))
    b = outline.extrude(FACE) - window
    b += (outline - rect(W - LEFT - WALL, H - 2 * WALL, (LEFT + W - WALL) / 2, H / 2, 1.0)).extrude(BACK_IN)
    b += (rect(PW + 2 * KT, KY + KT, CX, (KY + KT) / 2, 2.0) ^ outline).extrude(BACK_IN)
    b -= box3(X0, X1, -1, KY, -1, BACK_IN + 1)
    lt, y = LIP["t"], UP + WALL + 0.3
    b += (box3(X0 - 1, X0 + REACH["side"], y, KY, 0, lt) + box3(X1 - REACH["side"], X1 + 1, y, KY, 0, lt)
          + box3(X0 - 1, X1 + 1, KY - REACH["top"], KY + 1, 0, lt))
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
    c = SPRING
    b += box3(c["x"] - 1.6, c["x"], c["root"] - 1.0, c["end"] + 2.0, FACE - 0.1, BACK_IN - 0.2) + box3(c["x"] - 1.6, X0 - 0.5, c["end"] + 0.2, c["end"] + 1.8, FACE - 0.1, BACK_IN - 0.2)
    b -= box3(X0 - KT - 0.01, X0 + 0.01, BUMP_Y - 0.4, c["end"] - 5.0, FACE, BACK_IN + 1)
    b -= box3(X0, X1, -1, KY, FACE, BACK_IN + 1)      # nothing of a post in the numpad's way
    b += bump(CLICK["fixed"], 12.0).mirror([1, 0, 0]).translate([X1, BUMP_Y, 0.1])
    return b - cap_nubs(0.2) - hook_nubs(0.25) - snap_nubs(0.2)

def move(b):
    """slim.py's parts round the numpad, to here."""
    return b.translate([CX - S.CX, UP, 0])

def amp(z0=0.0):
    return O.amp().translate([AMP_AT[0] - O.AMP_AT[0], AMP_AT[1] - O.amp().bounding_box()[1], BACK_IN - S.AMP_STAND - O.BACK_IN + O.AMP_STAND])

def amp_holes():
    pitch, end = P.AMP["holes"]
    y = AMP_AT[1] + O.AMP_AT[1] - O.amp().bounding_box()[1]                 # the board's own lower edge
    return y, [(AMP_AT[0] + d * pitch / 2, y + P.AMP["pcb"][1] - end) for d in (-1, 1)]

def back():
    z1 = BACK_IN + BACK_T
    solid, cut = [rect(W, H, W / 2, H / 2, P.CORNER).extrude(BACK_T).translate([0, 0, BACK_IN]), move(S.ribs())], []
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

def cap():
    """slim.py's, its lower part UP taller and hollow, open to the back."""
    g, (za, zb), rear, y1 = CAP["play"], CAP["z"], BACK_IN - 0.2, UP + WALL
    b = box3(X0 + g, X1 - g, 0.0, y1, 0.0, rear) - box3(X0 + g + 2.0, X1 - g - 2.0, 2.4, y1 - 2.0, 1.6, rear + 1)
    b += box3(X1 - g - CAP["thick"], X1 - g, y1 - 0.1, UP + CAP["arm"], za, zb)
    b -= box3(X0 + g + 1.2, X0 + g + 2.5, -1, y1 - 2.0, 1.6, rear + 1)             # the left side: a tongue, free in front, below
    b -= box3(X0, X0 + g + 2.5, -1, 2.4, 1.6, rear + 1) - box3(X0 + g, X0 + g + 1.2, 0.2, 2.5, 2.1, rear)
    b -= box3(X0, X0 + g + 2.5, -1, y1 - 2.0, 1.6, 2.1)
    for s in (-1, 1):                               # under the numpad's lower feet
        x = CX + s * S.RIB_X
        b += poly_x([(y1 - 0.1, k0_under(WALL) + 0.1), (UP + 12.5, k0_under(12.5) + 0.1), (UP + 12.5, rear), (y1 - 0.1, rear)], x - 4.0, x + 4.0)
    return b + cap_nubs() - poly_y([(CX - 12, 0), (CX + 12, 0), (CX + 12, 1.4), (CX - 12, 1.4)], -1, 1.2)

def stand_ins():
    s = O.stand_ins(dict(_EINK, size=(181.0, O.H)))
    out = {n: eink(b) for n, b in s.items() if n in ("e-ink", "dial", "USB-C plug", "SD card", "battery plug", "header plugs")}
    out["DAC board"], out["DAC clamp"] = dac(O.dac_board(_DAC)), dac(O.dac_clamp(_DAC))
    out["numpad"] = O.numpad(_NUM).translate([0, UP, 0])
    out["spring"] = spring()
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

SLOT_X = EC[0] + O.CASE_H / 2 + O.CLEAR          # the slot test's left edge: the e-ink's bay ends there

def slot_test(f, b):
    """The numpad's slot in full size, cut from the front and the back (the user, 2026-12-25): does it slide in, click and
    stay? The back has windows, only to save time and filament."""
    box = box3(SLOT_X, W, 0, KY + KT, -1, BACK_IN + BACK_T + 1)
    lid = b ^ (box + box3(SLOT_X - 0.6, W, 0, KY + KT, BACK_IN - PAD_T - 1, BACK_IN + BACK_T + 1))      # the lower screw's pad whole
    for y0, y1 in ((16.0, 62.0), (70.0, 117.0)):
        lid -= box3(CX - S.RIB_X + 7.0, CX + S.RIB_X - 7.0, y0, y1, BACK_IN - 1, BACK_IN + BACK_T + 1)
    return f ^ box, lid

def key_rows():
    """Middles of the numpad's six rows, down from the visible screen's upper edge, and the screen's height."""
    upper = EC[1] - P.EINK_CLIP["win_x"] + 69.5
    top = KY - 1.4                               # the click pushes it up against the upper wall
    return [round(upper - (top - (k + 0.5) * 19.03 + 0.475), 1) for k in range(6)]

def check(f, b, c):
    bad, s = [], stand_ins()
    x0, y0, x1, y1 = EC[0] - O.CASE_H / 2, EC[1] - O.CASE_W / 2, EC[0] + O.CASE_H / 2, EC[1] + O.CASE_W / 2
    ways = {"e-ink from the back": box3(x0, x1, y0, y1, SKIN + 0.01, BACK_IN + 1),
            "dial from the back": box3(EC[0] - 6.7, EC[0] + 6.7, y0 - 2.4, y0, SKIN + 2.5, BACK_IN + 1)}
    for n, v in ways.items():
        if (v ^ f).volume() > 0.3:
            bad.append(f"{n}: {(v ^ f).volume():.1f}")
    s.update({"front": f, "back": b, "cap": c})
    z1 = BACK_IN + BACK_T
    for x, y in POSTS:
        s[f"screw {x:.0f},{y:.0f}"] = (Manifold.cylinder(8.0, 1.5, 1.5, 32).translate([x, y, z1 - HEAD[1] - 8.0])
                                       + Manifold.cylinder(3.0, 2.75, 2.75, 32).translate([x, y, z1 - HEAD[1]]))
    n = list(s)
    for i, a in enumerate(n):
        for q in n[i + 1:]:
            v = s[a] ^ s[q]
            if v.volume() > 0.3 and {a, q} != {"numpad", "spring"}:        # those two press on each other
                bad.append(f"{a} / {q}: {v.volume():.1f} at " + " ".join(f"{k:.1f}" for k in v.bounding_box()))
    side = (PW - K0["size"][0]) / 2 - 0.05
    for k in range(0, 133, 4):
        for dx in (-side, side):
            v = s["numpad"].translate([dx, -k, 0.0])
            for q in ("front", "back"):
                if q == "front" and k:              # the bumps are meant to touch on the way
                    v -= box3(0, W, BUMP_Y - 0.1, BUMP_Y + 5.1, -1, BACK_IN)
                if (v ^ s[q]).volume() > 0.3:
                    bad.append(f"numpad {k} out, {dx:.2f} aside / {q}: {(v ^ s[q]).volume():.1f}")
    for x, sp in ((SPRING["t"], spring()), (2.0, spring(2.0))):         # bent all the way out, does the arm meet anything
        arm = (sp ^ box3(0, X0 + 3, 0, SPRING["root"] - 1.5, 0, BACK_IN)).translate([-(CLICK["tongue"] + CLICK["fixed"] - PW + K0["size"][0]), 0, 0])
        if (arm ^ (f + b)).volume() > 0.3:
            bad.append(f"spring {x}, bent / case: {(arm ^ (f + b)).volume():.1f}")
    return bad

def main():
    f, b, c = front(), back(), cap()
    for n, q in (("front", f), ("back", b), ("cap", c)):    # parts left unjoined count twice in the volume
        cut = sum(q.slice(0.05 + k * 0.1).area() for k in range(225)) * 0.1
        if abs(cut - q.volume()) > 0.004 * cut:
            print(f"  ! {n}: volume {q.volume():.0f}, by slices {cut:.0f}")
    for line in check(f, b, c):
        print("  !", line)
    print("  pieces:", *(len(q.decompose()) for q in (f, b, c)), " knob, M1-M5 below the screen's upper edge:", key_rows())
    printed = dict(front=O.front_down(f), back=O.back_down(b), cap=O.front_down(c).rotate([180, 0, 0]), dac_clamp=O.clamp_down(_DAC))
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
    box, lid = slot_test(f, b)
    print("  slot test:", len(box.decompose()), len(lid.decompose()))
    soft, firm = spring(), spring(2.0)
    firm -= box3(SPRING["x"], X0 - KT - 1.5, SPRING["root"] + 6.0, SPRING["root"] + 8.0, 0, BACK_IN)      # a notch tells them apart
    parts = dict(front=O.front_down(box), back=O.back_down(lid), cap=printed["cap"], spring_soft=O.front_down(soft), spring_firm=O.front_down(firm))
    for n, q in parts.items():
        P.save(q, "tall_slot_" + n)
    def on(q, x, y):
        a = q.bounding_box()
        return q.translate([x - (a[0] + a[3]) / 2, y - (a[1] + a[4]) / 2, -a[2]])
    P.save_3mf([("slot_front", on(parts["front"], 67, 118), 0, 0), ("slot_back", on(parts["back"], 189, 118), 0, 0),
                ("end_piece", on(parts["cap"], 128, 202), 0, 0), ("spring_soft", on(parts["spring_soft"], 58, 110), 0, 0),
                ("spring_firm_notched", on(parts["spring_firm"], 78, 110), 0, 0)], "tall_slot", support=False)
    P.save_3mf([("snap_box", at(box, 111), 0, 0), ("snap_lid", at(lid, 145), 0, 0)], "tall_test_snap", support=False)
    return f, b, c, printed

if __name__ == "__main__":
    main()
