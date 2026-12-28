"""The app's icon: the original's, from your own copy, restored for today's screens. Usage: icon.py GAMEFOLDER OUT.png

The original is a painting of an owl, 64 points wide. Blown up it is a blur, so it is restored the way paintings are: each
time it is enlarged, the paint is drawn out along the direction of its strokes and the edges between them are made sharp
again; fine strokes follow the same directions; and what a restorer does by hand is done by hand: eyes, beak and claws.
Needs numpy and pillow."""

import os
import pathlib
import struct
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


def original(path):  # the largest picture in full colour
    b = pathlib.Path(path).read_bytes()
    n = struct.unpack('<H', b[4:6])[0]
    w, h, _, _, _, bits, size, at = max(
        (struct.unpack('<BBBBHHII', b[6 + 16 * i : 22 + 16 * i]) for i in range(n)), key=lambda e: (e[5] >= 24, e[0])
    )
    i = Image.frombytes('RGB', (w, h), b[at + 40 : at + 40 + w * h * 3], 'raw', 'BGR', 0, -1)
    return np.asarray(i, float) / 255


def soft(v, by):  # a blur for real numbers: three running means are as good as a bell
    n = max(1, int(by + 0.5))
    for _ in range(3):
        for axis in (0, 1):
            pad = [(0, 0)] * v.ndim
            pad[axis] = (n + 1, n)
            c = np.cumsum(np.pad(v, pad, mode='edge'), axis)
            size = c.shape[axis]
            v = (np.take(c, range(2 * n + 1, size), axis) - np.take(c, range(size - 2 * n - 1), axis)) / (2 * n + 1)
    return v


def larger(v, k=2):
    h, w = v.shape[:2]
    one = lambda c: np.asarray(Image.fromarray(c.astype(np.float32)).resize((w * k, h * k), Image.BICUBIC), float)
    return np.dstack([one(v[..., c]) for c in range(3)]) if v.ndim == 3 else one(v)


def between(shape, x, y):  # reads pictures of that shape between their points, all at the same places
    h, w = shape[:2]
    x, y = np.clip(x, 0, w - 1.001), np.clip(y, 0, h - 1.001)
    i, j = x.astype(np.intp), y.astype(np.intp)
    a, b, n = x - i, y - j, j * w + i

    def read(v):
        f, p, q = (v.reshape(h * w, -1), a[..., None], b[..., None]) if v.ndim == 3 else (v.ravel(), a, b)
        return (f.take(n, 0) * (1 - p) + f.take(n + 1, 0) * p) * (1 - q) + (f.take(n + w, 0) * (1 - p) + f.take(n + w + 1, 0) * p) * q

    return read


POOL = ThreadPoolExecutor(os.cpu_count())


