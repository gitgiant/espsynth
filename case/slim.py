#!/usr/bin/env python3
"""The slim one-board case (the user, 2026-12-25): numpad on the right, no knobs, as narrow and thin as the parts allow.

    /tmp/cadvenv/bin/python case/slim.py          # writes case/out/slim_*

It takes over from onebox.py's 194 x 28 layout and uses its parts; coordinates as there: mm, from the FRONT, x right,
y up from the lower edge, z into the case. The e-ink sets the width: its board, the screen in the middle, two walls.
The speaker sets the thickness: 15 deep.

The numpad slides in from the lower edge, its thick upper end first, under a lip on the other three sides. Two ribs on
the back carry its feet. A cap clicks into the opening: it keeps the numpad in and props its thin lower end.
Nothing needs supports: every part is flat on the bed, all else stands up from it.
"""
import onebox as O
import panel as P
from manifold3d import Manifold
from onebox import FACE, H, K0, LIP, NFC, PAD_FIT, PAD_R, SKIN, WALL, k0_under
from panel import PARTS, box3, rect

W = 181.0
BACK_IN, BACK_T = 20.0, 2.0      # the back's inside; its thickness
(PW, PH), KT = (O.SLIDE_W, PARTS["k0"]["win"][1]), PARTS["k0"]["wall"]
CX = W - WALL - PW / 2           # the numpad's middle; the case's right wall is its pocket's too
X0, X1, KY = CX - PW / 2, W - WALL, WALL + PH
COL = (WALL + X0 - KT) / 2       # the middle of the free column on the left
REACH = dict(side=1.6, top=2.4)  # the lip over the opening's edges; printed and tried, no key touches it
EX = W / 2 + P.EINK_CLIP["win_x"]
SPK_AT, SPK_INSERT = (COL, 65.0), 5.0            # upright in the column; M3 x 4 inserts, so that it sits 0.8 lower
AMP_AT, AMP_STAND = (COL, 92.0), 3.0             # on the back above the speaker: board's middle x, lower edge
PAD_T, HEAD = 3.0, (6.2, 3.2)    # the back's thicker spots at the screws; the M3 x 8 heads' holes
POSTS = [(6.7, 6.7), (72.5, 40.5), (6.7, 78.0), (6.7, 140.0), (W - 6.7, 140.0), (5.0, H - 6.0)]
POST_R, SLIM_R = 4.5, 3.9
# The right wall has no room for screws beside the numpad and the e-ink: there two hooks on the back go into it.
HOOKS, HOOK_Z = (30.0, 85.0, 176.0), 17.2        # y; the nub's middle
NFC_AT = (21.8, 25.8)            # away from the speaker's magnet and the numpad's metal
RIB_X, RIB_Y = 41.0, (17.0, 119.0)
CAP = dict(arm=14.0, thick=1.8, z=(13.0, BACK_IN - 0.2), nub=0.8, play=0.25)

# onebox.py's pieces, moved: made for its own layout, or for one whose middle is the numpad's
_REF = O.layout()
_NUM = dict(_REF, size=(2 * CX, H))
_DAC = dict(_REF, size=(X0 - KT + 3.2, H))       # the holder ends in the numpad's left wall
_EINK = dict(_REF, size=(W, H), ex=EX)

def poly_x(pts, a, b):
    """A prism along x from its (y, z) corners (convex)."""
    return Manifold.hull_points([(x, y, z) for x in (a, b) for y, z in pts])

def poly_y(pts, a, b):
    return Manifold.hull_points([(x, y, z) for y in (a, b) for x, z in pts])

def spk(b):
    return b.rotate([0, 0, 90]).translate([*SPK_AT, 0])

def post(x, y):
    r = SLIM_R if y > H - 10 else POST_R
    top = BACK_IN - PAD_T
    p = Manifold.cylinder(top - FACE + 0.1, r, r, 48).translate([x, y, FACE - 0.1])
    hole = Manifold.cylinder(P.INSERT_DEEP + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, top - P.INSERT_DEEP])
    return p, hole + pad(x, y, PAD_FIT).translate([0, 0, top])

def pad(x, y, grow=0.0):
    r = (SLIM_R - 0.3 if y > H - 10 else PAD_R) + grow
    return Manifold.cylinder(PAD_T + 0.1, r, r, 48).translate([x, y, 0])

def nubs(grow=0.0):
    """The cap's two nubs, which go into the pocket's side walls; 45 degrees both ways."""
    (a, b), n, out = CAP["z"], CAP["nub"] + grow, Manifold()
    y = CAP["arm"] - 2.0
    for x, s in ((X0 + CAP["play"], -1), (X1 - CAP["play"], 1)):
        out += Manifold.hull_points([(x + s * dx, y + dy, z) for z in (a - grow, b + grow)
                                     for dx, dy in ((0, -1.6 - grow), (0, 1.6 + grow), (n, -0.4), (n, 0.4))])
    return out

