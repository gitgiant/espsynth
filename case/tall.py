#!/usr/bin/env python3
"""The slim case with the e-ink upright (the user's pick, 2026-12-25): e-ink left, numpad right, no knobs.

    /tmp/cadvenv/bin/python case/tall.py          # writes case/out/tall_*

Built from slim.py's and onebox.py's parts; coordinates as there: mm, from the FRONT, x right, y up from the lower edge,
z into the case. The e-ink is turned a quarter to the left: its ports come out of the left side, its dial end is at the
bottom, its 2x10 header faces the numpad. Speaker, DAC (jack out of the top) and amp share the strip above the numpad.

The numpad slides in from below, its top flat with the face (the user, 2026-12-25): lips on the front at its left, upper
and right edge, the lower end open, and one lip behind it at the knob end only, between its feet. It is 5 thinner at its
lower end, which no fixed lip can follow, so a loose wedge() pushed in after it fills the slope and holds it up. Before:
clips at the lower end ("give up on the clip") and going in from behind (dropped).
The back: rigid hooks into the right wall go in first, snaps hold the left edge (no room for screws there), five M3 x 8
the rest. Nothing needs supports.
"""
import onebox as O
import panel as P
import slim as S
from manifold3d import Manifold
from onebox import FACE, K0, K0_HOLES, LIP, NFC, SKIN, WALL, k0_under
from panel import PARTS, box3, rect
from slim import BACK_IN, BACK_T, HEAD, KT, PAD_T, POST_R, PW, poly_x

W, H = 174.0, 177.0
LEFT = 2.0                       # the left wall, by the ports: they sit 2.5 behind the outside
KY = 118.8                       # the numpad's pocket ends here; open at the case's lower edge (the user's pick)
NUM_Y = KY - 0.3 - K0["size"][1]                 # the numpad's lower edge
CX = W - WALL - PW / 2
X0, X1 = CX - PW / 2, W - WALL
EC = (LEFT + 0.2 + O.CASE_H / 2, 4.0 + O.CASE_W / 2)      # the e-ink's middle
SPK_AT = (78.0, 151.0)
DAC_X = 131.6                    # right end of the DAC's holder
AMP_AT = (145.5, 129.1)          # board's middle x, lower edge of its plugs
POSTS = [(65.2, 10.5), (65.2, 121.0), (99.9, 134.3), (W - 6.7, H - 6.7), (W - 6.7, 134.3)]
HOOKS, HOOK_Z = (22.0, 100.0), 17.2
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
    p = Manifold.cylinder(top - FACE + 0.1, POST_R, POST_R, 48).translate([x, y, FACE - 0.1])
    hole = Manifold.cylinder(d + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, top - d])
    return p, hole + pad(x, y, O.PAD_FIT).translate([0, 0, top])

def pad(x, y, grow=0.0):
    return Manifold.cylinder(PAD_T + 0.1, O.PAD_R + grow, O.PAD_R + grow, 48).translate([x, y, 0])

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

REACH = LIP["side"]              # the front lip's, printed: no key touches it
SLOPE = (K0["thick"][1] - K0["thick"][0]) / K0["size"][1]
# The lip behind the knob end: half its width (the feet start 13 from the edges), how far down it reaches, its play.
CATCH = dict(half=33.5, reach=14.0, gap=0.2)
WEDGE = dict(half=25.0, long=56.0, out=8.0)      # out: what sticks out of the test piece when it just touches

def catch(x, top, rear):
    """The rear lip, from the plate behind (rear) up to the numpad's rear face; its lower edge sloped, to slide over."""
    z = O.SINK + K0["thick"][1] + CATCH["gap"]
    return poly_x([(top, rear), (top, z), (top - CATCH["reach"] + 3.0, z), (top - CATCH["reach"], z + 1.0), (top - CATCH["reach"], rear)],
                  x - CATCH["half"], x + CATCH["half"])

def wedge(x, low, rear, out=0.0):
    """Under the numpad's thin end, thin end first, between its feet: touches when out of it stick out below the numpad's
    lower edge (low), then 0.1 of thickness is 2.3 of way. The numpad lies against the front lip."""
    y0, y1 = low - out, low - out + WEDGE["long"]
    f = lambda y: LIP["t"] + K0["thick"][0] + (y - low) * SLOPE
    w = poly_x([(y0, f(y0)), (y1, f(y1)), (y1, rear), (y0, rear)], x - WEDGE["half"], x + WEDGE["half"])
    return w - poly_x([(y0 - 1, rear - 3.0), (y0, rear - 3.0), (y0 + 3.0, rear), (y0 + 3.0, rear + 1), (y0 - 1, rear + 1)], x - 12.0, x + 12.0)      # for a fingernail

SLEEVE = dict(t=2.4, rear=17.0, plate=1.8)

