#!/usr/bin/env python3
"""The one-board case (layout H): the synth on the e-ink's own ESP32, the numpad on Bluetooth.

    tools/out/cadvenv/bin/python case/onebox.py          # writes case/out/onebox_*

Coordinates as in panel.py: mm, from the FRONT, x right, y up from the bottom edge, z into the case
from the front face. Every part is built in the case's place, so that they can be checked against each
other, and turned for printing on the way out. Sizes shared with panel.py come from there.

The e-ink is turned half round from panel.py's EINK (USB-C, SD card and battery socket up, header down,
dial on the LEFT). It goes in from the back onto a 1.2 lip and the back panel's four pillars hold it.
"""
import math
from manifold3d import Manifold, OpType
import panel as P
from panel import rect, circle, box3, PARTS

FACE, WALL = P.T, P.BOX_WALL
H = 206.0
BACK_IN = 25.0        # the back panel's inside: the numpad's bed ends at 20, the speaker's amp behind it takes
                      # 2 more (23 is enough without its blue screw terminal). No battery (the user, 2026-12-23:
                      # USB power, or an outside power bank); one inside took 8 more
BACK_T = 3.0
# The back's screws: the user's M3 x 8 cap heads (5.5 wide, 3.0 tall), sunk flush. The back is too thin for
# that alone, so it is thicker by PAD round each screw, and the posts stop that much short of its inside:
# 1.8 under the head, then the whole of an M3 x 6 insert.
HEAD = (6.2, 3.2)     # counterbore: diameter, depth
PAD = 2.0
PAD_R, PAD_FIT = 4.2, 0.3
POST_TOP = BACK_IN - PAD
CLEAR = 0.25          # round the e-ink; 0.5 (0.3 above) let it slide in the second print (the user, 2026-12-23)
SKIN = 1.2            # face in front of the e-ink
CASE_W, CASE_H = P.EINK["case"]
EINK_T = 9.1          # with its back cover on
TOP_WALL, TOP_CLEAR = 1.2, 0.25  # the top wall over the e-ink is thin, so that its ports sit about 1.7 behind the
                      # outside (the user, 2026-12-23: flush; the gap below the e-ink gets the room instead)
RAIL = (1.6, 8.0)     # locating rails round the e-ink: thickness, z
EY = H - TOP_WALL - TOP_CLEAR - CASE_H / 2              # the e-ink's centre
# from the e-ink's centre, turned half round; checked against Elecrow's STEP 2026-12-23
USB_X, SD_X, BAT_X = 35.99, -37.69, 51.96
USB_Z = SKIN + 4.2
USB_HOLE = (14.0, 8.4)     # a plug's grip goes through the wall
SD_Z, SD_HOLE = SKIN + 3.9, (17.0, 7.8)      # the card and a fingernail
BAT_Z, BAT_HOLE = SKIN + 4.4, (8.0, 6.0)     # the battery's plug (SH1.0, 2 pins), pushed in from outside
SNAPS = (160.0, 190.0)     # fingers of the back that click into the right wall: no room for a screw there
DIAL_ROOM = 18.0           # half height kept free at the e-ink's left end for its dial and two buttons. They are
                           # shut in: the numpad does their job (the user, 2026-12-23)
PUSH = (118.0, 32.0, 16.0)  # a finger's hole in the back (x, y, diameter): the numpad is pushed out from behind.
                           # It replaced a thumb notch in the bottom edge (the user, 2026-12-23)
# The speaker's amp, on the back behind the numpad (the user, 2026-12-23), upright between two of its bars, its
# terminal and speaker plug down, where the numpad is thinnest. Place: board's middle x, lower edge y. Heights: the
# blue terminal 8.8 (LCSC C474892, by its look and 3.5 pitch), the white plugs about 6, board 1.6.
AMP_AT, AMP_STAND = (60.0, 15.2), 1.5
AMP_TERM, AMP_PLUG = 8.8, 6.0
AMP_INSERT = 4.0      # hole for an M3 x 3 insert; M3 x 6 screws with a washer
# A magnet pair holds the numpad (the user, 2026-12-23: one pair of the big ones): its bottom is ABS, so one is glued
# under it and the other sits in a post on the back. All of the user's are 2 thick; the big ones are 10 or 20 across,
# not measured. 20 is strong, so the pair is kept MAG_GAP apart: less gap, more pull (0.4 for a pair of 10).
MAGNET, MAG_FIT, MAG_GAP = (20.0, 2.0), 0.3, 1.5     # (diameter, thickness), glue fit in the cup, left between the pair
MAG_AT = [(0.0, 77.0)]                               # from the case's middle; just above the bed's middle bar
SPK_Y = WALL + P.SPK["ear_pitch"] / 2 + P.SPK["post"] / 2 + 0.6      # the speaker's middle
POST = P.EP["back_posts"]

