"""The matrix synth's case: the 32x8 matrix in the middle of the front, the ESP32 behind it, the power bank at the
back back. The matrix alone is on the face; the speaker, back in for ensemble (the user, 2026-12-24), plays out of the top. Run like panel.py; writes case/out/matrix_*.

Four printed parts: front (face and walls), divider (the ESP32's holder and pads for the matrix), tray (the power
bank's bay, open on the left) and the plate of the user's own ESP32 holder, whose lid is built into the divider.
Built as seen from the front: x from the left, y up, z from the face backwards; mirrored on the way out.

From the front, on the left: the ESP32's USB-C ports, and behind them the bank's three ports, USB-A lowest. A short
USB-A to C cable joins them outside. The bank's label faces the back.
The ESP32's parts face the bank and its pins the front. Its lower pin row (3V3 .. 5V, GND) is below the matrix, with
room for dupont plugs; the upper one is behind the matrix, with room for bare pins only. So all five wires of the
matrix go to the lower row: CLK moves from GPIO 21 to 12 (pins.h, XSMT the other way) when the case is put together.
"""
import numpy as np
import trimesh
from manifold3d import CrossSection, Manifold, Mesh
import panel as P
from panel import rect, circle, box3, INSERT

W, H, WL = 156.0, 80.0, 2.4        # outline; walls
CX, CY = W / 2, H / 2
MATRIX_DEEP = 15.0                 # front of the blocks to the back of the board: not measured; about 13 in shops' listings
PINS = 9.0                         # the ESP32's bare pins and header strips out of the holder's plate
BANK = (141.0, 68.0, 18.0)         # measured by the user: 17 to 18 thick
FIT = 0.6                          # the bank's play, in all
SX, SB, SP_FIT = 112.0, P.SPK["opening"], 0.3           # the speaker's middle; its body: along the ears (x), front to back (z here)
SP_WIRE = 2.3                      # behind it for its wire, and the divider's 2.0 more through a notch
SP_Z0 = P.T + SP_FIT
ZD0 = SP_Z0 + SB[1] + SP_WIRE
ZD1 = ZD0 + 2.0                    # the divider's back; 2.0 thick, as the holder's lid
ZF = ZD1 - P.ESP["stack"]          # the holder plate's front
assert ZF >= MATRIX_DEEP + PINS
BACK = 2.4
D = ZD1 + BANK[2] + FIT + BACK
MW, ML = P.ESP["module"]
HX, HY = WL + 0.2 + ML / 2, WL + 0.4 + MW / 2          # the holder's middle
BX0 = 2.6                                              # the bank's port end
A_FROM_EDGE, MID, IN_FROM_EDGE = 15.6, 33.8, 51.3      # the ports' middles from the USB-A side, from the user's photo (about 1)
M3 = [(W - 7.0, 7.5), (W - 7.0, H - 7.5)]              # M3 x 12 into M3 x 6 inserts
M2 = [(12.0, H - 3.2), (78.0, H - 3.2), (78.0, 3.2)]   # M2 x 12 into M2 x 4 inserts: beside the bank there is no room for M3
M2_HOLE = 2.8                                          # for the kit's 3.0 (2.7 lead-in) inserts: not tried yet
TONGUE = dict(y=57.0, w=12.0, long=42.0, slit=0.8, bump=1.2)   # holds the bank in: springs back as it passes; by the unused port
PADS = [(16, 50), (75, 30), (75, 50), (105, 50), (134, 30), (134, 50)]
PAD_GAP = 2.0                                          # for foam tape between the pads and the matrix

TOP = H - WL                                           # the top wall's inside; the speaker hangs from it
SP_FRONT = P.SPK["seat_min"]                           # its front, below that
GROOVE = (SP_FRONT + P.SPK["ear_z"] - 0.1, 3.8)        # for the ears: ear_t is a guess, so wide, with foam tape under them
AMP_AT, AMP_STAND, AMP_INSERT = (104.0, 22.0), 5.0, 4.0   # the amp's middle, I2S end to the left; M3 x 3 inserts, M3 x 6 and a washer

def outline(): return rect(W, H, CX, CY, P.CORNER)
def ring(): return outline() - rect(W - 2 * WL, H - 2 * WL, CX, CY, P.CORNER - WL)
def cyl(d, x, y, z0, z1): return circle(d, x, y).extrude(z1 - z0).translate([0, 0, z0])

