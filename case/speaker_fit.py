#!/usr/bin/env python3
"""A fit gauge for the speaker (panel.py's SPK): only the seat and a short wall, in several sizes.

    tools/out/cadvenv/bin/python case/speaker_fit.py    # writes case/out/test_speaker_fit*.3mf

The user's rough sizes (2026-12-22) are 30 by 27 to 30; SPK's body, an estimate from a photo,
was 29.0 x 32.2 with 0.8 clear all round, and its box came out a little too big. Each piece is one size with
one gap (the clearance on EACH side), both on its label: first number along the label, second across it.
The wall stands at the corners only: the ears and the wire pass through the open middles whichever way
round the speaker goes in, so no posts are needed.

Result of the first plate (2026-12-22): 30 x 28.5 gap 0.2 (opening 30.4 x 28.9) sits firmly, 30.4 right, a
small gap on the short side; 30 x 27 gap 0.5 (31 x 28) almost perfect, slightly loose, likely on the 31.
The second plate (OPENINGS) is labelled with the openings themselves, nothing added. Result: 30.4 x 28.3
"fits great"; it is SPK's opening now.
"""
from panel import OUT, SPK, box3, circle, mesh_of, rect, save_3mf, text

SIZES = ((30.0, 27.0), (30.0, 28.5), (30.0, 30.0))
GAPS = (0.2, 0.5)                    # on each side
OPENINGS = ((30.4, 28.3), (30.4, 28.6))     # the second plate: final openings, gap 0
FLOOR, WALL, WALL_H = 1.2, 2.0, SPK["rib_h"]
OPEN = 14.0                          # the wall's opening in the middle of each side; the ears are about 8 wide
SEAT = 1.0                           # the least seat left beside the round opening
RELIEF = 1.0                         # a round notch in each inner corner, for a sharp-cornered speaker
TAB, LETTER, RAISE = 15.0, 6.0, 0.6  # label: its depth, letter size, height of the letters
SPACE = 6.0                          # between pieces on the bed

def piece(size, gap):
    """Middle of the pocket at 0, 0; the label below it (towards -y); z = 0 on the bed."""
    w, h = (v + 2 * gap for v in size)
    ow, oh = w + 2 * WALL, h + 2 * WALL
    outer = rect(ow, oh, r=2.0)
    base = outer + rect(ow, TAB + 4, 0, -oh / 2 - TAB / 2 + 2, 2.0)
    wall = outer - rect(w, h) - rect(OPEN, oh + 2) - rect(ow + 2, OPEN)
    for sx in (-1, 1):
        for sy in (-1, 1):
            wall -= circle(RELIEF, sx * w / 2, sy * h / 2)
    base -= circle(min(SPK["cone"], min(size) - 2 * SEAT))
    body = base.extrude(FLOOR) + wall.extrude(WALL_H + 0.01).translate([0, 0, FLOOR - 0.01])
    for i, s in enumerate((f"{size[0]:g} x {size[1]:g}", f"gap {gap:g}" if gap else "opening")):
        t = text(s, LETTER, 0, -oh / 2 - 3.5 - 7.0 * i)
        x0, y0, x1, y1 = t.bounds()
        if x1 - x0 > ow - 3:                                       # a long label: smaller letters
            t = text(s, LETTER * (ow - 3) / (x1 - x0), 0, -oh / 2 - 3.5 - 7.0 * i)
            x0, y0, x1, y1 = t.bounds()
        assert x1 - x0 < ow - 2 and y0 > -oh / 2 - TAB + 0.5, f"label {s} does not fit"
        body += t.extrude(RAISE + 0.01).translate([0, 0, FLOOR - 0.01])
    return body

def check(body, size, gap, name):
    mesh = mesh_of(body)
    assert mesh.is_watertight and mesh.is_winding_consistent and len(body.decompose()) == 1, name
    down = (mesh.face_normals[:, 2] < -0.01) & (mesh.triangles_center[:, 2] > 0.001)
    assert not down.any(), f"{name} overhangs"
    w, h = size
    spk = box3(-w / 2, w / 2, -h / 2, h / 2, FLOOR, FLOOR + SPK["deep"])
    ear_z = FLOOR + SPK["ear_z"]
    for a, b in ((SPK["ears"] / 2, 4), (4, SPK["ears"] / 2)):      # the ears either way round
        assert (body ^ (spk + box3(-a, a, -b, b, ear_z, ear_z + SPK["ear_t"]))).volume() < 0.01, name
    d = gap + 0.05                                                 # and the wall is where the label says
    for dx, dy in ((d, 0), (-d, 0), (0, d), (0, -d)):
        assert (body ^ spk.translate([dx, dy, 0])).volume() > 0.01, name

def plate(sizes, gaps, file):
    pieces = []
    for j, gap in enumerate(gaps):
        for i, size in enumerate(sizes):
            name = f"speaker_{size[0]:g}x{size[1]:g}_" + (f"gap{gap:g}" if gap else "opening")
            body = piece(size, gap)
            check(body, size, gap, name)
            pieces.append((name, body, i, j))
    boxes = [b.bounding_box() for _, b, _, _ in pieces]
    px = max(b[3] - b[0] for b in boxes) + SPACE
    py = max(b[4] - b[1] for b in boxes) + SPACE
    placed = [(n, b, 128.0 + (i - (len(sizes) - 1) / 2) * px, 128.0 + TAB / 2 + ((len(gaps) - 1) / 2 - j) * py)
              for n, b, i, j in pieces]
    for (n, b, _, _), q in zip(pieces, boxes):
        print(f"  {n}: {q[3] - q[0]:.1f} x {q[4] - q[1]:.1f} x {q[5] - q[2]:.1f} mm")
    all_ = [b.translate([x, y, 0]).bounding_box() for _, b, x, y in placed]
    print(f"  plate {max(q[3] for q in all_) - min(q[0] for q in all_):.1f} x "
          f"{max(q[4] for q in all_) - min(q[1] for q in all_):.1f} mm, "
          f"{sum(b.volume() for _, b, _, _ in placed) / 1000:.1f} cm3; watertight, no overhangs")
    OUT.mkdir(exist_ok=True)
    save_3mf(placed, file)

def main():
    plate(SIZES, GAPS, "test_speaker_fit")
    plate(OPENINGS, (0.0,), "test_speaker_fit2")

if __name__ == "__main__":
    main()
