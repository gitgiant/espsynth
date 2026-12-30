#!/usr/bin/env python3
"""The slim case with the e-ink upright (the user's pick, 2026-12-25): e-ink left, numpad right; one knob above the
numpad (the user, later that day: "we have some room for a knob").

    /tmp/cadvenv/bin/python case/tall.py          # writes case/out/tall_*

Built from slim.py's and onebox.py's parts; coordinates as there: mm, from the FRONT, x right, y up from the lower edge,
z into the case. The e-ink is turned a quarter to the left: its ports come out of the left side, its dial end is at the
bottom, its 2x10 header faces the numpad. Speaker, DAC (jack out of the top) and amp share the strip above the numpad.

The numpad drops in from the front (the user, 2026-12-25): its upper edge under a lip that ends up under the knob and the
circle, triangle, square and X keys, then its lower end. Behind, its lower edges rest on a lip along both side walls,
sloped as it is and 45 degrees underneath: printed as a slice (`tall_numpad`), "fits great" (the user, 2026-12-25). So the
back panel only closes the case. Before: slid in from below, put in from behind, rails on the back panel.
The back: rigid hooks into the right wall go in first, snaps hold the left edge (no room for screws there), four M3 x 8
the rest. Nothing needs supports.
"""
import onebox as O
import panel as P
import slim as S
from manifold3d import Manifold
from onebox import FACE, K0, K0_HOLES, LIP, NFC, SINK, SKIN, WALL
from panel import PARTS, box3, rect
from slim import BACK_IN, BACK_T, HEAD, KT, PAD_T, POST_R, PW, poly_x

# More room beside the e-ink's header than the first front had (10.4, the plugs take 8): "there needs to be more room for the
# eink wires, probably at least 5mm more" (the user, 2026-12-25, from the print).
WIRES = 6.0
# Deeper, front to back, by a rim on the back panel: the speaker pushed front and back apart ("at least 3 millimeters", the user,
# 2026-12-30, from the print). The front stays as printed, and so do the M3 x 8 screws: their heads sit 3 lower in the back.
DEEPER = 3.0
W, H = 174.0 + WIRES, 177.0
LEFT = 2.0                       # the left wall, by the ports: they sit 2.5 behind the outside
LOW, LONG = 2.0, 116.8            # the wall below the numpad, at the case's lower edge (the user's pick); its pocket's length
KY = LOW + LONG
NUM_Y = LOW + (LONG - K0["size"][1]) / 2         # the numpad's lower edge
CX = W - WALL - PW / 2
X0, X1 = CX - PW / 2, W - WALL
EC = (LEFT + 0.2 + O.CASE_H / 2, 4.0 + O.CASE_W / 2)      # the e-ink's middle
# The screen's opening: 0.5 (3 pixels) over the picture's edge (139.00 x 47.74) on each side. panel.py's leaves 1.5 round it,
# which showed as a white border in dark mode ("more front plate cover", the user, 2026-12-25).
WINDOW = (138.0, 46.74)
SPK_AT = (78.0 + WIRES, 151.0)
DAC_X = 131.6 + WIRES                    # right end of the DAC's holder
AMP_AT = (168.4 + WIRES, 133.2)          # lying down since the knob came: its board's right end (terminal), middle y; speaker plug to the left
# WH148 pots: x, y, where their pins point (quarter turns from down). Two in a row, or one level with the speaker.
KNOBS = {2: [(115.8 + WIRES, 134.2, 3), (149.2 + WIRES, 134.2, 2)], 1: [(150.0 + WIRES, 151.0, 0)], 0: []}[1]
# Marks round the knob (the user, 2026-12-26: "notches on front panel for indicators"): 0 to 10 over the pot's 300 degrees, its
# gap on the pins' side, so the pot goes in with its pins down. From 11.5 out: clear of a cap up to 23 across (20 assumed).
MARKS = dict(n=11, turn=300.0, r=(11.5, 14.5, 16.0), wide=1.0, deep=0.6)      # r: from, to, to for the first, middle and last
POSTS = [(65.2 + WIRES, 10.5), (65.2 + WIRES, 121.0), (137.0 + WIRES, H - 6.7), (W - 6.7, H - 6.7)]
HOOKS, HOOK_Z = (22.0, 100.0), 17.2
SNAPS = (20.0, 88.0, 157.0)      # y, on the left wall
# The first ones were 1.2 thick and bent themselves, across their layers: one broke (the user, 2026-12-26, "thinner than the
# other clips"). Now 3 thick with two braces each: they stay stiff, and the front's long side wall gives instead (under 1 %).
# The nubs' sockets in the front are as printed (SOCKET), so only the back is new.
SNAP = dict(t=3.0, low=11.0, nub=0.3, half=6.0, brace=(1.6, 4.0))
SOCKET = 0.5
NFC_AT = (30.0, 52.0)
DIAL = (7.0, 16.8)               # half widths kept free for the dial and for its two buttons

