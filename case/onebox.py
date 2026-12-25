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
BACK_IN = 25.0        # the back panel's inside: the numpad's plate and its screws end at 23. The speaker's
                      # amp behind the e-ink needs 24 with its blue screw terminal. No battery (the user, 2026-12-23:
                      # USB power, or an outside power bank); one inside took 8 more
BACK_T = 3.0
# The back's screws: the user's M3 x 8 cap heads (5.5 wide, 3.0 tall), sunk flush. The back is too thin for
# that alone, so it is thicker by PAD round each screw, and the posts stop that much short of its inside:
# 1.8 under the head, then the whole of an M3 x 6 insert.
HEAD = (6.2, 3.2)     # counterbore: diameter, depth
PAD = 2.0
PAD_R, PAD_FIT = 4.2, 0.3
POST_TOP = BACK_IN - PAD
WIDE = 194.0          # was 182: 3 more on both sides of the speaker for its cable, and the same right of the numpad
                      # to keep it even (the user, 2026-12-24)
CLEAR = 0.2           # round the e-ink, each side: the best of 0.1-0.4 in the fit test, "very snug" (the user, 2026-12-24)
SKIN = 1.2            # face in front of the e-ink
CASE_W, CASE_H = P.EINK["case"]
EINK_T = 9.1          # with its back cover on
TOP_WALL, TOP_CLEAR = 1.2, 0.2  # the top wall over the e-ink is thin, so that its ports sit about 1.7 behind the
                      # outside (the user, 2026-12-23: flush; the gap below the e-ink gets the room instead)
RAIL = (1.6, 8.0)     # locating rails round the e-ink: thickness, z
EY = H - TOP_WALL - TOP_CLEAR - CASE_H / 2              # the e-ink's centre
# from the e-ink's centre, turned half round; checked against Elecrow's STEP 2026-12-23
USB_X, SD_X, BAT_X = 35.99, -37.69, 51.96
USB_Z = SKIN + 4.2
USB_HOLE = (14.0, 8.4)     # a plug's grip goes through the wall
SD_Z, SD_HOLE = SKIN + 3.9, (17.0, 7.8)      # the card and a fingernail
BAT_Z, BAT_HOLE = SKIN + 4.4, (8.0, 6.0)     # the battery's plug (SH1.0, 2 pins), pushed in from outside
DIAL_ROOM = 18.0           # half height kept free at the e-ink's left end for its dial and two buttons. They are
                           # shut in: the numpad does their job (the user, 2026-12-23)
# The back is one closed plate, flat outside (the user, 2026-12-24; it was open behind the numpad before).
# The numpad goes in from the front (the user, 2026-12-24): its top edge under a lip, then the bottom drops in. The lip
# is the face itself, reaching over the numpad's rim and under its keys: along the top, and a little down each side.
# So the numpad lies LIP["t"] + LIP["gap"] deeper than flush. Under a key pressed right down there is 2.0 to 2.3: the caps'
# lower edge is 5.41 above the numpad's top face (Keychron's model), and the travel 3.1 +- 0.3 (Keychron's page for the
# low-profile Milk POM switch). The switches stand 3.1 in from the edge, the knob 2.7: the lip must stay short of both. t: thickness. top, side: how far it reaches over the
# opening's edge (sides kept small, the user: 2.4 by 12 left no play for the tilt). down: how far down the sides; there its back slopes away by ramp, or the tilted numpad would hit it.
LIP = dict(t=1.2, gap=0.3, top=2.6, side=1.6, down=8.0, ramp=0.6)
# Supports under the platform, the only place that needs any: tree ones (the user, 2026-12-25; normal ones filled the
# pocket and could not be taken off), only from the bed, so none in the holes, and loose: a larger gap above and beside
# them, one thin interface layer.
TREE = dict(support_type="tree(auto)", support_on_build_plate_only="1", support_top_z_distance="0.3",
            support_interface_top_layers="1", support_interface_spacing="1", support_object_xy_distance="0.8")