def hook_nubs(grow=0.0):
    n, out = 1.0 + grow, Manifold()
    for y in HOOKS:
        out += Manifold.hull_points([(X1 - 0.3 + dx, yy, HOOK_Z + dz) for yy in (y - 5 - grow, y + 5 + grow)
                                     for dx, dz in ((0, -1.3 - grow), (0, 1.3 + grow), (n + 0.3, -0.2), (n + 0.3, 0.2))])
    return out

def front():
    outline = rect(W, H, W / 2, H / 2, P.CORNER)
    x0, y0, x1, y1 = O.envelope(_EINK)
    x1 = X1 if abs(x1 - X1) < 0.1 else x1           # the case's wall is the bay's right end
    b = (outline - rect(*P.EINK_CLIP["win"], W / 2, O.EY)).extrude(FACE)
    b += (outline - rect(W - 2 * WALL, H - 2 * WALL, W / 2, H / 2, 1.0)).extrude(BACK_IN)
    # the numpad's pocket: its left and upper wall; open below, all the way to the back
    b += (rect(PW + 2 * KT, KY + KT, CX, (KY + KT) / 2, 2.0) ^ outline).extrude(BACK_IN)
    b -= box3(X0, X1, -1, KY, -1, BACK_IN + 1)
    lt = LIP["t"]
    y = WALL + 0.3                                  # below that the cap comes to the front
    b += (box3(X0 - 1, X0 + REACH["side"], y, KY, 0, lt) + box3(X1 - REACH["side"], X1 + 1, y, KY, 0, lt)
          + box3(X0 - 1, X1 + 1, KY - REACH["top"], KY + 1, 0, lt))
    for dx, wide in O.K0_HOLES:
        b -= box3(CX + dx - wide / 2, CX + dx + wide / 2, KY, KY + KT + 0.5, FACE, BACK_IN + 1)
    # the e-ink's bay and its sockets
    t, rz = O.RAIL
    rails = rect(x1 - x0 + 2 * t, t, (x0 + x1) / 2, y0 - t / 2) + rect(t, y1 - y0 + 2 * t, x0 - t / 2, O.EY)
    rails -= rect(t + 2, 2 * O.DIAL_ROOM, x0 - t / 2, O.EY)
    rails -= rect(P.EP["header_gap"], t + 1, EX, y0 - t / 2)
    b += (rails ^ outline).extrude(rz)
    b -= box3(x0, x1, y0, y1, SKIN, BACK_IN + 1)
    for x, z, (hw, hh), r in ((O.USB_X, O.USB_Z, O.USB_HOLE, 2.0), (O.SD_X, O.SD_Z, O.SD_HOLE, 1.5), (O.BAT_X, O.BAT_Z, O.BAT_HOLE, 1.0)):
        b -= rect(hw, hh, EX + x, 0, r).extrude(H - y1 + 2).rotate([-90, 0, 0]).translate([0, y1 - 0.5, z])
    # speaker, DAC, screws
    mount, cuts = P.spk_mount((0.0, 0.0), SPK_INSERT)
    b += spk(mount)
    for c in cuts:
        b -= spk(c)
    b += O.dac_holder(_DAC) ^ box3(0, X0 - 0.1, 0, H, 0, BACK_IN)
    for c in O.dac_cuts(_DAC):
        b -= c
    for x, y in POSTS:
        p, hole = post(x, y)
        b = b + (p ^ outline.extrude(BACK_IN)) - hole
    return b - nubs(0.2) - hook_nubs(0.25)

def ribs():
    top, (a, c) = k0_under(WALL + 0.6 + K0["size"][1]), RIB_Y
    out = Manifold()
    for s in (-1, 1):
        for q in (RIB_X - 4.5, RIB_X + 4.5):
            x = CX + s * q                          # the lower end slopes, so that the numpad rides up on it
            out += poly_x([(a, BACK_IN + 0.1), (a, top + 2.0), (a + 4.0, top), (c, top), (c, BACK_IN + 0.1)], x - 0.8, x + 0.8)
        for y in (a + 5.0, (a + c) / 2, c - 0.8):
            out += box3(CX + s * RIB_X - 4.5, CX + s * RIB_X + 4.5, y - 0.8, y + 0.8, top, BACK_IN + 0.1)
    return out

def amp():
    return O.amp().translate([AMP_AT[0] - O.AMP_AT[0], AMP_AT[1] - O.AMP_AT[1], BACK_IN - AMP_STAND - O.BACK_IN + O.AMP_STAND])

def amp_holes():
    pitch, end = P.AMP["holes"]
    return [(AMP_AT[0] + d * pitch / 2, AMP_AT[1] + P.AMP["pcb"][1] - end) for d in (-1, 1)]