def layout(displays=False, low=59.0):
    """low: the lower knobs, clear of the speaker's upper ear with their pins turned up."""
    w = 200.0 if displays else 182.0
    k0 = (w / 2, WALL + PARTS["k0"]["win"][1] / 2)
    side = PARTS["k0"]["win"][0] / 2 + PARTS["k0"]["wall"]
    col = (w / 2 + side + w - WALL) / 2             # middle of the free column right of the numpad
    ys = (98.0, 44.0) if displays else (104.0, low)
    parts = [("k0", *k0)]
    for x in (w - col, col):
        for y in ys:
            parts.append(("potv" if displays else "pot", x, y))
            if displays:
                parts.append(("seg", x, y + 24.0))
    return dict(key="J" if displays else "H4", size=(w, H), parts=parts, ex=w / 2 + P.EINK_CLIP["win_x"],
                k0_side=side, displays=displays)

def dac_off(lay):
    """The DAC holder's far end wall is the case's right wall."""
    w = lay["size"][0]
    return (w - WALL - P.DAC["ix"], WALL + P.DAC["iy"], FACE)

def spk_turned(b, lay):
    """From the speaker's own place at 0, 0 (ears left and right) to the case: bottom left, ears up and down,
    so that its 30.4 lies across the column left of the numpad."""
    x = (WALL + lay["size"][0] / 2 - lay["k0_side"]) / 2
    return b.rotate([0, 0, 90]).translate([x, SPK_Y, 0])

def back_screws(lay):
    """(x, y, kind): round posts; "slim" is the one left of the e-ink, in the top corner."""
    w = lay["size"][0]
    q = WALL + POST["d"] / 2 - 1.0
    return [(q, q, "post"), (w / 2 + 45.0, q, "post"), (w - q, 34.0, "post"),
            (q, 140.0, "post"), (w - q, 140.0, "post"), (5.0, H - 6.0, "slim")]

def envelope(lay, c=CLEAR):
    ex = lay["ex"]
    return ex - CASE_W / 2 - c, EY - CASE_H / 2 - c, ex + CASE_W / 2 + c, EY + CASE_H / 2 + min(c, TOP_CLEAR)

def pad(x, y, kind, grow=0.0):
    """The back's thicker spot at a screw (grow: the room for it in the case), as a shape."""
    if kind == "post":
        return circle(2 * (PAD_R + grow), x, y)
    return circle(2 * (3.6 + grow), x, y)            # leaves the outer wall about 1 thick

def posts(lay):
    d, deep = P.INSERT
    ph = POST["h"]
    solids, holes = [], []
    for x, y, kind in back_screws(lay):
        r = POST["d"] / 2 if kind == "post" else 3.9
        p = Manifold.cylinder(ph - r, r, r, 48).translate([0, 0, POST_TOP - ph + r])
        p += Manifold.cylinder(r, 0.6, r, 48).translate([0, 0, POST_TOP - ph])
        p = p.translate([x, y, 0])
        solids.append(p)
        holes.append(Manifold.cylinder(deep + 1.0, d / 2, d / 2, 32).translate([x, y, POST_TOP - deep - 1.0 + 0.01]))
        holes.append(pad(x, y, kind, PAD_FIT).extrude(PAD + 1).translate([0, 0, POST_TOP]))
    return Manifold.batch_boolean(solids, OpType.Add), holes

SNAP_Z = 15.5
def ridge(x, y, wide, out):
    """A ridge along y on the plane x, standing out to the right, 45 degrees both ways."""
    return Manifold.hull_points([(x + dx, yy, SNAP_Z + dz) for yy in (y - wide / 2, y + wide / 2)
                                 for dx, dz in ((-0.4, -out - 0.4), (-0.4, out + 0.4), (out, 0.0))])

def numpad(lay, below=-0.05):
    """The K0 Max as a wedge; below: how far its underside reaches past nominal."""
    x, y = lay["size"][0] / 2, WALL + 0.6
    return Manifold.hull_points([(x + dx, y + dy, z) for dx in (-49.5, 49.5) for dy in (0, 116)
                                 for z in (0, P.k0_depth(dy + 0.6) + below)])

def speaker(grow=0.0):
    """The speaker at 0, 0, for checking, or grown on its sides to cut its room out of a post."""
    s, z = P.SPK, P.spk_z()[0]
    bw, bh = s["opening"]
    e = s["ears"] / 2 + grow
    return (rect(bw + 2 * grow, bh + 2 * grow, 0, 0).extrude(s["deep"] + grow).translate([0, 0, z])
            + box3(-e, e, -4 - grow, 4 + grow, z + s["ear_z"], z + s["ear_z"] + s["ear_t"]))

