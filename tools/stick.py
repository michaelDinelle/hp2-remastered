"""What fingers touch: a golden ring, its knob, an empty medallion and the sign for a jump, in the light of the game's frames.
Writes art/*.png; only needed to change them (numpy, pillow)."""
import pathlib
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

art = pathlib.Path(__file__).parent.parent / 'art'
N = 768
y, x = np.mgrid[0:N, 0:N] / (N / 2) - 1 + 1 / N
r = np.hypot(x, y)
ramp = np.array([[70, 34, 4], [150, 84, 14], [226, 156, 38], [255, 214, 96], [255, 250, 214]], float)


def gold(nx, ny, nz):
    l = np.array([-.5, -.65, .57]) / np.linalg.norm([-.5, -.65, .57])
    k = np.clip(nx * l[0] + ny * l[1] + nz * l[2], 0, .999) * 4
    i = k.astype(int)
    return ramp[i] + (ramp[i + 1] - ramp[i]) * (k - i)[..., None]


def ring(mid, half):  # a round bar bent into a circle
    t = np.clip((r - mid) / half, -1, 1)
    return gold(t * x / np.maximum(r, 1e-6), t * y / np.maximum(r, 1e-6), np.sqrt(1 - t * t)), np.clip((half - np.abs(r - mid)) * N / 4 + .5, 0, 1)


def save(name, rgb, a, size):
    Image.fromarray(np.dstack([np.clip(rgb, 0, 255), np.clip(a, 0, 1) * 255]).astype('u1'), 'RGBA').resize((size, size), Image.LANCZOS).save(art / name)


night = np.array([22, 28, 74]) * (1.25 - .5 * np.clip(r, 0, 1))[..., None] + np.array([90, 110, 190]) * (.35 * np.exp(-((x + .3) ** 2 + (y + .45) ** 2) * 5))[..., None]
rgb, a = ring(.92, .055)
save('stick-ring.png', rgb * a[..., None] + night * (1 - a[..., None]), np.maximum(a, np.clip((.9 - r) * N / 4, 0, 1) * .38), 512)
save('medallion.png', rgb * a[..., None] + night * (1 - a[..., None]), np.maximum(a, np.clip((.9 - r) * N / 4, 0, 1) * .8), 256)
z = np.sqrt(np.clip(1 - (r / .9) ** 2, 0, 1))
save('stick-knob.png', gold(x / .9 * .8, y / .9 * .8, z * .8 + .2), np.clip((.9 - r) * N / 4 + .5, 0, 1), 256)


save('dot.png', np.full((N, N, 3), 255.), np.clip((.94 - r) * N / 4, 0, 1), 64)

# a jump: off the ground, upwards
big = 1024
flat = Image.new('L', (big, big))
d = ImageDraw.Draw(flat)
d.polygon([(512, 90), (820, 440), (640, 440), (640, 640), (384, 640), (384, 440), (204, 440)], fill=255)
d.ellipse((150, 660, 874, 940), fill=255)
d.ellipse((262, 688, 762, 868), fill=0)
d.rectangle((384, 560, 640, 700), fill=255)
flat = flat.filter(ImageFilter.GaussianBlur(9)).point(lambda v: 255 * (v > 127))
h = sum(np.asarray(flat.filter(ImageFilter.GaussianBlur(k)), float) / 255 for k in (9, 20, 40)) / 3
dy, dx = np.gradient(h * 62)
n = np.sqrt(dx ** 2 + dy ** 2 + 1)
a = np.asarray(flat.filter(ImageFilter.GaussianBlur(1.5)), float) / 255
rim = np.asarray(flat.filter(ImageFilter.MaxFilter(37)).filter(ImageFilter.GaussianBlur(4)), float) / 255  # the game's signs have a dark edge
save('jump.png', gold(-dx / n, -dy / n, 1 / n) * a[..., None] + np.array([34, 16, 6]) * (1 - a[..., None]), rim, 256)
