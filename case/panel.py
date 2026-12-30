#!/usr/bin/env python3
"""The synth's front panel: one description, drawn (SVG mock-ups) and printed (STL) from the
same numbers.

    tools/out/cadvenv/bin/python case/panel.py          # writes case/out/

Needs manifold3d, trimesh (with networkx and lxml for 3MF), numpy and matplotlib (for the letters):
    python3 -m venv tools/out/cadvenv && tools/out/cadvenv/bin/pip install manifold3d trimesh networkx lxml numpy matplotlib

Everything is in mm, seen from the FRONT (x right, y up). A part is printed front face down, so
the solids are mirrored left-right on the way out: load the STL as it is, do not flip it.
"""
from pathlib import Path
import json
import math
import re
import zipfile
import numpy as np
import trimesh
from manifold3d import Manifold, Mesh, CrossSection, JoinType, OpType
from matplotlib.textpath import TextPath
from matplotlib.font_manager import FontProperties

OUT = Path(__file__).parent / "out"

# ---------------------------------------------------------------- the numbers to tune
T = 3.0            # panel thickness
WALL = 1.2         # the lip round a window, on the back
CORNER = 4.0       # panel corner radius
SCREW = 3.4        # M3 clearance hole
SCREW_INSET = 6.0
DEBOSS = 0.6       # depth of the letters in the front face

# NOMINAL sizes: from listings and datasheets, not from the parts on the desk. The test fits
# are there to prove or correct them. Windows are the part plus the clearance given here.
POT_HOLE = 7.4     # the pots are WH148 (B10K, 6 mm knurled shaft, M7 bushing). Test fit: 7.4 right, 7.0 too tight on the thread
# The WH148's locating tab: a blind slot in the back, left and right of the hole so either way
# round fits. NOMINAL (7.8 mm out, 2.8 x 1.2 mm tab). Test fit: the tab drops in, but 3.8 across let the
# pot turn, so 3.0 now (tab + 0.2).
TAB_R = 7.8        # shaft centre to tab centre
TAB_SLOT = (2.2, 3.0)   # slot: along the radius, across it
TAB_DEPTH = 2.6    # leaves 0.4 mm of front face
POT_BODY = 17.0    # the can behind the panel
POT_CAP = 20.0     # knob cap, for spacing only
PARTS = {
    # MAX7219 4-in-1: four 32 x 32 LED blocks pass through the panel, their faces flush.
    # Test fit: 128.8 wide bowed the blocks. Measured: the four blocks with their gaps span 129.0, so
    # 129.4. The header on the right end pressed on the
    # lip too: the right lip wall is open where the header sits (side_notch: its height).
    "matrix": dict(win=(129.4, 32.4), lip=4.0, side_notch=28.0, pcb=(148.0, 32.4), name="MAX7219 32x8"),
    # TM1637 4-digit 0.36": the display body passes through; the board (42 x 24) stays behind.
    # Test fit: window good. The 90-degree header on the right lies flat on the panel's back; the user
    # bends the pins to point back, and HEADER is a shallow relief under the header's plastic strip.
    "seg":    dict(win=(30.4, 14.4), lip=3.0, side_notch=14.0, pcb=(42.0, 24.0), name="TM1637"),
    # OLED and strip: test fit failed (OLED window too short, a black bar along its bottom not counted;
    # strip window a little short). Left off the prototype; to be measured and fitted later.
    # SSD1309 2.42" OLED: the glass stays behind the panel; the window shows the lit area.
    "oled":   dict(win=(57.0, 29.5), lip=0.0, pcb=(71.0, 44.0), name='OLED 2.42"'),
    # ST7789 2.25" 76 x 284 strip: as the OLED.
    "strip":  dict(win=(57.0, 16.5), lip=0.0, pcb=(70.0, 23.0), name='ST7789 2.25"'),
    # Keychron K0 Max: drops into a pocket open to the front. 99 x 116 is Keychron's figure.
    # A 10 mm wall round it on the back (1.6 thick), open in the middle of the top for the USB-C
    # port and the switch (positions not measured, so the notch is wide).
    # The bed: the case top sits flush with the panel's front face, so its sloped underside (3 deg
    # typing angle, 13.27 mm at the front edge without keycaps: Keychron's figures) rests on BED_BARS
    # cross bars bridging the pocket, each at the depth the slope gives it. The wall grows to reach.
    "k0":     dict(win=(100.2, 117.2), lip=10.0, wall=1.6, notch=70.0, pcb=(100.2, 117.2), r=3.0, name="K0 Max"),
}
K0_FRONT, K0_ANGLE = 11.27, 3.0   # bed depth at the K0's front (bottom) edge, typing angle. Keychron says
# 13.27; the test print (2026-12-20) sat 2+ mm recessed at that, so the bars come up 2.0.
# Window 99.6 x 116.6 was tight at the top (had to flex the wall): now +0.6 each way.
BED_BARS, BAR_W, BAR_T, BAR_IN = 3, 5.0, 2.0, 7.0   # cross bars: count, width, thickness, inset from the ends

def k0_depth(dy):
    """Depth of the K0's underside from the panel's front face, dy mm up from its bottom edge."""
    return K0_FRONT + dy * math.tan(math.radians(K0_ANGLE))

def k0_bars(cx, cy):
    """The bed's cross bars as solids, in panel coordinates (z from the front face)."""
    w, h = PARTS["k0"]["win"]
    t = PARTS["k0"]["wall"]
    out = []
    for i in range(BED_BARS):
        dy = BAR_IN + i * (h - 2 * BAR_IN) / (BED_BARS - 1)
        z = k0_depth(dy)
        bar = rect(w + 2 * t, BAR_W, cx, cy - h / 2 + dy).extrude(BAR_T).translate([0, 0, z])
        out.append(bar)
    return out

PARTS["k0"]["lip"] = math.ceil(k0_depth(PARTS["k0"]["win"][1] - BAR_IN) + BAR_T - T)
# From Keychron's own model (K0-Max-US-Full-Model-20251031.stp, Keychron-Keyboards-Hardware-Design on
# GitHub): on the K0's top edge the USB-C is 8.5 left of the centre (seen from the front), its middle
# 5.2 behind the top face (the bezel's top, flush with ours), its mouth 1.7 in from the edge; the mode
# switch 29.5 right of the centre, its slider 1.2-8.3 behind the top face, 0.8 out past the edge.
K0_USB, K0_SWITCH = -8.5, 29.5     # x from the K0's centre
USB_ROOM = 30.0    # K0 top edge (USB-C in) to the pot bodies: room for the plug and cable
HEADER = (16.6, 21.5, 13.0, 1.0)   # seg header relief: x from, x to (from the window centre), height, depth
GAUGE = [6.2, 6.6, 7.0, 7.4, 7.8, 9.4, 9.8, 10.2, 12.2, 12.6]   # pot hole gauge, diameters

# ---------------------------------------------------------------- layouts
def cols(n, pitch, centre):
    return [centre + (i - (n - 1) / 2) * pitch for i in range(n)]

def layout_a():
    """Tall slab: everything on one panel."""
    w, h = 236.0, 250.0
    p = [("matrix", 80.0, 220.0), ("oled", 192.0, 220.0)]
    for x in cols(5, 44.0, w / 2):
        p += [("seg", x, 180.0), ("pot", x, 148.0)]
    p += [("k0", 12.0 + 49.8, 10.0 + 58.3), ("oled", 173.0, 102.0), ("strip", 173.0, 60.0)]
    spare = [(120.0, 10.0, 106.0, 30.0, "spare: pads / speaker")]
    return dict(key="A", title="Tall slab", size=(w, h), parts=p, spare=spare)

def layout_p():
    """Fitting prototype: only the parts whose test fits passed, all on the centre line. The
    displays and knobs share columns at an even pitch. The K0's USB-C plug goes in its top edge,
    behind the panel: USB_ROOM clear from there to the pot bodies."""
    w, h = 236.0, 250.0
    k0_top = 8.0 + PARTS["k0"]["win"][1]
    pot = math.ceil(k0_top + USB_ROOM + POT_BODY / 2)
    p = [("matrix", w / 2, 226.0)]
    for x in cols(5, 44.0, w / 2):
        p += [("seg", x, pot + 30.0), ("pot", x, pot)]
    p += [("k0", w / 2, k0_top - PARTS["k0"]["win"][1] / 2)]
    return dict(key="P", title="Fitting prototype", size=(w, h), parts=p, spare=[])

def layout_t():
    """Top of the prototype only (asked for on 2026-12-20): P's matrix, displays and knobs at the
    same spacing, the K0 and everything below the pot bodies cut off. A test print."""
    p, cut = layout_p(), 142.0
    w, h = p["size"]
    parts = [(k, x, y - cut) for k, x, y in p["parts"] if k != "k0"]
    return dict(key="T", title="Prototype, top", size=(w, h - cut), parts=parts, spare=[])

def layout_s():
    """Slim (asked for on 2026-12-20, after panel_T): no number displays (their pins would not fit
    side by side, and they told little). Stacked: matrix on top, five knobs in a row, the K0 centred
    below with USB_ROOM clear above it for a straight plug. As narrow as the matrix board allows."""
    edge = SCREW_INSET + POST / 2 + 1.5    # the matrix board clears the box's corner posts
    w = math.ceil(PARTS["matrix"]["pcb"][0] + 2 * edge)
    k0_top = 8.0 + PARTS["k0"]["win"][1]
    pot = math.ceil(k0_top + USB_ROOM + POT_BODY / 2)
    mat = pot + POT_BODY / 2 + 6.0 + PARTS["matrix"]["pcb"][1] / 2
    h = math.ceil(mat + PARTS["matrix"]["pcb"][1] / 2 + edge)
    # The knobs then go halfway between the K0's window and the matrix's (the user, 2026-12-20: their
    # wires run upwards). The panel keeps its size; the straight plug now has less room behind.
    pot = (k0_top + mat - PARTS["matrix"]["win"][1] / 2) / 2
    p = [("matrix", w / 2, mat)] + [("pot", x, pot) for x in cols(5, 32.0, w / 2)]
    p += [("k0", w / 2, k0_top - PARTS["k0"]["win"][1] / 2)]
    return dict(key="S", title="Slim", size=(w, h), parts=p, spare=[])

LAYOUTS = [layout_a, layout_p, layout_t, layout_s]   # A chosen by the user on 2026-12-19; P is its first print, cut down; T is P's top

# ---------------------------------------------------------------- 2D shapes
def rect(w, h, cx=0.0, cy=0.0, r=0.0):
    c = CrossSection.square([w - 2 * r, h - 2 * r], center=True)
    if r > 0:
        c = c.offset(r, JoinType.Round, 2.0, 48)
    return c.translate([cx, cy])

def circle(d, cx=0.0, cy=0.0):
    return CrossSection.circle(d / 2, 72).translate([cx, cy])

def union(shapes):
    out = CrossSection()
    for s in shapes:
        out = out + s
    return out

FONT = FontProperties(family="DejaVu Sans", weight="bold")

def text(s, size, cx, cy):
    """Letters as a shape, centred on (cx, cy). size is about 1.37 x the height of a digit."""
    polys = [p[:-1].tolist() for p in TextPath((0, 0), s, size=size, prop=FONT).to_polygons() if len(p) > 3]
    c = CrossSection.even_odd(polys)
    x0, y0, x1, y1 = c.bounds()
    return c.translate([cx - (x0 + x1) / 2, cy - (y0 + y1) / 2])

def cut_of(kind, cx, cy):
    if kind in ("pot", "potv"):
        return circle(POT_HOLE, cx, cy)
    d = PARTS[kind]
    return rect(*d["win"], cx, cy, d.get("r", 0.0))

def tab_slots(cx, cy, vertical=False):
    """Left and right of the hole; vertical: above and below it (part "potv"), so the pot's lugs and
    wires point left or right."""
    if vertical:
        a, b = TAB_SLOT
        return rect(b, a, cx, cy - TAB_R) + rect(b, a, cx, cy + TAB_R)
    return rect(*TAB_SLOT, cx - TAB_R, cy) + rect(*TAB_SLOT, cx + TAB_R, cy)

def sink(body, shape):
    """Cut a blind pocket TAB_DEPTH deep into the back of a plate."""
    return body - shape.extrude(TAB_DEPTH + 0.1).translate([0, 0, T - TAB_DEPTH])

def lip_of(kind, cx, cy):
    """The wall on the back that grips the part: (shape, height) or None."""
    d = PARTS.get(kind)
    if not d or not d["lip"]:
        return None
    w, h = d["win"]
    t, r = d.get("wall", WALL), d.get("r", 0.0)
    ring = rect(w + 2 * t, h + 2 * t, cx, cy, r + t if r else 0.0)
    if d.get("notch"):
        ring -= rect(d["notch"], 2 * t + 2, cx, cy + h / 2 + t / 2)
    if d.get("side_notch"):
        ring -= rect(2 * t + 2, d["side_notch"], cx + w / 2 + t / 2, cy)
    return ring, d["lip"]

def behind(kind, cx, cy):
    """The room a part takes behind the panel: x0, y0, x1, y1."""
    w, h = (POT_BODY, POT_BODY) if kind in ("pot", "potv") else PARTS[kind]["pcb"]
    return cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2

# ---------------------------------------------------------------- solids
def solid(outline, parts, labels=(), mirror=True):
    """A plate: front face on z = 0, cut through for each part, lips on the back, labels sunk in
    the front. Mirrored so that it reads right when turned over (mirror=False to add more first)."""
    cuts = union([cut_of(k, x, y) for k, x, y in parts])
    body = (outline - cuts).extrude(T)
    for k, x, y in parts:
        lip = lip_of(k, x, y)
        if lip:
            body += ((lip[0] ^ outline) - cuts).extrude(lip[1]).translate([0, 0, T])
    for k, x, y in parts:
        if k == "k0":
            for bar in k0_bars(x, y):
                body += bar
    pots = [tab_slots(x, y, k == "potv") for k, x, y in parts if k in ("pot", "potv")]
    if pots:
        body = sink(body, union(pots))
    x0, x1, hh, depth = HEADER
    heads = [rect(x1 - x0, hh, x + (x0 + x1) / 2, y) for k, x, y in parts if k == "seg"]
    if heads:
        body -= union(heads).extrude(depth + 0.1).translate([0, 0, T - depth])
    for lab in labels:
        body -= lab.extrude(DEBOSS + 0.1).translate([0, 0, -0.1])
    return body.mirror([1, 0, 0]) if mirror else body

def mesh_of(body):
    m = body.to_mesh()
    return trimesh.Trimesh(np.asarray(m.vert_properties)[:, :3], np.asarray(m.tri_verts), process=False)

SUPPORT = dict(enable_support="1", support_type="tree(auto)")   # every 3MF opens with supports on
# The user's Bambu Studio project settings (Bambu Lab A1 0.4 nozzle, 0.20mm Standard @BBL A1,
# Generic PLA @BBL A1), as its command line exported them (version 02.08.02.61), with SUPPORT set.
# Without a project file Bambu Studio keeps its own process settings, where support is off.
BAMBU_PROJECT = Path(__file__).parent / "bambu_a1.json"
BAMBU_APP = "BambuStudio-02.08.02.61"

def project_settings(support):
    """The print settings, with this file's own support settings in them too: the user sees these ones first."""
    if not isinstance(support, dict):
        return BAMBU_PROJECT.read_text()
    conf = json.loads(BAMBU_PROJECT.read_text())
    conf.update(support)
    changed = conf["different_settings_to_system"]
    changed[0] = ";".join(sorted({*changed[0].split(";"), *support}))
    return json.dumps(conf, indent=4)