def back():
    z1 = BACK_IN + BACK_T
    b = rect(W, H, W / 2, H / 2, P.CORNER).extrude(BACK_T).translate([0, 0, BACK_IN]) + ribs()
    top = SKIN + O.EINK_T + 1.0                     # 1 of foam between pillar and e-ink
    for sx in (-1, 1):
        for sy in (-1, 1):
            b += Manifold.cylinder(BACK_IN - top + 0.1, 4.0, 5.0, 32).translate([EX + sx * 70.0, O.EY + sy * 17.0, top])
    for x, y in amp_holes():
        b += Manifold.cylinder(AMP_STAND + 0.1, 4.0, 4.0, 48).translate([x, y, BACK_IN - AMP_STAND])
        b -= Manifold.cylinder(O.AMP_INSERT + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, BACK_IN - AMP_STAND - 0.1])
    ax, ay = AMP_AT
    b += box3(ax - 3.0, ax - 0.5, ay + 9.0, ay + 13.0, BACK_IN - AMP_STAND, BACK_IN + 0.1)
    b -= Manifold.cylinder(NFC[3] + 1.0, NFC[2] / 2, NFC[2] / 2, 96).translate([*NFC_AT, BACK_IN - 1.0])
    for y in HOOKS:
        b += box3(X1 - 2.5, X1 - 0.3, y - 5.0, y + 5.0, HOOK_Z - 1.7, BACK_IN + 0.1)
    b += hook_nubs()
    for x, y in POSTS:
        b += pad(x, y).translate([0, 0, BACK_IN - PAD_T])
        b -= Manifold.cylinder(20, O.POST["screw"] / 2, O.POST["screw"] / 2, 32).translate([x, y, z1 - 12])
        b -= Manifold.cylinder(HEAD[1] + 0.1, HEAD[0] / 2, HEAD[0] / 2, 48).translate([x, y, z1 - HEAD[1]])
    return b

def cap():
    g, (za, zb), rear = CAP["play"], CAP["z"], BACK_IN - 0.2
    b = box3(X0 + g, X1 - g, 0.0, WALL, 0.0, rear)
    for x in (X0 + g, X1 - g - CAP["thick"]):
        b += box3(x, x + CAP["thick"], WALL - 0.1, CAP["arm"], za, zb)
    for s in (-1, 1):                               # under the numpad's lower feet
        x = CX + s * RIB_X
        b += poly_x([(WALL - 0.1, k0_under(WALL) + 0.1), (12.5, k0_under(12.5) + 0.1), (12.5, rear), (WALL - 0.1, rear)], x - 4.0, x + 4.0)
    b += nubs()
    return b - poly_y([(CX - 12, 0), (CX + 12, 0), (CX + 12, 1.6), (CX - 12, 1.6)], -1, 1.2)      # a fingernail's edge

def stand_ins():
    s = O.stand_ins(_REF)
    d, e = _DAC["size"][0] - _REF["size"][0], EX - _REF["ex"]
    out = {n: b.translate([e, 0, 0]) for n, b in s.items() if n in ("e-ink", "dial", "USB-C plug", "SD card", "battery plug", "header plugs")}
    out.update({n: b.translate([d, 0, 0]) for n, b in s.items() if n.startswith("DAC") and "pins" not in n})
    out["numpad"] = O.numpad(_NUM)
    sp, z = P.SPK, P.spk_z(SPK_INSERT)[0]
    (bw, bh), e2 = sp["opening"], sp["ears"] / 2
    out["speaker"] = spk(box3(-bw / 2, bw / 2, -bh / 2, bh / 2, z, z + sp["deep"])
                         + box3(-e2, e2, -4, 4, z + sp["ear_z"], z + sp["ear_z"] + sp["ear_t"]))
    out["amp"] = amp()
    return out

def check(f, b, c):
    bad, s = [], stand_ins()
    s.update({"front": f, "back": b, "cap": c})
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
    pad_ = s["numpad"]
    for k in range(0, 125, 4):                      # sliding in, at both ends of its play
        for dx in (0.05 - (PW - 99.0) / 2, (PW - 99.0) / 2 - 0.05):
            v = pad_.translate([dx, -k, 0.0])
            for q in ("front", "back"):
                if (v ^ s[q]).volume() > 0.3:
                    bad.append(f"numpad {k} out, {dx} aside / {q}: {(v ^ s[q]).volume():.1f}")
    return bad

def main():
    f, b, c = front(), back(), cap()
    for line in check(f, b, c):
        print("  !", line)
    print("  pieces:", *(len(q.decompose()) for q in (f, b, c)))
    # the cap lies on its rear edge, so that its arms bend along the layers
    printed = dict(front=O.front_down(f), back=O.back_down(b), cap=O.front_down(c).rotate([180, 0, 0]), dac_clamp=O.clamp_down(_DAC))
    for n, q in printed.items():
        P.save(q, "slim_" + n)
    return f, b, c, printed

if __name__ == "__main__":
    main()
