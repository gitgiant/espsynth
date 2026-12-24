"""Draws the still parts of the e-ink wallpapers (tools/one_board/full/wallpaper.h) and what moves in them, and writes
tools/one_board/full/wallpapers_gen.h. A set bit is lit: white on the panel in dark mode.
   python tools/wallpapers.py [preview folder]      Needs: pip install numpy pillow"""
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw

W, H = 792, 272
UP = 36                # the scenes are drawn around a middle of 200 rows: y is 0 this far down
HORIZON = 112          # of the sunset: under it the terrain is drawn by wallpaper.cpp
Y, X = np.mgrid[0:H, 0:W].astype(float)
Y -= UP


def blue_noise(n=64):
    """Void and cluster: a threshold for each pixel, spread evenly, so that a grey has no pattern."""
    f = np.fft.fftfreq(n)
    fx, fy = np.meshgrid(f, f)
    g = np.exp(-2 * (np.pi * 1.7) ** 2 * (fx ** 2 + fy ** 2))
    blur = lambda b: np.real(np.fft.ifft2(np.fft.fft2(b) * g))
    b = np.zeros((n, n))
    b.flat[np.random.default_rng(7).choice(n * n, n * n // 10, replace=False)] = 1
    while True:
        i = np.argmax(np.where(b > 0, blur(b), -9))
        b.flat[i] = 0
        j = np.argmin(np.where(b > 0, 9, blur(b)))
        b.flat[j] = 1
        if i == j:
            break
    rank, ones = np.zeros((n, n)), int(b.sum())
    c = b.copy()
    for r in range(ones - 1, -1, -1):
        i = np.argmax(np.where(c > 0, blur(c), -9))
        c.flat[i], rank.flat[i] = 0, r
    c = b.copy()
    for r in range(ones, n * n):
        i = np.argmin(np.where(c > 0, 9, blur(c)))
        c.flat[i], rank.flat[i] = 1, r
    return (rank + 0.5) / (n * n)


NOISE = np.tile(blue_noise(), (5, 13))[:H, :W]


def dots(grey):
    return np.clip(grey, 0, 1) > NOISE


def stars(n, seed, bottom):
    r, m = np.random.default_rng(seed), np.zeros((H, W), bool)
    for _ in range(n):
        x, y = int(r.integers(4, W - 4)), int((bottom + UP) * r.random() ** 1.3) + 2
        m[y, x] = True
        if r.random() < 0.22:
            m[y:y + 2, x:x + 2] = True
    return m


def rough(octaves, seed):
    r, out = np.random.default_rng(seed), np.zeros(W)
    for size, step in octaves:
        p = r.uniform(-1, 1, W // step + 3)
        out += size * np.interp(np.arange(W) / step, np.arange(len(p)), p)
    return out


def moon():
    """The moon over the sea; its reflection glitters."""
    sea = 118
    d = np.hypot(X - 560, Y - 62)
    sky = dots(np.clip(Y / sea, 0, 1) ** 2 * 0.22 + 0.30 * np.exp(-np.clip(d - 40, 0, None) / 26)) | (stars(150, 3, 95) & (d > 60))
    spots = np.zeros((H, W))
    for cx, cy, r, a in ((545, 52, 13, .33), (566, 46, 9, .28), (572, 72, 14, .30), (548, 78, 7, .25), (584, 58, 6, .22), (556, 64, 5, .2)):
        spots += a * np.clip(1.4 - np.hypot(X - cx, Y - cy) / r, 0, 1)
    sky = np.where(d < 40, dots(1 - spots - 0.12 * (d / 40) ** 4), sky)
    for base, octaves, seed, grey in ((92, ((20, 90), (9, 31), (3, 9)), 11, .30), (106, ((16, 120), (8, 37), (3, 11)), 5, .13)):
        top = base - rough(octaves, seed) + 34 * np.exp(-((np.arange(W) - 585) / 150.) ** 2)   # a gap under the moon
        sky = np.where((Y > top) & (Y < sea), dots(grey - 0.10 * (Y - top) / 30), sky) | ((np.abs(Y - top) < 0.9) & (Y < sea))
    frames = []
    for f in range(8):
        s, still = sky.copy(), np.random.default_rng(21)
        s[UP + sea:] = False
        for y in range(sea, H - UP):
            p = (y - sea) / (H - UP - sea)
            if (y - sea) % 2 and y > sea + 8 and (y - sea) % 3:
                continue
            for _ in range(6 + int(p * 3)):          # glints all over the water, that stay
                x, l = int(still.integers(0, W)), int(2 + p * 14 * still.random())
                if still.random() < 0.55:
                    s[UP + y, x:x + l] = True
            r, wide = np.random.default_rng(1000 * f + y // 2), 16 + p * 62
            for _ in range(4 + int(4 * (1 - p))):
                x, l = int(560 + np.clip(r.normal(0, wide * 0.45), -118, 118)), int(4 + (6 + p * 26) * r.random())
                s[UP + y, x - l // 2:x + l // 2] = True
        s[UP + sea] = True
        frames.append(s)
    return frames


def sunset():
    d = np.hypot(X - 396, Y - 102)
    s = dots(0.30 * np.exp(-np.clip(d - 86, 0, None) / 28)) | (stars(200, 9, 100) & (d > 105))
    stripe = (Y > 48) & ((Y - HORIZON) % 14 < 1.5 + 6.5 * np.clip((Y - 44) / 68, 0, 1))
    s = np.where(d < 84, dots(1 - 0.55 * np.clip((Y - 18) / 94, 0, 1) ** 1.5) & ~stripe, s)
    s[UP + HORIZON:] = False
    s[UP + HORIZON] = True
    return [s]


def ball(s, x0, y0, r, bright, bands=0.):
    dx, dy = (X - x0) / r, (Y - y0) / r
    q = np.hypot(dx, dy)
    light = np.clip(-0.62 * dx - 0.45 * dy + 0.62 * np.sqrt(np.clip(1 - q ** 2, 0, 1)), 0, 1)
    s = np.where(q < 1 + 3 / r, False, s)
    return np.where(q < 1, dots(light * bright * (1 - bands + bands * np.sin(dy * r / 2.6 + dx * r / 9))), s)


def planets():
    """A planet with rings, two more, stars; a small moon goes round the planet, behind it and in front of it."""
    cx, cy, r0 = 470, 104, 62
    s = stars(350, 41, 232)
    s |= dots(0.20 * np.exp(-(((Y - 150) + (X - 200) * 0.22) / 38) ** 2) * (1 + 0.6 * np.sin(X / 41) * np.cos(Y / 19 + X / 63)))
    a = np.deg2rad(-16)
    u, v = (X - cx) * np.cos(a) + (Y - cy) * np.sin(a), -(X - cx) * np.sin(a) + (Y - cy) * np.cos(a)
    d, e = np.hypot(u, v), np.hypot(u, v / 0.27)
    light = np.clip(-0.62 * (X - cx) / r0 - 0.45 * (Y - cy) / r0 + 0.62 * np.sqrt(np.clip(1 - (d / r0) ** 2, 0, 1)), 0, 1)
    body = dots(light * (0.80 + 0.20 * np.sin(v / 5.2 + 0.6 * np.sin(u / 24)) + 0.08 * np.sin(v / 2.1)) * 1.12)
    ring = (e > r0 * 1.28) & (e < r0 * 2.25) & ~((e > r0 * 1.80) & (e < r0 * 1.88))
    shadow = (np.abs((X - cx) * 0.45 - (Y - cy) * 0.62) < r0 * 0.55) & ((X - cx) * 0.62 + (Y - cy) * 0.45 > r0 * 0.5)
    rings = dots(np.where(shadow, 0.06, np.clip(0.80 - 0.32 * np.sin(e / 3.4) - 0.25 * (e > r0 * 1.88), 0.15, 1)))
    front = (d < r0) | ring
    planet = np.where(ring & (v < 0), rings, False)
    planet = np.where(d < r0, body, planet) | (np.abs(d - r0) < 0.7)
    planet = np.where(ring & (v >= 0), rings, planet)
    for x, y, r, bright in ((690, 146, 21, .95), (208, 150, 13, .85)):
        s = ball(s, x, y, r, bright, 0.25) | (np.abs(np.hypot(X - x, Y - y) - r) < 0.6)
    twinkle = ((120, 128), (300, 40), (620, 34), (735, 176), (60, 170), (380, 176))
    frames, steps = [], 48
    for f in range(steps):
        t = 2 * np.pi * f / steps
        x, y = cx + 178 * np.cos(t) + 10 * np.sin(t), cy + 66 * np.sin(t) - 38 * np.cos(t)
        g = s
        if np.sin(t) < 0:
            g = np.where(front, planet, ball(g, x, y, 6, 1.0))
        else:
            g = ball(np.where(front, planet, g), x, y, 8, 1.1)
        if f % 2:                                    # a star lights up, a small part of the screen
            sx, sy = twinkle[f // 2 % len(twinkle)]
            sy += UP
            g = g.copy()
            g[sy - 4:sy + 5, sx] = g[sy, sx - 4:sx + 5] = g[sy - 1:sy + 2, sx - 1:sx + 2] = True
        frames.append(g)
    return frames


SWAYS = 7                                            # the palms, from bent against the breeze to bent with it


def beach(sway=None):
    """Of the beach only what keeps its shape; wallpaper.cpp does the light and the water. Its layers: the things on the sand,
    their edges (lit at night), the clouds. With `sway`, -1 to 1: the palms alone, and their edges."""
    k = 4
    im = Image.new("L", (W * k, H * k), 0)
    d = ImageDraw.Draw(im)
    line = lambda pts, w: d.line([(x * k, (y + UP) * k) for x, y in pts], fill=255, width=int(w * k), joint="curve")
    r = np.random.default_rng(3)

    def palm(x0, y0, x1, y1, bend, size):
        pts = []
        for i in range(25):                          # the trunk, thinner towards the top
            t = i / 24
            x, y = x0 + (x1 - x0) * t + bend * np.sin(np.pi * t) + 7 * size * sway * t * t, y0 + (y1 - y0) * t
            w = (5.2 - 2.8 * t) * size + (0.7 if i % 2 else 0)
            pts.append((x - w / 2, x + w / 2, y))
        d.polygon([(a * k, (y + UP) * k) for a, _, y in pts] + [(b * k, (y + UP) * k) for _, b, y in reversed(pts)], fill=255)
        x1 += 7 * size * sway
        for a in (-172, -148, -118, -88, -58, -28, -4, 22, 158):
            a += r.uniform(-7, 7)
            a = np.deg2rad(a + sway * r.uniform(5, 13) * (1 if a < -90 or a > 90 else 0.7))   # each leaf in its own way
            l, drop = 50 * size * r.uniform(0.85, 1.1), (30 + 5 * sway * r.uniform(-1, 1)) * size
            spine = [(x1 + l * t * np.cos(a), y1 + l * t * np.sin(a) * 0.75 + drop * t * t) for t in np.linspace(0, 1, 15)]
            line(spine, 1.5 * size)
            for i in range(1, 15):                   # its leaves hang from it
                (x, y), t = spine[i], i / 14
                n = 15 * size * (1 - 0.75 * t) * min(1, 3 * t)
                line([(x, y), (x + n * (0.45 * np.cos(a) + 0.3 * sway), y + n)], 1.3 * size)
                line([(x, y), (x + n * (0.75 * np.cos(a) + 0.2 * sway), y + n * 0.35)], 1.2 * size)
        for dx, dy in ((-3, 3), (3, 4), (0, 6)):
            d.ellipse([(x1 + dx - 2.6) * k, (UP + y1 + dy - 2.6) * k, (x1 + dx + 2.6) * k, (UP + y1 + dy + 2.6) * k], fill=255)

    def cut():
        solid = np.asarray(im.resize((W, H), Image.LANCZOS)) > 127
        inner = solid.copy()
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            inner &= np.roll(solid, (dy, dx), (0, 1))
        return solid, solid & ~inner

    if sway is not None:
        palm(226, 190, 268, 62, -14, 1.0)
        palm(238, 192, 218, 98, 10, 0.72)
        return cut()
    # A parasol and a deck chair.
    ux, uy = 598, 128
    d.pieslice([(ux - 30) * k, (UP + uy - 13) * k, (ux + 30) * k, (UP + uy + 23) * k], 180, 360, fill=255)
    line([(ux, uy - 14), (ux + 3, 184)], 2)
    line([(612, 184), (630, 172), (650, 178)], 2.6)
    line([(612, 171), (630, 178)], 2.2)
    line([(616, 178), (613, 187)], 1.6)
    line([(645, 177), (648, 187)], 1.6)
    stripes = (np.abs(X - ux) < 31) & (Y > uy - 13) & (Y < uy + 5) & (np.abs(np.abs(X - ux) - 12) < 1)
    solid, edges = cut()
    clouds = np.zeros((H, W), bool)
    for x, y, s in ((392, 34, 1.0), (560, 22, 0.8), (742, 96, 0.8), (96, 100, 0.9), (640, 74, 0.55)):
        for dx, dy, q in ((-30, 0, 9), (-15, -6, 13), (3, -9, 16), (20, -3, 12), (34, 1, 8)):
            clouds |= (np.hypot(X - x - dx * s, (Y - y - dy * s) * 1.15) < q * s) & (Y < y + 5 * s)
    return solid & ~stripes, edges & ~stripes, clouds


def boxes(changed):
    """What differs, as boxes with whole bytes from left to right, wherever there is room between."""
    cols = np.flatnonzero(changed.reshape(H, W // 8, 8).any(axis=(0, 2)))
    out = []
    for run in np.split(cols, np.flatnonzero(np.diff(cols) > 2) + 1) if len(cols) else []:
        x0, x1 = run[0], run[-1] + 1
        rows = np.flatnonzero(changed[:, x0 * 8:x1 * 8].any(axis=1))
        out.append((x0, rows[0], x1 - x0, rows[-1] + 1 - rows[0]))
    return out


data, scenes, patches, starts = bytearray(), [], [], []
for name, frames in (("moon", moon()), ("sunset", sunset()), ("planets", planets())):
    scenes.append((len(data), len(starts), len(frames)))
    base = frames[0]
    data += np.packbits(base, axis=1).tobytes()
    for frame in frames:
        starts.append(len(patches))
        for x, y, w, h in boxes(frame != base):
            patches.append((len(data), x, y, w, h))
            data += np.packbits(frame[y:y + h, x * 8:(x + w) * 8], axis=1).tobytes()
    if len(sys.argv) > 1:
        pics = [Image.fromarray(f) for f in frames]
        pics[0].save(Path(sys.argv[1]) / f"{name}.gif", save_all=True, append_images=pics[1:], duration=1000, loop=0)
starts.append(len(patches))
layers = []
for layer in beach():
    layers.append(len(data))
    data += np.packbits(layer, axis=1).tobytes()
palms = [beach(sway) for sway in np.linspace(-1, 1, SWAYS)]
(px, py, pw, ph), = boxes(np.any([solid for solid, _ in palms], axis=0) | (Y > 100) & (Y < 104) & (X > 200) & (X < 280))
palmAt = len(data)
for solid, edges in palms:
    for layer in (solid, edges):
        data += np.packbits(layer, axis=1)[py:py + ph, px:px + pw].tobytes()
noise = (NOISE[:64, :64] * 256).astype(int).ravel()

out = Path(__file__).resolve().parent / "one_board" / "full" / "wallpapers_gen.h"
row = lambda items, n: ",\n".join(",".join(items[i:i + n]) for i in range(0, len(items), n))
out.write_text(f"""// Made by tools/wallpapers.py: do not edit. Pictures of {W} x {H}, a bit a pixel, a set bit is lit. A scene is its first
// frame whole; each frame then has boxes that go over it: PATCHES from STARTS[scene.start + frame] to the next one.
#pragma once
#include <stdint.h>
const int WALL_W = {W}, WALL_H = {H}, WALL_HORIZON = {UP + HORIZON};
struct WallScene {{ uint32_t at; uint16_t start, frames; }};
struct WallPatch {{ uint32_t at; uint8_t x; uint8_t w; uint16_t y, h; }};   // x and w in bytes
static const WallScene WALL_SCENES[] = {{{", ".join("{%d, %d, %d}" % s for s in scenes)}}};   // moon, sunset, planets
static const uint32_t WALL_BEACH[] = {{{', '.join(map(str, layers))}}};   // things, their edges, clouds: each whole
// The palms as they sway, a box for each: all of it, then its edges. X and W in bytes.
static const int WALL_SWAYS = {SWAYS}, WALL_PALM_X = {px}, WALL_PALM_Y = {py}, WALL_PALM_W = {pw}, WALL_PALM_H = {ph};
static const uint32_t WALL_PALMS = {palmAt};
static const uint8_t WALL_NOISE[64 * 64] = {{{row([str(n) for n in noise], 64)}}};   // blue noise: a grey is lit where it is over this
static const uint16_t WALL_STARTS[] = {{{row([str(s) for s in starts], 30)}}};
static const WallPatch WALL_PATCHES[] = {{{row(["{%d,%d,%d,%d,%d}" % (at, x, w, y, h) for at, x, y, w, h in patches], 8)}}};
static const uint8_t WALL_DATA[] = {{
{row([str(b) for b in data], 40)}}};
""")
print(f"{len(data) / 1024:.0f} KB, {len(patches)} boxes")
