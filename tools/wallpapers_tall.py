"""The wallpapers for the upright panel, 272 x 792: composed for its height, giant's pick of 2026-12-26. Used by wallpapers.py.
Each is a list of frames, True where a pixel is lit; what the sound or the time of day moves is drawn by wallpaper.cpp."""
import numpy as np
from PIL import Image, ImageDraw

W, H, K = 272, 792, 4
Y, X = np.mgrid[0:H, 0:W].astype(float)
clip = np.clip
HORIZON, LAKE = 418, 600            # of the sunset; of the northern lights
SWAYS = 5
grain = None                        # the threshold of each pixel: wallpapers.py's blue noise


def dots(grey):
    return clip(grey, 0, 1) > grain


def ss(a, b, v):
    t = clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def noise(sx, sy, seed, octaves=4):
    """Smooth, about -1 to 1, its features sx by sy pixels."""
    out, amp, total, r = np.zeros((H, W)), 1., 0., np.random.default_rng(seed)
    for _ in range(octaves):
        gw, gh = int(W / sx) + 3, int(H / sy) + 3
        im = Image.fromarray(r.uniform(-1, 1, (gh, gw)).astype(np.float32))
        out += amp * np.asarray(im.resize((W, H), Image.BICUBIC, box=(0.5, 0.5, 0.5 + W / sx, 0.5 + H / sy)))
        total += amp
        amp, sx, sy = amp / 2, max(sx / 2, 1), max(sy / 2, 1)
    return out / total * 1.6


class Pen:
    """A layer drawn four times too large; mask() is how much of each pixel it covers."""
    def __init__(self):
        self.im = Image.new("L", (W * K, H * K), 0)
        self.d = ImageDraw.Draw(self.im)

    def line(self, p, w=1.):
        self.d.line([(x * K, y * K) for x, y in p], fill=255, width=max(1, int(w * K)), joint="curve")

    def poly(self, p):
        self.d.polygon([(x * K, y * K) for x, y in p], fill=255)

    def oval(self, x, y, rx, ry):
        self.d.ellipse([(x - rx) * K, (y - ry) * K, (x + rx) * K, (y + ry) * K], fill=255)

    def mask(self):
        return np.asarray(self.im.resize((W, H), Image.BOX)) / 255.


def stars(n, seed, bottom=H, big=.2):
    r, m = np.random.default_rng(seed), np.zeros((H, W))
    for _ in range(n):
        x, y = int(r.integers(3, W - 3)), int(r.integers(2, bottom - 3))
        m[y, x] = 1
        if r.random() < big:
            m[y:y + 2, x:x + 2] = 1
    return m


def pine(p, x, y, h, r):
    """With its foot at x, y."""
    p.poly([(x - h * .13 - .4, y), (x, y - h), (x + h * .13 + .4, y)])
    n = max(6, int(h / 5))
    for i in range(n):
        t = i / n
        yy, w = y - h * (1 - t), h * .23 * t ** .85 + .6
        for s in (-1, 1):
            q = w * r.uniform(.7, 1.12)
            p.poly([(x, yy - h * .02), (x + s * q, yy + h * .055 + q * .22), (x, yy + h * .05)])


def sphere(cx, cy, r, lx=-.62, ly=-.45, lz=.62):
    dx, dy = (X - cx) / r, (Y - cy) / r
    q = np.hypot(dx, dy)
    return q, clip(lx * dx + ly * dy + lz * np.sqrt(clip(1 - q * q, 0, 1)), 0, 1)