def save_3mf(placed, name, support=True, brim=None):
    """One 3MF holding several parts: placed is a list of (name, body, x, y) on the bed. Laid out as
    Bambu Studio lays out its own (each part an object whose mesh is in 3D/Objects), so that the
    per-object settings in Metadata/model_settings.config are read when it is opened, and with a
    whole project settings file, so that the print settings themselves have support on. (Marked
    as Bambu Studio's without that file, it will not load the 3MF.) brim: width of an outer brim for the parts named."""
    ns = ('xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
          'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021" '
          'xmlns:p="http://schemas.microsoft.com/3dmanufacturing/production/2015/06" requiredextensions="p"')
    head = '<?xml version="1.0" encoding="UTF-8"?>\n'
    meshes, objs, items, settings = [], [], [], []
    for i, (n, body, x, y) in enumerate(placed):
        mesh = mesh_of(body)
        c = mesh.bounds.mean(axis=0)                  # Bambu keeps each mesh centred on its object
        mesh.apply_translation(-c)
        v = "".join(f'<vertex x="{a:.9g}" y="{b:.9g}" z="{c:.9g}"/>' for a, b, c in mesh.vertices)
        t = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in mesh.faces)
        mid, oid = 2 * i + 1, 2 * i + 2
        n1 = i + 1                                    # Bambu numbers its UUIDs from the object's place
        meshes.append((f"3D/Objects/object_{n1}.model",
                       f'<object id="{mid}" p:UUID="{n1:04x}0000-81cb-4c03-9d28-80fed5dfa1dc" type="model"><mesh>'
                       f'<vertices>{v}</vertices><triangles>{t}</triangles></mesh></object>'))
        objs.append(f'<object id="{oid}" p:UUID="{n1:08x}-61cb-4c03-9d28-80fed5dfa1dc" type="model"><components>'
                    f'<component p:path="/3D/Objects/object_{n1}.model" objectid="{mid}" '
                    f'p:UUID="{n1:04x}0000-b206-40ff-9872-83e8017abed1" transform="1 0 0 0 1 0 0 0 1 0 0 0"/>'
                    '</components></object>')
        items.append(f'<item objectid="{oid}" p:UUID="{oid:08x}-b1ec-4553-aec9-835e5b724bb4" '
                     f'transform="1 0 0 0 1 0 0 0 1 {x + c[0]:.4f} {y + c[1]:.4f} {c[2]:.4f}" printable="1"/>')
        keys = "".join(f'<metadata key="{k}" value="{val}"/>' for k, val in ({**SUPPORT, **support} if isinstance(support, dict) else SUPPORT if support else {"enable_support": "0"}).items())
        if n in (brim or {}):
            keys += f'<metadata key="brim_type" value="outer_only"/><metadata key="brim_width" value="{brim[n]}"/>'
        settings.append(f'<object id="{oid}"><metadata key="name" value="{n}"/><metadata key="extruder" value="1"/>'
                        f'{keys}<part id="{mid}" subtype="normal_part"><metadata key="name" value="{n}"/></part></object>')
    files = {
        "[Content_Types].xml": head + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
            '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
            '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>',
        "_rels/.rels": head + '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel-1" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>',
        "3D/_rels/3dmodel.model.rels": head + '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            + "".join(f'<Relationship Target="/{path}" Id="rel-{k + 1}" '
                      'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>'
                      for k, (path, _) in enumerate(meshes)) + '</Relationships>',
        "3D/3dmodel.model": head + f'<model unit="millimeter" xml:lang="en-US" {ns}>'
            f'<metadata name="Application">{BAMBU_APP}</metadata>'
            '<metadata name="BambuStudio:3mfVersion">1</metadata>'
            f'<resources>{"".join(objs)}</resources>'
            f'<build p:UUID="2c7c17d8-22b5-4d84-8835-1976022ea369">{"".join(items)}</build></model>',
        "Metadata/model_settings.config": head + f'<config>{"".join(settings)}<plate>'
            '<metadata key="plater_id" value="1"/><metadata key="locked" value="false"/>'
            + "".join(f'<model_instance><metadata key="object_id" value="{2 * i + 2}"/>'
                      f'<metadata key="instance_id" value="0"/><metadata key="identify_id" value="{100 + i}"/>'
                      '</model_instance>' for i in range(len(placed)))
            + '</plate></config>',
        "Metadata/project_settings.config": project_settings(support),
    }
    for path, obj in meshes:
        files[path] = (head + f'<model unit="millimeter" xml:lang="en-US" {ns}>'
                       f'<metadata name="BambuStudio:3mfVersion">1</metadata><resources>{obj}</resources><build/></model>')
    with zipfile.ZipFile(OUT / f"{name}.3mf", "w", zipfile.ZIP_DEFLATED) as z:
        for path, text_ in files.items():
            z.writestr(path, text_)
    print(f"  {name}.3mf  {len(placed)} part(s), supports {'on' if support else 'off'}")

def save(body, name):
    mesh = mesh_of(body)
    assert mesh.is_watertight and body.genus() >= 0, name
    OUT.mkdir(exist_ok=True)
    mesh.export(OUT / f"{name}.stl")
    (x0, y0, z0), (x1, y1, z1) = mesh.bounds
    print(f"  {name}.stl  {x1 - x0:.1f} x {y1 - y0:.1f} x {z1 - z0:.1f} mm, {mesh.volume / 1000:.1f} cm3")

def panel(lay):
    w, h = lay["size"]
    outline = rect(w, h, w / 2, h / 2, CORNER)
    i = SCREW_INSET
    holes = union([circle(SCREW, x, y) for x in (i, w - i) for y in (i, h - i)])
    return solid(outline - holes, lay["parts"])

def coupon(kind, border=6.0, foot=9.0):
    """One part's cut on a small plate, with its window size in the bottom margin."""
    w, h = PARTS[kind]["win"]
    lw = WALL if PARTS[kind]["lip"] else 0
    ow, oh = w + 2 * (lw + border), h + 2 * lw + border + foot
    cy = (foot - border) / 2
    outline = rect(ow, oh, 0, 0, 2.0)
    label = text(f"{w:g} x {h:g}", 5.0, 0, -oh / 2 + foot / 2 + 0.3)
    return solid(outline, [(kind, 0.0, cy)], [label]), outline, [(kind, 0.0, cy)], [label]

def gauge(pitch=19.0, height=27.0):
    n = len(GAUGE)
    outline = rect(n * pitch, height, 0, 0, 2.0)
    xs = cols(n, pitch, 0)
    cuts = union([circle(d, x, 3.5) for d, x in zip(GAUGE, xs)])
    labels = [text(f"{d:g}", 5.0, x, -height / 2 + 4.0) for d, x in zip(GAUGE, xs)]
    body = (outline - cuts).extrude(T)
    body = sink(body, union([tab_slots(x, 3.5) for d, x in zip(GAUGE, xs) if 6.9 < d < 8]))   # the M7 holes
    for lab in labels:
        body -= lab.extrude(DEBOSS + 0.1).translate([0, 0, -0.1])
    return body.mirror([1, 0, 0]), outline - cuts, labels


# ---------------------------------------------------------------- the e-ink terminal's test fit
# Elecrow CrowPanel ESP32 5.79" e-paper (the user's is V1.2; Elecrow's V1.2 and V1.3 boards match in
# size and parts). Sizes from Elecrow's own STEP model ("3D file" in their GitHub repo, measured
# 2026-12-20), seen from the front, the case's centre at 0: case 168.22 x 57.24, 9.1 deep with its
# back panel, 7.1 without it (the user takes it off: under it are a spacer and the board).
# The back panel's four corner screws (x +-79.8, y +-24.3) go into threaded inserts in posts
# that come from the front frame; the panel was 2.0 thick, so tabs of 2.0 take the same screws.
# Right edge: the dial (y +-6.6, 2.35 out, 2.5-5.3 behind the front) and two buttons (y +-8.7..16.3,
# 0.9 out, 4.1-5.6 behind). Bottom edge: battery plug x -54..-50, USB-C x -40.5..-31.5 (2.1-6.3
# behind), SD card x +29.5..+45.9 (2.5-4.9 behind). The 2x10 header is on the back, top centre: a
# right-angle one (x -12.8..+12.8, 4.2-9.3 behind), its pins pointing up, ending 1.15 inside the top
# edge, where the e-ink's own top wall has a slot (x -14.0..+13.85) open to its back: plugs go in from above.
# It goes in from the FRONT, its face flush with the panel's, and rests on a frame round its back:
# one continuous ring on the walls (bridging their gaps) with a ledge over its back edge, widening
# into a tab at each corner; its own screws go through the tabs into its inserts. The ledge is left
# out where the 2x10 header (to 27.5 up, 8.1 behind) would hit it, and the ring outside the wall
# where the USB-C plug passes (it reaches 7.4 behind the front). Its right end sits on the panel's right edge, open
# between y +-18 so the dial and buttons stick out past it; short walls at the right corners.
# The plate under its bottom edge is cut away where the plugs and the SD card go in.
# Printed front down, the ledge and tabs overhang the pocket (2 mm, and the tabs 8.5 from the corner).
EINK = dict(
    case=(168.22, 57.24), depth=7.1, clear=0.5,
    wall=1.6, border=6.0, foot=10.0,
    screws=[(sx * 79.8, sy * 24.3) for sx in (-1, 1) for sy in (-1, 1)],
    screw_hole=2.7,                        # passes M2 or M2.5 (the screws are not measured)
    tab=(8.5, 2.0),                        # from the screw to the tab's inner edges x2, thickness
    ledge=2.0,                             # the ring's reach in over the display's back edge
    header=30.0,                           # ledge left out over the header: wide
    usb=(-45.0, -27.0),                    # ring left out outside the wall for the USB-C plug: x
    side_open=36.0,                        # the right edge open for the dial and buttons: tall
    top_notch=30.0,                        # top wall open in the middle, for the header's cable
    bottom_open=[(-62.0, -26.0), (25.0, 51.0)],   # bottom wall open: battery + USB-C, SD card
    reliefs=[(-59.0, -45.0, 2.0), (-45.0, -27.0, T), (26.0, 50.0, 1.5)],
    # the plate under the bottom edge, thinned from the back: battery plug, USB-C plug (cut
    # through: it reaches to 1 mm behind the front), SD card: x from, x to, depth
)

def eink_fit():
    e = EINK
    pw, ph = (s + 2 * e["clear"] for s in e["case"])
    t, back_z = e["wall"], e["depth"]               # back_z: the spacer's back, from the front
    th = e["side_open"]
    x0 = -pw / 2 - t - e["border"]
    x1 = pw / 2 + t                                 # no border on the right
    y0 = -ph / 2 - t - e["border"] - e["foot"]
    y1 = ph / 2 + t + e["border"]
    outline = rect(x1 - x0, y1 - y0, (x0 + x1) / 2, (y0 + y1) / 2, 2.0)
    side = rect(t + 2, th, pw / 2 + t / 2 + 1, 0)
    label = text(f"e-ink {pw:.1f}x{ph:.1f}x{back_z:g}  screws {e['screw_hole']:g}", 4.2,
                 30.0, y0 + e["foot"] / 2 + 0.5)

    body = (outline - side - rect(pw, ph)).extrude(T)
    ring = rect(pw + 2 * t, ph + 2 * t) - rect(pw, ph)
    ring -= rect(2 * t + 2, th, pw / 2 + t / 2, 0)                    # right: the dial and buttons
    ring -= rect(e["top_notch"], 2 * t + 2, 0, ph / 2 + t / 2)
    for a, b in e["bottom_open"]:
        ring -= rect(b - a, 2 * t + 2, (a + b) / 2, -ph / 2 - t / 2)
    body += ring.extrude(back_z)
    for a, b, d in e["reliefs"]:
        body -= rect(b - a, -ph / 2 - y0 + 0.1, (a + b) / 2, (y0 - ph / 2) / 2).extrude(d + 0.1).translate([0, 0, T - d])
    reach, tt = e["tab"]
    led = e["ledge"]
    frame = rect(pw + 2 * t, ph + 2 * t) - rect(pw - 2 * led, ph - 2 * led)
    for x, y in e["screws"]:
        sx, sy = (1 if x > 0 else -1), (1 if y > 0 else -1)
        ex, ey = sx * (pw / 2 + t), sy * (ph / 2 + t)                 # the wall's outer corner
        ix, iy = x - sx * reach / 2, y - sy * reach / 2               # the tab's inner corner
        frame += rect(abs(ex - ix), abs(ey - iy), (ex + ix) / 2, (ey + iy) / 2)
    frame -= rect(e["header"], led + 0.2, 0, ph / 2 - led / 2 - 0.1)
    ua, ub = e["usb"]
    frame -= rect(ub - ua, t + 0.2, (ua + ub) / 2, -ph / 2 - t / 2 - 0.1)
    frame -= union([circle(e["screw_hole"], x, y) for x, y in e["screws"]])
    body += frame.extrude(tt).translate([0, 0, back_z])
    body -= label.extrude(DEBOSS + 0.1).translate([0, 0, -0.1])
    return body.mirror([1, 0, 0])

# The clip version (the user printed it on 2026-12-20): it drops into a pocket from the back, onto a
# front lip that frames the screen; four snap hooks catch its back edge (back panel left on, 9.1 deep).
# The window is the active area + 1.5 a side, placed from the glass's own drawing (GDEY0579T93,
# 150.92 x 56.94, the same glass as the STEP's, x +-75.46): the active area is 2.80 from the right
# end and 9.12 from the left, where the flex cable leaves the glass; 4.60 top and bottom. So its
# centre is x +3.16, not the film's +0.6: the first print's window was 2.56 too far left (the user
# saw about 2). Right edge open for the dial and buttons, as above.
EINK_CLIP = dict(
    case=EINK["case"], depth=9.1, clear=EINK["clear"],
    win=(142.0, 50.7), win_x=3.16,         # active area 139.00 x 47.74 + 1.5 a side
    lip=1.2, wall=EINK["wall"], border=EINK["border"], foot=EINK["foot"],
    side_open=EINK["side_open"], top_notch=EINK["top_notch"], bottom_open=EINK["bottom_open"],
    usb_relief=(-36.0, 16.0, 2.0),         # back of the plate thinned under the USB-C plug: x, width, depth
    hooks=[("top", -62.0), ("top", 45.0), ("bottom", -8.0), ("bottom", 66.0)],
    hook=(10.0, 1.2, 1.0, 2.0),            # arm width, arm thickness, catch (0.5 over the case
                                           # edge after the clearance), ramp height
)