SINK = LIP["t"] + LIP["gap"]
# The numpad by Keychron's model (K0-Max-US-Full-Model-20251031.stp), square to its top face: thickness at its lower and
# upper edge without the feet, the feet's height and places (x and y from the edges, from and to), corner radius, the
# switch's slider past the edge. panel.py's K0_FRONT was made from the page's "13.27 front", which is really the thick
# upper end: so the numpad sat 2 and more too deep in the first test print, and still about 2 on the bars.
K0 = dict(size=(99.0, 116.0), thick=(8.2, 13.3), feet=1.3, foot_x=(3.0, 13.0), foot_y=((2.6, 8.4), (107.9, 113.8)), r=4.5,
          slider=(4.5, 0.9, 3.95, 7.05))
# What it lies on: a solid platform, one piece with the case (the user, 2026-12-24, after the three bars, weak and badly
# printed, and a screwed-on plate). It hangs over the opening when printed, so it needs supports; their marks end up
# behind the numpad. The numpad stands on it on its rubber feet. t: thickness.
# hole: x from the middle, y, diameter, to push a stuck numpad out with the back off (the user, 2026-12-24); low
# down, because the bottom has to come out first.
BED = dict(t=3.0, hole=(0.0, 38.0, 28.0))
# Holes in the wall above the numpad, for its USB-C port and mode switch, reached with the back off (the user,
# 2026-12-24): place from the middle (panel.py, from Keychron's model) and width.
K0_HOLES = ((P.K0_USB, 14.0), (P.K0_SWITCH, 18.0))
# The speaker's amp, on the back behind the e-ink since the numpad's plate is closed (2026-12-24; behind the numpad
# before), upright, its terminal and speaker plug down, towards the speaker. Place: board's middle x, lower edge y. Heights: the
# blue terminal 8.8 (LCSC C474892, by its look and 3.5 pitch), the white plugs about 6, board 1.6.
AMP_AT, AMP_STAND = (52.0, 152.0), 1.5
AMP_TERM, AMP_PLUG = 8.8, 6.0
AMP_INSERT = 4.0      # hole for an M3 x 3 insert; M3 x 6 screws with a washer
SPK_Y = WALL + P.SPK["ear_pitch"] / 2 + P.SPK["post"] / 2 + 0.6      # the speaker's middle
POST = P.EP["back_posts"]

def layout(displays=False, low=59.0):
    """low: the lower knobs, clear of the speaker's upper ear with their pins turned up."""
    w = 200.0 if displays else WIDE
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

# The DAC board in the holder of the tub printed 2026-12-12, which fitted: parts and jack towards the face, the back
# with its solder joints (or pins) towards the back, the jack at the right end. A clamp on two screws holds it:
# panel.py's key, held by friction, did not (the user, 2026-12-24). In the holder's own coordinates y runs to the
# jack's wall, z up from the face's inside.
DAC_CLAMP = dict(x=(-28.0, -12.0), y=-12.0, post=8.0, plate=3.0, pinch=0.3)      # its M3 x 8 screws (holder's x, y) go
                      # into M3 x 6 inserts; pinch: the posts end this much below the board's top, so it is pressed
DAC_SNUG = 0.2        # from the board's edge to two ribs on the jack's wall, 0.8 without them. That and the clamp's own
                      # 0.3 gave about 1 of play (the user, 2026-12-24, test printed without inserts or screws)

# A round NFC sticker (25 or 30 mm) on the back panel's inside, to open the synth's web page (the user, 2026-12-24):
# x, y, the recess's diameter and depth. Between the right knobs, away from their metal; 2.4 of plastic behind it.
NFC = (169.75, 81.5, 31.0, 0.6)

def dac_frame(lay):
    """panel.py's frame; off: x and y of the holder's origin in the case."""
    d, f = P.DAC, P.dac_frame()
    f["ky1"] = f["by0"] - 0.05                       # the clamp's bar, closer to the board than panel.py's key
    f.update(off=(lay["size"][0] - WALL - 2.0 - f["bx1"], WALL + d["iy"], FACE))
    return f