def moon(frames=6):
    """The moon over a waterfall: the water runs, the pool glitters."""
    U, V = (X - 152) * 40 / 66, (Y - 178) * 40 / 66
    q, spots = np.hypot(U, V) / 40, np.zeros((H, W))
    for x, y, r, k in ((-15, -10, 13, .33), (6, -16, 9, .28), (12, 10, 14, .30), (-12, 16, 7, .25), (24, -4, 6, .22), (-4, 2, 5, .2)):
        spots += k * clip(1.4 - np.hypot(U - x, V - y) / r, 0, 1)
    a = np.where(q < 1, 1 - spots - .12 * q ** 4, np.maximum(.07 + .55 * np.exp(-clip(q - 1, 0, None) * .75), stars(120, 5, 330) * (q > 1.4)))
    r, xs = np.random.default_rng(4), np.arange(W)
    far = 318 - 34 * np.abs(np.interp(xs, np.arange(0, 300, 22), r.uniform(-1, 1, 14))) - .1 * np.abs(xs - 140)
    a = np.where(Y > far, .30 - .16 * ss(0, 60, Y - far), a)
    lip, pool, rough = 352, 664, noise(26, 26, 8)
    left = 104 + 9 * noise(300, 46, 12) - (Y - lip) * .05
    right = 178 + 9 * noise(300, 40, 13) + (Y - lip) * .07
    top_l, top_r = 330 - 62 * ss(105, 0, X) + 7 * rough, 338 - 104 * ss(170, 272, X) + 7 * rough
    rock = noise(20, 75, 21, 5) + .55 * noise(60, 14, 22, 3)
    lit = np.gradient(rock, axis=1) * 3.1 + np.gradient(rock, axis=0) * 2
    near = np.exp(-np.minimum(np.abs(X - left), np.abs(X - right)) / 46)
    shade = clip(.10 + .22 * near + lit * (.9 + .5 * near), 0, .85) * (1 - .45 * ss(480, 700, Y))
    for wall, top in (((X < left) & (Y > top_l), top_l), ((X > right) & (Y > top_r), top_r)):
        a = np.where(wall, np.maximum(shade, .95 * (Y - top < 2.2)), a)
    c = (X - (left + right) / 2) / ((right - left) / 2)
    a = np.where((np.abs(c) <= 1) & (Y > lip), .03, a)
    back, front, r = Pen(), Pen(), np.random.default_rng(6)
    for x in (6, 22, 35, 52, 66, 84):
        pine(back, x, 342 - 62 * ss(105, 0, x), r.uniform(34, 62), r)
    for x in (196, 214, 228, 246, 262):
        pine(back, x, 348 - 104 * ss(170, 272, x), r.uniform(32, 58), r)
    a = np.where(back.mask() > .3, 0, a)
    for x, h in ((-4, 210), (30, 150), (60, 92), (276, 230), (246, 160), (216, 100)):
        pine(front, x, 800, h, r)
    trees = front.mask() > .4
    streaks, ripples, puff, out = noise(5, 260, 31, 3) + .5 * noise(13, 420, 32, 2), noise(34, 3.2, 41, 3), noise(46, 34, 51, 4), []
    for f in range(frames):
        water = clip(.80 + .42 * streaks + .30 * noise(6, 90, 300 + f, 2) - .30 * c ** 4, .05, 1)
        b = np.where((X >= left + 5) & (X <= right - 5) & (Y > lip), water, a)
        b = np.where((Y > lip - 5 * (1 - clip(c, -1, 1) ** 2)) & (Y <= lip) & (np.abs(c) < 1), water, b)   # it rounds over the edge
        glints = clip((.7 * ripples + .75 * noise(30, 3.2, 400 + f, 2)) * 1.5 - .40 + np.exp(-((X - 142) / (46 + (Y - pool) * .30)) ** 2), 0, 1)
        b = np.where(Y > pool, glints, b)
        b = np.maximum(b, clip(np.exp(-(((X - 142) / 92) ** 2 + ((Y - pool + 6) / 40) ** 2) * 1.2) * (1.15 + .55 * puff), 0, 1))
        out.append(dots(np.where(trees, 0, b)))
    return out


def sunset():
    """The sun at the end of a canyon; its walls and floor come from the sound."""
    cx, cy, R = 136, 330, 104
    d = np.hypot(X - cx, Y - cy)
    a = np.maximum(.05 * Y / HORIZON + .36 * np.exp(-clip(d - R, 0, None) / 40), stars(170, 9, 400) * (d > R + 14))
    low = (Y - cy + 34) % 17 < 1.5 + 9 * clip((Y - cy + 34) / 130, 0, 1)
    a = np.where(d < R, np.where((Y > cy - 34) & low, 0, 1 - .5 * clip((Y - cy + R) / (2 * R), 0, 1) ** 1.4), a)
    return [dots(np.where(Y > HORIZON, 0, a))]