def banded(work, h):  # every core paints some rows
    n = max(1, h // 128)  # not fewer: they would only wait for each other
    rows = [slice(h * k // n, h * (k + 1) // n) for k in range(n)]
    return np.concatenate(list(POOL.map(work, rows)))


def grey(v):
    return v @ np.array([0.3, 0.55, 0.15])


def strokes(v, by):  # which way the paint runs at each point
    g = grey(v)
    gy, gx = np.gradient(g)
    e, f, k = soft(gx * gx, by), soft(gx * gy, by), soft(gy * gy, by)
    a = 0.5 * np.arctan2(2 * f, e - k) + np.pi / 2
    sure = np.sqrt((e - k) ** 2 + 4 * f * f) / (e + k + 1e-7)
    return np.cos(a), np.sin(a), sure


def along(v, tx, ty, steps, by):  # draw it out along the strokes
    h, w = tx.shape

    def some(rows):
        y0, x0 = np.mgrid[rows, 0:w].astype(float)
        total, much = v[rows].copy(), 1.0
        for way in (1, -1):
            x, y, dx, dy = x0, y0, tx[rows] * way, ty[rows] * way
            for i in range(1, steps + 1):
                x, y = x + dx, y + dy
                k = np.exp(-0.5 * (i / by) ** 2)
                read = between(tx.shape, x, y)
                total, much = total + read(v) * k, much + k
                nx, ny = read(tx), read(ty)
                same = np.sign(nx * dx + ny * dy)
                dx, dy = nx * same, ny * same
        return total / much

    return banded(some, h)


def sharp(v, tx, ty, by, reach=1.0):  # where paint meets paint each side keeps its own colour
    h, w = tx.shape
    g = soft(grey(v), by)

    def some(rows):
        y, x = np.mgrid[rows, 0:w].astype(float)
        cx, cy, here = tx[rows], ty[rows], v[rows]
        bend = between(g.shape, x - cy * by, y + cx * by)(g) + between(g.shape, x + cy * by, y - cx * by)(g) - 2 * g[rows]
        a, b = between(v.shape, x - cy * reach, y + cx * reach)(v), between(v.shape, x + cy * reach, y - cx * reach)(v)
        ga, gb, gv = grey(a), grey(b), grey(here)
        bright = np.where((np.maximum(ga, gb) > gv)[..., None], np.where((ga > gb)[..., None], a, b), here)
        dark = np.where((np.minimum(ga, gb) < gv)[..., None], np.where((ga < gb)[..., None], a, b), here)
        k = np.clip(np.abs(bend) * 60, 0, 1)[..., None]
        return here * (1 - k) + np.where((bend < 0)[..., None], bright, dark) * k

    return banded(some, h)


def bird(first):  # where she is: pale, against dark paint
    m = np.clip((grey(first) - 0.44) / 0.16, 0, 1) * (np.mgrid[0:64, 0:64][0] < 54)
    m[52:, :] *= first[52:, :, 2] > first[52:, :, 0] - 0.02  # the golden globe is pale as well
    return m


def lift_spots(first):  # the grey marks in her feathers: where they were and how dark, and the paint without them
    g, tint = grey(first), np.ptp(first, 2)
    wide = (
        np.asarray(Image.fromarray((g * 255).astype('u1')).filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1)), float)
        / 255
    )
    y, x = np.mgrid[0:64, 0:64]
    much = np.clip((wide - g - 0.07) * 2.3, 0, 1) * (tint < 0.13) * (y > 12) * (y < 47) * (bird(soft(first, 1)) > 0.4)
    wing = (x < 40 - np.clip(y - 26, 0, 40) * 0.72) & (y > 13)
    much = np.where(wing, much, much * (much > 0.42) * (y > 31))  # elsewhere only the plain ones: the rest are folds
    clean, known = first.copy(), much < 0.06
    for _ in range(6):
        k = soft(known.astype(float), 1)
        fill = soft(clean * known[..., None], 1) / np.maximum(k, 1e-6)[..., None]
        clean = np.where((~known & (k > 0.02))[..., None], fill, clean)
    return clean, much


def enlarge(first):
    v = first
    for n in range(4):  # 128, 256, 512, 1024
        v = larger(v)
        g = grey(v)
        gy, gx = np.gradient(soft(g, 1 + n))
        firm = np.clip(np.hypot(gx, gy) * 2**n * 9 - 0.25, 0, 1)[..., None]  # only where one thing ends and another begins
        for _ in range(2 + n):
            tx, ty, _sure = strokes(v, 1.5 + n)
            drawn = along(v, tx, ty, 2 + 2 * n, 1 + n)
            v = drawn * (1 - firm) + sharp(drawn, tx, ty, 1 + 0.5 * n) * firm
        s = v.shape[0] // 64  # nothing may drift from the original's colours
        v = v + larger(first - v.reshape(64, s, 64, s, 3).mean((1, 3)), s) * 0.8
    return np.clip(v, 0, 1)


BIG = 2048
S = BIG / 64  # by hand, everything is measured in the original's points


def layer():
    i = Image.new('RGBA', (BIG, BIG), (0, 0, 0, 0))
    return i, ImageDraw.Draw(i)


def curve(points, n=40):  # smooth through the points
    p = np.array(points, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    out = []
    for a, b, c, d in zip(p, p[1:], p[2:], p[3:]):
        t = np.linspace(0, 1, n, endpoint=False)[:, None]
        out.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t**2 + (3 * b - a - 3 * c + d) * t**3))
    return np.vstack(out + [p[-2:-1]])