def eink_clip():
    e = EINK_CLIP
    pw, ph = (s + 2 * e["clear"] for s in e["case"])
    t, lip = e["wall"], e["lip"]
    back_z = lip + e["depth"]                       # the case's back face, from the panel's front
    th = e["side_open"]
    x0 = -pw / 2 - t - e["border"]
    x1 = pw / 2 + t                                 # no border on the right
    y0 = -ph / 2 - t - e["border"] - e["foot"]
    y1 = ph / 2 + t + e["border"]
    outline = rect(x1 - x0, y1 - y0, (x0 + x1) / 2, (y0 + y1) / 2, 2.0)
    side = rect(t + 2, th, pw / 2 + t / 2 + 1, 0)
    win = rect(*e["win"], e["win_x"], 0)
    label = text(f"e-ink clip  window {e['win'][0]:g}x{e['win'][1]:g} at x{e['win_x']:+g}", 4.2,
                 30.0, y0 + e["foot"] / 2 + 0.5)

    body = (outline - side - win).extrude(T)
    body -= rect(pw, ph).extrude(20).translate([0, 0, lip])           # the pocket
    ring = rect(pw + 2 * t, ph + 2 * t) - rect(pw, ph)
    ring -= rect(2 * t + 2, th, pw / 2 + t / 2, 0)                    # right: the dial and buttons
    ring -= rect(e["top_notch"], 2 * t + 2, 0, ph / 2 + t / 2)
    for a, b in e["bottom_open"]:
        ring -= rect(b - a, 2 * t + 2, (a + b) / 2, -ph / 2 - t / 2)
    aw, at, catch, ramp = e["hook"]
    for side, x in e["hooks"]:                                        # slits free the arms
        ring -= rect(aw + 2.0, 2 * t + 2, x, (ph / 2 + t / 2) * (1 if side == "top" else -1))
    body += ring.extrude(back_z)
    ux, uw, ud = e["usb_relief"]
    body -= rect(uw, -ph / 2 - y0 + 0.1, ux, (y0 - ph / 2) / 2).extrude(ud + 0.1).translate([0, 0, T - ud])
    z0 = back_z + 0.15                                                # catch's underside
    for side, x in e["hooks"]:
        s = 1 if side == "top" else -1
        edge = s * ph / 2
        arm = rect(aw, at, x, edge + s * at / 2).extrude(z0 + ramp)
        pts = [(xx, yy, zz) for xx in (x - aw / 2, x + aw / 2)
               for yy, zz in ((edge, z0), (edge - s * catch, z0), (edge, z0 + ramp))]
        body += arm + Manifold.hull_points(pts)
    body -= label.extrude(DEBOSS + 0.1).translate([0, 0, -0.1])
    return body.mirror([1, 0, 0])

# ---------------------------------------------------------------- the box behind a front panel
# A separate frame, so front panels can be swapped: the panel screws on through its four corner
# holes into heat-set inserts in the frame's corner posts. The back slides in grooves in the left,
# right and bottom walls and out of the top, over the lower top wall; a ridge under its top end
# clicks into a channel in the top wall to hold it shut. Printed: frame front end down, back flat.
DEPTH = 40.0       # inside, from the front panel's back face to the back panel
BOX_WALL = 3.2
GROOVE = 1.4       # how far the groove goes into a wall (leaves 1.8)
BACK_T = 2.0       # back panel thickness
BACK_GAP = 0.4     # groove height = BACK_T + BACK_GAP
LAND = 2.0         # wall above the groove
INSERT = (4.0, 6.0)     # M3 heat-set insert: hole diameter, depth (the user's Kadrick M3 x 6: 4.5 outside, 3.9 lead-in)
POST = 9.0         # corner post diameter
POST_H = 12.0
SLOT = (40.0, 12.0)     # cable slot at the top edge of the back
DETENT = 0.6       # ridge radius under the back's top end

def frame(size):
    w, h = size
    t, g = BOX_WALL, GROOVE
    z0, z1 = DEPTH, DEPTH + BACK_T + BACK_GAP
    H = z1 + LAND
    outer = rect(w, h, w / 2, h / 2, CORNER)
    inner = rect(w - 2 * t, h - 2 * t, w / 2, h / 2, 1.0)
    body = (outer - inner).extrude(H)
    # the top wall stops at the groove, so the back slides out over it
    body -= rect(w - 2 * t + 0.01, t + 1, w / 2, h - t / 2 + 0.5).extrude(H).translate([0, 0, z0])
    # grooves: left, right, bottom (and on through the top end)
    groove = rect(w - 2 * (t - g), h - (t - g) + 1, w / 2, (t - g + h + 1) / 2)
    body -= groove.extrude(z1 - z0).translate([0, 0, z0])
    # detent channel across the top wall's top face
    ch = Manifold.cylinder(w - 2 * t, DETENT + 0.15, DETENT + 0.15, 32).rotate([0, 90, 0])
    body -= ch.translate([t, h - t / 2, z0])
    i = SCREW_INSET
    for x in (i, w - i):
        for y in (i, h - i):
            post = circle(POST, x, y).extrude(POST_H)
            body += post ^ outer.extrude(POST_H)
            body -= circle(INSERT[0], x, y).extrude(INSERT[1] + 0.1).translate([0, 0, -0.1])
    return body

def back(size):
    """The sliding back, ridge on top as printed (it faces the frame's inside when fitted)."""
    w, h = size
    t, g = BOX_WALL, GROOVE
    bw = w - 2 * (t - g) - 0.6
    y0, y1 = (t - g) + 0.3, h
    plate = rect(bw, y1 - y0, w / 2, (y0 + y1) / 2, 1.0)
    plate -= rect(SLOT[0], SLOT[1] * 2, w / 2, h)
    body = plate.extrude(BACK_T)
    ridge = Manifold.cylinder(bw - 2 * g - 1.0, DETENT, DETENT, 32).rotate([0, 90, 0])
    ridge = ridge.translate([w / 2 - (bw - 2 * g - 1.0) / 2, h - t / 2, BACK_T])
    body += ridge ^ plate.extrude(BACK_T + DETENT + 1)
    return body

# ---------------------------------------------------------------- the EP-133-sized case
# Asked for on 2026-12-20: the same outline as the user's teenage engineering EP-133 K.O. II (and its
# EP-136 Sidekick), 176 x 240 upright, which is 22 x 30 units of the 8 mm LEGO grid it is drawn on
# (from a grid drawing on r/teenageengineering, "EP133 lego grid"). Face, top down, as on the EP-133:
# the LED matrix in its label/speaker strip (y_down 0-56); the e-ink in its display band (y_down
# 56-104, 48 tall) behind a 142 x 48 window, its dial and buttons out of the right wall; below, the
# K0 upright where its pads are and a column on the left (its volume and fader) of the TM1637 over
# four knobs. One piece: face and walls, back open (the user is still arranging the inside).
# Coordinates as everywhere here: from the front, x right, y UP from the bottom edge.
# The e-ink slides in from the right: its front rests on a 1.2 mm skin behind the window, two rails
# hold its top and bottom edges, ledges reach in over its back edge, and a block at the left end
# stops it. Nothing stops it sliding back out to the right yet: a keeper is for after the test print.
# Its USB-C and the K0's (the K0's top edge ends 6 mm under the band) take flat FPC USB-C cables
# with 90-degree ends that turn straight back (the user's choice, over a straight plug).
# LEGO Technic holes (6.2 counterbore, 4.8 bore) through both side walls where the EP-133 has its
# side holes (y_down 16, 24, 48, 216, 224), in two rows: 8 mm behind the face (faces level with the
# EP-133's, its holes taken as mid-thickness of its 16 mm) and 8 mm above the open back's edge (both
# standing on the desk). The right wall loses its front y_down 48 hole: it would cut into the e-ink's
# slot. No stud holes in the face (the user said no).
EP = dict(
    size=(176.0, 240.0), depth=48.0, grid=8.0,
    back=3.0,                              # the back panel (2026-12-21): the walls are depth - back
    band=(56.0, 104.0),                    # y_down of the EP-133's display band
    win=(142.0, 48.0),                     # e-ink window: the active area's width, the band's height
    skin=1.2,                              # face in front of the e-ink
    eink_depth=9.1, eink_play=0.3,         # the e-ink with its back panel on, front to back
    button_room=0.6,                       # its back buttons stand 0.5 past the back panel
    rail=1.6, ledge=2.0, ledge_t=2.0, header_gap=60.0,   # gap: 30 until 2026-12-21, too tight for the wires
    # the e-ink's own top wall is open for its header's plugs (from Elecrow's STEP, 2026-12-21): x -14.0..+13.85
    # from its centre, from its board (3.05 behind its front) to its back. The port in the top rail:
    header_port=(-14.0 - 0.6, 13.85 + 0.6, 3.05 - 0.5),   # x from, x to (from the e-ink's centre), z from its front
    holes=[16.0, 24.0, 48.0, 216.0, 224.0],    # y_down of the side holes
    hole_rows=(8.0, 8.0),                  # from the face, from the back edge
    technic=(4.8, 6.2, 0.8, 8.0, 8.0),     # bore, counterbore, its depth, hole depth, boss size
    power=(16.0, 16.0, 10.0, 3.0, 9.5),    # the room kept for power in, bottom wall: x centre, w (h, r, z unused)
    # The power socket (2026-12-21): the user's panel-mount USB-C extension ("USB C 3.2 Panel Mount",
    # 30 cm; listing: flange 25 x 8, 33 long, screws about 11 long, holes threaded in the flange). It
    # stands on end (only 24 mm between the left wall and the DAC), its flange inside against the
    # bottom wall. From outside the wall is thinned to a skin round the socket so a plug's grip lets it
    # go fully in. No screws from outside (first test print, 2026-12-21: their heads kept plugs from
    # seating) and the flange's own threaded holes are not used: blocks round the flange place it, and
    # a keeper behind it (usb_in_keeper()) presses on its two ends, held by two M3 x 8 from inside
    # into heat-set inserts in the blocks. Second test print (2026-12-21): the flange is 10 thick across, not the listing's 8,
    # and the body behind it about 12 x 10 (both as measured by the user), so the socket did not go in
    # and the keeper did not go over it. The inserts went above and below the flange (z): beside it
    # there is no room for a full wall round them. The socket sits half way up the 48 for that.
    # Third print: it fits; the flange is about 5 thick (read off a photo of the gap, not measured), so it
    # stands about 0.5 out of the 4.5 blocks and a flat keeper clamps it (it had 3 mm feet before).
    # The back panel screws on (asked for on 2026-12-21): M3 heat-set inserts (INSERT) in posts in the
    # corners and halfway up each side wall, the posts only the back 12 deep (a 45-degree cone under
    # each, to print) so they miss everything on the face; countersunk M3 from outside.
    back_posts=dict(d=9.0, h=12.0, y=(None, 120.0), screw=3.4, head=6.2),
    # Side joints to the next box or riser (2026-12-21, LEGO pins too weak for the rig): M3 through a
    # clearance hole in the left wall into a heat-set insert in the right wall of the box on the left.
    # 16 above the desk (32 behind the face), between the Technic rows; y_down clear of their bosses.
    join=dict(y_down=(36.0, 136.0, 200.0), z=32.0, boss=8.0, deep=10.0),
    usb_in=dict(x=16.0, z=24.0, flange=(10.0, 25.0), hole=(4.4, 10.2, 1.8), grip=(8.6, 13.6, 2.5),
                skin=1.0, screw=3.4, fit=0.4, block=4.5, right=26.5, top=44.6,
                screws=((16.0, 7.1), (16.0, 40.9)),       # (x, z): 2 of wall to the flange's pocket, 1.7 or more elsewhere
                body=(11.2, 13.2), keeper=(11.7, 26.2, 3.8, 44.4),    # keeper: x0, x1, z0, z1
                plate=3.5),
)

def layout_ep():
    w, h = EP["size"]
    t = BOX_WALL
    k0w, k0h = PARTS["k0"]["win"]
    kt = PARTS["k0"]["wall"]
    k0_right = w - t - (EP["technic"][3] - t) - kt   # clear of the right wall's hole bosses
    # upright against the bottom wall, its USB-C on the top edge, inside the case (2026-12-21: it was
    # turned half round with its port out of the bottom wall; turned back so no cable leaves the box).
    # 8.9 clear from its top edge to the e-ink's bottom rail, for a 90-degree FPC USB-C head.
    k0 = (k0_right - k0w / 2, t + k0h / 2)
    # no matrix (taken out on 2026-12-22: it left the e-ink header's plugs no room to bend). The strip above
    # the e-ink holds the speaker, top right (SPK); its left is still to be decided.
    # no knobs (the last two were taken out on 2026-12-21: the ESP32 is where they were)
    p = [("k0", *k0)]
    return dict(key="EP", title="EP-133 size", size=(w, h), parts=p, spare=[])

def eink_place():
    """The e-ink's case centre (x, y), its envelope with clearance (x0, y0, x1, y1), the window's centre."""
    w, h = EP["size"]
    cw, ch = EINK["case"]
    c = EINK["clear"]
    b0, b1 = EP["band"]
    cy = h - (b0 + b1) / 2
    cx = w - cw / 2                                  # its right end on the wall's outer face
    env = (cx - cw / 2 - c, cy - ch / 2 - c, w + 1.0, cy + ch / 2 + c)
    return (cx, cy), env, (cx + EINK_CLIP["win_x"], cy)

# The headphone jack: the GY-PCM5102 board in the holder of the DAC tub printed on 2026-12-12
# (Desktop/3d_print/esp_synth_box/dac_version/dac_tub.scad, its numbers kept): the board lies upside
# down on four supports, jack towards the floor, its end against a stop, held from behind by a key
# that drops in (here from the open back) with lips over the board's edge. Here the floor is the
# face itself, at the bottom left next to the power opening (moved there on 2026-12-21; before, a
# shelf on the K0 pocket's rim at the bottom right). The jack's nose goes out through the bottom wall.
# Below, everything is in the tub's own coordinates: x along the board, y towards the jack's wall
# (its inside face at y = iy), z up from the shelf's front face; turned half round (about z) onto
# the case, so the supports still meet the board's bare spots (a mirror would not).
DAC = dict(board=(32.0, 17.0, 1.6), jack_h=5.0, jack_d=5.0, jack_from_end=5.2,
           fit=0.4, hole=5.4, plug_d=11.0, plug_deep=1.6, lift=2.0, fl=2.0, iy=14.1, ix=31.7,
           gap=3.0)                        # from the power opening to the holder's left edge

def dac_frame(off=None):
    """off: where the holder goes, tub to case (None: case_EP's place)."""
    d = DAC
    bl, bw, bt = d["board"]
    ix, iy, fl = d["ix"], d["iy"], d["fl"]
    bx1 = -ix + bl + d["fit"]
    bx = bx1 - 0.1
    by1 = iy - 0.8
    by0 = by1 - bw
    pz = fl + d["lift"] + d["jack_h"]
    pt = pz + bt
    jx, jz = bx - d["jack_from_end"], fl + d["lift"] + d["jack_d"] / 2
    ky1 = by0 - 0.15
    ky0 = ky1 - 3.5
    px, pw = EP["power"][:2]
    left = px + pw / 2 + d["gap"]                   # the holder's left edge: just right of the power opening
    right = left + ix + bx1 + 4.0
    off = off or (right - ix - 2.0, BOX_WALL + iy, T)      # tub coordinates to the case's: case = off - (x, y), z + off
    return dict(bx1=bx1, bx=bx, by0=by0, by1=by1, pz=pz, pt=pt, jx=jx, jz=jz, ky0=ky0, ky1=ky1, off=off)

def box3(x0, x1, y0, y1, z0, z1):
    return Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])