def dac_in_case(b, f):
    """From the tub's coordinates to the case's. The case is mirrored on its way out (front_down), so it is
    mirrored here too: together they turn the tub's holder half round, as it was printed and fitted.
    panel.py's own dac_holder turns it instead, so it prints as a mirror image and the board doesn't fit."""
    return b.mirror([0, 1, 0]).translate(list(f["off"]))

def dac_holder(lay):
    d, f = P.DAC, dac_frame(lay)
    ix, iy, fl = d["ix"], d["iy"], d["fl"]
    bx, by0, y0, top = f["bx"], f["by0"], f["ky0"] - 2.15, f["pt"] + 1.5
    b = box3(-ix - 2.0, f["bx1"] + 2.0, y0, iy + 0.5, -0.1, fl)                # the shelf, into the wall
    b += box3(-ix - 2.0, -ix, y0, iy + 0.5, 0, top)                             # the far end's wall
    for f0, f1, g0, g1 in ((0, 1.9, 0, 3.8), (0, 1.9, 8.5, 13), (25.3, 28.1, 0, 2.2), (26.3, 28.5, 15.7, 17)):
        b += box3(bx - f1, bx - f0, by0 + g0, by0 + g1, fl - 0.1, f["pz"])       # bare spots on the board
    b += box3(f["jx"] - 3.0, f["jx"] + 3.0, by0 + 5.0, f["by1"], fl - 0.1, fl + d["lift"] - 0.3)     # under the jack
    for a in (30.0, 14.0):
        b += box3(bx - a, bx - a + 4.0, f["by1"] + DAC_SNUG, iy + 0.1, fl - 0.1, f["pt"])        # see DAC_SNUG
    b += box3(f["bx1"], f["bx1"] + 2.1, y0, iy + 0.5, 0, top)                   # end stop, on the case's wall
    c, low = DAC_CLAMP, f["pt"] - DAC_CLAMP["pinch"]
    b += box3(-ix - 0.1, f["bx1"] + 2.0, y0, f["ky0"] - 0.15, 0, low)           # backs the clamp when a plug is pushed in
    for x in c["x"]:
        b += Manifold.cylinder(low + 0.1, c["post"] / 2, c["post"] / 2, 48).translate([x, c["y"], -0.1])
        b += box3(x - 3.0, x + 3.0, c["y"], y0 + 0.1, 0, low)
    b -= box3(-ix - 3.0, f["bx1"] + 0.0, y0 - 0.1, f["ky1"], low, top + 1)      # the plate passes over the walls here
    for x in c["x"]:
        b -= Manifold.cylinder(P.INSERT_DEEP + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, c["y"], low - P.INSERT_DEEP])
    return dac_in_case(b, f)

def dac_cuts(lay):
    """The jack's hole through the bottom wall and the recess round it for the plug's grip."""
    d, f = P.DAC, dac_frame(lay)
    x, z = f["off"][0] + f["jx"], f["off"][2] + f["jz"]
    hole = Manifold.cylinder(WALL + 2, d["hole"] / 2, d["hole"] / 2, 48).rotate([90, 0, 0])
    grip = Manifold.cylinder(d["plug_deep"] + 1, d["plug_d"] / 2, d["plug_d"] / 2, 64).rotate([90, 0, 0])
    return [hole.translate([x, WALL + 1, z]), grip.translate([x, d["plug_deep"], z])]

def dac_clamp(lay):
    """Where it sits: a bar behind the board's inner edge, under a plate with two lips over the board."""
    c, f = DAC_CLAMP, dac_frame(lay)
    bx, pt, ky0, ky1 = f["bx"], f["pt"], f["ky0"], f["ky1"]
    x0, x1, z1 = -P.DAC["ix"] + 0.25, f["bx1"] - 0.25, pt + c["plate"]
    b = box3(x0, x1, ky0, ky1, P.DAC["fl"] + 0.2, pt + 0.1) + box3(x0, x1, ky0 - 1.5, ky1, pt, z1)
    b += box3(x0, c["x"][1] + 4.0, c["y"] - 4.0, ky0, pt, z1)
    b -= box3(bx - 25.3, bx - 1.8, ky1 - 0.8, ky1 + 1, pt + 0.1, z1 + 1)       # room for the nine pins' header, if it overhangs
    for a, e in ((bx - 28.1, bx - 25.3), (bx - 1.8, x1)):
        b += box3(a, e, ky1 - 0.1, f["by0"] + 2.0, pt, z1)
    for x in c["x"]:
        b -= Manifold.cylinder(c["plate"] + 2, 1.7, 1.7, 32).translate([x, c["y"], pt - 1])
    return dac_in_case(b, f)