def planets(frames=24):
    """One above the other. A small moon goes round the ringed one, and stars light up."""
    a = stars(260, 41)
    band = 136 + 62 * np.sin(Y / 150 + .6)                       # the Milky Way runs down the screen
    a = np.maximum(a, clip(.26 * np.exp(-((X - band) / 44) ** 2) * (1 + .9 * noise(40, 60, 3)), 0, 1))
    q, l = sphere(70, 905, 330, -.35, -.72, .55)                 # the giant at the foot
    t = np.deg2rad(-14)
    v = -(X - 70) * np.sin(t) + (Y - 905) * np.cos(t) + 5 * noise(70, 26, 6)
    bands, spot = .72 + .20 * np.sin(v / 9) + .13 * np.sin(v / 3.7 + 1) + .10 * noise(60, 5, 7), np.hypot((X - 176) / 34, (Y - 690) / 15)
    bands = np.where(spot < 1, .95 - .35 * (spot > .72) - .3 * (spot < .35), bands)
    a = np.where(q < 1.012, 0, a)
    a = np.where(q < 1, clip(l * 1.25, 0, 1) * bands * (1 - .45 * ss(700, 792, Y)), np.maximum(a, .55 * np.exp(-(q - 1) * 55) * (q > 1.004)))

    def ball(a, x, y, r, stripes=0., bright=1.2):
        q, l = sphere(x, y, r)
        a = np.where(q < 1 + 2.5 / r, 0, a)
        a = np.where(q < 1, l * bright * (1 - stripes + stripes * np.sin((Y - y) / 2.4 + (X - x) / 8)), a)
        return np.where(np.abs(q - 1) * r < .6, .8, a)

    for x, y, r, stripes in ((226, 128, 17, .3), (44, 196, 9, 0), (52, 500, 22, .25), (218, 540, 11, 0)):
        a = ball(a, x, y, r, stripes)
    cx, cy, r, t = 146, 322, 56, np.deg2rad(-58)                 # the ringed one: its rings are steep, to use the height
    u, v = (X - cx) * np.cos(t) + (Y - cy) * np.sin(t), -(X - cx) * np.sin(t) + (Y - cy) * np.cos(t)
    d, e = np.hypot(u, v), np.hypot(u, v / .21)
    body = clip(sphere(cx, cy, r)[1] * 1.25 + .05, 0, 1) * (.8 + .2 * np.sin(v / 4.6) + .08 * np.sin(v / 2))
    ring = (e > r * 1.3) & (e < r * 2.5) & ~((e > r * 1.92) & (e < r * 2.02))
    shadow = (np.abs((X - cx) * .45 - (Y - cy) * .62) < r * .56) & ((X - cx) * .62 + (Y - cy) * .45 > r * .4)
    rings = np.where(shadow, .04, clip(.78 - .3 * np.sin(e / 3.2) - .22 * (e > r * 2.02), .12, 1))
    solid = (d < r + 1.5) | ring
    planet = np.where(ring & (v < 0), rings, 0)
    planet = np.where(d < r, body, planet)
    planet = np.where(np.abs(d - r) < .6, .8, planet)
    planet = np.where(ring & (v >= 0), rings, planet)
    out, twinkle = [], ((40, 150), (230, 210), (30, 430), (245, 470), (120, 560), (185, 120))
    for f in range(frames):
        t = 2 * np.pi * f / frames
        x, y = cx + 100 * np.cos(t) + 24 * np.sin(t), cy - 62 * np.cos(t) + 62 * np.sin(t)
        b = np.where(solid, planet, ball(a, x, y, 6)) if np.sin(t) < 0 else ball(np.where(solid, planet, a), x, y, 7, 0, 1.4)
        if f % 2:
            sx, sy = twinkle[f // 2 % len(twinkle)]
            b[sy - 4:sy + 5, sx] = b[sy, sx - 4:sx + 5] = b[sy - 1:sy + 2, sx - 1:sx + 2] = 1
        out.append(dots(b))
    return out


def beach():
    """Seen from above. Black: the palms' crowns in each sway of the breeze, and all else that stands on the sand. White: what
    is lit in it. wallpaper.cpp does the light, the shadows and the water."""
    palms = ((244, 178, 44, .1), (262, 262, 40, .5), (226, 486, 40, .2), (266, 560, 46, .4), (240, 676, 46, 0))
    sways = []
    for sway in np.linspace(-1, 1, SWAYS):
        p = Pen()
        for x, y, size, turn in palms:
            r = np.random.default_rng(int(x * 7 + y))
            for i in range(9):
                an, l, bend = turn + i * 2 * np.pi / 9 + r.uniform(-.13, .13), size * r.uniform(.85, 1.1), r.uniform(-.35, .35)
                bend += sway * r.uniform(.10, .26)               # each leaf in its own way
                rib = [(x + l * t * np.cos(an + bend * t), y + l * t * np.sin(an + bend * t)) for t in np.linspace(0, 1, 13)]
                p.line(rib, 1.8)
                for j in range(2, 13):
                    t = j / 12
                    n = size * .24 * np.sin(np.pi * min(1, t * .9 + .1)) + 1
                    for side in (-.95, .95):
                        b = an + bend * t + side
                        p.line([rib[j], (rib[j][0] + n * np.cos(b), rib[j][1] + n * np.sin(b))], 1.15)
        sways.append(p.mask() > .5)
    black, white = np.zeros((H, W), bool), np.zeros((H, W), bool)
    for x, y, r in ((214, 356, 17), (250, 404, 15), (196, 590, 15)):                       # parasols
        q, an = np.hypot(X - x, Y - y), np.arctan2(Y - y, X - x)
        black |= q < r + 1.3
        white |= (q < r) & (q >= 2) & (np.floor((an + np.pi) / (np.pi / 4)) % 2 == 0)
    for x, y, t in ((232, 372, .5), (214, 622, -.4), (262, 440, .2)):                       # towels
        u, v = (X - x) * np.cos(t) + (Y - y) * np.sin(t), -(X - x) * np.sin(t) + (Y - y) * np.cos(t)
        cloth = (np.abs(u) < 6) & (np.abs(v) < 12) & ~black
        black |= cloth
        white |= cloth & (np.abs(u) <= 5) & (np.abs(v) <= 11) & (np.floor(v / 3) % 2 != 0)
    return sways, black, white


def deep(frames=8):
    """Jellyfish; the large one swims, and the shoal goes to and fro."""
    a = .50 * np.exp(-Y / H * 4.2) + .015
    ray = np.interp(((X - 190) / (Y + 170)).ravel(), np.linspace(-1.3, .6, 60), np.random.default_rng(3).uniform(0, 1, 60) ** 2).reshape(H, W)
    a = a + ray * .42 * np.exp(-Y / H * 3.3)
    a = np.where(Y < 9 + 5 * np.sin(X / 17) + 3 * np.sin(X / 7), 1, a)
    r = np.random.default_rng(8)
    for _ in range(110):
        a[r.integers(260, H - 2), r.integers(2, W - 2)] = 1

    def jelly(a, cx, cy, R, seed, lean, phase=0.):
        squeeze, lift = 1 - .07 * np.sin(phase), 5 * np.sin(phase + .9)     # it draws together, and rises by it
        r = np.random.default_rng(seed)
        a = np.maximum(a, .30 * np.exp(-clip(np.hypot(X - cx, Y - cy) / R - .8, 0, None) * 2.6))
        threads, arms, t = Pen(), Pen(), np.linspace(0, 1, 70)
        y0 = cy - lift * (1 if phase else 0)
        for i in range(15):
            x0, L, ph = cx + R * squeeze * .86 * (i / 7 - 1), R * r.uniform(3.2, 5.6), r.uniform(0, 6)
            threads.line(list(zip(x0 + (cx - x0) * .35 * t + lean * R * t * t + R * .13 * np.sin(t * 9 + ph - phase) * (.3 + t), y0 + R * .22 + L * t)), .8 if R < 40 else 1.1)
        for i in range(5):
            x0, L, ph = cx + R * .15 * (i - 2), R * r.uniform(2, 3), r.uniform(0, 6)
            wide = R * .12 * (1 - t) ** .7 * (1 + .55 * np.sin(t * 55 + ph))
            xs, ys = x0 + lean * R * .7 * t * t + R * .12 * np.sin(t * 7 + ph - phase) * t, y0 + R * .15 + L * t
            arms.poly(list(zip(xs - wide, ys)) + list(zip(xs + wide, ys))[::-1])
        a = np.where(threads.mask() > .35, .85, a)
        a = np.where(arms.mask() > .3, .55 + .4 * noise(5, 9, seed + 1, 2), a)
        u, v = (X - cx) / R / squeeze, (Y - y0) / R * squeeze
        dome = (u ** 2 + (clip(-v, 0, None) / .92) ** 2 < 1) & (v < (.24 + .055 * np.cos(u * 26)) * np.sqrt(clip(1 - u ** 2 * .75, 0, 1)))
        rib = np.abs(np.sin(np.arcsin(clip(u / np.sqrt(clip(1 - np.minimum(v, 0) ** 2, .05, 1)), -1, 1)) * 8))
        s = .30 + .62 * clip(np.hypot(u, v / .95), 0, 1) ** 3 + .25 * np.exp(-((u + .35) ** 2 + (v + .55) ** 2) * 12) - .24 * (rib < .22) * (v < .05)
        s = np.where(v > .06, .95 - .5 * (rib < .3), s)
        inner = (u / .42) ** 2 + ((v + .22) / .3) ** 2
        return np.where(dome, np.where((inner < 1) & (inner > .55), .95, s), a)

    a = jelly(jelly(a, 218, 175, 24, 5, .3), 46, 560, 30, 9, .35)
    out = []
    for f in range(frames):
        phase = 2 * np.pi * f / frames
        b, fish, r = jelly(a, 146, 330, 74, 2, -.25, phase), Pen(), np.random.default_rng(4)
        for _ in range(17):
            x, y, s = r.normal(52, 20) + 7 * np.sin(phase), r.normal(206, 26), r.uniform(4, 6.5)
            fish.oval(x, y, s, s * .36)
            fish.poly([(x + s * .7, y), (x + s * 1.6, y - s * .45), (x + s * 1.6, y + s * .45)])
        out.append(dots(np.where(fish.mask() > .45, .95, b)))
    return out


def rocket(frames=6):
    """It stands on its flame; the flame flickers and the smoke under it rolls."""
    cx = 160
    a = np.maximum(stars(230, 15, 640), .02 + .22 * ss(330, 792, Y))
    q, l = sphere(62, 168, 30, .62, -.2, .55)
    a = np.where(q < 1, l * 1.1 * (.86 + .3 * noise(11, 11, 3, 3)), np.maximum(a, .16 * np.exp(-(q - 1) * 3)))
    a = np.maximum(a, .55 * np.exp(-(((X - cx) / 62) ** 2 + ((Y - 440) / 105) ** 2)))
    r, puffs = np.random.default_rng(19), []
    for _ in range(620):                                         # lit balls, narrow under the rocket and wide on the ground
        t = r.random() ** .62
        wide, down = 5 + 26 * t + 150 * clip((t - .6) / .4, 0, 1) ** 1.7, clip((t - .6) / .4, 0, 1)
        puffs.append((r.random(), cx + r.normal(0, .55) * wide, 442 + 350 * t + r.normal(0, 5), 5 + 15 * t + 17 * down * r.uniform(.5, 1.2)))
    top, bottom, R = 196, 360, 19
    half = R * np.sqrt(clip(1 - (1 - clip((Y - top) / 62, 0, 1)) ** 2, 0, 1)) * np.where(Y > 322, 1 - .20 * ((Y - 322) / 38) ** 2, 1)
    body, k = (Y >= top) & (Y < bottom) & (np.abs(X - cx) <= half), Pen()
    for s in (-1, 1):
        k.poly([(cx + s * 13, 306), (cx + s * 38, 350), (cx + s * 38, 384), (cx + s * 14, 354)])
    k.poly([(cx - 10, 358), (cx + 10, 358), (cx + 13, 371), (cx - 13, 371)])
    fins = k.mask() > .5
    edge = body | fins
    for _ in range(2):
        edge = edge | np.roll(edge, 1, 0) | np.roll(edge, -1, 0) | np.roll(edge, 1, 1) | np.roll(edge, -1, 1)
    u, w = (X - cx) / np.maximum(half, 1), np.hypot(X - cx, Y - 277)
    skin = clip(1.08 - .85 * ss(-.2, 1.05, u) - .25 * ss(-.7, -1.05, u), .1, 1) * np.where(Y < 238, .45, 1)
    skin = np.where((np.abs(Y - 254) < 1) | (np.abs(Y - 318) < 1) | ((Y > 324) & (Y < 336)), 0, skin)
    skin = np.where(w < 9.5, np.where(w < 8, np.where(w < 6, .12, 1), 0), skin)
    skin = np.where(np.hypot(X - cx + 2, Y - 275) < 1.8, 1, skin)
    out = []
    for f in range(frames):
        b, r = a.copy(), np.random.default_rng(700 + f)
        for _, x, y, z in sorted(puffs):
            if y < 590 and f:
                x, y = x + r.normal(0, 2.6), y + r.normal(0, 4)
            s = np.s_[int(max(0, y - z - 1)):int(min(H, y + z + 2)), int(max(0, x - z - 1)):int(min(W, x + z + 2))]
            if not b[s].size:
                continue
            dx, dy = (X[s] - x) / z, (Y[s] - y) / z
            d = np.hypot(dx, dy)
            li = clip(.40 + .48 * (clip((cx - x) / 60, -1, 1) * dx - .75 * dy) + .22 * np.sqrt(clip(1 - d * d, 0, 1)), .04, 1)
            b[s] = np.where(d < 1, li * (1 - .30 * ss(620, 792, y)) + .35 * np.exp(-(y - 442) / 70), b[s])
        long, swing = 112 + 9 * np.cos(f * 2.4), 1 + .10 * np.sin(f * 1.9)
        wide = swing * 11 * (1 - clip((Y - 372) / long, 0, 1)) ** .6 * (1 + .12 * np.sin(Y / 5 + f * 2.1)) + 1.5
        b = np.where((Y > 368) & (Y < 378 + long) & (np.abs(X - cx) < wide + 5), np.maximum(b, .75), b)
        b = np.where((Y > 368) & (Y < 368 + long) & (np.abs(X - cx) < wide), 1, b)
        b = np.where(edge, 0, b)
        b = np.where(fins, np.where(X < cx, .9, .5), b)
        out.append(dots(np.where(body, skin, b)))
    return out


def aurora():
    """What stands still under the northern lights: the stars, the hills with their pines, the pines in front of the lake."""
    r, xs, back, front = np.random.default_rng(2), np.arange(W), Pen(), Pen()
    hill = 580 - 40 * np.exp(-((xs - 40) / 60.) ** 2) - 26 * np.exp(-((xs - 235) / 50.) ** 2)
    x = -4.
    while x < 280:
        pine(back, x, np.interp(x, xs, hill) + 6, r.uniform(20, 58), r)
        x += r.uniform(7, 17)
    for x, h in ((-6, 250), (24, 130), (280, 200), (254, 100)):
        pine(front, x, 800, h, r)
    return stars(170, 23, LAKE) > 0, (Y <= LAKE) & ((Y > hill) | (back.mask() > .3)), front.mask() > .4