def shell(lay, dac=True, screws=True, spk=True):
    """Face and walls, one piece."""
    w, h = lay["size"]
    x0, y0, x1, y1 = envelope(lay)
    ex = lay["ex"]
    outline = rect(w, h, w / 2, h / 2, P.CORNER)
    window = rect(*P.EINK_CLIP["win"], w / 2, EY)
    body = P.solid(outline - window, lay["parts"], mirror=False)
    body += (outline - rect(w - 2 * WALL, h - 2 * WALL, w / 2, h / 2, 1.0)).extrude(BACK_IN)
    # panel.py's numpad pocket is open in the middle of its top for a USB-C plug. Here the numpad is wireless,
    # so that wall is closed again, all but the mode switch's place: the wires run right behind it
    kt, gap, ky = PARTS["k0"]["wall"], PARTS["k0"]["notch"], WALL + PARTS["k0"]["win"][1]
    guard = rect(gap + 2, kt, w / 2, ky + kt / 2).extrude(PARTS["k0"]["lip"]).translate([0, 0, FACE])
    guard -= box3(w / 2 + P.K0_SWITCH - 7, w / 2 + P.K0_SWITCH + 7, ky - 0.1, ky + kt - 0.8, 0, 11.0)
    body += guard
    # the e-ink's bay: a rail below, a short one at its left end; the top wall is the upper one
    t, rz = RAIL
    rails = rect(x1 - x0 + 2 * t, t, (x0 + x1) / 2, y0 - t / 2)
    rails += rect(t, y1 - y0 + 2 * t, x0 - t / 2, EY)
    rails -= rect(t + 2, 2 * DIAL_ROOM, x0 - t / 2, EY)               # the dial and buttons turn free inside
    rails -= rect(P.EP["header_gap"], t + 1, ex, y0 - t / 2)          # header plugs, below
    body += (rails ^ outline).extrude(rz)
    body -= box3(x0, x1, y0, y1, SKIN, BACK_IN + 1)
    # USB-C, SD card and battery plug, through the top wall
    for x, z, (hw, hh), rad in ((USB_X, USB_Z, USB_HOLE, 2.0), (SD_X, SD_Z, SD_HOLE, 1.5), (BAT_X, BAT_Z, BAT_HOLE, 1.0)):
        body -= rect(hw, hh, ex + x, 0, rad).extrude(h - y1 + 2).rotate([-90, 0, 0]).translate([0, y1 - 0.5, z])
    # grooves for the back's snaps
    for y in SNAPS:
        body -= ridge(w - WALL, y, 15.0, 0.8)
    if spk and not lay["displays"]:
        mount, cuts = P.spk_mount((0.0, 0.0))
        bh, rb, wire = P.SPK["opening"][1], P.SPK["rib"], P.SPK["wire"]
        z = P.spk_z()[0]                            # a gap for the wire on both sides, whichever way it goes in
        mount -= box3(-wire / 2, wire / 2, -bh / 2 - rb - 1, -bh / 2, z, z + P.SPK["rib_h"] + 1)
        body += spk_turned(mount, lay)
        for c in cuts:
            body -= spk_turned(c, lay)
    if dac:
        off = dac_off(lay)
        body += P.dac_holder(off) ^ outline.extrude(BACK_IN)
        left = off[0] - P.dac_frame(off)["bx1"] - 2.0                 # tie its left end to the numpad's wall
        if left - (w / 2 + lay["k0_side"]) < 3.0:
            body += box3(w / 2 + lay["k0_side"] - 0.1, left + 0.1, WALL - 0.1, WALL + 23.0, FACE - 0.1, FACE + 9.0)
        for c in P.dac_cuts(off):
            body -= c
    if screws:
        s, holes = posts(lay)
        body += s - numpad(lay, 0.4)                # one post stands behind the numpad
        body -= spk_turned(speaker(0.4), lay) if spk and not lay["displays"] else Manifold()
        for c in holes:
            body -= c
    return body

def pillars(lay):
    """Where the back panel presses on the e-ink's back cover."""
    return [(lay["ex"] + sx * 70.0, EY + sy * 17.0) for sx in (-1, 1) for sy in (-1, 1)]

def amp_holes():
    x, y = AMP_AT
    pitch, end = P.AMP["holes"]
    return [(x + d * pitch / 2, y + P.AMP["pcb"][1] - end) for d in (-1, 1)]

def amp():
    """The amp in its place: board, terminal (left, seen from the front, as its face looks forward), plugs."""
    x, y = AMP_AT
    bw, bl, bt = P.AMP["pcb"]
    z = BACK_IN - AMP_STAND - bt
    return (box3(x - bw / 2, x + bw / 2, y, y + bl, z, z + bt)
            + box3(x - bw / 2, x - bw / 2 + 8.0, y, y + 8.0, z - AMP_TERM, z)
            + box3(x - bw / 2 + 8.0, x + bw / 2, y - 1.0, y + 8.0, z - AMP_PLUG, z)
            + box3(x - 8.0, x + 8.0, y + bl - 8.0, y + bl + 5.0, z - AMP_PLUG, z))

def magnets(lay, on_pad):
    """The ones on the numpad or the ones in the back's posts, upright: x, y, front face's z."""
    d, t = MAGNET
    out = []
    for dx, y in MAG_AT:
        z = P.k0_depth(y - WALL + d / 2)      # its deepest edge
        out.append((lay["size"][0] / 2 + dx, y, z if on_pad else z + t + MAG_GAP))
    return out

