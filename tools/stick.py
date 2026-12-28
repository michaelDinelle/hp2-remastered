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


# what a tap on the wand would hit: a star of light
e = np.abs(x) ** .62 + np.abs(y) ** .62
c, s = np.cos(np.pi / 4), np.sin(np.pi / 4)
e2 = np.abs(x * c + y * s) ** .62 + np.abs(y * c - x * s) ** .62
glow = np.clip(np.exp(-(e / .52) ** 3) + .55 * np.exp(-(e2 / .36) ** 3) + .3 * np.exp(-(r / .33) ** 2) + .55 * np.exp(-((r - .62) / .035) ** 2), 0, 1) * np.clip((1 - r) * 5, 0, 1)
save('mark.png', np.array([255, 206, 84]) + (np.array([255, 253, 236]) - np.array([255, 206, 84])) * np.clip(glow * 1.5 - .5, 0, 1)[..., None], glow, 128)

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


# the signs of the first game, which has none of its own: a wand with its spark, and an open book
def sign(name, draw):
    flat = Image.new('L', (big, big))
    draw(ImageDraw.Draw(flat))
    flat = flat.filter(ImageFilter.GaussianBlur(7)).point(lambda v: 255 * (v > 127))
    h = sum(np.asarray(flat.filter(ImageFilter.GaussianBlur(k)), float) / 255 for k in (9, 18, 34)) / 3
    dy, dx = np.gradient(h * 62)
    n = np.sqrt(dx ** 2 + dy ** 2 + 1)
    a = np.asarray(flat.filter(ImageFilter.GaussianBlur(1.5)), float) / 255
    rim = np.asarray(flat.filter(ImageFilter.MaxFilter(37)).filter(ImageFilter.GaussianBlur(4)), float) / 255
    save(name, gold(-dx / n, -dy / n, 1 / n) * a[..., None] + np.array([34, 16, 6]) * (1 - a[..., None]), rim, 256)


def star(d, x, y, r, thin=.2):
    d.polygon([(x + (r if i % 2 == 0 else r * thin) * np.sin(i * np.pi / 4), y - (r if i % 2 == 0 else r * thin) * np.cos(i * np.pi / 4)) for i in range(8)], fill=255)


def wand(d):
    d.polygon([(176, 816), (208, 848), (640, 452), (610, 420)], fill=255)
    d.polygon([(110, 838), (186, 914), (378, 728), (300, 650)], fill=255)
    d.ellipse((92, 832, 192, 932), fill=255)
    star(d, 706, 318, 236), star(d, 872, 560, 104), star(d, 460, 210, 92)


def book(d):
    d.polygon([(500, 300), (430, 244), (300, 226), (130, 250), (130, 740), (300, 716), (430, 734), (500, 786)], fill=255)
    d.polygon([(524, 300), (594, 244), (724, 226), (894, 250), (894, 740), (724, 716), (594, 734), (524, 786)], fill=255)
    for i in range(3):
        y = 372 + i * 112
        d.line([(206, y - 22), (310, y - 32), (424, y)], fill=0, width=30)
        d.line([(818, y - 22), (714, y - 32), (600, y)], fill=0, width=30)


def halt(d):  # the broom stands
    d.rounded_rectangle((270, 210, 450, 814), 60, fill=255), d.rounded_rectangle((574, 210, 754, 814), 60, fill=255)


def dash(d):  # and flies
    for x in (170, 420, 670):
        d.polygon([(x, 220), (x + 130, 220), (x + 330 - 120, 512), (x + 130, 804), (x, 804), (x + 80, 512)], fill=255)


for name, draw in {'wand': wand, 'book': book, 'halt': halt, 'dash': dash}.items():
    sign(name + '.png', draw)
