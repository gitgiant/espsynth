#!/usr/bin/env python3
"""A test enclosure for a Teensy 4.1 with its header pins soldered on, pointing down.

    tools/out/cadvenv/bin/python case/teensy.py         # writes case/out/teensy41*

Three parts: a base (the headers' plastic strips sit in two slots, flush with the underside, so the
pins stay free for jumpers or a breadboard), a snap-on lid (reset button, LEDs, card), and a tray
that covers the pins when nothing is plugged on them.

Into a case: four ears on the base take M3 heat-set inserts, at MOUNT (57 x 29 apart). Their holes go
right through, so the screws can come from either side: from the lid's side (behind a panel, the lid in
a cutout of it) or from below (on posts, taller than the pins and their plugs). Press the insert in
from the face away from the screw's head, so that the screw cannot pull it out.

mm. x from the board's USB edge, y from the edge with pins 0-12, z = 0 on the board's top face.
Board sizes: pjrc.com/teensy/dimensions_teensy41.png. NOMINAL (not in it): pin tails 1.5 above the
board, pins 6 below the plastic, the card socket's width and the LEDs' place (from PJRC's pictures).
"""
from manifold3d import Manifold, CrossSection
from panel import INSERT, circle, rect, save, save_3mf

L, W, PCB = 60.96, 17.78, 1.57       # the width is +-0.6
MID = W / 2
GX, GY = 0.3, 0.4                    # clearance round the board: ends, sides
WALL, THIN = 2.0, 1.0                # walls; what is left of the end walls at the USB and the card
STRIP = 2.54                         # the headers' plastic: its height, and its width from the edge
FLOOR = 2.5
UP, LID = 4.2, 1.6                   # room above the board (USB 3.07), lid
LIP, LIP_T, FIT = 2.2, 1.2, 0.15     # the lid's lip stops 2.0 above the board, over the pin tails
SNAP, SNAP_Z, SNAP_X = 0.5, 2.9, ((8.0, 20.0), (41.0, 53.0))
BUTTON, BUTTON_TOP = (42.93, MID), 2.5
PIN = 6.0                            # pins below the plastic
BOT = -PCB - FLOOR                   # the base's underside
X0, X1, Y0, Y1 = -GX - WALL, L + GX + WALL, -GY - WALL, W + GY + WALL

MOUNT = [(x, MID + s * 14.5) for x in (2.0, 59.0) for s in (-1, 1)]   # the inserts' middles
EAR = INSERT[0] + 4.4                # across an ear: 2.2 of wall round the insert

def ears(z0, z1, grow=0.0):
    """The ears' outline, joined to the base's side walls."""
    out = CrossSection()
    for x, y in MOUNT:
        wall = Y0 + 1 if y < MID else Y1 - 1
        out += circle(EAR + 2 * grow, x, y) + rect(EAR + 2 * grow, abs(wall - y), x, (wall + y) / 2)
    return out.extrude(z1 - z0).translate([0, 0, z0])

def box(x0, x1, y0, y1, z0, z1):
    return Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])

def shell(z0, z1, grow=0.0):
    return rect(X1 - X0 + 2 * grow, Y1 - Y0 + 2 * grow, (X0 + X1) / 2, MID, 2.5 + grow).extrude(z1 - z0).translate([0, 0, z0])

def end_recess(z0, z1):
    """Outside of both end walls, thinned so the cable's and the card's ends reach the board."""
    return (box(X0 - 1, -GX - THIN, MID - 6.75, MID + 6.75, z0, z1),
            box(L + GX + THIN, X1 + 1, MID - 7.5, MID + 7.5, z0, z1))

def ridge(x0, x1, y, side, size, z=SNAP_Z):
    """A 45 degree ridge along x, standing out of the plane y towards side (+1 or -1)."""
    tri = CrossSection([[(-0.2 * side, -size - 0.2), (size * side, 0), (-0.2 * side, size + 0.2)][::side]])
    return tri.extrude(x1 - x0).rotate([90, 0, 90]).translate([x0, y, z])

def base():
    b = shell(BOT, UP) + ears(BOT, UP) - box(-GX, L + GX, -GY, W + GY, -PCB, UP + 1)
    for y0, y1 in ((-GY, STRIP + 0.3), (W - STRIP - 0.3, W + GY)):
        b -= box(-GX, L + GX, y0, y1, BOT - 1, 0)
    b -= box(3, 47, MID - 4, MID + 4, -PCB - 0.8, 0)          # solder under the board
    b -= box(45, 60, MID - 5, MID + 5, -PCB - 1.9, 0)         # the memory chips' pads
    usb, card = end_recess(-PCB - 1.1, UP + 1)
    b -= usb
    b -= card ^ box(0, 99, -99, 99, -PCB, 99)
    b -= box(X0 - 1, 0, MID - 4.5, MID + 4.5, -0.3, UP + 1)   # USB, open upwards: the board drops in
    b -= box(L, X1 + 1, MID - 6.75, MID + 6.75, -0.2, UP + 1)
    for x, y in MOUNT:
        b -= circle(INSERT[0], x, y).extrude(UP - BOT + 2).translate([0, 0, BOT - 1])
    for x0, x1 in SNAP_X:
        b -= ridge(x0 - 0.4, x1 + 0.4, -GY, -1, SNAP + 0.05)
        b -= ridge(x0 - 0.4, x1 + 0.4, W + GY, 1, SNAP + 0.05)
    return b