def back(lay):
    w, h = lay["size"]
    z1 = BACK_IN + BACK_T
    body = rect(w, h, w / 2, h / 2, P.CORNER).extrude(BACK_T).translate([0, 0, BACK_IN])
    top = SKIN + EINK_T + 1.0                       # 1 mm of foam between pillar and e-ink
    for x, y in pillars(lay):
        body += Manifold.cylinder(BACK_IN - top + 0.1, 4.0, 5.0, 32).translate([x, y, top])
    lz = SKIN + EINK_T + 2.0                        # a ledge behind the e-ink that stiffens the thin top wall
    x0, _, x1, y1 = envelope(lay)
    body += box3(x0 + 1.0, x1 - 4.0, y1 - 2.0, y1, lz, BACK_IN + 0.1)
    if not lay["displays"]:
        d, t = MAGNET
        for x, y, z in magnets(lay, False):         # the cup is flush with its magnet
            body += Manifold.cylinder(BACK_IN - z + 0.1, d / 2 + 2.0, d / 2 + 1.6, 48).translate([x, y, z])
            body -= Manifold.cylinder(t + 0.1, (d + MAG_FIT) / 2, (d + MAG_FIT) / 2, 48).translate([x, y, z - 0.1])
        for x, y in amp_holes():
            body += Manifold.cylinder(AMP_STAND + 0.1, 4.0, 4.0, 48).translate([x, y, BACK_IN - AMP_STAND])
        ax, ay = AMP_AT                             # bare rest under the speaker's end, clear of the terminal's pins
        body += box3(ax - 3.0, ax - 0.5, ay + 9.0, ay + 13.0, BACK_IN - AMP_STAND, BACK_IN + 0.1)
        for x, y in amp_holes():
            body -= Manifold.cylinder(AMP_INSERT + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, BACK_IN - AMP_STAND - 0.1])
    for y in SNAPS:                                 # fingers that click into the right wall
        fx = w - WALL - 0.2
        body += box3(fx - 1.2, fx, y - 7, y + 7, SNAP_Z - 2.5, BACK_IN + 0.1)
        body += ridge(fx, y, 14.0, 0.6)
    if not lay["displays"]:
        px, py, pd = PUSH
        body -= Manifold.cylinder(BACK_T + 2, pd / 2, pd / 2, 64).translate([px, py, BACK_IN - 1])
        body -= Manifold.cylinder(1.01, pd / 2, pd / 2 + 1.0, 64).translate([px, py, z1 - 1.0])
    for x, y, kind in back_screws(lay):
        body += pad(x, y, kind).extrude(PAD + 0.1).translate([0, 0, POST_TOP])
        body -= Manifold.cylinder(20, POST["screw"] / 2, POST["screw"] / 2, 32).translate([x, y, z1 - 10])
        body -= Manifold.cylinder(HEAD[1] + 0.1, HEAD[0] / 2, HEAD[0] / 2, 48).translate([x, y, z1 - HEAD[1]])
    return body

def key(lay):
    return P.dac_key(dac_off(lay), BACK_IN)

# ---------------------------------------------------------------- the parts, for checking
def stand_ins(lay):
    """What goes in, as blocks in the case's place (nominal sizes, no clearance)."""
    w, h = lay["size"]
    ex = lay["ex"]
    x0, y0, x1, y1 = envelope(lay, 0.0)
    out = {"e-ink": box3(x0, x1, y0, y1, SKIN, SKIN + EINK_T),
           "dial": box3(x0 - 2.35, x0, EY - 6.6, EY + 6.6, SKIN + 2.5, SKIN + 5.3),
           "USB-C plug": box3(ex + USB_X - 6.25, ex + USB_X + 6.25, y1 + 0.3, h + 20, USB_Z - 3.4, USB_Z + 3.4),
           "SD card": box3(ex + SD_X - 5.5, ex + SD_X + 5.5, y1, y1 + 2.0, SKIN + 2.9, SKIN + 4.5),
           "battery plug": box3(ex + BAT_X - 2.5, ex + BAT_X + 2.5, y1, h + 8, BAT_Z - 1.9, BAT_Z + 1.9),
           "header plugs": box3(ex - 12.9, ex + 12.9, y0 - 8.0, y0, SKIN + 4.0, SKIN + 9.3)}
    out["numpad"] = numpad(lay)
    n = 0
    for k, x, y in lay["parts"]:
        n += 1
        if k.startswith("pot"):
            body = circle(P.POT_BODY, x, y).extrude(10.0).translate([0, 0, FACE + 0.01])
            lug = rect(8.0, 14.0, x, y + (14.0 if y < 80 else -14.0)) if k == "pot" else rect(14.0, 8.0, x + (14.0 if x < w / 2 else -14.0), y)
            out[f"knob {n}"] = body + lug.extrude(2.0).translate([0, 0, FACE + 6.0])
        if k == "seg":
            out[f"display {n}"] = rect(42.0, 24.0, x, y).extrude(1.6).translate([0, 0, FACE + 3.01])
            out[f"display {n} pins"] = rect(2.6, 11.0, x + 19.0, y).extrude(16.0).translate([0, 0, FACE + 3.01])
    if not lay["displays"]:
        out["amp"] = amp()
        d, t = MAGNET
        for on in (True, False):
            for i, (x, y, z) in enumerate(magnets(lay, on)):
                out[f"magnet {'on numpad' if on else 'in post'} {i + 1}"] = Manifold.cylinder(t - 0.02, d / 2, d / 2, 32).translate([x, y, z + 0.01])
        out["speaker"] = spk_turned(speaker(), lay)
        for i, dx in enumerate((-1, 1)):            # M3 x 8 through the ears, heads on them
            px, z = dx * P.SPK["ear_pitch"] / 2, P.spk_z()[0] + P.SPK["ear_z"] + P.SPK["ear_t"]
            out[f"speaker screw {i + 1}"] = spk_turned(Manifold.cylinder(3.0, 2.75, 2.75, 32).translate([px, 0, z]), lay)
    f, off = P.dac_frame(dac_off(lay)), dac_off(lay)
    bl, bw, bt = P.DAC["board"]
    b = box3(f["bx"] - bl, f["bx"], f["by0"], f["by1"], f["pz"] + 0.01, f["pt"] - 0.01)
    out["DAC board"] = b.rotate([0, 0, 180]).translate(list(off))
    return out