def speaker_rails():
    """The speaker slides in from the back: its ears run in two grooves under the top wall."""
    half, ear, (g0, gw) = SB[0] / 2 + 0.35, P.SPK["ears"] / 2 + 0.4, GROOVE
    body, cuts = Manifold(), []
    for s in (-1, 1):
        x = lambda a, b: (SX + s * a, SX + s * b) if s > 0 else (SX - b, SX - a)
        z = (P.T - 0.01, ZD0 - 0.5)
        body += box3(*x(half, ear + 1.8), TOP - g0, TOP + 0.01, *z)
        body += box3(*x(ear, ear + 1.8), TOP - g0 - gw - 2.0, TOP, *z)
        body += box3(*x(half, ear + 1.8), TOP - g0 - gw - 2.0, TOP - g0 - gw, *z)
    d, pitch, round_ = P.SPK["grille"]
    zc, n = SP_Z0 + SB[1] / 2, int(round_ / pitch) + 1
    for j in range(-n, n + 1):
        for i in range(-n, n + 1):
            gx, gz = (i + (j % 2) / 2) * pitch, j * pitch * 3 ** 0.5 / 2
            if (gx * gx + gz * gz) ** 0.5 + d / 2 <= round_ / 2:
                cuts.append(Manifold.cylinder(WL + 2, d / 2, d / 2, 24).rotate([-90, 0, 0]).translate([SX + gx, TOP - 1, zc + gz]))
    return body, cuts

def speaker():
    k, y = P.SPK, TOP - SP_FRONT
    zc = SP_Z0 + SB[1] / 2
    return (box3(SX - SB[0] / 2, SX + SB[0] / 2, y - k["deep"], y, SP_Z0, SP_Z0 + SB[1])
            + box3(SX - k["ears"] / 2, SX + k["ears"] / 2, y - k["ear_z"] - k["ear_t"], y - k["ear_z"], zc - 4, zc + 4))

def amp():
    (x, y), (w, l, t) = AMP_AT, P.AMP["pcb"]
    z = ZD0 - AMP_STAND
    return box3(x - l / 2 - 5, x + l / 2 + 3, y - w / 2, y + w / 2, z - t - 10.4, z)

def amp_mount():
    (x, y), (w, l, t), (pitch, end) = AMP_AT, P.AMP["pcb"], P.AMP["holes"]
    z, body, cuts = ZD0 - AMP_STAND, Manifold(), []
    for s in (-1, 1):
        at = (x - l / 2 + end, y + s * pitch / 2)
        body += cyl(P.AMP["post"], *at, z, ZD0 + 0.01)
        cuts.append(cyl(INSERT[0], *at, z - 1, z + AMP_INSERT))
    return body + box3(x + l / 2 - 13, x + l / 2 - 9, y - 3, y - 0.5, z, ZD0 + 0.01), cuts      # a rest where its back is bare, as onebox.py

def front():
    window, (lip, lip_h) = P.cut_of("matrix", CX, CY), P.lip_of("matrix", CX, CY)
    body = (outline() - window).extrude(P.T) + ring().extrude(ZD0) + (lip - window).extrude(lip_h + 0.01).translate([0, 0, P.T - 0.01])
    inner = outline().extrude(ZD0)
    for x, y in M3: body += cyl(9.0, x, y, 1, ZD0) + (box3(x, W - 1, min(y, CY) if y < CY else y - 4.5, y + 4.5 if y < CY else H - 1, 1, ZD0) ^ inner)
    for x, y in M2: body += cyl(6.4, x, y, 1, ZD0) ^ inner
    for x, y in M3: body -= cyl(INSERT[0], x, y, ZD0 - 9, ZD0 + 1)
    for x, y in M2: body -= cyl(M2_HOLE, x, y, ZD0 - 9, ZD0 + 1)
    rails, holes = speaker_rails()
    body += rails
    for c in holes: body -= c
    # the ESP32's two USB-C ports: room for the plugs' bodies
    return body - box3(-1, WL + 0.1, HY - 13.0, HY + 13.0, ZF + 1.2, ZD0 + 1)

def ref(name, m):
    t = trimesh.load(P.REF / f"esp_holder_{name}.stl"); t.merge_vertices()
    return Manifold(Mesh(t.vertices.astype(np.float32), t.faces.astype(np.uint32))).transform(np.array(m, float))
def lid(): return ref("lid", [[-1, 0, 0, HX], [0, -1, 0, HY], [0, 0, -1, ZD1 - 2.0]])
def plate(): return ref("plate", [[-1, 0, 0, HX], [0, 1, 0, HY], [0, 0, 1, ZF + 3.5]])

def divider():
    body = outline().extrude(2.0).translate([0, 0, ZD0])
    body -= box3(HX - ML / 2 + 0.3, HX + ML / 2 - 0.3, HY - MW / 2 + 0.3, HY + MW / 2 - 0.3, ZD0 - 1, ZD1 + 1)
    body += lid()
    for x, y in PADS: body += box3(x - 3, x + 3, y - 3, y + 3, MATRIX_DEEP + PAD_GAP, ZD0 + 0.01)
    mount, holes = amp_mount()
    body += mount
    for c in holes: body -= c
    for s in (-1, 1): body += box3(SX + s * 11 - 2.5, SX + s * 11 + 2.5, TOP - 13, TOP - 6, ZD0 - SP_WIRE + 0.2, ZD0 + 0.01)   # keep the speaker in
    body -= box3(SX - 6, SX + 6, TOP - 17, TOP - 1, ZD0 - 1, ZD1 + 1)                                                     # its wire
    for x, y in M3: body -= cyl(3.4, x, y, ZD0 - 1, ZD1 + 1)
    for x, y in M2: body -= cyl(2.4, x, y, ZD0 - 1, ZD1 + 1)
    return body - box3(-1, WL + 0.1, HY - 13.0, HY + 13.0, ZD0 - 1, ZD1 + 1)

