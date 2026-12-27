"""The butterfly in the game's gold: art/butterfly-shape.png (from butterfly.svg) becomes art/butterfly.png, a raised
golden line with glass between, like the crests and frames of the menus. Needs numpy and pillow."""
import pathlib
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

art = pathlib.Path(__file__).parent.parent / 'art'
line = Image.open(art / 'butterfly-shape.png').getchannel('A')
W, H = line.size
a = np.asarray(line, float) / 255
# the surface inside the outline: what cannot be reached from the edge of the picture
f = Image.fromarray(((a > .35) * 255).astype('u1')).filter(ImageFilter.MaxFilter(5))
f = ImageDraw and f.copy()
pad = Image.new('L', (W + 2, H + 2), 0)
pad.paste(f, (1, 1))
ImageDraw.floodfill(pad, (0, 0), 128)
inside = (np.asarray(pad)[1:-1, 1:-1] != 128).astype(float)
inside = np.asarray(Image.fromarray((inside * 255).astype('u1')).filter(ImageFilter.GaussianBlur(1.5)), float) / 255
# a rounded bar of gold, lit from the upper left
height = np.asarray(line.filter(ImageFilter.GaussianBlur(5)), float) / 255 * 9
gy, gx = np.gradient(height)
n = np.stack([-gx, -gy, np.full_like(gx, .55)], -1)
n /= np.linalg.norm(n, axis=-1, keepdims=True)
l = np.array([-.5, -.65, .57])
d = np.clip((n * (l / np.linalg.norm(l))).sum(-1), 0, 1)
ramp = np.array([[70, 34, 4], [150, 84, 14], [226, 156, 38], [255, 214, 96], [255, 250, 214]], float)
k = np.clip(d, 0, .999) * 4
i = k.astype(int)
gold = ramp[i] + (ramp[i + 1] - ramp[i]) * (k - i)[..., None]
# between the ribs, dark blue glass that catches a little light
y = np.linspace(0, 1, H)[:, None, None]
x = np.abs(np.linspace(-1, 1, W))[None, :, None]
glass = np.array([40, 62, 150]) * (1.35 - y) + np.array([120, 160, 255]) * .35 * np.clip(1 - 1.6 * np.abs(x - .55), 0, 1)
rgb = np.broadcast_to(glass, (H, W, 3)) * (1 - a[..., None]) + gold * a[..., None]
alpha = np.maximum(a, inside * .72)
out = Image.fromarray(np.dstack([np.clip(rgb, 0, 255), alpha * 255]).astype('u1'), 'RGBA').resize((512, 512 * H // W), Image.LANCZOS)
sq = Image.new('RGBA', (512, 512), (0, 0, 0, 0))
sq.paste(out, (0, (512 - out.height) // 2))
sq.save(art / 'butterfly.png')