def way_in(lay):
    """The room each part sweeps on its way in, against the shell."""
    x0, y0, x1, y1 = envelope(lay, 0.2)
    o = {"e-ink from the back": box3(x0, x1, y0, y1, SKIN + 0.01, BACK_IN + 1),
         "dial from the back": box3(x0 - 2.25, x0 + 1, EY - 7.0, EY + 7.0, SKIN + 2.5, BACK_IN + 1),
         "buttons from the back": box3(x0 - 0.8, x0 + 1, EY - 16.6, EY + 16.6, SKIN + 2.9, BACK_IN + 1)}
    f, off = P.dac_frame(dac_off(lay)), dac_off(lay)
    bl = P.DAC["board"][0]
    o["DAC board from the back"] = box3(f["bx"] - bl, f["bx"], f["by0"], f["by1"], f["pz"] + 0.01, 60).rotate([0, 0, 180]).translate(list(off))
    return o

def check(lay, sh, bk):
    bad = []
    s = stand_ins(lay)
    def hit(a, b, what):
        v = (a ^ b).volume()
        if v > 0.5:
            box = (a ^ b).bounding_box()
            bad.append(f"{what}: {v:.0f} mm3 at " + " ".join(f"{q:.1f}" for q in box))
    names = list(s)
    for i, n in enumerate(names):
        hit(s[n], sh, f"{n} / case")
        hit(s[n], bk, f"{n} / back")
        for m in names[i + 1:]:
            if n.split(" pins")[0] != m.split(" pins")[0]:
                hit(s[n], s[m], f"{n} / {m}")
    for n, v in way_in(lay).items():
        hit(v, sh, n)
    hit(sh, bk, "case / back")
    z1 = BACK_IN + BACK_T                           # each screw meets nothing but its insert's hole
    for x, y, _ in back_screws(lay):
        shaft = Manifold.cylinder(8.0, 1.5, 1.5, 32).translate([x, y, z1 - HEAD[1] - 8.0])
        head = Manifold.cylinder(3.0, 2.75, 2.75, 32).translate([x, y, z1 - HEAD[1]])
        hit(shaft + head, sh, f"screw at {x:.0f},{y:.0f} / case")
        hit(shaft + head, bk, f"screw at {x:.0f},{y:.0f} / back")
    return bad

# ---------------------------------------------------------------- printing
def front_down(b):
    return b.mirror([1, 0, 0])

def back_down(b):
    return b.mirror([1, 0, 0]).rotate([0, 180, 0])

def at(b, x, y):
    """Standing on the bed, its middle at x, y."""
    x0, y0, z0, x1, y1, _ = b.bounding_box()
    return b.translate([x - (x0 + x1) / 2, y - (y0 + y1) / 2, -z0])

def test_bottom():
    """The bottom third at its full depth, with everything that goes there: the lower half of the numpad's
    pocket (two of its three bars), the speaker, the DAC with its jack, the lower knobs, four of the back's posts
    (the user, 2026-12-23)."""
    lay = layout()
    return lay, shell(lay) ^ box3(-1, lay["size"][0] + 1, -1, 70.0, -1, BACK_IN + 1)

def test_top():
    """The e-ink's bay with its three ports and the wiring gap down to the numpad's top wall. The first one
    (y from 92, with the upper knobs) was printed 2026-12-23: its ports sat 9 deep."""
    lay = layout()
    return lay, shell(lay, dac=False, screws=False, spk=False) ^ (
        box3(-1, lay["size"][0] + 1, 116.0, H + 1, -1, 14.0) + box3(-1, lay["size"][0] + 1, 116.0, 143.0, -1, 21.0))