def lid():
    a = shell(UP, UP + LID)
    for part in end_recess(UP - 1, UP + LID + 1):
        a -= part
    for y0, side in ((-GY + FIT, -1), (W + GY - FIT, 1)):
        a += box(2, L - 2, min(y0, y0 - side * LIP_T), max(y0, y0 - side * LIP_T), UP - LIP, UP + 0.1)
        for x0, x1 in SNAP_X:
            a += ridge(x0, x1, y0, side, SNAP)
    # a finger's notch over the card
    a -= Manifold.cylinder(9, 6.5, 6.5, 72).translate([X1, MID, UP - 3])
    # the button: a tongue cut free on three sides, thinned, with a nub on its end
    bx, by = BUTTON
    root, tip, half = bx - 17, bx + 3, 2.6
    a -= box(root, tip + 0.5, by - half - 0.5, by + half + 0.5, UP - 1, UP + 9)
    a += box(root - 0.5, tip, by - half, by + half, UP + LID - 1.0, UP + LID)
    a += Manifold.cylinder(UP + LID - 0.5 - BUTTON_TOP - 0.3, 1.5, 1.5, 48).translate([bx, by, BUTTON_TOP + 0.3])
    a -= box(43.0, 45.8, 3.4, 5.4, UP - 1, UP + 9)            # the LEDs
    for x in (8, 12, 16, 20):
        a -= box(x, x + 1.6, 4, W - 4, UP - 1, UP + 9)        # air
    for x in (27, 31, 35):
        for y in (3.2, W - 5.2):
            a -= box(x, x + 2.4, y, y + 2.0, UP - 1, UP + 9)
    return a

def tray():
    top, low = BOT + 3.0, BOT - PIN - 1.5
    t = shell(low - 1.6, top, 0.3 + 1.6) - shell(BOT, top + 1, 0.3)
    t -= box(-GX, L + GX, -GY, W + GY, low, BOT + 1)
    t -= ears(BOT, top + 1, 0.4)
    return t - box(X0 - 9, X0 + 0.5, MID - 6.75, MID + 6.75, -PCB - 1.1, 9)

def board():
    """The Teensy, for checking only."""
    b = box(0, L, 0, W, -PCB, 0) + box(-0.7, 5, MID - 4.03, MID + 4.03, 0, 3.07)
    b += box(47.5, L, MID - 6.3, MID + 6.3, 0, 1.9) + box(bx0 := BUTTON[0] - 1.5, bx0 + 3, MID - 1.1, MID + 1.1, 0, BUTTON_TOP)
    for y in (1.27, W - 1.27):
        b += box(0, L, y - 1.27, y + 1.27, -PCB - STRIP, -PCB)
        for i in range(24):
            x = 1.27 + 2.54 * i
            b += box(x - .32, x + .32, y - .32, y + .32, -PCB - STRIP - PIN, 1.5)
    return b

def main():
    b, a, t, pcb = base(), lid(), tray(), board()
    parts = dict(base=b, lid=a, tray=t, board=pcb)
    names = list(parts)
    for i, m in enumerate(names):
        assert m == "board" or len(parts[m].decompose()) == 1, f"{m} is in pieces"
        for n in names[i + 1:]:
            v = (parts[m] ^ parts[n]).volume()
            assert v < 0.01, f"{m} and {n} overlap by {v:.2f} mm3"
    assert UP - BOT > INSERT[1] + 1, "the ears are too short for the inserts"
    assert (a.translate([0, 0, 1.0]) ^ b).volume() > 0.5, "the lid does not snap"
    print("No overlaps; the lid's ridges hold.")
    flat = dict(base=b.translate([0, 0, -BOT]),
                lid=a.rotate([180, 0, 0]).translate([0, W, UP + LID]),   # outside face down
                tray=t.translate([0, 0, -(BOT - PIN - 3.1)]))
    for n, p in flat.items():
        assert abs(p.bounding_box()[2]) < 1e-6, n
        save(p, f"teensy41_{n}")
    save_3mf([(f"teensy41_{n}", p, 98.0, 85.0 + 34 * i) for i, (n, p) in enumerate(flat.items())], "teensy41")
    return parts, flat

if __name__ == "__main__":
    main()