def dac_holder(off=None):
    """The shelf, supports, stops and the jack's hole, in the case's coordinates (unmirrored)."""
    d, f = DAC, dac_frame(off)
    ix, iy, fl = d["ix"], d["iy"], d["fl"]
    bx, by0, pz, pt = f["bx"], f["by0"], f["pz"], f["pt"]
    y0 = f["ky0"] - 2.15
    body = box3(-ix - 2.0, f["bx1"] + 2.0, y0, iy + 0.5, 0, fl)            # the shelf, into the wall
    body += box3(-ix - 2.0, -ix, y0, iy + 0.5, 0, pt + 1.5)                 # the far end's wall
    for f0, f1, g0, g1 in ((0, 1.9, 0, 3.8), (0, 1.9, 8.5, 13), (25.3, 28.1, 0, 2.2), (26.3, 28.5, 15.7, 17)):
        body += box3(bx - f1, bx - f0, by0 + g0, by0 + g1, fl - 0.1, pz)    # bare spots on the board
    body += box3(f["jx"] - 3, f["jx"] + 3, by0 + 5, f["by1"], fl - 0.1, fl + d["lift"] - 0.3)   # under the jack
    body += box3(f["bx1"], f["bx1"] + 2, y0, iy + 0.5, fl - 0.1, pt + 1.5)                     # end stop
    body += box3(-ix - 0.1, f["bx1"] + 2, y0, f["ky0"] - 0.15, fl - 0.1, pt + 1.5)             # backs the key
    return body.rotate([0, 0, 180]).translate(list(f["off"]))

def dac_cuts(off=None):
    """The jack's hole through the bottom wall and the recess round it for the plug's grip."""
    d, f = DAC, dac_frame(off)
    ox, _, oz = f["off"]
    x, z = ox - f["jx"], f["jz"] + oz
    hole = Manifold.cylinder(BOX_WALL + 2, d["hole"] / 2, d["hole"] / 2, 48).rotate([90, 0, 0])
    grip = Manifold.cylinder(d["plug_deep"] + 1, d["plug_d"] / 2, d["plug_d"] / 2, 64).rotate([90, 0, 0])
    return [hole.translate([x, BOX_WALL + 1, z]), grip.translate([x, d["plug_deep"], z])]

def dac_key(off=None, back=None):
    """The key, as printed: lying on its back face. Its pillars reach the open back's edge, where a
    back panel will press on them; until then it holds by friction."""
    d, f = DAC, dac_frame(off)
    ix, fl = d["ix"], d["fl"]
    bx, pt, ky0, ky1 = f["bx"], f["pt"], f["ky0"], f["ky1"]
    top = (back or EP["depth"] - EP["back"]) - 0.2 - f["off"][2]
    x0, x1 = -ix + 0.25, f["bx1"] - 0.25
    body = box3(x0, x1, ky0, ky1, fl + 0.1, pt)
    for a, b in ((bx - 28.1, bx - 25.3), (bx - 1.8, bx - 0.1)):
        body += box3(a, b, ky0, f["by0"] + 2, pt + 0.1, pt + 1.9)      # lips over the board's edge
    for a, b in ((bx - 28.1, bx - 25.1), (bx - 4, x1)):
        body += box3(a, b, ky0, ky1, pt - 1, top)                          # pillars
    return body.translate([0, -ky0, 0]).rotate([90, 0, 0])

# The ESP32-S3 board, on the back panel (moved there on 2026-12-21, late, so the side walls are free
# for the joint screws; before that in the face against the left wall). Seen from the front it is
# where it was, its far end under the e-ink, x 16 to 52.6 (12.8 in from the left wall's inside for
# the joint screws' heads and the back panel's side post), so straight in front of its pins there is
# only the face: about 36 of clear depth for the dupont plugs and their wires. Its USB-C ports face
# DOWN into the case, so the K0's cable and the power cable plug in inside. Power comes in through a panel-mount USB-C socket in the bottom wall at the
# bottom left (EP["usb_in"]); its 30 cm cable goes to the ESP32's COM port.
# It goes in the user's own printed holder: the bottom plate of the 3-piece enclosure printed in
# February (Desktop/3d_print/esp_synth_box/esp32-s3-wroom-1.3mf). The board clicks into the plate
# (67.4 x 32.2, walls 2.0, 6.0 deep), its header strips through two slots in the plate's floor. That
# enclosure's lid (2.0 plate, 1.0 rim, four 1.0 corner pegs into 1.0 sockets in the plate's wall
# tops: a press fit the user knows holds) is built into the face here, as its own mesh
# (case/ref/esp_holder_lid.stl, taken from the user's 3MF), so the plate with the board presses onto
# the face as it does onto that lid (asked for on 2026-12-21; its third part, the vented cap over the
# pins, is left out). The lid takes the face's place, its outer face flush with the front, so its
# vents, LED ring and two flexure buttons (BOOT, RST) are open to the outside. Lid and plate are 9.0
# together; the plate's floor faces the open back, the pins out of it for dupont plugs. Round it, the
# left wall, a right wall and a far wall, and posts at the USB end's corners so pulling a plug does
# not pull it out. The board's ports then sit 3.9 behind the front, so a USB-C plug (6.5 thick) would
# reach to 0.6: under them the face is thinned from the back to a 1.0 skin, a channel for the plugs.
ESP = dict(module=(32.2, 67.4), stack=9.0, fit=0.2, wall=2.0, rim_gap=0.3,
           usb=(-5.95, 5.95), post=1.5, lid_z=0.0, lid_in=0.3,
           plugs=(25.0, 25.0, 1.0))
# module: the holder's outline, wide (case x) and long (case y); stack: lid + plate, front to back;
# usb: the ports from the board's middle; post: the USB end's corner posts; lid_z: the lid's outer
# face (0: flush with the front); lid_in: the face's hole for it, inside its outline (it overlaps the
# face there); plugs: the plugs' channel under the ports, wide, long (down from the USB end), skin;
# x: the holder's left side, inside, from the front, in case x. Everything below is built in the back
# panel's own frame: x from the left seen from BEHIND (w - case x), z from its outer face inward.
ESP["x"] = 16.0
REF = Path(__file__).resolve().parent / "ref"

def esp_room():
    """The holder's room in the back panel's frame: x0, x1, y0 (the USB end), y1 (the far end)."""
    e = ESP
    mw, ml = e["module"]
    _, (_, ey0, _, _), _ = eink_place()
    y1 = ey0 - EP["rail"] - e["wall"]                # level with the e-ink's bottom rail
    x1 = EP["size"][0] - e["x"]
    return x1 - mw - 2 * e["fit"], x1, y1 - ml - 2 * e["fit"], y1

def esp_z():
    """The bottom plate's back face, and the bay's walls' rim."""
    zp = ESP["lid_z"] + ESP["stack"]
    return zp, zp - ESP["rim_gap"]

def esp_holder(name):
    """One of the user's holder parts placed in the case (unmirrored): "lid" or "plate". In their own
    files: x along the board (+x the USB end), z up; the plate's walls up from its floor, the lid's rim
    and pegs up from its outer face. Here the lid's outer face lies on the face, and the plate sits on
    the lid turned over (about its long axis, so the lid's open end meets the plate's tall USB end)."""
    x0, x1, y0, y1 = esp_room()
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    t = trimesh.load(REF / f"esp_holder_{name}.stl")
    t.merge_vertices()
    v = t.vertices
    lz = ESP["lid_z"]
    if name == "lid":                                # (x, y, z) -> (cx + y, cy - x, lz + 2 + z)
        nv = np.c_[cx + v[:, 1], cy - v[:, 0], lz + 2.0 + v[:, 2]]
    else:                                            # (x, y, z) -> (cx - y, cy - x, lz + 5.5 - z)
        nv = np.c_[cx - v[:, 1], cy - v[:, 0], lz + 5.5 - v[:, 2]]
    m = trimesh.Trimesh(nv, t.faces, process=False)
    if m.volume < 0:
        m.invert()
    return Manifold(Mesh(vert_properties=np.asarray(m.vertices, np.float32),
                         tri_verts=np.asarray(m.faces, np.uint32)))

def esp_bay():
    """The side and far walls, the USB end's corner posts (the lid goes in after esp_cuts())."""
    e = ESP
    x0, x1, y0, y1 = esp_room()
    bw = e["wall"]
    zp, rim = esp_z()
    block = box3(x0 - bw, x1 + bw, y0, y1 + bw, T - 0.01, rim)
    block -= box3(x0, x1, y0 - 1, y1, T - 1, rim + 1)
    pw = e["post"]
    for a, b in ((x0 - bw, x0 + pw), (x1 - pw, x1 + bw)):  # posts at the USB end's corners
        block += box3(a, b, y0 - pw, y0, T - 0.01, rim)
    return block

def esp_cuts():
    """The back panel's hole for the lid, the plugs' channel."""
    x0, x1, y0, y1 = esp_room()
    i = ESP["fit"] + ESP["lid_in"]
    cw, cl, skin = ESP["plugs"]
    cx = (x0 + x1) / 2
    out = [box3(x0 + i, x1 - i, y0 + i, y1 - i, -1, T + 0.01),
           box3(cx - cw / 2, cx + cw / 2, y0 - cl, y0 + i + 0.01, skin, T + 0.01),
           # the lid has no rim at the USB end: the plate's taller end wall comes down to its inner face
           box3(x0 + ESP["fit"], x1 - ESP["fit"], y0 + ESP["fit"] - 0.01, y0 + i + 0.01, ESP["lid_z"] + 2.0, T + 0.01)]
    return out

def wall_cut(w, h, cx, cz, r, y0, y1):
    """A rounded rectangle w (x) by h (z) through the bottom wall, from y0 to y1."""
    return rect(w, h, cx, cz, r).extrude(y1 - y0).rotate([90, 0, 0]).translate([0, y1, 0])

def usb_in_cuts():
    """The power socket: its mouth, the pocket for a plug's grip (leaving a skin), the insert holes."""
    u = EP["usb_in"]
    x, z = u["x"], u["z"]
    out = [wall_cut(*u["hole"][:2], x, z, u["hole"][2], -1.0, BOX_WALL + 1.0),
           wall_cut(*u["grip"][:2], x, z, u["grip"][2], -1.0, BOX_WALL - u["skin"])]
    top = BOX_WALL + u["block"]
    fw, fh = u["flange"][0] / 2 + u["fit"], u["flange"][1] / 2 + u["fit"]
    out.append(box3(x - fw, x + fw, BOX_WALL, 13.0, z - fh, z + fh))   # the corner post's edge out of the flange's way in
    for sx, sz in u["screws"]:
        out.append(wall_cut(INSERT[0], INSERT[0], sx, sz, INSERT[0] / 2 - 0.01, top - INSERT[1] - 0.4, top + 1.0))
    return out

def usb_in_blocks():
    """Round the socket's flange, up from the face: they place it and hold the keeper's inserts."""
    u = EP["usb_in"]
    fw, fh = u["flange"][0] / 2 + u["fit"], u["flange"][1] / 2 + u["fit"]
    y0, y1 = BOX_WALL - 0.01, BOX_WALL + u["block"]
    body = box3(BOX_WALL - 0.01, u["right"], y0, y1, T - 0.01, u["top"])
    return body - box3(u["x"] - fw, u["x"] + fw, y0 - 1, y1 + 1, u["z"] - fh, u["z"] + fh)

def usb_in_keeper(flange_t=5.0):
    """The flat plate behind the flange, in the case's coordinates (unmirrored) on a flange flange_t
    thick: a U round the socket's body, open towards the left wall (so it goes on from the side and
    clears the back panel's corner post), the same either face up."""
    u = EP["usb_in"]
    x, z = u["x"], u["z"]
    y0 = BOX_WALL + flange_t
    y1 = y0 + u["plate"]
    kx0, kx1, kz0, kz1 = u["keeper"]
    k = box3(kx0, kx1, y0, y1, kz0, kz1)
    k -= box3(0, x + u["body"][0] / 2, y0 - 1, y1 + 1, z - u["body"][1] / 2, z + u["body"][1] / 2)
    for sx, sz in u["screws"]:
        k -= wall_cut(u["screw"], u["screw"], sx, sz, u["screw"] / 2 - 0.01, y0 - 1, y1 + 1)
    return k

def usb_in_keeper_print():
    """The keeper as printed: mirrored as the case is, flat on the bed."""
    k = usb_in_keeper().mirror([1, 0, 0]).rotate([-90, 0, 0])
    x0, y0, z0, x1, y1, z1 = k.bounding_box()
    return k.translate([-(x0 + x1) / 2, -(y0 + y1) / 2, -z0])

def technic(w, h, zs, skip=lambda side, zi, y: False):
    """LEGO Technic holes through both side walls of a w x h box (face on z = 0, z going back) at the
    EP-133's side-hole places, a row at each z of zs: (the bosses inside the walls, the cuts)."""
    t = BOX_WALL
    bore, cb, cbd, deep, boss = EP["technic"]
    bosses, cuts = [], []
    for yd in EP["holes"]:
        y = h - yd
        for zi, z in enumerate(zs):
            for side in (0, 1):
                if skip(side, zi, y):
                    continue
                bx0, bx1 = (t - 0.01, deep) if side == 0 else (w - deep, w - t + 0.01)
                bosses.append(Manifold.cube([bx1 - bx0, boss, boss]).translate([bx0, y - boss / 2, z - boss / 2]))
                hole = Manifold.cylinder(deep + 0.1, bore / 2, bore / 2, 48)
                cbore = Manifold.cylinder(cbd + 0.1, cb / 2, cb / 2, 48)
                if side == 0:
                    cuts += [hole.rotate([0, 90, 0]).translate([-0.1, y, z]),
                             cbore.rotate([0, 90, 0]).translate([-0.1, y, z])]
                else:
                    cuts += [hole.rotate([0, -90, 0]).translate([w + 0.1, y, z]),
                             cbore.rotate([0, -90, 0]).translate([w + 0.1, y, z])]
    return Manifold.batch_boolean(bosses, OpType.Add) if bosses else Manifold(), cuts

# ---------------------------------------------------------------- the speaker and its amp
# One set of the "2-Pack NS4168 I2S Audio Amplifier & 3W Speaker Kit" (NULLLAB), 2026-12-22. The speaker
# goes on the face at the top right, above the e-ink (asked for on 2026-12-22, like the EP-133; before, left
# of the K0); the amp on the back panel behind the e-ink, below it, its speaker plug down, its I2S plug up. Both on M3 screws into heat-set
# inserts (INSERT) in round posts.
# Speaker: the seller gives no sizes. These are ESTIMATES scaled from the product photo (the amp's
# holes, 16 apart, give the scale; good to about 1.5), except opening, a test fit (2026-12-22, "fits great":
# case/speaker_fit.py): the final hole, nothing to add; which sides the ears are on is not confirmed. ear_z (its front to the
# front of its ears), ear_t and deep are guesses, not visible in the photo.
# Amp: 38.4 x 22.4, holes 4.7, 16 apart and 15.2 from the I2S end (the maker's drawing); its holes are wide
# for M3, so each screw needs a washer.
SPK_IN_CASE = True     # both are in case_EP. Do not print the case until the test enclosure fits (SPK is estimates)
SPK = dict(at=(144.0, 212.0),          # the middle, from the front, in case x, y; the wire leaves upwards
           opening=(28.3, 30.4), deep=15.0, ears=44.0, ear_pitch=37.4, ear_z=3.0, ear_t=2.5,
           cone=27.5,                 # the seat's opening: clear of the moving cone and its rim
           seat_min=1.5,              # the least room in front of the cone
           post=8.0, post_gap=0.3,    # the posts end this much short of the ears, so the screws pull the
                                      # speaker's front onto its seat
           rib=1.6, rib_h=5.0, wire=12.0,     # ribs above and below the body; the gap in the upper one
           ear_gap=14.0, relief=1.0,  # the side walls' opening for the ears; a notch in each inner corner
           grille=(2.2, 3.2, 24.0))   # holes, their pitch, the round they fill
AMP = dict(at=(144.0, 160.0), pcb=(22.4, 38.4, 1.6), holes=(16.0, 15.2), post=8.0, stand=5.0, tall=10.0,
           rest=(7.2, 4.0, 5.0))      # a bare rest under the speaker end: x from the middle, y from the end, d
