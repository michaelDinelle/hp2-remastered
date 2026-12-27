"""The butterfly in the game's gold, as a thing with depth. art/butterfly-shape.png (from butterfly.svg) becomes
art/butterfly.png with three pictures side by side: the ribs seen from the front, the same ribs as their sides look, and
the glass between them. The game stacks them into a turning body (menu.cpp, butterfly()). Needs numpy and pillow."""
import pathlib
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

art = pathlib.Path(__file__).parent.parent / 'art'
S = 512
shape = Image.open(art / 'butterfly-shape.png').getchannel('A')
line = Image.new('L', (shape.width, shape.width), 0)
line.paste(shape, (0, (shape.width - shape.height) // 2))
line = line.resize((2 * S - 80, 2 * S - 80), Image.LANCZOS)  # some room around it
full = Image.new('L', (2 * S, 2 * S), 0)
full.paste(line, (40, 40))
line = full.filter(ImageFilter.MaxFilter(5))  # cast metal is a little stronger than a drawn line
a = np.asarray(line, float) / 255
pad = Image.new('L', (2 * S + 2, 2 * S + 2), 0)
pad.paste(Image.fromarray(((a > .35) * 255).astype('u1')), (1, 1))
ImageDraw.floodfill(pad, (0, 0), 128)
inside = np.asarray(Image.fromarray(((np.asarray(pad)[1:-1, 1:-1] != 128) * 255).astype('u1')).filter(ImageFilter.GaussianBlur(1.5)), float) / 255
ramp = np.array([[62, 28, 4], [142, 78, 14], [222, 150, 36], [255, 212, 94], [255, 250, 216]], float)
light = np.array([-.5, -.65, .57]) / np.linalg.norm([-.5, -.65, .57])


def gold(n):
    n = n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
    d, h = np.clip(n @ light, 0, 1), np.clip(n @ (light + [0, 0, 1]) / np.linalg.norm(light + [0, 0, 1]), 0, 1)
    k = np.clip(.12 + .72 * d + .4 * h ** 22, 0, .999) * 4
    i = k.astype(int)
    return ramp[i] + (ramp[i + 1] - ramp[i]) * (k - i)[..., None]


soft = lambda r: np.asarray(line.filter(ImageFilter.GaussianBlur(r)), float) / 255
gy, gx = np.gradient(soft(7) * 13 + soft(3) * 3)
front = gold(np.stack([-gx, -gy, np.full_like(gx, .5)], -1))
gy, gx = np.gradient(soft(5))
side = gold(np.stack([-gx, -gy, np.full_like(gx, .004)], -1)) * .74
y, x = np.mgrid[0:2 * S, 0:2 * S] / S - 1
glass = np.array([34, 58, 158]) * (1.2 - .45 * y)[..., None] + np.array([130, 170, 255]) * (.42 * np.clip(1 - 2.2 * np.abs(x + y * .5 + .1 - .5 * np.sign(x)), 0, 1))[..., None]
glass = glass * (1 - .5 * np.clip(soft(16) * 1.5 - .3, 0, 1))[..., None]  # darker where the ribs shade it
cell = lambda rgb, al: Image.fromarray(np.dstack([np.clip(rgb, 0, 255), np.clip(al, 0, 1) * 255]).astype('u1'), 'RGBA').resize((S, S), Image.LANCZOS)
out = Image.new('RGBA', (3 * S, S))
for i, c in enumerate((cell(front, a), cell(side, a), cell(glass, inside * .78))):
    out.paste(c, (i * S, 0))
out.save(art / 'butterfly.png')