_DAC = dict(O.layout(), size=(100.0, O.H))
_NUM = dict(O.layout(), size=(2 * CX, O.H))
_EINK = dict(O.layout(), ex=0.0)

# One layer left over each screw's hole: the heads' recesses are on the bed, and without it the ring round the hole would
# start in mid-air. The screw pokes through it.
HEAD_SKIN = 0.2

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

def snap_nubs(grow=0.0, nub=SNAP["nub"]):
    """45 degrees both ways, so that the back's left edge clicks in and pulls out again."""
    n, z, out = nub + grow, SNAP["low"] + 1.6, Manifold()
    x, h = LEFT + 0.2, SNAP["half"] - 1.0 + grow
    for y in SNAPS:
        out += Manifold.hull_points([(x + dx, yy, z + dz) for yy in (y - h, y + h)
                                     for dx, dz in ((0.1, -1.1 - grow), (0.1, 1.1 + grow), (-n - 0.2, -0.2), (-n - 0.2, 0.2))])
    return out

def back_lips():
    """What the numpad rests on: along its pocket's side walls, 3 wide; its feet (1.3 deep, 3 in) stay clear. The right one
    makes room for the back panel's hooks."""
    b, tilt = Manifold(), (K0["thick"][1] - K0["thick"][0]) / K0["size"][1]
    for wall, s in ((X0, 1), (X1, -1)):
        pts = []
        for y in (LOW - 0.1, KY + 0.1):
            d = SINK + K0["thick"][0] + (y - NUM_Y) * tilt - (PW - K0["size"][0]) / 2          # at the wall
            pts += [(wall + s * q, y, d + z) for q, z in ((-0.5, -0.5), (3.0, 3.0), (3.0, 4.2), (-0.5, 4.8))]
        b += Manifold.hull_points(pts)
    for y in HOOKS:
        b -= box3(X1 - 3.5, X1, y - 5.6, y + 5.6, HOOK_Z - 2.0, BACK_IN + 1)
    return b

def front():
    outline = rect(W, H, W / 2, H / 2, P.CORNER)
    x0, y0, x1, y1, t, rz = LEFT, EC[1] - O.CASE_W / 2 - O.CLEAR, EC[0] + O.CASE_H / 2 + O.CLEAR, EC[1] + O.CASE_W / 2 + O.CLEAR, *O.RAIL
    ww, wh = WINDOW
    window = eink(rect(ww, wh, -P.EINK_CLIP["win_x"], O.EY).extrude(FACE + 1).translate([0, 0, -0.5]))
    b = outline.extrude(FACE) - window
    b += (outline - rect(W - LEFT - WALL, H - 2 * WALL, (LEFT + W - WALL) / 2, H / 2, 1.0)).extrude(BACK_IN)
    b += (rect(PW + 2 * KT, KY + KT, CX, (KY + KT) / 2, 2.0) ^ outline).extrude(BACK_IN)
    b -= box3(X0, X1, LOW, KY - LIP["top"], -1, FACE + 0.1) + box3(X0, X1, LOW, KY, LIP["t"], BACK_IN + 1)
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
    b -= box3(X0, X1, LOW, KY, FACE, BACK_IN + 1)    # nothing of a post in the numpad's way
    return b + back_lips() - knob_cuts() - hook_nubs(0.25) - snap_nubs(0.2, SOCKET)

def amp_place(b):
    """From onebox.py's place to here: a quarter turn, its speaker plug to the left."""
    dz = BACK_IN + DEEPER - S.AMP_STAND - O.BACK_IN + O.AMP_STAND
    return b.translate([-O.AMP_AT[0], -O.AMP_AT[1], dz]).rotate([0, 0, 90]).translate([*AMP_AT, 0])