def taper(d, points, wide, color, end=0.0):  # a stroke that grows thin
    c = curve(points) * S
    n = len(c)
    t = np.gradient(c, axis=0)
    t = np.stack([-t[:, 1], t[:, 0]], 1) / np.maximum(np.hypot(*t.T), 1e-6)[:, None]
    w = (wide * S / 2) * (1 - (1 - end) * np.linspace(0, 1, n) ** 1.4)[:, None]
    d.polygon([tuple(q) for q in np.vstack([c + t * w, (c - t * w)[::-1]])], fill=color)


def put(under, over, blur=0.0):
    return Image.alpha_composite(under, over.filter(ImageFilter.GaussianBlur(blur)) if blur else over)


def feathers(i, first, v):  # fine strokes, each in the colour it lies on, a little lighter or darker
    rng = np.random.default_rng(1998)
    tx, ty, _ = strokes(soft(v, 5), 14)
    k = 1024 // 64
    owl = np.asarray(Image.fromarray((bird(soft(first, 1)) * 255).astype('u1')).resize((1024, 1024), Image.BICUBIC), float) / 255
    y, x = np.mgrid[0:1024, 0:1024]
    wing = np.clip((38 * k - x) / 60, 0, 1) * np.clip((y - 11 * k) / 40, 0, 1) * np.clip((47 * k - y) / 30, 0, 1)
    wx, wy = -0.75, 0.66  # the wing's own feathers all lie one way
    sign = np.sign(tx * wx + ty * wy + 1e-9)
    tx, ty = tx * sign * (1 - wing) + wx * wing, ty * sign * (1 - wing) + wy * wing
    tx, ty, edge = tx.tolist(), ty.tolist(), lambda z: min(max(int(z), 0), 1023)
    for much, long, wide, strong in ((2600, 46, 5, 34), (7000, 30, 2.4, 60), (9000, 20, 1.5, 74)):
        o, d = layer()
        for px, py in (rng.random((much, 2)) * 1024).tolist():
            a, b = int(px), int(py)
            on = owl[b, a]
            c = v[b, a]
            line = [(px, py)]
            for _ in range(int(long * (0.5 + rng.random())) // 3):
                px, py = line[-1]
                m, n = edge(px), edge(py)
                line.append((px + 3 * tx[n][m], py + 3 * ty[n][m]))
            f = edge(line[-1][0]), edge(line[-1][1])
            if np.abs(grey(v[f[1], f[0]]) - grey(c)) > 0.16 or abs(owl[f[1], f[0]] - on) > 0.4:
                continue  # it would run into something else
            c = np.clip(c + (rng.random() - 0.5) * (0.17 if on > 0.5 else 0.11), 0, 1)
            w = wide * (1 if on > 0.5 else 2.2)
            d.line(
                [(2 * m, 2 * n) for m, n in line],
                fill=tuple(int(255 * z) for z in c) + (int(strong * (1 if on > 0.5 else 0.7)),),
                width=max(1, round(w)),
                joint='curve',
            )
        i = put(i, o, 0.8)
    return i


def spots(i, much, inside):  # back where they were, as soft dabs across the feathers
    o, d = layer()
    rng = np.random.default_rng(7)
    t = np.linspace(0, 2 * np.pi, 24, endpoint=False)
    for y, x in zip(*np.where(much > 0.07)):
        m = much[y, x]
        cx, cy = x + 0.5 + rng.normal() * 0.07, y + 0.5 + rng.normal() * 0.07
        a = np.radians(62 + rng.normal() * 9)  # nearly upright, as they were painted
        long, wide = 0.50 + 0.26 * m, 0.24 + 0.22 * m
        u, w = np.cos(t) * long, np.sin(t) * wide * (1 + 0.35 * np.cos(t))
        tone = int(112 - 66 * m)
        q = np.stack([cx + u * np.cos(a) - w * np.sin(a), cy + u * np.sin(a) + w * np.cos(a)], 1) * S
        d.polygon([tuple(p) for p in q], fill=(tone, tone - 5, tone + 9, int(95 + 150 * m)))
    taper(d, [(40.6, 28.7), (42.3, 30.0), (44.6, 30.3), (46.6, 31.1)], 0.62, (112, 106, 122, 215), 0.2)  # the fold on her breast
    o.putalpha(Image.fromarray((np.asarray(o.getchannel('A'), float) * inside).astype('u1')))
    return put(i, o, 3.2)


def eye(i, c, left, right, lid, low, iris, warm):
    x, y = c
    shape = np.vstack([curve([left, lid, right]), curve([right, low, left])]) * S
    hole = Image.new('L', (BIG, BIG))
    ImageDraw.Draw(hole).polygon([tuple(p) for p in shape], fill=255)
    hole = hole.filter(ImageFilter.GaussianBlur(1.5))
    gy, gx = np.mgrid[0:BIG, 0:BIG] / S
    r = np.hypot(gx - x, gy - y) / iris
    a = np.arctan2(gy - y, gx - x)
    rays = 0.5 + 0.5 * np.sin(a * 23 + 2 * np.sin(a * 7))
    ramp = np.array([[88, 40, 6], [196, 104, 18], [244, 176, 44], [255, 224, 96]], float) * np.array(warm)
    k = np.clip((1.06 - r) * 1.9 + 0.55 * (gy - y) / iris - 0.1 + 0.16 * rays, 0, 0.999) * 3
    n = k.astype(int)
    col = ramp[n] + (ramp[np.minimum(n + 1, 3)] - ramp[n]) * (k - n)[..., None]
    col *= (1 - np.clip((r - 0.86) / 0.16, 0, 1) * 0.8)[..., None]
    col *= (0.42 + 0.58 * np.clip((gy - y + iris * 0.75) / (iris * 0.7), 0, 1))[..., None]  # the lid's shadow
    pupil = np.clip((0.47 - np.hypot(gx - x, gy - y + 0.18) / iris) * S * iris / 2.5, 0, 1)
    col = col * (1 - pupil[..., None]) + np.array([10, 8, 14]) * pupil[..., None]
    shine = np.exp(-(((gx - x + iris * 0.34) / 0.3) ** 2 + ((gy - y + iris * 0.38) / 0.24) ** 2) * 1.6)
    col = col + (255 - col) * np.clip(shine * 1.15, 0, 1)[..., None]
    i = Image.composite(Image.fromarray(np.clip(col, 0, 255).astype('u1')).convert('RGBA'), i, hole)
    o, d = layer()
    top, under = curve([left, lid, right]) * S, curve([left, low, right]) * S
    d.line([tuple(p) for p in top], fill=(30, 23, 38, 255), width=int(0.85 * S), joint='curve')
    d.line([tuple(p) for p in under], fill=(52, 34, 48, 230), width=int(0.24 * S), joint='curve')
    return put(i, o, 2.5)


def beak(i):
    o, d = layer()
    out = (
        np.vstack(
            [
                curve([(49.55, 10.1), (48.35, 11.5), (48.25, 13.1), (49.55, 15.6)]),
                curve([(49.55, 15.6), (50.95, 13.3), (50.8, 11.5), (49.55, 10.1)]),
            ]
        )
        * S
    )
    d.polygon([tuple(p) for p in out], fill=(44, 34, 56, 255))
    i = put(i, o, 2)
    o, d = layer()
    taper(d, [(49.35, 10.7), (49.0, 12.3), (49.45, 14.4)], 0.95, (150, 136, 170, 215), 0.1)
    i = put(i, o, 7)
    o, d = layer()
    taper(d, [(49.3, 11.1), (49.05, 12.2), (49.3, 13.4)], 0.3, (232, 224, 244, 220), 0.1)
    d.ellipse([49.95 * S, 11.55 * S, 50.4 * S, 11.85 * S], fill=(14, 10, 20, 255))
    return put(i, o, 2.5)


def claws(i):
    toes = [
        ((20.3, 52.6), (21.9, 53.2), (21.6, 55.6), (21.2, 59.0)),
        ((24.6, 52.4), (25.7, 53.3), (25.6, 55.8), (25.2, 59.2)),
        ((28.9, 52.0), (29.9, 52.9), (29.7, 55.0), (29.0, 57.9)),
        ((40.0, 50.9), (41.2, 52.0), (41.3, 54.4), (41.0, 57.5)),
        ((45.2, 50.8), (47.1, 51.8), (47.6, 54.3), (47.3, 57.6)),
        ((49.3, 50.0), (51.0, 51.2), (51.8, 53.6), (51.6, 56.6)),
    ]
    o, d = layer()
    for t in toes:  # what they throw on the gold
        taper(d, [(x + 0.55, y + 0.5) for x, y in t], 1.7, (40, 14, 10, 120), 0.1)
    i = put(i, o, 12)
    o, d = layer()
    for t in toes:
        taper(d, t, 1.75, (20, 17, 26, 255), 0.06)
        taper(
            d,
            [
                (t[0][0] - 0.9, t[0][1] + 0.15),
                (t[0][0] + 0.3, t[0][1] - 0.35),
                (t[0][0] + 1.5, t[0][1] + 0.5),
                (t[1][0] + 0.25, t[1][1] + 0.9),
            ],
            1.35,
            (24, 20, 30, 255),
            0.7,
        )
    i = put(i, o, 2)
    o, d = layer()
    for t in toes:
        a = [(x - 0.28, y + 0.15) for x, y in t[1:]]
        taper(d, a, 0.42, (158, 152, 178, 225), 0.05)
        taper(
            d,
            [(t[0][0] - 0.5, t[0][1] - 0.05), (t[0][0] + 0.3, t[0][1] - 0.45), (t[0][0] + 1.1, t[0][1] - 0.05)],
            0.26,
            (126, 118, 146, 190),
            0.3,
        )
    return put(i, o, 3.5)


def main(game, to):
    first = original(pathlib.Path(game) / 'System/Game.ico')
    clean, much = lift_spots(first)
    v = enlarge(clean)
    i = Image.fromarray((v * 255 + 0.5).astype('u1')).resize((BIG, BIG), Image.BICUBIC).convert('RGBA')
    i = feathers(i, first, v)
    pale = np.clip((soft(grey(v), 2) - 0.50) / 0.10, 0, 1)
    i = spots(i, much, np.asarray(Image.fromarray((pale * 255).astype('u1')).resize((BIG, BIG), Image.BICUBIC), float) / 255)
    i = eye(i, (44.95, 8.7), (41.0, 7.9), (48.3, 9.7), (44.9, 7.45), (44.3, 10.75), 2.45, (1, 0.98, 0.85))
    i = eye(i, (54.85, 8.8), (58.4, 8.0), (51.6, 9.7), (55.0, 7.55), (55.3, 10.75), 2.35, (1, 0.84, 0.85))
    i = claws(beak(i))
    i = i.convert('RGB').resize((1024, 1024), Image.LANCZOS)
    i.save(to)
    i.save(pathlib.Path(to).with_suffix('.icns'))


if __name__ == '__main__':
    main(*sys.argv[1:3])