INSERT_DEEP = INSERT[1] + 1.0         # M3 x 8 in both

def spk_z(insert=INSERT_DEEP):
    """The speaker's front, and its posts' ends, from the face's front. The seat is raised until an
    insert's hole under the ears leaves 1.0 of the face. insert: that hole's depth."""
    s = SPK
    front = T + max(s["seat_min"], 1.0 + insert + s["post_gap"] - s["ear_z"] - T)
    return front, front + s["ear_z"] - s["post_gap"]

def spk_mount(at=None, insert=INSERT_DEEP):
    """Seat, ribs, corner walls and posts on the face, and the cuts (unmirrored, case coordinates)."""
    s = SPK
    x, y = at or s["at"]
    bw, bh = s["opening"]
    front, top = spk_z(insert)
    rb = s["rib"]
    outer = rect(bw + 2 * rb, bh + 2 * rb, x, y)      # the seat reaches under the side walls and joins the posts
    walls = outer - rect(bw, bh, x, y) - rect(bw + 2 * rb + 1, s["ear_gap"], x, y)
    for sx in (-1, 1):
        for sy in (-1, 1):
            walls -= circle(s["relief"], x + sx * bw / 2, y + sy * bh / 2)
    body = outer.extrude(front - T + 0.01).translate([0, 0, T - 0.01])
    body += walls.extrude(s["rib_h"] + 0.01).translate([0, 0, front - 0.01])
    body -= box3(x - s["wire"] / 2, x + s["wire"] / 2, y + bh / 2, y + bh / 2 + rb + 1, front, front + s["rib_h"] + 1)
    cuts = [circle(s["cone"], x, y).extrude(front).translate([0, 0, T])]
    for sx in (-1, 1):
        px = x + sx * s["ear_pitch"] / 2
        post = circle(s["post"], px, y).extrude(top - T + 0.01).translate([0, 0, T - 0.01])
        body += post - box3(x - bw / 2, x + bw / 2, y - bh, y + bh, front, top + 1)    # out of the body's way
        cuts.append(circle(INSERT[0], px, y).extrude(insert + 0.1).translate([0, 0, top - insert]))
    d, pitch, round_ = s["grille"]
    n = int(round_ / pitch) + 1
    for j in range(-n, n + 1):
        for i in range(-n, n + 1):
            gx, gy = (i + (j % 2) / 2) * pitch, j * pitch * math.sqrt(3) / 2
            if math.hypot(gx, gy) + d / 2 <= round_ / 2:
                cuts.append(Manifold.cylinder(T + 1, d / 2, d / 2, 24).translate([x + gx, y + gy, -0.5]))
    return body, cuts

def spk_solid(at=None):
    """The speaker itself, for checking room (case coordinates)."""
    s = SPK
    x, y = at or s["at"]
    (bw, bh), z = s["opening"], spk_z()[0]
    return (box3(x - bw / 2, x + bw / 2, y - bh / 2, y + bh / 2, z, z + s["deep"])
            + box3(x - s["ears"] / 2, x + s["ears"] / 2, y - 4, y + 4, z + s["ear_z"], z + s["ear_z"] + s["ear_t"]))

def amp_mount(at=None, w=None):
    """The amp's two posts and its rest on the back panel, and the insert holes (the back panel's frame)."""
    a, w, at = AMP, w or EP["size"][0], at or AMP["at"]
    x, y = w - at[0], at[1]
    pitch, end = a["holes"]
    z0, z1 = EP["back"], EP["back"] + a["stand"]
    hy = y + a["pcb"][1] / 2 - end                    # the I2S end is up
    # the parts face the front, I2S end up: the screw terminal (its pins come through) is then at low x
    # here, and the rest goes on the other side, under the plug, where the back should be bare
    rx, ry, rd = a["rest"]
    body = circle(rd, x + rx, y - a["pcb"][1] / 2 + ry).extrude(z1 - z0 + 0.01).translate([0, 0, z0 - 0.01])
    cuts = []
    for sx in (-1, 1):
        px = x + sx * pitch / 2
        body += circle(a["post"], px, hy).extrude(z1 - z0 + 0.01).translate([0, 0, z0 - 0.01])
        cuts.append(circle(INSERT[0], px, hy).extrude(INSERT_DEEP + 0.1).translate([0, 0, z1 - INSERT_DEEP]))
    return body, cuts

def amp_solid(at=None, inside=None):
    """The amp with its tallest part's height all over, for checking room (case coordinates)."""
    a = AMP
    (x, y), (w, l, t) = at or a["at"], a["pcb"]
    z = (inside or EP["depth"] - EP["back"]) - a["stand"]
    return box3(x - w / 2, x + w / 2, y - l / 2 - 3, y + l / 2 + 3, z - t - a["tall"], z)

# The test enclosure: a closed box with the speaker on its front and the amp beside it on its back,
# on the same mounts as the case will get. The back screws on with four countersunk M3 x 8 or 10 into
# heat-set inserts in corner posts. The amp's five wires leave through a slot in the top wall.
SPK_BOX = dict(size=(82.4, 74.4), walls=26.0, spk=(27.0, 37.2), amp=(65.0, 37.2), slot=(14.0, 13.0))
# The amp alone (asked for on 2026-12-22; its sizes are the maker's, so it need not wait for the
# speaker's): the same back mount, and a second slot in the bottom wall for the speaker's wire.
AMP_BOX = dict(size=(40.0, 74.4), walls=22.0, spk=None, amp=(20.0, 37.2), slot=(14.0, 13.0))

def spk_box_posts(b):
    (w, h), q = b["size"], BOX_WALL + EP["back_posts"]["d"] / 2 - 1.0
    return [(x, y) for x in (q, w - q) for y in (q, h - q)]

def spk_box_front(b=SPK_BOX):
    """Unmirrored, as seen from the front."""
    (w, h), H, t = b["size"], b["walls"], BOX_WALL
    outline = rect(w, h, w / 2, h / 2, CORNER)
    body = outline.extrude(T) + (outline - rect(w - 2 * t, h - 2 * t, w / 2, h / 2, 1.0)).extrude(H)
    cuts = []
    if b["spk"]:
        mount, cuts = spk_mount(b["spk"])
        body += mount
    for x, y in spk_box_posts(b):
        body += circle(EP["back_posts"]["d"], x, y).extrude(H) ^ outline.extrude(H)
        cuts.append(circle(INSERT[0], x, y).extrude(INSERT_DEEP + 1.1).translate([0, 0, H - INSERT_DEEP - 1.0]))
    sw, sd = b["slot"]
    cuts.append(box3(b["amp"][0] - sw / 2, b["amp"][0] + sw / 2, h - t - 0.1, h + 1, H - sd, H + 1))
    if not b["spk"]:
        cuts.append(box3(b["amp"][0] - sw / 2, b["amp"][0] + sw / 2, -1, t + 0.1, H - sd, H + 1))
    for c in cuts:
        body -= c
    return body

def spk_box_back(b=SPK_BOX):
    """In the back panel's frame (x from the left seen from behind, z from its outer face)."""
    bp = EP["back_posts"]
    w, h = b["size"]
    body = rect(w, h, w / 2, h / 2, CORNER).extrude(EP["back"])
    mount, cuts = amp_mount(b["amp"], w)
    body += mount
    hd = bp["head"] / 2
    for x, y in spk_box_posts(b):
        cuts.append(circle(bp["screw"], w - x, y).extrude(EP["back"] + 2).translate([0, 0, -1]))
        cuts.append(Manifold.cylinder(hd + 0.01, hd + 0.01, 0.0, 32).translate([w - x, y, -0.01]))
    for c in cuts:
        body -= c
    return body

def speaker_box():
    w, h = SPK_BOX["size"]
    front, back_ = spk_box_front().mirror([1, 0, 0]), spk_box_back().mirror([1, 0, 0])
    save(front, "test_speaker_box_front")
    save(back_, "test_speaker_box_back")
    save_3mf([("test_speaker_box_front", front, 75.0 + w / 2, 128.0 - h / 2),
              ("test_speaker_box_back", back_, 180.0 + w / 2, 128.0 - h / 2)], "test_speaker_box")

def amp_box():
    w, h = AMP_BOX["size"]
    front, back_ = spk_box_front(AMP_BOX).mirror([1, 0, 0]), spk_box_back(AMP_BOX).mirror([1, 0, 0])
    save(front, "test_amp_box_front")
    save(back_, "test_amp_box_back")
    save_3mf([("test_amp_box_front", front, 100.0 + w / 2, 128.0 - h / 2),
              ("test_amp_box_back", back_, 156.0 + w / 2, 128.0 - h / 2)], "test_amp_box")

def ep_case():
    lay = layout_ep()
    w, h = lay["size"]
    t, H = BOX_WALL, EP["depth"] - EP["back"]       # H: the walls' back edge
    outline = rect(w, h, w / 2, h / 2, CORNER)
    (cx, cy), (ex0, ey0, ex1, ey1), (wx, wy) = eink_place()
    win = rect(*EP["win"], wx, wy)
    body = solid(outline - win, lay["parts"], mirror=False)
    # walls, open at the back
    body += (outline - rect(w - 2 * t, h - 2 * t, w / 2, h / 2, 1.0)).extrude(H)
    # the e-ink: pocket behind the skin, rails, ledges, the stop
    sk, rl = EP["skin"], EP["rail"]
    back = sk + EP["eink_depth"] + EP["eink_play"] + EP["button_room"]    # the ledges' front
    lt = EP["ledge_t"]
    rails = rect(ex1 - ex0 + 1, rl, (ex0 + ex1 + 1) / 2, ey1 + rl / 2) + rect(ex1 - ex0 + 1, rl, (ex0 + ex1 + 1) / 2, ey0 - rl / 2)
    for a, b in EINK["bottom_open"]:                 # its plugs and SD card on the bottom edge
        rails -= rect(b - a, rl + 1, cx + (a + b) / 2, ey0 - rl / 2)
    body += (rails ^ outline).extrude(back + lt - sk).translate([0, 0, sk])
    led = EP["ledge"]
    ledges = (rect(ex1 - ex0, led + rl, (ex0 + ex1) / 2, ey1 + rl / 2 - led / 2)
              + rect(ex1 - ex0, led + rl, (ex0 + ex1) / 2, ey0 - rl / 2 + led / 2))
    ledges -= rect(EP["header_gap"], led + 1, cx, ey1 - led / 2)      # the 2x10 header, top centre
    body += (ledges ^ outline).extrude(lt).translate([0, 0, back])
    # room for the header's plugs and wires (asked for on 2026-12-21): the top rail cut down to the
    # e-ink's back across the ledge's gap, so the plugs and their wires have nothing beside them
    gap = EP["header_gap"]
    body -= box3(cx - gap / 2, cx + gap / 2, ey1 - led - 0.5, ey1 + rl + 0.01, back - 0.6, back + lt + 1)
    # The header is a right-angle 2x10 on the e-ink's back, its pins pointing UP to its top edge, so the
    # plugs go in from above through the e-ink's own top-wall slot: the rail gets a port to match
    px0, px1, pz = EP["header_port"]
    body -= box3(cx + px0, cx + px1, ey1 - 0.5, ey1 + rl + 0.01, sk + pz, back + lt + 1)
    stop = rect(ex0 - t + 0.01, ey1 - ey0 + 2 * rl, (t + ex0) / 2, (ey0 + ey1) / 2)
    body += stop.extrude(back + lt)
    pocket = rect(ex1 - ex0, ey1 - ey0, (ex0 + ex1) / 2, (ey0 + ey1) / 2).extrude(back - sk).translate([0, 0, sk])
    # Technic holes: a boss inside the wall at each, so a pin gets its full depth
    zs = (EP["hole_rows"][0], EP["depth"] - EP["hole_rows"][1])
    boss = EP["technic"][4]
    bosses, cuts = technic(w, h, zs, skip=lambda side, zi, y: side == 1 and zi == 0 and ey0 - boss < y < ey1 + boss)
    body += bosses                                   # skip: the right wall's front hole by the e-ink slot
    body += dac_holder()
    if SPK_IN_CASE:
        spk, spk_cut = spk_mount()
        body += spk
        cuts += spk_cut
    body += usb_in_blocks()
    cuts += dac_cuts() + usb_in_cuts()
    posts, holes = back_posts(H)
    body += posts
    cuts += holes
    cuts += join_holes(w, h, "clear")
    body -= pocket
    for c in cuts:
        body -= c
    # the right wall opened for the e-ink to slide in, its dial and buttons to stand out
    body -= Manifold.cube([t + 2, ey1 - ey0, back - sk]).translate([w - t - 1, ey0, sk])
    return body.mirror([1, 0, 0]), lay

def back_post_places():
    """The back panel's screws: (x, y) in case coordinates."""
    w, h = EP["size"]
    q = BOX_WALL + EP["back_posts"]["d"] / 2 - 1.0
    ys = [q, h - q] + [y for y in EP["back_posts"]["y"] if y]
    return [(x, y) for x in (q, w - q) for y in ys]

def back_posts(H):
    """The posts the back panel screws into, their back faces on the walls' back edge H, and their
    insert holes. Each a round post into the walls, a 45-degree cone under it."""
    bp = EP["back_posts"]
    r, ph = bp["d"] / 2, bp["h"]
    d, deep = INSERT
    posts, holes = [], []
    for x, y in back_post_places():
        p = Manifold.cylinder(ph - r, r, r, 48).translate([0, 0, H - ph + r])
        p += Manifold.cylinder(r, 0.6, r, 48).translate([0, 0, H - ph])
        posts.append(p.translate([x, y, 0]))
        holes.append(Manifold.cylinder(deep + 1.0, d / 2, d / 2, 32).translate([x, y, H - deep - 1.0 + 0.01]))
    return Manifold.batch_boolean(posts, OpType.Add), holes

def join_holes(w, h, kind, z=None):
    """The side joints: "clear" holes through the left wall, or "insert" holes into the right wall
    (with "boss" giving the bosses inside it). z: from the box's face (case_EP: EP["join"]["z"])."""
    j = EP["join"]
    z = j["z"] if z is None else z
    t = BOX_WALL
    d, deep = INSERT
    out = []
    for yd in j["y_down"]:
        y = h - yd
        if kind == "clear":
            out.append(Manifold.cylinder(t + 2, EP["back_posts"]["screw"] / 2, EP["back_posts"]["screw"] / 2, 32)
                       .rotate([0, 90, 0]).translate([-1, y, z]))
        elif kind == "boss":
            b = j["boss"]
            out.append(box3(w - j["deep"], w - t + 0.01, y - b / 2, y + b / 2, z - b / 2, z + b / 2))
        else:
            out.append(Manifold.cylinder(deep + 1.5, d / 2, d / 2, 32).rotate([0, -90, 0]).translate([w + 0.01, y, z]))
    return out

def back_panel():
    """The back panel, as printed: outer face on the bed, built in its own frame (x from the left
    seen from behind, z from its outer face) and mirrored, as the face is. It carries the ESP32's
    holder (the lid in it, flush with the outside, so BOOT, RST and the LED are reachable from the
    back) and countersunk holes for the screws into the case's posts."""
    w, h = EP["size"]
    bt = EP["back"]
    bp = EP["back_posts"]
    body = rect(w, h, w / 2, h / 2, CORNER).extrude(bt)
    body += esp_bay()
    for c in esp_cuts():
        body -= c
    for x, y in back_post_places():
        xb = w - x
        body -= Manifold.cylinder(bt + 2, bp["screw"] / 2, bp["screw"] / 2, 32).translate([xb, y, -1])
        hd = bp["head"] / 2
        body -= Manifold.cylinder(hd + 0.01, hd + 0.01, 0.0, 32).translate([xb, y, -0.01])   # 90-degree countersink
    if SPK_IN_CASE:
        amp, amp_cut = amp_mount()
        body += amp
        for c in amp_cut:
            body -= c
    body += esp_holder("lid")
    return body.mirror([1, 0, 0])