def dac_board(lay):
    """The board and its jack, without clearance."""
    d, f = P.DAC, dac_frame(lay)
    b = box3(f["bx"] - d["board"][0], f["bx"], f["by0"], f["by1"], f["pz"] + 0.01, f["pt"] - 0.01)
    j = d["jack_d"] / 2
    b += box3(f["jx"] - 3.0, f["jx"] + 3.0, f["by0"] + 4.0, f["by1"], f["pz"] - d["jack_h"], f["pz"] + 0.02)
    b += Manifold.cylinder(2.5, j, j, 32).rotate([-90, 0, 0]).translate([f["jx"], f["by1"] - 0.1, f["jz"]])   # its nose
    return dac_in_case(b, f)

def spk_turned(b, lay):
    """From the speaker's own place at 0, 0 (ears left and right) to the case: bottom left, ears up and down,
    so that its 30.4 lies across the column left of the numpad."""
    x = (WALL + lay["size"][0] / 2 - lay["k0_side"]) / 2
    return b.rotate([0, 0, 90]).translate([x, SPK_Y, 0])

def back_screws(lay):
    """(x, y, kind): round posts (the right one was at y 34, in the way of the DAC's clamp: the user, 2026-12-24); "slim" are the ones beside the e-ink, in the top corners."""
    w = lay["size"][0]
    q = WALL + POST["d"] / 2 - 1.0
    return [(q, q, "post"), (w / 2 + 45.0, q, "post"), (w - q, 52.0, "post"),
            (q, 140.0, "post"), (w - q, 140.0, "post"), (5.0, H - 6.0, "slim"), (w - 5.0, H - 6.0, "slim")]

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

def k0_under(y):
    """Depth of the plane the numpad's feet stand on, at case y."""
    (a, b), d = K0["thick"], K0["size"][1]
    return SINK + a + K0["feet"] + (y - WALL - 0.6) * (b - a) / d

def numpad(lay, below=-0.05):
    """The K0 Max without its keys; below: how far its feet reach past nominal."""
    x, y = lay["size"][0] / 2, WALL + 0.6
    (kw, kd), f = K0["size"], K0["feet"]
    body = Manifold.hull_points([(x + dx, yy, z) for dx in (-kw / 2, kw / 2) for yy in (y, y + kd) for z in (SINK, k0_under(yy) - f)])
    for a, b in K0["foot_y"]:
        for sx in (-1, 1):
            body += Manifold.hull_points([(x + sx * (kw / 2 - q), yy, z) for q in K0["foot_x"] for yy in (y + a, y + b)
                                          for z in (k0_under(yy) - f - 1.0, k0_under(yy) + below)])
    body = body ^ rect(kw, kd, x, y + kd / 2, K0["r"]).extrude(40)
    sw, out, a, b = K0["slider"]
    return body + box3(x + P.K0_SWITCH - sw / 2, x + P.K0_SWITCH + sw / 2, y + kd - 1, y + kd + out, SINK + a, SINK + b)

def speaker(grow=0.0):
    """The speaker at 0, 0, for checking, or grown on its sides to cut its room out of a post."""
    s, z = P.SPK, P.spk_z()[0]
    bw, bh = s["opening"]
    e = s["ears"] / 2 + grow
    return (rect(bw + 2 * grow, bh + 2 * grow, 0, 0).extrude(s["deep"] + grow).translate([0, 0, z])
            + box3(-e, e, -4 - grow, 4 + grow, z + s["ear_z"], z + s["ear_z"] + s["ear_t"]))