def amp_holes():
    (pitch, end), length = P.AMP["holes"], P.AMP["pcb"][1]
    return [(AMP_AT[0] - length + end, AMP_AT[1] + d * pitch / 2) for d in (-1, 1)]

def knob_cuts():
    """The shafts' holes and the slots for the pots' locating tabs, either side."""
    (along, across), out = P.TAB_SLOT, Manifold()
    for x, y, turn in KNOBS:
        b = Manifold.cylinder(FACE + 1, P.POT_HOLE / 2, P.POT_HOLE / 2, 64).translate([0, 0, -0.5])
        for s in (-1, 1):
            b += box3(s * P.TAB_R - along / 2, s * P.TAB_R + along / 2, -across / 2, across / 2, FACE - P.TAB_DEPTH, FACE + 0.5)
        out += (b.rotate([0, 0, 90 * turn]) + knob_marks()).translate([x, y, 0])
    return out

def knob_marks():
    """Grooves in the face, round (0, 0)."""
    m, out = MARKS, Manifold()
    for i in range(m["n"]):
        far = m["r"][2 if i % (m["n"] // 2) == 0 else 1]
        out += box3(-m["wide"] / 2, m["wide"] / 2, m["r"][0], far, -0.1, m["deep"]).rotate([0, 0, m["turn"] * (0.5 - i / (m["n"] - 1))])
    return out

def dial():
    """The same marks on a ring that goes under the pot's nut, for a front printed without them."""
    b = Manifold.cylinder(1.2, 17.5, 17.5, 128) - Manifold.cylinder(3, P.POT_HOLE / 2, P.POT_HOLE / 2, 64).translate([0, 0, -1])
    return b - knob_marks()

def pots():
    """The pots behind the face, with their pins."""
    b = Manifold.cylinder(10.0, P.POT_BODY / 2, P.POT_BODY / 2, 64) + box3(-7.0, 7.0, -21.0, -7.0, 6.0, 8.0)
    return {f"knob {n + 1}": b.rotate([0, 0, 90 * turn]).translate([x, y, FACE + 0.01]) for n, (x, y, turn) in enumerate(KNOBS)}

def back(skin=HEAD_SKIN):
    inside = BACK_IN + DEEPER
    outline = rect(W, H, W / 2, H / 2, P.CORNER)
    rim = outline - rect(W - LEFT - WALL, H - 2 * WALL, (LEFT + W - WALL) / 2, H / 2, 1.0)
    solid, cut = [outline.extrude(BACK_T).translate([0, 0, inside]), rim.extrude(DEEPER + 0.1).translate([0, 0, BACK_IN])], []
    top = SKIN + O.EINK_T + 1.0                     # 1 of foam between pillar and e-ink
    for sx in (-1, 1):
        for sy in (-1, 1):
            solid.append(Manifold.cylinder(inside - top + 0.1, 4.0, 5.0, 32).translate([EC[0] + sx * 17.0, EC[1] + sy * 70.0, top]))
    for x in (EC[0] - 17.0, EC[0] + 17.0):          # stiffens the wide free part behind the e-ink
        solid.append(box3(x - 0.8, x + 0.8, EC[1] - 70.0, EC[1] + 70.0, inside - 4.0, inside + 0.1))
    for x, y in amp_holes():
        solid.append(Manifold.cylinder(S.AMP_STAND + 0.1, 4.0, 4.0, 48).translate([x, y, inside - S.AMP_STAND]))
        cut.append(Manifold.cylinder(O.AMP_INSERT + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, inside - S.AMP_STAND - 0.1]))
    solid.append(box3(AMP_AT[0] - 13.0, AMP_AT[0] - 9.0, AMP_AT[1] - 3.0, AMP_AT[1] - 0.5, inside - S.AMP_STAND, inside + 0.1))
    cut.append(Manifold.cylinder(NFC[3] + 1.0, NFC[2] / 2, NFC[2] / 2, 96).translate([*NFC_AT, inside - 1.0]))
    for y in HOOKS:
        solid.append(box3(X1 - 2.5, X1 - 0.3, y - 5.0, y + 5.0, HOOK_Z - 1.7, inside + 0.1))
        solid.append(box3(X1 - 0.4, X1 + 0.1, y - 5.0, y + 5.0, BACK_IN + 0.2, inside + 0.1))      # one with the rim
    for y in SNAPS:
        solid.append(box3(LEFT + 0.2, LEFT + 0.2 + SNAP["t"], y - SNAP["half"], y + SNAP["half"], SNAP["low"], inside + 0.1))
        solid.append(box3(LEFT - 0.1, LEFT + 0.3, y - SNAP["half"], y + SNAP["half"], BACK_IN + 0.2, inside + 0.1))    # one with the rim
        x, (wide, deep) = LEFT + 0.2 + SNAP["t"], SNAP["brace"]
        deep *= (inside - SNAP["low"]) / (BACK_IN - SNAP["low"])
        for a in (y - SNAP["half"], y + SNAP["half"] - wide):
            solid.append(Manifold.hull_points([(xx, yy, z) for yy in (a, a + wide) for xx, z in
                                               ((x - 0.1, SNAP["low"] + 0.6), (x - 0.1, inside + 0.1), (x + deep, inside + 0.1))]))
    solid += [hook_nubs(), snap_nubs()]
    seat = BACK_IN + BACK_T - HEAD[1]                 # under the screws' heads
    for x, y in POSTS:
        solid.append(pad(x, y).translate([0, 0, BACK_IN - PAD_T]))
        solid.append(Manifold.cylinder(DEEPER + 0.1, HEAD[0] / 2 + 1.6, HEAD[0] / 2 + 1.6, 48).translate([x, y, BACK_IN]) ^ outline.extrude(40))
        cut.append(Manifold.cylinder(12 - skin, O.POST["screw"] / 2, O.POST["screw"] / 2, 32).translate([x, y, seat - 12]))
        cut.append(Manifold.cylinder(inside + BACK_T - seat + 0.1, HEAD[0] / 2, HEAD[0] / 2, 48).translate([x, y, seat]))
    return stepwise(solid, cut)

def stand_ins():
    s = O.stand_ins(dict(_EINK, size=(181.0, O.H)))
    out = {n: eink(b) for n, b in s.items() if n in ("e-ink", "dial", "USB-C plug", "SD card", "battery plug", "header plugs")}
    out["DAC board"], out["DAC clamp"] = dac(O.dac_board(_DAC)), dac(O.dac_clamp(_DAC))
    out["numpad"] = O.numpad(_NUM).translate([0, NUM_Y - WALL - 0.6, 0])      # on the back lips
    sp, z = P.SPK, P.spk_z(S.SPK_INSERT)[0]
    (bw, bh), e2 = sp["opening"], sp["ears"] / 2
    out["speaker"] = spk(box3(-bw / 2, bw / 2, -bh / 2, bh / 2, z, z + sp["deep"])
                         + box3(-e2, e2, -4, 4, z + sp["ear_z"], z + sp["ear_z"] + sp["ear_t"]))
    out["amp"] = amp_place(O.amp())
    out.update(pots())
    return out

def snap_test(f, b):
    """One snap and its piece of the left wall, cut from the real parts. In the case the right wall's hooks keep the back
    from moving away from the snap; here a second wall and a stiff tab against it do."""
    y0, y1 = SNAPS[1] - 12.0, SNAPS[1] + 12.0
    box = (f ^ box3(0, LEFT, y0, y1, 0, BACK_IN)) + box3(0, 24.0, y0, y1, 0, 3.0) + box3(21.0, 24.0, y0, y1, 0, BACK_IN)
    lid = (b ^ box3(0, LEFT + 2.0, y0, y1, 0, 40)) + box3(1.0, 24.0, y0, y1, BACK_IN, BACK_IN + DEEPER + BACK_T)
    lid += box3(17.8, 20.8, y0 + 2, y1 - 2, SNAP["low"], BACK_IN + 0.1)
    return box, lid

def keys():
    """The key caps and the knob, pressed down, as the numpad stands in the case."""
    x, y, z = CX - 49.5, NUM_Y, SINK - 2.0
    return box3(x + 1.6, x + 97.4, y + 1.6, y + 95.0, z - 7, z) + box3(x + 21.0, x + 97.4, y + 95.5, y + 114.4, z - 7, z)

def drop_in(b, low=0.0):
    """Tilts the numpad in, upper edge first; the least overlap (mm3) with b at each angle, wherever it is moved."""
    pad, out = O.numpad(_NUM).translate([0, NUM_Y - WALL - 0.6, -0.02]) + keys(), []
    py = NUM_Y + K0["size"][1]
    for a in (14, 12, 10, 8, 6, 5, 4, 3, 2, 1.5, 1, 0.7, 0.4, 0.2, 0):
        t = pad.translate([0, -py, -SINK]).rotate([a, 0, 0]).translate([0, py, SINK])
        best = min(((t.translate([0, -dy * 0.2, dz * 0.2]) ^ b).volume(), dy, dz) for dy in range(-2, 20) for dz in range(-1, 4))
        out.append((a, round(best[0], 2), round(-best[1] * 0.2, 1), round(best[2] * 0.2, 1)))
    return out

def numpad_test(f):
    """The numpad's part of the real front (the user, 2026-12-25: tests are slices of the actual plate)."""
    return f ^ box3(59.6 + WIRES, W + 1, -1, 127.0, -1, 40)

def speaker_test(f):
    """The speaker's part of the real front."""
    x, y = SPK_AT
    return f ^ box3(x - 18.4, x + 17.0, y - 24.4, y + 24.4, -1, 40)

def wires_test(f):
    """The room beside the e-ink's header, from the real front: half the e-ink's bay, up to the case's upper left corner."""
    return f ^ box3(-1, X0 + 10.0, 68.0, H + 1, -1, 40)

def clip_strip(b):
    """A strip across the real back with one snap and one hook, to try on the printed front."""
    return b ^ box3(-1, W + 1, SNAPS[1] - 9.0, HOOKS[1] + 7.0, -1, 40)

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
    s.update({"front": f, "back": back(0.0)})      # without the skins the screws poke through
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
    for a, v, dy, dz in drop_in(f + b):
        if v > 0.3:
            bad.append(f"numpad tilted {a}: {v}")
    return bad

def main():
    f, b = front(), back()
    for n, q in (("front", f), ("back", b)):    # parts left unjoined count twice in the volume
        cut = sum(q.slice(0.05 + k * 0.1).area() for k in range(255)) * 0.1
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
    q = numpad_test(f)
    print("  numpad test:", len(q.decompose()), *(f"tilted {a}: {v}" for a, v, _, _ in drop_in(q) if v > 0.3))
    q = O.front_down(q)
    P.save(q, "tall_numpad")
    P.save_3mf([("numpad_slice", at(q, 128), 0, 0)], "tall_numpad", support=False)
    q = O.front_down(speaker_test(f))
    print("  speaker test:", len(q.decompose()))
    P.save(q, "tall_speaker")
    P.save_3mf([("speaker_pocket", at(q, 128), 0, 0)], "tall_speaker", support=False)
    q = wires_test(f)
    print("  wires test:", len(q.decompose()))
    P.save(O.front_down(q), "tall_wires")
    P.save_3mf([("wires_slice", at(O.front_down(q), 128), 0, 0)], "tall_wires", support=False)
    q = O.back_down(clip_strip(b))
    print("  clip strip:", len(q.decompose()))
    P.save(q, "tall_clip_strip")
    P.save_3mf([("clip_strip", at(q, 128), 0, 0)], "tall_clip_strip", support=False)
    P.save(O.front_down(dial()), "tall_dial")
    P.save_3mf([("dial", at(O.front_down(dial()), 128), 0, 0)], "tall_dial", support=False)
    P.save_3mf([("front", at(O.front_down(f), 128), 0, 0)], "tall_front", support=False)
    clamp = O.clamp_down(_DAC)
    P.save_3mf([("back", at(O.back_down(b), 110), 0, 0), ("dac_clamp", at(clamp, 222), 0, 0)], "tall_back",
               support=False, brim={"back": 8})    # it peeled off the bed without (the user, 2026-12-30)
    P.save_3mf([("snap_box", at(box, 111), 0, 0), ("snap_lid", at(lid, 145), 0, 0)], "tall_test_snap", support=False)
    return f, b, printed

if __name__ == "__main__":
    main()