def sleeve():
    """The pocket on its own, for a test: x from its middle, y from the numpad's lower edge. The same section all along, so
    that it prints standing on its closed end, without supports. rear: 0.9 behind the thick end's feet."""
    c, a, top = SLEEVE, PW / 2, K0["size"][1] + 0.3
    z1 = c["rear"] + c["plate"]
    b = box3(-a - c["t"], a + c["t"], 0, top + c["t"], 0, z1) - box3(-a, a, -1, top, LIP["t"], c["rear"])
    b -= box3(-a + REACH, a - REACH, -1, top - LIP["top"], -1, LIP["t"] + 1)
    b += catch(0.0, top + 0.1, c["rear"] + 0.1)
    for s in (-1, 1):                               # wider where the numpad goes in
        b -= Manifold.hull_points([(s * (a + dx), y, z) for z in (LIP["t"], c["rear"]) for dx, y in ((-0.5, -0.1), (0.8, -0.1), (0.0, 6.0), (-0.5, 6.0))])
    for dx, wide in K0_HOLES:
        b -= box3(dx - wide / 2, dx + wide / 2, top - 0.1, top + c["t"] + 1, 3.0, 14.0)
    return b

def sleeve_check(b):
    pad = O.numpad(_NUM).translate([-CX, -WALL - 0.6, 0])
    kw, kd = K0["size"]
    caps = box3(-kw / 2 + 2.0, kw / 2 - 2.0, 1.4, kd - 3.0, -12, 1.5)
    side = (PW - kw) / 2 - 0.02
    for k in range(0, 125, 3):
        for dx in (-side, side):
            v = (pad + caps).translate([dx, -k, 0]) ^ b
            if v.volume() > 0.1:
                print(f"  ! sleeve, numpad {k} out: {v.volume():.2f}")
    w = wedge(0.0, 0.0, SLEEVE["rear"], WEDGE["out"])
    held = pad.translate([0, 0, -LIP["gap"]])
    print(f"  sleeve: pieces {len(b.decompose())}, wedge in sleeve {(w ^ b).volume():.2f}, in numpad {(w ^ held).volume():.2f}, "
          f"2 further {(w.translate([0, 2, 0]) ^ held).volume():.1f}")
    return w

def front():
    outline = rect(W, H, W / 2, H / 2, P.CORNER)
    x0, y0, x1, y1, t, rz = LEFT, EC[1] - O.CASE_W / 2 - O.CLEAR, EC[0] + O.CASE_H / 2 + O.CLEAR, EC[1] + O.CASE_W / 2 + O.CLEAR, *O.RAIL
    ww, wh = P.EINK_CLIP["win"]
    window = eink(rect(ww, wh, -P.EINK_CLIP["win_x"], O.EY).extrude(FACE + 1).translate([0, 0, -0.5]))
    b = outline.extrude(FACE) - window
    b += (outline - rect(W - LEFT - WALL, H - 2 * WALL, (LEFT + W - WALL) / 2, H / 2, 1.0)).extrude(BACK_IN)
    b += (rect(PW + 2 * KT, KY + KT, CX, (KY + KT) / 2, 2.0) ^ outline).extrude(BACK_IN)
    b -= box3(X0 + REACH, X1 - REACH, -1, KY - LIP["top"], -1, FACE) + box3(X0, X1, -1, KY, LIP["t"], BACK_IN + 1)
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
    b -= box3(X0, X1, -1, KY, FACE, BACK_IN + 1)    # nothing of a post in the numpad's way
    return b - hook_nubs(0.25) - snap_nubs(0.2)

def amp(z0=0.0):
    return O.amp().translate([AMP_AT[0] - O.AMP_AT[0], AMP_AT[1] - O.amp().bounding_box()[1], BACK_IN - S.AMP_STAND - O.BACK_IN + O.AMP_STAND])

def amp_holes():
    pitch, end = P.AMP["holes"]
    y = AMP_AT[1] + O.AMP_AT[1] - O.amp().bounding_box()[1]                 # the board's own lower edge
    return y, [(AMP_AT[0] + d * pitch / 2, y + P.AMP["pcb"][1] - end) for d in (-1, 1)]

def back():
    z1 = BACK_IN + BACK_T
    solid, cut = [rect(W, H, W / 2, H / 2, P.CORNER).extrude(BACK_T).translate([0, 0, BACK_IN]), catch(CX, KY - 0.3, BACK_IN + 0.1)], []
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
    out["numpad"] = O.numpad(_NUM).translate([0, NUM_Y - WALL - 0.6, -LIP["gap"]])      # held against the lip
    out["wedge"] = wedge(CX, NUM_Y, BACK_IN)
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

def key_rows():
    """Middles of the numpad's six rows, down from the visible screen's upper edge, and the screen's height."""
    upper = EC[1] - P.EINK_CLIP["win_x"] + 69.5
    top = NUM_Y + K0["size"][1] - 1.4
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
    side = (PW - K0["size"][0]) / 2 - 0.02
    for k in range(0, 125, 4):                      # on its way in, without the wedge
        for dx in (-side, side):
            v = s["numpad"].translate([dx, -k, LIP["gap"]])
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
    q = sleeve()
    w = sleeve_check(q)
    q, w = q.rotate([-90, 0, 0]), w.rotate([90, 0, 0])      # on the closed end; the wedge on its thick end
    P.save(q, "tall_sleeve")
    P.save(w, "tall_wedge")
    P.save_3mf([("numpad_sleeve", at(q, 128), 0, 0), ("wedge", at(w, 128).translate([0, 40, 0]), 0, 0)], "tall_sleeve", support=False)
    P.save_3mf([("snap_box", at(box, 111), 0, 0), ("snap_lid", at(lid, 145), 0, 0)], "tall_test_snap", support=False)
    return f, b, printed

if __name__ == "__main__":
    main()
