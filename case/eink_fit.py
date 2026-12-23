#!/usr/bin/env python3
"""A fit gauge for the e-ink's housing: four shallow frames in one plate, each a little looser.

    tools/out/cadvenv/bin/python case/eink_fit.py       # writes case/out/test_eink_fit.3mf

In the second onebox_test_top (0.5 a side, 0.3 at the ports' edge) it slid a little, so the user asked for
one like the speaker's (speaker_fit.py). The label on each frame is the room on EACH side, in mm. The e-ink
goes in screen down, as in the case; take the SD card and all plugs out first. The end walls are open in
the middle for its dial and buttons, whichever way round it goes in. The best number goes into onebox.py's
CLEAR and TOP_CLEAR.
"""
from manifold3d import CrossSection
from panel import EINK, OUT, box3, mesh_of, rect, save, save_3mf, text
from onebox import DIAL_ROOM, EINK_T, SKIN

GAPS = (0.1, 0.2, 0.3, 0.4)
W, H = EINK["case"]
LIP = 3.0                            # what the housing's front rests on
WALL, WALL_H = 1.6, 3.6              # as thick as the case's rails, lower to print faster
TAB, LETTER, RAISE = 12.0, 6.0, 0.6

def plate():
    """Lying as printed; returns the body and each frame's middle."""
    wide = W + 2 * max(GAPS) + 2 * WALL
    base, wall, tabs, middles = CrossSection(), CrossSection(), CrossSection(), []
    y = 0.0
    for g in GAPS:                                  # upwards, neighbours sharing a wall
        w, h = W + 2 * g, H + 2 * g
        cy = y + WALL + h / 2
        outer = rect(wide, h + 2 * WALL, 0, cy)
        base += outer - rect(w - 2 * LIP, h - 2 * LIP, 0, cy)
        wall += outer - rect(w, h, 0, cy) - rect(wide + 2, 2 * DIAL_ROOM, 0, cy)
        base += rect(TAB + 1, 14.0, wide / 2 + TAB / 2 - 0.5, cy, 2.0)
        tabs += text(f"{g:g}", LETTER, wide / 2 + TAB / 2, cy)
        middles.append((g, cy))
        y += h + WALL
    body = base.extrude(SKIN) + wall.extrude(SKIN + WALL_H)
    body += tabs.extrude(RAISE + 0.01).translate([0, 0, SKIN - 0.01])
    return body, middles

def check(body, middles):
    assert mesh_of(body).is_watertight and len(body.decompose()) == 1
    for g, cy in middles:
        e = box3(-W / 2, W / 2, cy - H / 2, cy + H / 2, SKIN, SKIN + EINK_T)
        dial = box3(-W / 2 - 2.35, W / 2 + 2.35, cy - 16.6, cy + 16.6, SKIN + 2.5, SKIN + 5.3)
        assert (body ^ (e + dial)).volume() < 0.01, g
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):          # and the walls are where the label says
            d = g + 0.03
            assert (body ^ e.translate([dx * d, dy * d, 0])).volume() > 0.01, g
            d = g - 0.03
            assert (body ^ e.translate([dx * d, dy * d, 0])).volume() < 0.01, g

def main():
    body, middles = plate()
    check(body, middles)
    save(body, "test_eink_fit")
    x0, y0, _, x1, y1, _ = body.bounding_box()
    assert max(x1 - x0, y1 - y0) < 250
    OUT.mkdir(exist_ok=True)
    save_3mf([("eink_fit", body.translate([-(x0 + x1) / 2, -(y0 + y1) / 2, 0]), 128.0, 128.0)], "test_eink_fit")

if __name__ == "__main__":
    main()
