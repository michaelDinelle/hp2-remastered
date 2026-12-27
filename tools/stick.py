"""The touch stick: a golden ring, its knob, and an empty medallion, in the light of the game's frames. Writes art/*.png"""
import pathlib
import numpy as np
from PIL import Image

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