# A test print of the power socket's mount (asked for on 2026-12-21, before deciding how to hold it):
# the bottom-left corner of case_EP, the bottom wall up to just past the flange, a strip of the face
# and the left wall's end, cut short of the Technic bosses and the DAC holder. Full depth, and wide
# enough to take the blocks whole (at 26 x 32 it cut into the wall of an insert's hole).
USB_IN_TEST = dict(x=26.8, y=11.0, z=45.0)

def usb_in_test(body):
    """case_EP's print body (mirrored) cut down to the power socket's corner."""
    k = USB_IN_TEST
    return body ^ box3(-k["x"], 1.0, -1.0, k["y"], -1.0, k["z"])

# A test print of the e-ink's slide-in and the K0's top (asked for on 2026-12-21; the user kept the
# slide-in rails over snap hooks): a full-width band of case_EP from the K0 pocket's top bed bar to
# the top wall, the matrix's pocket included (asked for: to test the wires from the e-ink's header
# into the space under the matrix), the walls cut to 22 (the K0's lip and bar reach 20).
# Tests the e-ink sliding in, its window and dial, its header's wiring, an FPC head over the K0's port.
EINK_K0_TEST = dict(y0=105.0, y1=241.0, z=22.0)

def eink_k0_test(body):
    """case_EP's print body (mirrored) cut down to the e-ink band and the K0's top."""
    k, w = EINK_K0_TEST, EP["size"][0]
    return body ^ box3(-w - 1.0, 1.0, k["y0"], k["y1"], -1.0, k["z"])