def sloped(x0, x1, y0, y1, a, b):
    """A block between two planes parallel to the one the numpad's feet stand on, a and b behind it."""
    return Manifold.hull_points([(x, y, k0_under(y) + d) for x in (x0, x1) for y in (y0, y1) for d in (a, b)])

def pocket(lay, body):
    """The numpad's pocket in the case: walls, platform, lip, holes."""
    w = lay["size"][0]
    (pw, ph), kt = PARTS["k0"]["win"], PARTS["k0"]["wall"]
    x0, x1, ky = w / 2 - pw / 2, w / 2 + pw / 2, WALL + ph
    room = rect(pw, ph, w / 2, WALL + ph / 2, PARTS["k0"]["r"])
    block = rect(pw + 2 * kt, ph + 2 * kt, w / 2, WALL + ph / 2, PARTS["k0"]["r"] + kt).extrude(BACK_IN - 0.1).translate([0, 0, 0.1])
    body -= block ^ box3(x0 - 9, x1 + 9, WALL, ky + 9, FACE, BACK_IN + 1)       # panel.py's walls and bars
    block -= sloped(x0 - 9, x1 + 9, -9, ky + 9, BED["t"], 40.0)
    body = body + block - (room.extrude(BACK_IN) - sloped(x0 - 9, x1 + 9, -9, ky + 9, 0.0, 40.0))
    hx, hy, hd = BED["hole"]
    body -= Manifold.cylinder(BACK_IN, hd / 2, hd / 2, 96).translate([w / 2 + hx, hy, FACE])
    lt, top, side, down, ramp = (LIP[k] for k in ("t", "top", "side", "down", "ramp"))
    lip = box3(x0 - 1, x1 + 1, ky - top, ky + 1, 0, lt)
    for a, b in ((x0 - 1, x0 + side), (x1 - side, x1 + 1)):
        lip += Manifold.hull_points([(x, y, z) for x in (a, b) for y, z in
                                     ((ky, 0), (ky, lt), (ky - top, lt), (ky - down, lt - ramp), (ky - down, 0))])
    body += lip
    for dx, wide in K0_HOLES:                       # open to the back: a closed top would need supports in the hole
        body -= box3(w / 2 + dx - wide / 2, w / 2 + dx + wide / 2, ky, ky + kt + 0.5, FACE, BACK_IN)
    return body

# The user's next idea (2026-12-25): the numpad slides in from the case's lower edge, under a lip on the other three
# sides. First a frame to try only that: it is laid over the numpad on the table and pushed on from the top edge.
# t: as thick as the lip and its gap together (LIP), so the keys get no more room than in the case. left, right: two
# reaches to compare, the longer one away from the knob. deep: the walls' height beside the numpad, short of the switch's slider.
SLIDE = dict(t=1.5, left=1.6, right=2.4, top=2.4, deep=3.5, wall=2.4, flare=(0.8, 10.0))

# Printed (the user, 2026-12-25): no key touches either lip, but 100.2 wide leaves the numpad (99) too much play. slim.py's
# opening is SLIDE_W wide; slide_test() tries a tighter and a
# looser one: the upper end only, the same lip on both sides, stiffer arms.
SLIDE_W = 99.4       # one notch: "feels better, tighter" than 99.7 (the user, 2026-12-25)

def slide_frame(pw=None, ph=None):
    """Lip and walls round the numpad's left, upper and right edge; x from the middle, y from the opening's lower end."""
    c, (out, up) = SLIDE, SLIDE["flare"]
    if ph:
        c = dict(c, right=c["left"], wall=3.0)
    pw, ph = pw or PARTS["k0"]["win"][0], ph or PARTS["k0"]["win"][1]
    a, b, k = -pw / 2, pw / 2, c["wall"]
    outer = rect(pw + 2 * k, ph + k, 0, (ph + k) / 2, 2.0)
    lip = outer - P.CrossSection([[(a + c["left"], -1), (b - c["right"], -1), (b - c["right"], ph - c["top"]), (a + c["left"], ph - c["top"])]])
    inside = rect(pw, ph + 20, 0, ph / 2 - 10, PARTS["k0"]["r"])
    inside += P.CrossSection([[(a - out, -1), (b + out, -1), (b + out, 0), (b, up), (a, up), (a - out, 0)]])       # wider where it goes in
    return lip.extrude(c["t"]) + (outer - inside).extrude(c["t"] + c["deep"])