def tray():
    by = (BANK[1] + FIT) / 2
    full = outline().extrude(D - ZD1).translate([0, 0, ZD1])
    x1 = BX0 + BANK[0] + FIT
    body = full - box3(-1, x1, CY - by, CY + by, ZD1 - 1, D - BACK)
    body -= box3(x1 + 3, W - WL, CY - 24, CY + 24, ZD1 - 1, D - BACK)         # lighter right of the bank
    body -= box3(x1 - 1, W + 1, CY - 9, CY + 9, ZD1 + 4, D - BACK - 3)        # to push the bank out
    t = TONGUE
    y0, y1 = t["y"] - t["w"] / 2, t["y"] + t["w"] / 2
    for a, b in ((y0 - t["slit"], y0), (y1, y1 + t["slit"])): body -= box3(-1, t["long"], a, b, D - BACK - 1, D + 1)
    ramp = CrossSection([[(0, 0), (2.2, 0), (1.4, t["bump"]), (0.8, t["bump"])]]).extrude(t["w"])      # x, depth into the bay
    body += ramp.transform(np.array([[1, 0, 0, 0], [0, 0, 1, y0], [0, -1, 0, D - BACK + 0.01]], float))
    for pts, hole, head in ((M3, 3.4, 6.4), (M2, 2.4, 4.4)):
        for x, y in pts: body -= cyl(hole, x, y, ZD1 - 1, D + 1) + cyl(head, x, y, ZD1 + 3, D + 1)
    return body

def bank():
    r = 9.0
    return rect(BANK[0], BANK[1], BX0 + 0.3 + BANK[0] / 2, CY, r).extrude(BANK[2]).translate([0, 0, ZD1 + 0.3])
def matrix(): 
    pw, ph = P.PARTS["matrix"]["pcb"]
    return box3(CX - 64.5, CX + 64.5, CY - 16, CY + 16, 0, 9) + box3(CX - pw / 2, CX + pw / 2, CY - ph / 2, CY + ph / 2, 8, MATRIX_DEEP)
def plugs():   # the lower row's dupont plugs, and the upper row's bare pins
    return {"plugs": box3(HX - 28, HX + 28, HY - 14.0, HY - 11.4, ZF - 15.0, ZF), "pins": box3(HX - 28, HX + 28, HY + 11.4, HY + 14.0, ZF - 8.5, ZF)}

def bank_test():
    """The tray's left 46 mm: does the bank slide in, and do its plugs go in?"""
    return tray() ^ box3(-1, 46, -1, H + 1, ZD1 - 1, D + 1)

def speaker_test():
    """The front round the speaker: do its ears slide in, does its wire have room?"""
    return front() ^ box3(SX - 25, SX + 25, 60, H + 1, -1, ZD0 + 1)

def main():
    parts = {"front": front(), "divider": divider(), "tray": tray()}
    things = {"bank": bank(), "matrix": matrix(), "plate": plate(), "speaker": speaker(), "amp": amp(), **plugs()}
    everything = {**parts, **things}
    names, bad = list(everything), 0
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            v = (everything[a] ^ everything[b]).volume()
            if v > 0.5 and {a, b} not in ({"plate", "divider"},):   # the plate presses onto the lid
                bad += 1; print(f"  overlap: {a} and {b}, {v:.1f} mm3")
    print(f"case {W:g} x {H:g} x {D:g} mm, overlaps: {bad}")
    flip = lambda b, up: (b.mirror([1, 0, 0]) if not up else b.mirror([0, 0, 1])).translate([0, 0, 0])
    on_bed = {"front": flip(parts["front"], False), "divider": flip(parts["divider"], True), "tray": flip(parts["tray"], True),
              "bank_test": flip(bank_test(), True), "speaker_test": flip(speaker_test(), False)}
    for n, b in on_bed.items():
        x0, y0, z0, x1, y1, z1 = b.bounding_box()
        on_bed[n] = b.translate([-(x0 + x1) / 2, -(y0 + y1) / 2, -z0])
        assert len(b.decompose()) == 1, n
        P.save(on_bed[n], f"matrix_{n}")
    t = trimesh.load(P.REF / "esp_holder_plate.stl"); t.merge_vertices()
    pl = Manifold(Mesh(t.vertices.astype(np.float32), t.faces.astype(np.uint32))).translate([0, 0, 3.5])
    P.save_3mf([("matrix_front", on_bed["front"], 90, 212), ("matrix_divider", on_bed["divider"], 90, 128), ("matrix_tray", on_bed["tray"], 90, 44),
                ("esp_holder_plate", pl.rotate([0, 0, 90]), 200, 128)], "matrix_synth_case_v2")
    P.save_3mf([("matrix_bank_test", on_bed["bank_test"], 128, 128)], "matrix_bank_test_v1")
    P.save_3mf([("matrix_speaker_test", on_bed["speaker_test"], 128, 128)], "matrix_speaker_test_v1")
    return everything

if __name__ == "__main__":
    main()