def draw_ep(lay, bad):
    """The layout drawing, with the e-ink band, window and side holes added."""
    w, h = lay["size"]
    svg = draw_layout(lay, bad)
    (cx, cy), (ex0, ey0, ex1, ey1), (wx, wy) = eink_place()
    b0, b1 = EP["band"]
    ww, wh = EP["win"]
    o = [r_(0, b0, w, b1 - b0, "#26262a"),
         r_(wx - ww / 2, h - wy - wh / 2, ww, wh, "#eceae2", 0.6),
         t_(wx, h - wy - 6, "e-ink 5.79&#8243;", 5.0, "#222"),
         t_(wx, h - wy + 2, f"window {ww:g} x {wh:g} &#183; slides in from the right", 3.2, "#555"),
         t_(wx, h - wy + 8, "PRESET 12 &#183; CH 3 &#183; 120 BPM", 4.0, "#222"),
         r_(w - 0.2, h - cy - 6.6, 2.35, 13.2, ORANGE, 1.0)]
    for yd in EP["holes"]:
        for x in (0, w):
            o.append(f'<circle cx="{x}" cy="{yd}" r="{EP["technic"][1] / 2}" fill="none" stroke="#4466cc" stroke-width="0.5"/>')
    e = ESP                                          # the ESP32 on the back panel, its USB-C ports facing down
    x0, x1, y0, y1 = esp_room()
    x0, x1 = w - x1, w - x0                          # the back panel's frame to the face's
    o.append(r_(x0, h - y1, x1 - x0, y1 - y0, "#eef3fb", 0.5,
                'fill-opacity="0.85" stroke="#4466cc" stroke-width="0.4" stroke-dasharray="1.5 1"'))
    o.append(t_((x0 + x1) / 2, h - y1 + 8, "ESP32 inside", 2.8, "#4466cc"))
    o.append(t_((x0 + x1) / 2, h - y1 + 12, "on the back panel", 2.4, "#4466cc"))
    for u in e["usb"]:
        o.append(r_((x0 + x1) / 2 + u - 4.5, h - y0 - 1.5, 9.0, 1.5, "#4466cc"))
    o.append(t_((x0 + x1) / 2, h - y0 + 5, "USB-C x2 (K0, power)", 2.4, "#4466cc"))
    kx, ky = [(x, y) for k, x, y in lay["parts"] if k == "k0"][0]
    ktop = h - ky - PARTS["k0"]["win"][1] / 2          # the K0's USB-C, inside: an FPC cable to the ESP32
    o.append(r_(kx + K0_USB - 4.5, ktop - 1.6, 9.0, 1.6, "#4466cc"))
    u = EP["usb_in"]
    o.append(r_(u["x"] - u["grip"][0] / 2, h, u["grip"][0], 1.6, "#4466cc"))
    o.append(t_(u["x"], h + 5.5, "USB-C in", 3.0, "#4466cc"))
    f = dac_frame()                                  # the DAC on the face, next to the power opening
    ox, oy, _ = f["off"]
    x0, x1 = ox - (f["bx1"] + 2.0), ox + DAC["ix"] + 2.0
    y1 = oy - (f["ky0"] - 2.15)                      # the shelf's top edge (turned)
    o.append(r_(x0, h - y1, x1 - x0, y1 - BOX_WALL, "#f3eefb", 0.5,
                'fill-opacity="0.85" stroke="#7a4fb8" stroke-width="0.4" stroke-dasharray="1.5 1"'))
    o.append(t_((x0 + x1) / 2, h - y1 + 5, "PCM5102 behind", 2.8, "#7a4fb8"))
    jx = ox - f["jx"]
    o.append(f'<circle cx="{jx:.2f}" cy="{h + 1.5}" r="{DAC["plug_d"] / 2}" fill="none" stroke="#7a4fb8" stroke-width="0.5"/>')
    o.append(t_(jx + 8, h + 5.5, "headphones", 3.0, "#7a4fb8", "start"))
    if SPK_IN_CASE:
        (x, y), (bw, bh) = SPK["at"], SPK["opening"]           # the speaker on the face, the amp on the back panel
        dash = 'stroke="#2f8f5b" stroke-width="0.4" stroke-dasharray="1.5 1"'
        o.append(r_(x - SPK["ears"] / 2, h - y - 4, SPK["ears"], 8, "none", 3, dash))
        o.append(r_(x - bw / 2, h - y - bh / 2, bw, bh, "none", 1, dash))
        o.append(f'<circle cx="{x}" cy="{h - y}" r="{SPK["grille"][2] / 2}" fill="#77776f" fill-opacity="0.5"/>')
        o.append(t_(x, h - y + 1, "speaker", 3.2, "#fff"))
        (x, y), (bw, bh, _) = AMP["at"], AMP["pcb"]
        o.append(r_(x - bw / 2, h - y - bh / 2, bw, bh, "#eaf6ef", 1, 'fill-opacity="0.85" ' + dash))
        o.append(t_(x, h - y, "amp", 3.0, "#2f8f5b"))
        o.append(t_(x, h - y + 4, "on the back", 2.4, "#2f8f5b"))
    for gx in range(1, int(w // EP["grid"])):          # the 8 mm grid, faint
        o.append(f'<line x1="{gx * 8}" y1="0" x2="{gx * 8}" y2="{h}" stroke="#4466cc" stroke-opacity="0.12" stroke-width="0.25"/>')
    for gy in range(1, int(h // EP["grid"])):
        o.append(f'<line x1="0" y1="{gy * 8}" x2="{w}" y2="{gy * 8}" stroke="#4466cc" stroke-opacity="0.12" stroke-width="0.25"/>')
    svg = re.sub(r'<circle [^>]*r="2.6" fill="#b9b9b3"[^>]*/>', "", svg)   # no corner screws: one piece
    head, tail = svg.rsplit("</svg>", 1)
    # the band goes under the parts: put it right after the plate
    plate = r_(0, 0, w, h, PLATE, CORNER)
    head = head.replace(plate, plate + "\n" + o[0], 1)
    return head + "\n".join(o[1:]) + "\n</svg>" + tail

# ---------------------------------------------------------------- checks
def check(lay):
    w, h = lay["size"]
    boxes = [(k, behind(k, x, y)) for k, x, y in lay["parts"]]
    bad = []
    for n, (k, b) in enumerate(boxes):
        if (b[0] < 2 or b[1] < 2 or b[2] > w - 2 or b[3] > h - 2):
            bad.append(f"{k} within 2 mm of the edge")
        for k2, c in boxes[n + 1:]:
            if b[0] < c[2] and c[0] < b[2] and b[1] < c[3] and c[1] < b[3]:
                bad.append(f"{k} and {k2} collide behind the panel")
    return bad

# ---------------------------------------------------------------- drawings
INK, PLATE, DARK, RED, DIM, ORANGE = "#1a1a1a", "#d9d9d4", "#141414", "#ff3b1f", "#3a1410", "#ff6a13"
MONO = "font-family=\"'IBM Plex Mono', monospace\""
K0_KEYS = [(0, 0, 1, 1), (1.25, 0, 1, 1), (2.25, 0, 1, 1), (3.25, 0, 1, 1), (4.25, 0, 1, 1),
           (0, 1.25, 1, 1), (1.25, 1.25, 1, 1), (2.25, 1.25, 1, 1), (3.25, 1.25, 1, 1), (4.25, 1.25, 1, 1),
           (0, 2.25, 1, 1), (1.25, 2.25, 1, 1), (2.25, 2.25, 1, 1), (3.25, 2.25, 1, 1), (4.25, 2.25, 1, 2),
           (0, 3.25, 1, 1), (1.25, 3.25, 1, 1), (2.25, 3.25, 1, 1), (3.25, 3.25, 1, 1),
           (0, 4.25, 1, 1), (1.25, 4.25, 1, 1), (2.25, 4.25, 1, 1), (3.25, 4.25, 1, 1),
           (0, 5.25, 1, 1), (1.25, 5.25, 2, 1), (3.25, 5.25, 1, 1), (4.25, 4.25, 1, 2)]

def path(shape, flip):
    """An SVG path for a CrossSection; flip is the height to turn y over with."""
    d = []
    for poly in shape.to_polygons():
        d.append("M" + " L".join(f"{x:.2f},{flip - y:.2f}" for x, y in poly) + "Z")
    return " ".join(d)

def r_(x, y, w, h, fill, rx=0.0, extra=""):
    return f'<rect x="{x:.2f}" y="{y:.2f}" width="{w:.2f}" height="{h:.2f}" rx="{rx}" fill="{fill}" {extra}/>'

def t_(x, y, s, size=3.0, fill="#555", anchor="middle", extra=""):
    return f'<text x="{x:.2f}" y="{y:.2f}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" {MONO} {extra}>{s}</text>'

def draw_part(kind, cx, cy, H, n):
    """A part as it looks from the front. H turns y over; n counts parts of this kind."""
    o, y = [], H - cy
    if kind in ("pot", "potv"):
        a = math.radians(-130 + 65 * n)
        o.append(f'<circle cx="{cx}" cy="{y}" r="{POT_CAP / 2}" fill="{INK}"/>')
        o.append(f'<line x1="{cx + 3 * math.sin(a):.2f}" y1="{y - 3 * math.cos(a):.2f}" x2="{cx + 8.5 * math.sin(a):.2f}" '
                 f'y2="{y - 8.5 * math.cos(a):.2f}" stroke="{ORANGE}" stroke-width="1.4" stroke-linecap="round"/>')
        o.append(t_(cx, y + POT_CAP / 2 + 4.2, f"K{n + 1}", 3.0))
        return o
    w, h = PARTS[kind]["win"]
    x0, y0 = cx - w / 2, y - h / 2
    if kind == "matrix":
        o.append(r_(x0, y0, w, h, DARK))
        for c in range(32):
            top = 1.2 + 3.4 * abs(math.sin(c * 0.41 + 0.6)) + 2.6 * abs(math.sin(c * 0.13))
            for row in range(8):
                lit = (7 - row) < top
                o.append(f'<circle cx="{x0 + 0.4 + 2 + 4 * c:.1f}" cy="{y0 + 0.2 + 2 + 4 * row:.1f}" r="1.5" fill="{RED if lit else DIM}"/>')
    elif kind == "seg":
        o.append(r_(x0, y0, w, h, "#140606"))
        o.append(t_(cx, y + 3.4, ["PAGE", " 440", "  72", " 0.35", "  12"][n % 5].replace(" ", "&#160;"), 9.0, RED,
                    extra='font-weight="700" letter-spacing="0.6"'))
    elif kind == "oled":
        o.append(r_(x0, y0, w, h, "#05070a"))
        pts = " ".join(f"{x0 + 3 + i * (w - 6) / 40:.1f},{y + (h / 2 - 5) * math.sin(i * 0.55) * math.exp(-i / 30):.1f}" for i in range(41))
        o.append(f'<polyline points="{pts}" fill="none" stroke="#bfe9ff" stroke-width="0.6"/>')
        o.append(t_(x0 + 3, y0 + 5.5, "CH 1 &#183; SCOPE", 3.0, "#bfe9ff", "start"))
    elif kind == "strip":
        o.append(r_(x0, y0, w, h, "#05070a"))
        for i, c in enumerate(["#ff6a13", "#ffd23f", "#3ddc97", "#4aa3ff", "#b388ff", "#ff5c8a", "#9aa0a6", "#e9e8e1"]):
            o.append(r_(x0 + 2.5 + i * 6.6, y0 + 3, 5.4, h - 6, c, 0.8))
    elif kind == "k0":
        o.append(r_(x0, y0, w, h, "#9f9f99", PARTS[kind]["r"]))
        o.append(r_(x0 + 0.3, y0 + 0.3, w - 0.6, h - 0.6, "#1c1c1c", PARTS[kind]["r"]))
        u = min((w - 5) / 5.25, (h - 5) / 6.25)
        kx, ky = cx - 5.25 * u / 2, y - 6.25 * u / 2
        for i, (a, b, kw, kh) in enumerate(K0_KEYS):
            if i == 0:
                o.append(f'<circle cx="{kx + u / 2:.2f}" cy="{ky + u / 2:.2f}" r="{u * 0.42:.2f}" fill="#555" stroke="#2a2a2a" stroke-width="1"/>')
                continue
            fill = ORANGE if (a > 4 and b < 4) else "#e9e8e1" if a > 4 else "#3a3a3a"
            o.append(r_(kx + a * u + 0.8, ky + b * u + 0.8, kw * u - 1.6, kh * u - 1.6, fill, 1.5))
    return o

def draw_layout(lay, bad):
    w, h = lay["size"]
    m, foot = 12.0, 12.0
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{-m} {-m} {w + 2 * m} {h + m + foot + 8}" '
         f'width="{(w + 2 * m) * 3:.0f}" height="{(h + m + foot + 8) * 3:.0f}" role="img" '
         f'aria-label="Layout {lay["key"]}, {lay["title"]}, {w:g} by {h:g} mm, seen from the front">']
    o.append(r_(0, 0, w, h, PLATE, CORNER))
    i = SCREW_INSET
    for x in (i, w - i):
        for y in (i, h - i):
            o.append(f'<circle cx="{x}" cy="{y}" r="2.6" fill="#b9b9b3" stroke="#8f8f8a" stroke-width="0.3"/>')
    for x, y, sw, sh, label in lay["spare"]:
        o.append(r_(x, h - y - sh, sw, sh, "none", 2, 'stroke="#8a8a84" stroke-width="0.4" stroke-dasharray="2 1.5"'))
        o.append(t_(x + sw / 2, h - y - sh / 2 + 1, label, 3.0, "#555"))
    for k, x, y in lay["parts"]:                       # what hides behind the panel
        b = behind(k, x, y)
        if k in ("pot", "potv"):
            o.append(f'<circle cx="{x}" cy="{h - y}" r="{POT_BODY / 2}" fill="none" stroke="#77776f" stroke-width="0.3" stroke-dasharray="1.5 1"/>')
        elif k != "k0":
            o.append(r_(b[0], h - b[3], b[2] - b[0], b[3] - b[1], "none", 0.5, 'stroke="#77776f" stroke-width="0.3" stroke-dasharray="1.5 1"'))
        else:                                            # the wall round the K0, and its top notch
            d = PARTS["k0"]
            t, n, (kw, kh) = d["wall"], d["notch"], d["win"]
            o.append(r_(x - kw / 2 - t, h - y - kh / 2 - t, kw + 2 * t, kh + 2 * t, "none", d["r"] + t, 'stroke="#77776f" stroke-width="0.3" stroke-dasharray="1.5 1"'))
            o.append(r_(x - n / 2, h - y - kh / 2 - t - 0.6, n, t + 1.2, PLATE))
            o.append(t_(x, h - y - kh / 2 - t - 2.5, f"{n:g} mm notch: USB-C and switch", 3.0, "#555"))
            for bar in k0_bars(x, y):                     # the bed's cross bars, behind the K0
                bx0, by0, _, bx1, by1, _ = bar.bounding_box()
                o.append(r_(bx0, h - by1, bx1 - bx0, by1 - by0, "none", 0, 'stroke="#ff6a13" stroke-width="0.4" stroke-dasharray="2 1.2"'))
        if PARTS.get(k, {}).get("side_notch"):          # the gap in the lip for the header
            d = PARTS[k]
            o.append(r_(x + d["win"][0] / 2, h - y - d["side_notch"] / 2, WALL + 0.6, d["side_notch"], "#c9c9c3", 0.3, 'stroke="#77776f" stroke-width="0.3"'))
        if k == "seg":                                   # the header relief, sunk 1 mm in the back
            x0, x1, hh, _ = HEADER
            o.append(r_(x + x0, h - y - hh / 2, x1 - x0, hh, "#c9c9c3", 0.4, 'stroke="#77776f" stroke-width="0.3"'))
    count = {}
    for k, x, y in lay["parts"]:
        n = count.get(k, 0)
        count[k] = n + 1
        o += draw_part(k, x, y, h, n)
    # the size, under the panel
    y = h + 6
    o.append(f'<line x1="0" y1="{y}" x2="{w}" y2="{y}" stroke="#aaa" stroke-width="0.3"/>')
    for x in (0, w):
        o.append(f'<line x1="{x}" y1="{y - 2}" x2="{x}" y2="{y + 2}" stroke="#aaa" stroke-width="0.3"/>')
    o.append(t_(w / 2, y + 6, f"{w:g} mm wide &#183; {h:g} mm tall &#183; bed 256 x 256", 4.0, "#bbb"))
    if bad:
        o.append(t_(w / 2, y + 11, "; ".join(bad), 3.5, RED))
    o.append("</svg>")
    return "\n".join(o)

def draw_tests(items):
    """The test-fit pieces on the 256 mm bed, seen from the front."""
    B = 256.0
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-6 -6 {B + 12} {B + 12}" width="{(B + 12) * 3:.0f}" '
         f'height="{(B + 12) * 3:.0f}" role="img" aria-label="The test-fit pieces laid out on the 256 mm bed">']
    o.append(r_(0, 0, B, B, "#232323", 3, 'stroke="#555" stroke-width="0.4"'))
    for g in range(1, 10):
        o.append(f'<line x1="{g * 25.6}" y1="0" x2="{g * 25.6}" y2="{B}" stroke="#2e2e2e" stroke-width="0.3"/>')
        o.append(f'<line x1="0" y1="{g * 25.6}" x2="{B}" y2="{g * 25.6}" stroke="#2e2e2e" stroke-width="0.3"/>')
    for name, shape, labels, cx, cy in items:
        s = shape.translate([cx, cy])
        o.append(f'<path d="{path(s, B)}" fill="{PLATE}" fill-rule="evenodd"/>')
        for lab in labels:
            o.append(f'<path d="{path(lab.translate([cx, cy]), B)}" fill="#8f8f8a" fill-rule="evenodd"/>')
        x0, y0, x1, y1 = s.bounds()
        o.append(t_(x0, B - y1 - 2.5, name, 3.6, "#bbb", "start"))
    o.append("</svg>")
    return "\n".join(o)

# ---------------------------------------------------------------- main
# The rig (asked for on 2026-12-21): the user's EP-133 and EP-136 Sidekick clicked together with LEGO,
# the Sidekick on the EP-133's right, and case_EP pinned on the Sidekick's right. The EP-133s are 16
# thick (teenage engineering: 240 x 176 x 16) against case_EP's 48, so each stands on a riser 32 tall
# (4 grid units) and the three faces are level. Every hole is on the 8 mm grid from the face: the
# EP-133s' own side holes (taken as mid-thickness, 8 behind the face) meet case_EP's front row; the
# risers' bottom row (40 behind the face, 8 above the desk) meets case_EP's back row, and a second
# row 24 behind the face pins the two risers together. A riser: the EP-133's outline, walls, a deck
# round the top 14 wide for the EP-133 to rest on (open in the middle), open underneath. It prints
# deck down. Nothing holds an EP-133 down onto its riser but the pins to its neighbours. The boxes are
# screwed together side by side (EP["join"]): M3 from inside each box through its left wall into a
# heat-set insert in the right wall of the box on its left (riser into riser, case_EP into the
# Sidekick's riser), the heads reached from under the risers and through case_EP's back.
RISER = dict(h=32.0, deck=2.4, ledge=14.0)   # no Technic holes in the risers since they are screwed (2026-12-21)
# The Sidekick is half the EP-133's width (teenage engineering's EP-136 page: 240 x 88 x 16, 11 grid
# units; its press release said 84), so it has its own riser, 88 wide. Its side holes are taken to be
# at the EP-133's places (to check: it clicks onto the EP-133 with LEGO).
SIDEKICK_W = 88.0

# The EP-133's riser has a cheek (asked for on 2026-12-21): its left wall carried up the EP-133's left
# side to its face, 8 thick on the outside of the wall (the riser is then 184 wide), with Technic holes
# at the EP-133's side holes, 8 behind its face. LEGO pins pushed in from outside hold the EP-133's
# left end; its right end is pinned to the Sidekick, the Sidekick's right to case_EP's front row, and
# the risers and case_EP are screwed together, so each instrument is caught at both ends. With the
# cheek the riser prints open side down, so the deck's underside slopes at 45 degrees to the wall.
CHEEK = dict(t=8.0, up=16.0)

def ep_riser(w=None, cheek=False):
    """One riser w wide (the EP-133's 176 by default), in its own frame: z = 0 its top, where the
    EP-133 or the Sidekick sits, z going down to the desk at RISER["h"]; the cheek above z = 0."""
    h = EP["size"][1]
    w = w or EP["size"][0]
    t, H, r = BOX_WALL, RISER["h"], RISER
    outline = rect(w, h, w / 2, h / 2, CORNER)
    body = (outline - rect(w - 2 * t, h - 2 * t, w / 2, h / 2, 1.0)).extrude(H)
    body += (outline - rect(w - 2 * r["ledge"], h - 2 * r["ledge"], w / 2, h / 2, 4.0)).extrude(r["deck"])
    if cheek:                                        # the deck's 45-degree underside, in 0.4 steps
        step, z = 0.4, r["deck"]
        while z < r["deck"] + r["ledge"] - t:
            i = r["ledge"] - (z - r["deck"]) - step
            ring = outline - rect(w - 2 * i, h - 2 * i, w / 2, h / 2, 4.0)
            body += ring.extrude(step + 0.01).translate([0, 0, z])
            z += step
    cuts = []                                        # no Technic holes: the risers are screwed together (2026-12-21)
    # the side joints, 16 above the desk as on case_EP: inserts in the right wall, clear holes in the left
    jz = H - (EP["depth"] - EP["join"]["z"])
    body += Manifold.batch_boolean(join_holes(w, h, "boss", jz), OpType.Add)
    cuts += join_holes(w, h, "insert", jz) + join_holes(w, h, "clear", jz)
    if cheek:
        ct, up = CHEEK["t"], CHEEK["up"]
        cs = rect(ct + 1.0, h, -ct / 2 + 0.5, h / 2, 0.0) ^ rect(ct + 1.0 + 2 * CORNER, h, -ct / 2 + 0.5 + CORNER, h / 2, CORNER)
        body += cs.extrude(H + up).translate([0, 0, -up])
        bore, cb, cbd, _, _ = EP["technic"]
        for yd in EP["holes"]:
            for z in (-up / 2,):                     # the EP-133's row
                cuts += [Manifold.cylinder(ct + 0.2, bore / 2, bore / 2, 48).rotate([0, 90, 0]).translate([-ct - 0.1, h - yd, z]),
                         Manifold.cylinder(cbd + 0.1, cb / 2, cb / 2, 48).rotate([0, 90, 0]).translate([-ct - 0.1, h - yd, z])]
    for c in cuts:
        body -= c
    return body

def riser_print(body):
    """A riser as it prints. In its own frame z runs down from its top, so the frame is a mirror
    image: without a cheek it prints deck down (mirrored in x to undo that), with one open side down
    (z turned to height above the bed)."""
    zmin = body.bounding_box()[2]
    if zmin < -0.5:
        return body.mirror([0, 0, 1]).translate([0, 0, RISER["h"]])
    return body.mirror([1, 0, 0])

def draw_rig(case_body, back, risers, path):
    """A picture of the rig: from the front and above, and from the right side."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from mpl_toolkits.mplot3d.art3d import Poly3DCollection
    w, h = EP["size"]
    H, rh = EP["depth"], RISER["h"]
    ep_t = H - rh
    def world(body, dx, top, flip=True):
        """A body built face (or top) on z = 0, z going back, placed with that face at height top."""
        m = mesh_of(body)
        v = m.vertices.copy()
        v[:, 2] = top - v[:, 2]
        v[:, 0] += dx
        return v[m.faces]
    def block(x0, x1, y0, y1, z0, z1):
        return world(box3(x0, x1, y0, y1, 0, z1 - z0), 0, z1)
    parts = []                                   # (triangles, colour)
    grey, dark, orange, white, riser_c = "#c9c9c4", "#3a3a3a", "#ff6a13", "#ecebe6", "#7fa7d9"
    sw = SIDEKICK_W
    X = (0.0, w, w + sw)                         # left edges: EP-133, Sidekick, case_EP
    total = 2 * w + sw
    b0, b1 = EP["band"]
    parts.append((world(risers[0], 0, rh), riser_c))                     # the EP-133
    parts.append((block(0, w, 0, h, rh, H), grey))
    parts.append((block(12, w - 12, h - b1 + 4, h - b0 - 4, H, H + 0.3), dark))     # display band
    for gx in range(4):                                                   # pads
        for gy in range(4):
            x, y = 72 + gx * 24, 20 + gy * 24
            parts.append((block(x, x + 18, y, y + 18, H, H + 1.5), orange if (gx == 3 and gy == 0) else "#9b9b96"))
    for gy in range(3):                                                    # left column of buttons
        parts.append((block(14, 50, 20 + gy * 24, 38 + gy * 24, H, H + 1.5), "#9b9b96"))
    dx = X[1]                                                              # the Sidekick (a stand-in face)
    parts.append((world(risers[1], dx, rh), riser_c))
    parts.append((block(dx, dx + sw, 0, h, rh, H), white))
    parts.append((block(dx + 10, dx + sw - 10, h - b1 + 4, h - b0 - 4, H, H + 0.3), dark))
    for gy in range(4):
        for gx in range(2):
            x, y = dx + 14 + gx * 34, 20 + gy * 24
            parts.append((block(x, x + 26, y, y + 18, H, H + 1.5), "#9b9b96"))
    cb = case_body.mirror([1, 0, 0])             # back to the front view (ep_case mirrors for printing)
    parts.append((world(cb, X[2], H), "#4d4f53"))
    mb = mesh_of(back)                           # as printed: x - w is case x, z up from the desk
    vb = mb.vertices.copy()
    vb[:, 0] += X[2] + w
    parts.append((vb[mb.faces], "#5d6066"))
    (cx, cy), _, (wx, wy) = eink_place()
    parts.append((block(X[2] + wx - EP["win"][0] / 2, X[2] + wx + EP["win"][0] / 2,
                        wy - EP["win"][1] / 2, wy + EP["win"][1] / 2, H - 1.3, H - 1.2), "#e6e4dc"))   # e-ink
    for k, x, y in layout_ep()["parts"]:          # stand-ins in the windows
        ww, wh = PARTS[k]["win"]
        if k == "matrix":
            parts.append((block(X[2] + x - ww / 2, X[2] + x + ww / 2, y - wh / 2, y + wh / 2, H - 3.5, H - 3.4), "#2a0d0d"))
            for i in range(0, 32, 3):
                for j in range(8):
                    px, py = X[2] + x - ww / 2 + (i + 0.5) * ww / 32, y - wh / 2 + (j + 0.5) * wh / 8
                    parts.append((block(px - 1.4, px + 1.4, py - 1.4, py + 1.4, H - 3.4, H - 3.3), "#ff3b1f"))
        elif k == "k0":
            pitch = min(ww / 4, wh / 5)
            for i in range(4):
                for j in range(5):
                    kx, ky = X[2] + x + (i - 1.5) * pitch, y + (j - 2) * pitch
                    parts.append((block(kx - pitch * 0.42, kx + pitch * 0.42, ky - pitch * 0.42, ky + pitch * 0.42, H - 6, H + 1.0), "#e9e7e1"))
    tris = np.concatenate([t for t, _ in parts])
    base = np.concatenate([np.tile(matplotlib.colors.to_rgb(c), (len(t), 1)) for t, c in parts])
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    light = np.array([0.35, -0.55, 0.75]); light /= np.linalg.norm(light)
    cols = np.clip(base * (0.5 + 0.5 * np.abs(n @ light))[:, None], 0, 1)
    fig = plt.figure(figsize=(16, 10), dpi=110)
    # from the front and above; then straight at the front edges, where the risers show
    views = [(fig.add_axes([-0.12, 0.22, 1.24, 0.95], projection="3d"), 38, -70, (-40, h + 20), (-20, 70), 1.0),
             ]
    for ax, elev, azim, ylim, zlim, zoom in views:
        ax.add_collection3d(Poly3DCollection(tris, facecolors=cols, edgecolors="none", linewidths=0))
        ax.set_xlim(-5, total + 5); ax.set_ylim(*ylim); ax.set_zlim(*zlim)
        ax.set_box_aspect((total + 10, ylim[1] - ylim[0], zlim[1] - zlim[0]), zoom=zoom)
        ax.set_proj_type("ortho")
        ax.view_init(elev=elev, azim=azim)
        ax.set_axis_off()
    # the front edges, drawn flat to scale, with the side holes where pins join neighbours
    ax = fig.add_axes([0.06, 0.13, 0.88, 0.2])
    from matplotlib.patches import Rectangle, Circle
    for x0, bw, col, lab in ((X[0], w, grey, "EP-133"), (X[1], sw, white, "Sidekick")):
        ax.add_patch(Rectangle((x0, 0), bw, rh, fc=riser_c, ec="k", lw=0.6))
        ax.add_patch(Rectangle((x0, rh), bw, ep_t, fc=col, ec="k", lw=0.6))
        ax.text(x0 + bw / 2, rh + ep_t / 2, lab, ha="center", va="center", fontsize=10)
        ax.text(x0 + bw / 2, rh / 2, f"riser {bw:g} x {rh:g}", ha="center", va="center", fontsize=10, color="white")
    ax.add_patch(Rectangle((-CHEEK["t"], 0), CHEEK["t"], H, fc=riser_c, ec="k", lw=0.6))   # the cheek
    ax.add_patch(Rectangle((X[2], 0), w, H, fc="#4d4f53", ec="k", lw=0.6))
    ax.text(X[2] + w / 2, H / 2, f"espsynth, case_EP {H:g}", ha="center", va="center", fontsize=10, color="white")
    for x, z in ((-CHEEK["t"], H - 8), (X[1], H - 8), (X[2], H - 8), (total, H - 8), (total, 8)):
            ax.add_patch(Circle((x, z), EP["technic"][1] / 2, fc="#ffd23f", ec="k", lw=0.5, zorder=5))
    jz = EP["depth"] - EP["join"]["z"]
    for x in (X[1], X[2]):                           # the screw joints
        ax.add_patch(Rectangle((x - 5, jz - 1.7), 10, 3.4, fc="#222", ec="none", zorder=6))
    ax.add_patch(Rectangle((X[2], 0), w, EP["back"], fc="#6d7076", ec="k", lw=0.4))
    ax.text(total + 8, jz, "M3 joints", va="center", fontsize=9)
    ax.text(total + 8, 1.5, "back panel", va="center", fontsize=8)
    for z in (8, 16, 24, 32, 40, 48):
        ax.axhline(z, color="#4466cc", lw=0.3, alpha=0.4, zorder=0)
    ax.set_xlim(-12, total + 40); ax.set_ylim(-4, H + 6); ax.set_aspect("equal"); ax.set_axis_off()
    ax.text(total + 8, H - 8, "face row", va="center", fontsize=9)
    ax.text(total + 8, 8, "back row", va="center", fontsize=9)
    fig.text(0.03, 0.07, "EP-133   |   Sidekick   |   espsynth (case_EP)", fontsize=16, weight="bold")
    fig.text(0.03, 0.015, f"EP-133 and Sidekick: {ep_t:g} thick on {rh:g} risers (blue), faces level with case_EP's {H:g}. "
             f"Rig {total + CHEEK['t']:g} x {h:g} x {H:g} (with the EP-133 riser's cheek). \n"
             f"LEGO pins only at the faces (yellow). Boxes screwed side to side (M3 into heat-set inserts, 16 above the desk); case_EP's back panel screws on.", fontsize=11)
    fig.savefig(path)
    plt.close(fig)

# ---------------------------------------------------------------- display enclosures (test prints)
# The OLED and the strip each in a closed box: a bezel whose window shows the picture only, a pocket
# round the board, and a stiff back on four M3 screws into heat-set inserts (INSERT) beside the board.
# First print (2026-12-21): windows, bezel and fit right (keep them); its click-in back with springy
# tongues was flimsy and the boards sat loose, so the back is now a 3 mm plate with solid pads and the
# pocket 0.2 instead of 0.3 clear. The inserts cannot go under the OLED board's own corner holes: the
# glass corner is 2.2 from a hole's centre, an insert's radius is 2 and it needs a wall round it.
# For the case: the shell's block (behind the 3 mm face) goes on the back of the face as it is.
# Everything from the board's centre, seen from the front (x right, y up); z from the front face.
# OLED: the 4-pin "2.42OLED-IIC VER:1.1" board: 70.1 x 48.1, from a CAD model's to-scale views, checked
# against product photos (the first print fitted). Glass 62.3 x 39 and 3.16 thick with its tape, a 1 mm hump
# at the bottom, board 1.0 thick in the CAD; the picture sits 3.05 above the board's centre.
# Strip: the seller's drawing. Board 73.15 x 21.08, header at the left; glass module 62.5 x 17.9, 3.54
# from the header's end; picture 55.3 x 14.8, 5.15 from it. 3.56 thick in all.
DISPLAYS = {
    "oled": dict(pcb=(70.2, 48.1), win=(0.0, 3.05),
                 recess=[(-31.85, 31.95, -20.7, 21.4),                     # glass
                         (-35.3, -30.0, -7.0, 7.0), (-7.0, 7.0, 19.0, 24.25)],   # solder tails of either header
                 pad_z=5.5,                                                # the pads' ends; the board's back is at 5.76
                 pads=[(sx * 31.0, sy * 15.0) for sx in (-1, 1) for sy in (-1, 1)], pad_d=5.0,
                 land=(8.4, 1.0), screws=[(sx * 39.5, sy * 17.0) for sx in (-1, 1) for sy in (-1, 1)],
                 ports=[("left", 13.0), ("top", 13.0)]),
    "strip": dict(pcb=(73.15, 21.08), win=(-3.78, 0.0),
                  recess=[(-33.7, 32.4, -9.6, 9.6), (-36.775, -33.0, -10.7, 10.7)],
                  pad_z=5.0,                                               # the board's back is at 5.16
                  pads=[(x, sy * 7.3) for x in (-22.0, 16.4) for sy in (-1, 1)], pad_d=3.5,
                  land=(1.0, 8.4), screws=[(sx * 28.0, sy * 15.0) for sx in (-1, 1) for sy in (-1, 1)],
                  ports=[("left", 22.0)]),
}
DISP = dict(fit=0.2,          # clearance round the board, each side
            bezel=1.6,        # what is left of the 3 mm face in front of the glass
            bevel=0.8,        # the window's edge, 45 degrees
            wall=2.0,         # round the back plate (land: from the pocket to that wall, x and y)
            seat=9.6, lid=3.0, lid_gap=0.2,    # the back's inside, its thickness, clearance each side
            insert_deep=7.0,  # INSERT's hole and 1 more, so M3 x 8 and x 10 both fit
            screw=3.4, head=6.4,               # clearance hole, countersink
            port=5.0)         # width of the back's slot over a header

def display_sizes(kind):
    """Pocket (w, h) and the back plate's seat (w, h)."""
    d = DISPLAYS[kind]
    iw, ih = (v + 2 * DISP["fit"] for v in d["pcb"])
    return (iw, ih), (iw + 2 * d["land"][0], ih + 2 * d["land"][1])

def display_shell(kind):
    """The front: bezel, block and walls. Unmirrored (as solid(mirror=False))."""
    d, g = DISPLAYS[kind], DISP
    (iw, ih), (sw, sh) = display_sizes(kind)
    end = g["seat"] + g["lid"]
    ow, oh = sw + 2 * g["wall"], sh + 2 * g["wall"]
    body = rect(ow, oh, 0, 0, 3.0).extrude(end)
    body -= rect(iw, ih).extrude(end).translate([0, 0, T])
    body -= rect(sw, sh, 0, 0, 1.0).extrude(end).translate([0, 0, g["seat"]])
    for x0, x1, y0, y1 in d["recess"]:
        body -= box3(x0, x1, y0, y1, g["bezel"], T + 0.1)
    ww, wh = PARTS[kind]["win"]
    cx, cy = d["win"]
    body -= rect(ww, wh, cx, cy).extrude(T + 1).translate([0, 0, -0.5])
    b = g["bevel"]
    body -= Manifold.hull_points([(cx + sx * (ww / 2 + e), cy + sy * (wh / 2 + e), z)
                                  for sx in (-1, 1) for sy in (-1, 1) for e, z in ((b + 0.1, -0.1), (0.0, b))])
    # the header's pins or wires may go out sideways: a channel from the pocket through the wall
    for side, l in d["ports"]:
        if side == "left":
            body -= box3(-ow / 2 - 1, -iw / 2 + 0.1, -l / 2, l / 2, T, g["seat"] + 0.1)
        else:
            body -= box3(-l / 2, l / 2, ih / 2 - 0.1, oh / 2 + 1, T, g["seat"] + 0.1)
    for x, y in d["screws"]:
        body -= circle(INSERT[0], x, y).extrude(g["insert_deep"] + 0.1).translate([0, 0, g["seat"] - g["insert_deep"]])
    return body

def display_back(kind):
    """The back, in the shell's coordinates: a stiff plate, pads that press the board on its glass."""
    d, g = DISPLAYS[kind], DISP
    (iw, ih), (sw, sh) = display_sizes(kind)
    z0, z1 = g["seat"], g["seat"] + g["lid"]
    body = rect(sw - 2 * g["lid_gap"], sh - 2 * g["lid_gap"], 0, 0, 1.0).extrude(g["lid"]).translate([0, 0, z0])
    for x, y in d["pads"]:
        body += circle(d["pad_d"], x, y).extrude(z0 - d["pad_z"] + 0.1).translate([0, 0, d["pad_z"]])
    for side, l in d["ports"]:             # slots over the headers, for straight pins and their plugs
        if side == "left":
            edge = -iw / 2 if d["land"][0] > 4 else -sw / 2 - 1     # no sliver left where the plate ends just past it
            body -= box3(edge, -iw / 2 + g["port"], -l / 2, l / 2, z0 - 1, z1 + 1)
        else:
            body -= box3(-l / 2, l / 2, ih / 2 - g["port"], sh / 2 + 1, z0 - 1, z1 + 1)
    r, R = g["screw"] / 2, g["head"] / 2
    for x, y in d["screws"]:
        body -= circle(g["screw"], x, y).extrude(g["lid"] + 2).translate([0, 0, z0 - 1])
        body -= Manifold.cylinder(R - r + 0.1, r, R + 0.1, 72).translate([x, y, z1 - (R - r)])
    return body

def display_back_print(kind):
    """Outside down on the bed."""
    b = display_back(kind)
    return b.rotate([180, 0, 0]).translate([0, 0, DISP["seat"] + DISP["lid"]]).mirror([1, 0, 0])

def display_boxes():
    placed = []
    for kind, y in (("oled", 165.0), ("strip", 95.0)):
        front = display_shell(kind).mirror([1, 0, 0])
        back = display_back_print(kind)
        save(front, f"test_{kind}_box_front")
        save(back, f"test_{kind}_box_back")
        placed += [(f"test_{kind}_box_front", front, 75.0, y), (f"test_{kind}_box_back", back, 180.0, y)]
    save_3mf(placed, "test_displays_v2")

def main():
    OUT.mkdir(exist_ok=True)
    print("Test fits:")
    items, plate = [], []
    body, shape, labels = gauge()
    save(body, "test_pot_gauge")
    plate.append(("test_pot_gauge", body, 256 - 128, 236))
    items.append(("test_pot_gauge: pot holes, diameters in mm", shape, labels, 128, 236))
    spots = {"matrix": (128, 186), "k0": (64, 82), "oled": (188, 128), "strip": (188, 78), "seg": (160, 30)}
    for kind in ("matrix", "seg", "oled", "strip", "k0"):
        body, outline, parts, labels = coupon(kind, border=7.0 if kind == "k0" else 6.0)
        save(body, f"test_{kind}")
        plate.append((f"test_{kind}", body, 256 - spots[kind][0], spots[kind][1]))
        shape = outline - union([cut_of(k, x, y) for k, x, y in parts])
        items.append((f"test_{kind}: {PARTS[kind]['name']}", shape, labels, *spots[kind]))
    (OUT / "testfit.svg").write_text(draw_tests(items))
    save_3mf(plate, "testfit_plate")      # all six, placed on the 256 mm bed
    body = eink_fit()
    save(body, "test_eink")
    save_3mf([("test_eink", body, 128.0, 128.0)], "test_eink")
    body = eink_clip()
    save(body, "test_eink_clip")
    save_3mf([("test_eink_clip", body, 128.0, 128.0)], "test_eink_clip")
    print("Display enclosures:")
    display_boxes()
    print("Speaker and amp test enclosure:")
    speaker_box()
    amp_box()
    print("Panels (not for printing until the test fits are in):")
    for make in LAYOUTS:
        lay = make()
        bad = check(lay)
        for b in bad:
            print(f"  ! layout {lay['key']}: {b}")
        body = panel(lay)
        save(body, f"panel_{lay['key']}")
        save_3mf([(f"panel_{lay['key']}", body, 246.0, 3.0)], f"panel_{lay['key']}")
        (OUT / f"layout_{lay['key']}.svg").write_text(draw_layout(lay, bad))
    print("EP-133-sized case (face and walls, one piece):")
    body, lay = ep_case()
    bad = check(lay)
    for b in bad:
        print(f"  ! layout EP: {b}")
    save(body, "case_EP")
    usb = usb_in_test(body)
    save(usb, "test_usb_in")
    keeper = usb_in_keeper_print()
    save(keeper, "usb_in_keeper")
    save_3mf([("usb_in_keeper", keeper, 128.0, 128.0)], "usb_in_keeper")
    ek = eink_k0_test(body)
    save(ek, "test_eink_k0")
    k = EINK_K0_TEST
    save_3mf([("test_eink_k0", ek, 128.0 + EP["size"][0] / 2, 128.0 - (k["y0"] + k["y1"]) / 2)], "test_eink_k0")
    save_3mf([("test_usb_in", usb, 128.0 + USB_IN_TEST["x"] / 2, 128.0 - USB_IN_TEST["y"] / 2),
              ("usb_in_keeper", keeper, 160.0, 128.0)], "test_usb_in")
    key = dac_key()
    save(key, "case_EP_dac_key")
    kx0, ky0_, _, kx1, ky1_, _ = key.bounding_box()
    # the case against the bed's right edge, the DAC key in the 78 mm left of it
    save_3mf([("case_EP", body, 254.0, 8.0),
              ("case_EP_dac_key", key, 38.0 - (kx0 + kx1) / 2, 128.0 - (ky0_ + ky1_) / 2),
              ("usb_in_keeper", keeper, 38.0, 60.0)], "case_EP")
    (OUT / "layout_EP.svg").write_text(draw_ep(lay, bad))
    print("Risers for the EP-133 and the Sidekick, and the rig:")
    riser = ep_riser(cheek=True)
    rp = riser_print(riser)
    save(rp, "riser_EP")
    x0, y0, _, x1, y1, _ = rp.bounding_box()
    save_3mf([("riser_EP", rp, 128.0 - (x0 + x1) / 2, 128.0 - (y0 + y1) / 2)], "riser_EP")
    bk = back_panel()
    save(bk, "case_EP_back")
    save_3mf([("case_EP_back", bk, 128.0 + EP["size"][0] / 2, 128.0 - EP["size"][1] / 2)], "case_EP_back")
    rsk = ep_riser(SIDEKICK_W)
    rp = riser_print(rsk)
    save(rp, "riser_SK")
    x0, y0, _, x1, y1, _ = rp.bounding_box()
    save_3mf([("riser_SK", rp, 128.0 - (x0 + x1) / 2, 128.0 - (y0 + y1) / 2)], "riser_SK")
    draw_rig(body, bk, (riser, rsk), OUT / "rig_mockup.png")
    print("Box (fits any front panel of this size):")
    for size in (layout_p()["size"], layout_s()["size"]):
        tag = f"{size[0]:g}x{size[1]:g}"
        f, b = frame(size), back(size)
        save(f, f"frame_{tag}")
        save(b, f"back_{tag}")
        save_3mf([(f"frame_{tag}", f, 10.0, 3.0)], f"frame_{tag}")
        save_3mf([(f"back_{tag}", b, 10.0, 3.0)], f"back_{tag}")

if __name__ == "__main__":
    main()