def slide_test(pw, marks, ph=40.0):
    """A short slide_frame; notches in its upper edge tell the pieces apart."""
    f = slide_frame(pw, ph)
    for i in range(marks):
        x = (i - (marks - 1) / 2) * 6.0
        f -= box3(x - 1.25, x + 1.25, ph + 1.5, ph + 4.0, -1, 10.0)
    return f

def shell(lay, dac=True, screws=True, spk=True):
    """Face and walls, one piece."""
    w, h = lay["size"]
    x0, y0, x1, y1 = envelope(lay)
    ex = lay["ex"]
    outline = rect(w, h, w / 2, h / 2, P.CORNER)
    window = rect(*P.EINK_CLIP["win"], w / 2, EY)
    body = P.solid(outline - window, lay["parts"], mirror=False)
    body += (outline - rect(w - 2 * WALL, h - 2 * WALL, w / 2, h / 2, 1.0)).extrude(BACK_IN)
    body = pocket(lay, body)
    # the e-ink's bay: a rail below, a short one at its left end; the top wall is the upper one
    t, rz = RAIL
    rails = rect(x1 - x0 + 2 * t, t, (x0 + x1) / 2, y0 - t / 2)
    rails += rect(t, y1 - y0 + 2 * t, x0 - t / 2, EY)
    if w - WALL - x1 > t:
        rails += rect(t, y1 - y0 + 2 * t, x1 + t / 2, EY)             # at its right end; the case's wall was close enough at 182
    rails -= rect(t + 2, 2 * DIAL_ROOM, x0 - t / 2, EY)               # the dial and buttons turn free inside
    rails -= rect(P.EP["header_gap"], t + 1, ex, y0 - t / 2)          # header plugs, below
    body += (rails ^ outline).extrude(rz)
    body -= box3(x0, x1, y0, y1, SKIN, BACK_IN + 1)
    # USB-C, SD card and battery plug, through the top wall
    for x, z, (hw, hh), rad in ((USB_X, USB_Z, USB_HOLE, 2.0), (SD_X, SD_Z, SD_HOLE, 1.5), (BAT_X, BAT_Z, BAT_HOLE, 1.0)):
        body -= rect(hw, hh, ex + x, 0, rad).extrude(h - y1 + 2).rotate([-90, 0, 0]).translate([0, y1 - 0.5, z])
    if spk and not lay["displays"]:
        mount, cuts = P.spk_mount((0.0, 0.0))
        bh, rb, wire = P.SPK["opening"][1], P.SPK["rib"], P.SPK["wire"]
        z = P.spk_z()[0]                            # a gap for the wire on both sides, whichever way it goes in
        mount -= box3(-wire / 2, wire / 2, -bh / 2 - rb - 1, -bh / 2, z, z + P.SPK["rib_h"] + 1)
        body += spk_turned(mount, lay)
        for c in cuts:
            body -= spk_turned(c, lay)
    if dac:
        body += dac_holder(lay) ^ outline.extrude(BACK_IN)
        for c in dac_cuts(lay):
            body -= c
    if screws:
        s, holes = posts(lay)
        s -= numpad(lay, 0.4)                       # one post stands behind the numpad
        if spk and not lay["displays"]:             # and one beside the speaker. Cut only the post: cut from the whole
            s -= spk_turned(speaker(0.4), lay)      # case, this made the speaker's own pocket 0.8 too wide (front v3)
        body += s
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
        for x, y in amp_holes():
            body += Manifold.cylinder(AMP_STAND + 0.1, 4.0, 4.0, 48).translate([x, y, BACK_IN - AMP_STAND])
        ax, ay = AMP_AT                             # bare rest under the speaker's end, clear of the terminal's pins
        body += box3(ax - 3.0, ax - 0.5, ay + 9.0, ay + 13.0, BACK_IN - AMP_STAND, BACK_IN + 0.1)
        for x, y in amp_holes():
            body -= Manifold.cylinder(AMP_INSERT + 0.1, P.INSERT[0] / 2, P.INSERT[0] / 2, 32).translate([x, y, BACK_IN - AMP_STAND - 0.1])
    if not lay["displays"]:
        x, y, d, deep = NFC
        body -= Manifold.cylinder(deep + 1.0, d / 2, d / 2, 96).translate([x, y, BACK_IN - 1.0])
    for x, y, kind in back_screws(lay):
        body += pad(x, y, kind).extrude(PAD + 0.1).translate([0, 0, POST_TOP])
        body -= Manifold.cylinder(20, POST["screw"] / 2, POST["screw"] / 2, 32).translate([x, y, z1 - 10])
        body -= Manifold.cylinder(HEAD[1] + 0.1, HEAD[0] / 2, HEAD[0] / 2, 48).translate([x, y, z1 - HEAD[1]])
    return body