# Wires, as paths from the header round the numpad: name, colour, radius (the bundle), points
def wires(lay):
    w = lay["size"][0]
    hx, hy, hz = lay["ex"], EY - CASE_H / 2, SKIN + 6.6     # the header's plugs come out downwards
    side = lay["k0_side"]
    cr, cl = w / 2 + side + 3.2, w / 2 - side - 3.2         # just outside the numpad's walls
    ch = hy - 13.0                                          # the channel between e-ink and numpad
    pots = [p for p in lay["parts"] if p[0].startswith("pot")]
    lx, rx, hi, lo = pots[0][1], pots[2][1], pots[0][2], pots[1][2]
    return [
        ("sound to headphones", "#2e8b3d", 1.8, [(hx + 9, hy - 8, hz), (hx + 9, ch, hz + 3), (cr, ch, 13), (cr, 40, 13), (cr + 9, 30, 13)]),
        ("sound to speaker amp", "#d9822b", 1.6, [(hx - 9, hy - 8, hz), (hx - 9, ch, hz + 3), (cl, ch, 13), (cl, 82, 16)]),
        ("knobs right", "#2f6fc4", 1.2, [(hx + 4, hy - 8, hz), (hx + 4, ch - 1.5, hz + 8), (rx + 5, ch - 1.5, 18), (rx + 5, lo + 12, 18), (rx, lo + 9, 11)]),
        ("knobs left", "#2f6fc4", 1.2, [(hx - 4, hy - 8, hz), (hx - 4, ch - 1.5, hz + 8), (lx - 5, ch - 1.5, 18), (lx - 5, lo + 12, 18), (lx, lo + 9, 11)]),
    ]

def tube(pts, r):
    out = Manifold()
    for a, b in zip(pts, pts[1:]):
        out += Manifold.batch_hull([Manifold.sphere(r, 16).translate(list(a)), Manifold.sphere(r, 16).translate(list(b))])
    return out

def test_pieces(lay, sh):
    """Cut out of the case itself, so what fits here fits there."""
    w = lay["size"][0]
    side = lay["k0_side"]
    eink = sh ^ box3(-1, w + 1, 144.0, H + 1, -1, 14.0)
    pad = shell(lay, dac=False, screws=False, spk=False) ^ box3(w / 2 - side - 2, w / 2 + side + 2, -1, 124.0, -1, 21.0)
    dac = sh ^ box3(w / 2 + side - 1.5, w + 1, -1, 68.0, -1, 40)
    return dict(eink=eink, numpad=pad, dac_knob=dac)

# ---------------------------------------------------------------- the mock-up
MONO = "font-family=\"'DejaVu Sans Mono', monospace\""
SANS = "font-family=\"'DejaVu Sans', sans-serif\""

