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

save('glow.png', np.full((N, N, 3), 255.), np.clip(1 - r, 0, 1) ** 2.2, 128)  # a soft light

# The app's icon: a golden bolt in the night sky, inside the same ring, with the butterfly at rest on it.
from PIL import ImageDraw, ImageFilter
big = 2048
y, x = np.mgrid[0:big, 0:big] / (big / 2) - 1 + 1 / big
r = np.hypot(x, y)
sky = np.array([14, 16, 52]) + np.array([46, 62, 150]) * np.exp(-(x ** 2 * 1.3 + (y + .1) ** 2) * 2.2)[..., None]
rng = np.random.default_rng(7)
for sx, sy, s in zip(*rng.uniform(-.98, .98, (2, 70)), rng.uniform(.002, .006, 70)):
    sky += np.array([190, 205, 255]) * np.exp(-((x - sx) ** 2 + (y - sy) ** 2) / s ** 2)[..., None]


def relief(shape, soft):  # a flat shape, raised and rounded at its edges
    m = Image.new('L', (big, big))
    ImageDraw.Draw(m).polygon([((a + 1) * big / 2, (b + 1) * big / 2) for a, b in shape], fill=255)
    h = np.zeros((big, big))
    for k in (.35, 1, 2.2):
        h += np.asarray(m.filter(ImageFilter.GaussianBlur(soft * k)), float) / 255 / 3
    dy, dx = np.gradient(h * soft * 2.6)
    n = np.sqrt(dx ** 2 + dy ** 2 + 1)
    return gold(-dx / n, -dy / n, 1 / n), np.asarray(m.filter(ImageFilter.GaussianBlur(1.2)), float) / 255


bolt = [(.20, -.74), (-.40, .10), (-.05, .10), (-.24, .76), (.42, -.14), (.05, -.14), (.36, -.74)]
glow = Image.new('L', (big, big))
ImageDraw.Draw(glow).polygon([((a + 1) * big / 2, (b + 1) * big / 2) for a, b in bolt], fill=255)
sky += np.array([255, 170, 60]) * (np.asarray(glow.filter(ImageFilter.GaussianBlur(110)), float) / 255 * .55)[..., None]
for (rgb, a) in (relief(bolt, 26), ring(.90, .05)):
    sky = rgb * a[..., None] + sky * (1 - a[..., None])
icon = Image.fromarray(np.clip(sky, 0, 255).astype('u1')).convert('RGBA')
cells = Image.open(art / 'butterfly.png').convert('RGBA')
front, side, glass = (cells.crop((i * 512, 0, i * 512 + 512, 512)).resize((820, 820), Image.LANCZOS) for i in range(3))
turn, thick = .5, 820 * .075  # the same body as in the game, seen a little from the side
b = Image.new('RGBA', (1000, 820), (0, 0, 0, 0))


def layer(z, p, bright):
    p = p.resize((round(820 * np.cos(turn)), 820), Image.LANCZOS)
    r, g, bl, al = p.split()
    p = Image.merge('RGBA', [c.point(lambda v: min(255, int(v * bright))) for c in (r, g, bl)] + [al])
    b.alpha_composite(p, (round(500 + z * np.sin(turn) - p.width / 2), 0))


for z in np.linspace(-1, 1, 70)[:-1]:
    layer(z * thick, side, .85 + .3 * z)
    if abs(z - .5) < .015:
        layer(z * thick, glass, 1.25)
layer(thick, front, 1.1)
b.crop((90, 90, 910, 730)).resize((410, 320), Image.LANCZOS).save(art / 'emblem.png')
b = b.rotate(-14, Image.BICUBIC, expand=True)
shade = Image.new('RGBA', b.size, (0, 0, 20, 0))
shade.putalpha(b.getchannel('A').filter(ImageFilter.GaussianBlur(22)).point(lambda v: int(v * .7)))
at = (960, 1020)
icon.alpha_composite(shade, (at[0] + 14, at[1] + 26))
icon.alpha_composite(b, at)
icon.convert('RGB').resize((1024, 1024), Image.LANCZOS).save(art / 'icon.png')