def clamp_down(lay):
    """The DAC board's clamp as printed: its plate on the bed."""
    return dac_clamp(lay).rotate([180, 0, 0])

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
        out["speaker"] = spk_turned(speaker(), lay)
        for i, dx in enumerate((-1, 1)):            # M3 x 8 through the ears, heads on them
            px, z = dx * P.SPK["ear_pitch"] / 2, P.spk_z()[0] + P.SPK["ear_z"] + P.SPK["ear_t"]
            out[f"speaker screw {i + 1}"] = spk_turned(Manifold.cylinder(3.0, 2.75, 2.75, 32).translate([px, 0, z]), lay)
    out["DAC board"] = dac_board(lay)
    out["DAC clamp"] = dac_clamp(lay)
    return out

def way_in(lay):
    """The room each part sweeps on its way in, against the shell."""
    x0, y0, x1, y1 = envelope(lay, 0.2)
    o = {"e-ink from the back": box3(x0, x1, y0, y1, SKIN + 0.01, BACK_IN + 1),
         "dial from the back": box3(x0 - 2.25, x0 + 1, EY - 7.0, EY + 7.0, SKIN + 2.5, BACK_IN + 1),
         "buttons from the back": box3(x0 - 0.8, x0 + 1, EY - 16.6, EY + 16.6, SKIN + 2.9, BACK_IN + 1)}
    x0, y0, _, x1, y1, _ = dac_board(lay).bounding_box()
    f = dac_frame(lay)
    o["DAC board from the back"] = box3(x0, x1, y1 - P.DAC["board"][1], y1, FACE + f["pz"] + 0.01, 60)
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