def draw(lay, inside):
    """One view from the front, as SVG lines in mm; inside: what lies behind the face."""
    w, h = lay["size"]
    ex = lay["ex"]
    o = []
    def r(x0, y0, x1, y1, fill, stroke="none", rx=0.8, sw=0.4, dash=""):
        d = f'stroke-dasharray="{dash}"' if dash else ""
        o.append(f'<rect x="{x0:.2f}" y="{h - y1:.2f}" width="{x1 - x0:.2f}" height="{y1 - y0:.2f}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}" {d}/>')
    def c(x, y, rad, fill, stroke="none", dash=""):
        d = f'stroke-dasharray="{dash}"' if dash else ""
        o.append(f'<circle cx="{x:.2f}" cy="{h - y:.2f}" r="{rad}" fill="{fill}" stroke="{stroke}" stroke-width="0.4" {d}/>')
    def t(x, y, s, size=3.6, fill="#333", anchor="middle"):
        o.append(f'<text x="{x:.2f}" y="{h - y:.2f}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" {MONO}>{s}</text>')
    ink = "#161616"
    k0x, k0y = lay["parts"][0][1:]
    kw, kh = PARTS["k0"]["win"]
    x0, y0, x1, y1 = envelope(lay, 0.0)
    sx, ux, bx = ex + SD_X, ex + USB_X, ex + BAT_X
    if not inside:
        r(0, 0, w, h, "#3b3b3e", ink, 4)
        r(sx - 5.5, h, sx + 5.5, h + 0.6, "#8a4b2a", "none", 0.3)
        ww, wh = P.EINK_CLIP["win"]
        a, b = w / 2 - ww / 2, EY - wh / 2
        r(a, b, a + ww, b + wh, "#d8d7cf", ink, 0.6, 0.7)
        t(a + 5, b + wh - 8.5, "01 SAMPLE PATCH", 4.6, ink, "start")
        pts = " ".join(f"{a + 5 + i * 0.75:.2f},{h - (b + 24 + 8 * math.sin(i * 0.19) + 4 * math.sin(i * 0.6)):.2f}" for i in range(102))
        o.append(f'<polyline points="{pts}" fill="none" stroke="{ink}" stroke-width="0.6"/>')
        t(a + 5, b + 3.6, "A MIN OCT 3", 3.4, ink, "start")
        for i, v in enumerate((0.55, 0.3, 0.7, 0.85)):
            yy = b + wh - 11 - i * 9.3
            t(a + 93, yy - 1.2, str(i + 1), 3.2, ink)
            r(a + 97, yy - 1.3, a + 137, yy + 1.3, "none", ink, 0, 0.3)
            r(a + 97, yy - 1.3, a + 97 + 40 * v, yy + 1.3, ink, "none", 0)
        r(k0x - kw / 2, 3.2, k0x + kw / 2, 3.2 + kh, "#29292b", ink, 3)
        if not lay["displays"]:
            gd, gp, gr = P.SPK["grille"]
            for j in range(-8, 9):
                for i in range(-8, 9):
                    gx, gy = (i + (j % 2) / 2) * gp, j * gp * math.sqrt(3) / 2
                    if math.hypot(gx, gy) + gd / 2 <= gr / 2:
                        c((WALL + w / 2 - lay["k0_side"]) / 2 - gy, SPK_Y + gx, gd / 2, "#111")
        u = 18.0
        gx, gy = k0x - 2.625 * u, k0y + 3.125 * u
        for i, (ka, kb, kkw, kkh) in enumerate(P.K0_KEYS):
            qx, qy = gx + ka * u, gy - kb * u
            if i == 0:
                c(qx + u / 2, qy - u / 2, 7.6, "#8b8b86", "#555")
                continue
            r(qx + 0.7, qy - kkh * u + 0.7, qx + kkw * u - 0.7, qy - 0.7, "#bcbbb3", "none", 1.6)
            r(qx + 2.2, qy - kkh * u + 2.4, qx + kkw * u - 2.2, qy - 2.0, "#e9e8e1", "none", 1.2)
    else:
        r(0, 0, w, h, "#fbfbf9", "#3b3b3e", 4, 1.0)
        r(WALL, WALL, w - WALL, h - WALL, "none", "#aaa", 1, 0.3)
        r(x0, y0, x1, y1, "none", "#777", 0.5, 0.4, "2 1.4")
        t(x0 + 26, y0 + 7, "e-ink (in front)", 3.4, "#666")
        r(k0x - 49.5, 3.8, k0x + 49.5, 119.8, "none", "#777", 2, 0.4, "2 1.4")
        t(k0x + 15, 90, "numpad (in front)", 3.4, "#666")
        for a, b, lab in ((sx - 8.2, sx + 8.2, "SD card"), (ux - 4.5, ux + 4.5, "USB-C"), (bx - 2, bx + 2, "battery plug")):
            r(a, y1 - 7, b, y1, "#f6cdc5", "#a5331f")
            t((a + b) / 2 + (11 if lab == "battery plug" else -2 if lab == "USB-C" else 0), y1 - 11.5, lab, 3.4)
        r(ux - 6.2, y1 + 0.5, ux + 6.2, h + 5, "#cfdff5", "#1d4f91")
        t(ux, h + 7, "power", 3.4, "#1d4f91")
        r(ex - 12.8, y0 - 8, ex + 12.8, y0 + 16, "#f3de8a", "#7a5c00")
        t(ex, y0 + 7, "header", 3.4)
        if not lay["displays"]:
            sb = spk_turned(speaker(), lay).bounding_box()
            r((sb[0] + sb[3]) / 2 - 4, sb[1], (sb[0] + sb[3]) / 2 + 4, sb[4], "#fbe3c8", "#a5641f")
            r(sb[0], SPK_Y - P.SPK["opening"][0] / 2, sb[3], SPK_Y + P.SPK["opening"][0] / 2, "#fbe3c8", "#a5641f")
            t((sb[0] + sb[3]) / 2, SPK_Y - 1.2, "speaker", 3.6)
            (ax, ay), (bw, bl, _) = AMP_AT, P.AMP["pcb"]
            r(ax - bw / 2, ay, ax + bw / 2, ay + bl, "#fbe3c8", "#a5641f")
            t(ax, ay + bl / 2 - 1.2, "amp", 3.6)
            for x, y, _ in magnets(lay, False):
                c(x, y, MAGNET[0] / 2, "#c9ccd1", "#444")
            c(PUSH[0], PUSH[1], PUSH[2] / 2, "#fff", "#444")
            t(PUSH[0], PUSH[1] - 13, "push out", 3.4, "#444")
            t(w / 2, 62.0, "magnet", 3.4, "#444")
        bb = stand_ins(lay)["DAC board"].bounding_box()
        r(bb[0] - 0.5, WALL, w - WALL, WALL + 23.6, "#d3ead0", "#3a7d34")
        t((bb[0] + bb[3]) / 2, 14.5, "DAC", 3.6)
        jx = dac_off(lay)[0] - P.dac_frame(dac_off(lay))["jx"]
        r(jx - 2.6, -4, jx + 2.6, WALL, "#3a7d34", "#3a7d34")
        t(jx, -8, "headphones", 3.4, "#3a7d34")
        rx = w / 2 + lay["k0_side"] + 1.6
        o.append(f'<path d="M{ex + 6},{h - y0 + 8} V{h - 125} H{rx} V{h - 27}" fill="none" stroke="#3a7d34" stroke-width="0.9" stroke-dasharray="2.4 1.4"/>')
    n = m = 0
    for p in lay["parts"]:
        k, x, y = p
        if k.startswith("pot"):
            if inside:
                c(x, y, P.POT_BODY / 2, "none", "#777", "2 1.4")
            else:
                c(x, y, 7.5, "#141414")
                a = math.radians((-80, -30, 45, 100)[n])
                o.append(f'<line x1="{x + 2.5 * math.sin(a):.2f}" y1="{h - y - 2.5 * math.cos(a):.2f}" x2="{x + 6 * math.sin(a):.2f}" y2="{h - y - 6 * math.cos(a):.2f}" stroke="#ff6a13" stroke-width="1.3" stroke-linecap="round"/>')
                if not lay["displays"]:
                    t(x, y + 9.6, str(n + 1), 3.6, "#d8d7cf")
            n += 1
        if k == "seg":
            if inside:
                r(x - 21, y - 12, x + 21, y + 12, "#fff", "#777", 0.5, 0.4, "2 1.4")
                r(x + 17.5, y - 5.5, x + 20.5, y + 5.5, "#f3de8a", "#7a5c00", 0.3)
                t(x - 2, y - 1, "display", 3.4, "#666")
            else:
                r(x - 15.2, y - 7.2, x + 15.2, y + 7.2, "#160606", ink, 0.4)
                t(x, y - 3.7, ("&#160;440", "0.35", "&#160;&#160;72", "&#160;&#160;12")[m], 10.5, "#ff3b1f")
            m += 1
    return o

def mockup(path):
    """Front and inside, one SVG."""
    gap, top, row = 26.0, 34.0, H + 52.0
    lays = [layout()]              # layout(True), with displays, was dropped
    o = []
    for n, lay in enumerate(lays):
        x = 14.0
        o.append(f'<g transform="translate(0,{n * row})">')
        for inside in (False, True):
            w = lay["size"][0]
            if inside:
                head, sub = "Inside", ("Seen from the front, through the face" if not lay["displays"] else "Displays leave about 1.5 mm each side; pins bent back")
            else:
                head, sub = (("A. Four knobs", f"182 x 206 mm, {BACK_IN + BACK_T:g} deep") if not lay["displays"] else ("B. A number display above each knob", "200 x 206 mm"))
            o.append(f'<text x="{x}" y="14" font-size="8" font-weight="700" fill="#161616" {SANS}>{head}</text>')
            o.append(f'<text x="{x}" y="21.5" font-size="4.4" fill="#555" {SANS}>{sub}</text>')
            o.append(f'<g transform="translate({x},{top})">' + "".join(draw(lay, inside)) + "</g>")
            x += w + gap
        o.append("</g>")
    W, HH = x - gap + 14, len(lays) * row - 2
    path.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {HH}" width="{W * 2:.0f}" height="{HH * 2:.0f}"><rect width="100%" height="100%" fill="#e4e5e0"/>' + "\n".join(o) + "</svg>")

def main():
    mockup(P.OUT / "onebox_mockup.svg")
    for lay in (layout(), layout(True)):
        sh, bk = shell(lay), back(lay)
        print(f"Layout {lay['key']}, {lay['size'][0]:g} x {H:g} x {BACK_IN + BACK_T:g}:")
        for b in check(lay, sh, bk):
            print("  !", b)
        print("  pieces:", len(sh.decompose()), len(bk.decompose()))
        if lay["displays"]:
            continue                                # a mock-up only, until it is chosen
        k = key(lay)
        P.save(front_down(sh), "onebox_case")
        P.save(back_down(bk), "onebox_back")
        P.save(k, "onebox_dac_key")
        P.save_3mf([("onebox_case", at(front_down(sh), 128, 128), 0, 0)], "onebox_case")
        P.save_3mf([("onebox_back", at(back_down(bk), 128, 128), 0, 0)], "onebox_back")
        t = {n: front_down(b) for n, b in test_pieces(lay, sh).items()}
        for n, b in t.items():
            P.save(b, f"onebox_test_{n}")
        P.save_3mf([("dac_knob", at(t["dac_knob"], 118, 128), 0, 0), ("dac_key", at(k, 160, 128), 0, 0)], "onebox_test_1_dac_knob")
        P.save_3mf([("eink", at(t["eink"], 128, 128), 0, 0)], "onebox_test_2_eink")
        P.save_3mf([("numpad", at(t["numpad"], 128, 128), 0, 0)], "onebox_test_3_numpad")
        fl, top = test_top()
        whole = shell(fl, dac=False)
        for n, _, rad, pts in wires(fl):
            v = tube(pts, rad)
            hits = {m: round((v ^ q).volume()) for m, q in {"case": whole, "back": back(fl), **stand_ins(fl)}.items()}
            print(f"  wires, {n}: {sum(math.dist(a, b) for a, b in zip(pts, pts[1:])):.0f} mm,", {m: q for m, q in hits.items() if q > 0} or "clear")
        bottom = front_down(test_bottom()[1])
        P.save(bottom, "onebox_test_bottom")
        P.save_3mf([("bottom", at(bottom, 128, 128), 0, 0), ("dac_key", at(k, 128, 185), 0, 0)], "onebox_test_bottom")
        P.save(front_down(top), "onebox_test_top")
        P.save_3mf([("top", at(front_down(top), 128, 128), 0, 0)], "onebox_test_top")
        P.save_3mf([("eink", at(t["eink"], 128, 212), 0, 0), ("numpad", at(t["numpad"], 76, 106), 0, 0),
                    ("dac_knob", at(t["dac_knob"], 170, 106), 0, 0), ("dac_key", at(k, 170, 50), 0, 0)], "onebox_test_all")

if __name__ == "__main__":
    main()