def test_speaker():
    """The bottom left corner on its own: the speaker with its cable (the user, 2026-12-24)."""
    lay = layout()
    return lay, shell(lay) ^ box3(-1, lay["size"][0] / 2 - lay["k0_side"] + P.PARTS["k0"]["wall"] + 0.5, -1, 53.0, -1, BACK_IN + 1)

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
        ("sound to headphones", "#2e8b3d", 1.8, [(hx + 9, hy - 8, hz), (hx + 9, ch, hz + 3), (cr, ch, 13), (cr, 40, 13), (cr, 30, 18.6), (cr + 6, 20, 18.6)]),
        ("sound to speaker amp", "#d9822b", 1.6, [(hx - 9, hy - 8, hz), (hx - 9, ch, hz + 3), (cl + 10, ch, 13), (AMP_AT[0], AMP_AT[1] - 3.0, 18)]),
        ("amp to speaker", "#a5641f", 1.2, [(AMP_AT[0] - 7.0, AMP_AT[1] - 3.0, 18), (cl, ch + 3, 18), (cl, 60, 18), (cl - 3, 52, 18)]),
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
    jack = sh ^ box3(154.4 + w - 194.0, w - WALL, -1, 33.5, FACE, 17.0)     # only the holder, without the face and the side wall
    ring = shell(lay, dac=False, screws=False, spk=False) ^ box3(w / 2 - side - 0.8, w / 2 + side + 0.8, -1, WALL + PARTS["k0"]["win"][1] + PARTS["k0"]["wall"] + 2.0, -1, 19.5)
    ky = WALL + PARTS["k0"]["win"][1]
    strip = ring ^ box3(0, w, ky - 26.0, H, -1, 40.0)          # its upper end: lip, depth, the two holes, the supports
    return dict(eink=eink, numpad=pad, dac_knob=dac, dac=jack, pocket=ring, lip=strip)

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
        bb = stand_ins(lay)["DAC board"].bounding_box()
        r(bb[0] - 0.5, WALL, w - WALL, WALL + 23.6, "#d3ead0", "#3a7d34")
        t((bb[0] + bb[3]) / 2, 14.5, "DAC", 3.6)
        jx = dac_frame(lay)["off"][0] + dac_frame(lay)["jx"]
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
                head, sub = (("A. Four knobs", f"{WIDE:g} x {H:g} mm, {BACK_IN + BACK_T:g} deep") if not lay["displays"] else ("B. A number display above each knob", "200 x 206 mm"))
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
        k = clamp_down(lay)
        P.save(front_down(sh), "onebox_case")
        P.save(back_down(bk), "onebox_back")
        P.save(k, "onebox_dac_clamp")
        P.save_3mf([("onebox_case", at(front_down(sh), 128, 128), 0, 0),
                    ("dac_clamp", at(k, 128, 128 - H / 2 + EY), 0, 0)], "onebox_case", support=TREE)        # the DAC's clamp in the screen's window
        P.save_3mf([("onebox_back", at(back_down(bk), 128, 128), 0, 0)], "onebox_back", support=False)
        t = {n: front_down(b) for n, b in test_pieces(lay, sh).items()}
        for n, b in t.items():
            P.save(b, f"onebox_test_{n}")
        P.save_3mf([("dac_knob", at(t["dac_knob"], 118, 128), 0, 0), ("dac_clamp", at(k, 160, 128), 0, 0)], "onebox_test_1_dac_knob")
        P.save_3mf([("dac", at(t["dac"], 118, 128), 0, 0), ("dac_clamp", at(k, 165, 128), 0, 0)], "onebox_test_dac")
        f = front_down(slide_frame())
        P.save(f, "onebox_test_slide")
        P.save_3mf([("numpad_slide_frame", at(f, 128, 128), 0, 0)], "onebox_test_slide", support=False)
        two = [front_down(slide_test(99.4, 1)), front_down(slide_test(99.7, 2))]
        P.save_3mf([("one_notch_99_4", at(two[0], 128, 100), 0, 0), ("two_notches_99_7", at(two[1], 128, 156), 0, 0)],
                   "onebox_test_width", support=False)
        for q, n in zip(two, ("99_4", "99_7")):
            P.save(q, "onebox_test_width_" + n)
        P.save_3mf([("numpad_lip_strip", at(t["lip"], 128, 128), 0, 0)], "onebox_test_lip", support=TREE)
        P.save_3mf([("numpad_pocket", at(t["pocket"], 128, 128), 0, 0)], "onebox_test_pocket", support=TREE)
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
        P.save_3mf([("bottom", at(bottom, 128, 128), 0, 0), ("dac_clamp", at(k, 128, 185), 0, 0)], "onebox_test_bottom")
        corner = front_down(test_speaker()[1])
        P.save(corner, "onebox_test_speaker")
        P.save_3mf([("speaker", at(corner, 128, 128), 0, 0)], "onebox_test_speaker")
        P.save(front_down(top), "onebox_test_top")
        P.save_3mf([("top", at(front_down(top), 128, 128), 0, 0)], "onebox_test_top")
        P.save_3mf([("eink", at(t["eink"], 128, 212), 0, 0), ("numpad", at(t["numpad"], 76, 106), 0, 0),
                    ("dac_knob", at(t["dac_knob"], 170, 106), 0, 0), ("dac_clamp", at(k, 170, 50), 0, 0)], "onebox_test_all")

if __name__ == "__main__":
    main()
