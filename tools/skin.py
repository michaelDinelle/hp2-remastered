"""What our own pages are made of, taken from the player's own copy: the castle's wall with a crest cut into it, a golden
frame, the title without its sky, and for the first game its painted pages, as wide as today's screens. Which stone, crest
and frame: SKIN in game.py. Usage: skin.py GAME OUT; writes OUT/*.png (numpy, pillow)."""
import pathlib
import sys

import numpy as np
from PIL import Image, ImageFilter

sys.path.append(str(pathlib.Path(__file__).resolve().parent.parent))
import game as this
from uc import Package, Reader, properties

game, out = map(pathlib.Path, sys.argv[1:3])
LOOK = this.SKIN
out.mkdir(parents=True, exist_ok=True)


def pictures(file):
    file = next(f for f in game.glob('*/*') if f.name.lower() == file.lower())
    p, found = Package(file), {}
    places = {p.obj(i + 1, True): i for i in range(len(p.exports))}
    for name, i in places.items():
        e = p.exports[i]
        if p.kind(e) != 'Texture' or not e[5]:
            continue

        def read(e=e):
            r = Reader(p.d, e[6])
            q = dict(properties(p, r))
            r.idx(), r.raw('I')
            size = r.idx()
            px = np.frombuffer(p.d, np.uint8, size, r.at).reshape(int(q['VSize']), int(q['USize']))
            r = Reader(p.d, p.exports[places[q['Palette']]][6])
            properties(p, r)
            pal = np.frombuffer(p.d, np.uint8, r.idx() * 4, r.at).reshape(-1, 4)[:, :3]
            return pal[px].astype(float), px != 0  # color 0 is a hole
        found[name.lower().split('.')[-1]] = read
    return found


def page(t, name):  # six pieces of 256
    rgb, solid = np.zeros((512, 768, 3)), np.zeros((512, 768), bool)
    for i in range(6):
        c, s = t[f'{name}{i + 1}'.lower()]()
        y, x = i // 3 * 256, i % 3 * 256
        rgb[y:y + len(c), x:x + len(c[0])], solid[y:y + len(c), x:x + len(c[0])] = c, s
    return rgb[:480, :640], solid[:480, :640]


def blur(a, k):
    if a.ndim == 3:
        return np.dstack([blur(a[..., i], k) for i in range(3)])
    n = int(k * 3) | 1
    w = np.exp(-(np.arange(-n, n + 1) / k) ** 2 / 2)
    w /= w.sum()
    for ax in (0, 1):
        a = np.apply_along_axis(lambda v: np.convolve(np.pad(v, n, 'edge'), w, 'valid'), ax, a)
    return a


def bigger(a, w, h):  # numbers from 0 to 255, or 0 to 1
    a = a if a.ndim == 3 else a[..., None]
    return np.dstack([np.asarray(Image.fromarray(a[..., i].astype('f4')).resize((w, h), Image.LANCZOS)) for i in range(a.shape[2])]).squeeze()


def save(name, rgb, a):
    Image.fromarray(np.dstack([np.clip(rgb, 0, 255), np.clip(a, 0, 1) * 255]).round().astype('u1'), 'RGBA').save(out / name, compress_level=1)


rng = np.random.default_rng(1)


def first_pages():
    menu = pictures('HPMenu.u')

    # --- its own pages, as wide as the screen: what they show stays in the middle, their edges go out to the sides ---
    yy, xx = np.mgrid[0:480, 0:640]
    W, H, G = 860, 480, 220


    def wide(a):  # what is at the left stays there, what is at the right too; between them the pattern goes on
        o = np.zeros((H, W) + a.shape[2:])
        o[:, :320], o[:, W - 320:] = a[:, :320], a[:, 320:]
        o[:, 320:320 + G] = a[:, 210:210 + G]
        k = (np.arange(24) + .5) / 24
        k = k.reshape((1, 24) + (1,) * (a.ndim - 2))
        o[:, 308:332] = a[:, 308:332] * (1 - k) + a[:, 198:222] * k
        o[:, 528:552] = a[:, 418:442] * (1 - k) + a[:, 308:332] * k
        return o


    y, x = np.mgrid[0:H, 0:W]


    def spread(name, to, keep, feather, dark=1.0):  # KEEP: how much at each side is edge and not what the page shows
        c, _ = page(menu, name)
        low = blur(c, 14)
        around = np.asarray([bigger(low[..., i], W, H) for i in range(3)]).transpose(1, 2, 0)
        m = np.clip(np.minimum(x - (110 + keep), W - 111 - keep - x) / feather, 0, 1)[..., None]
        m = m * m * (3 - 2 * m)
        middle = np.zeros((H, W, 3))
        middle[:, 110:750] = c
        rows = np.clip(np.minimum(y - 62, 416 - y) / 10, 0, 1)[..., None]  # above and below is the border, which goes on
        o = around + wide(c - low) * (1 - rows * np.clip(np.minimum(x - keep, W - 1 - keep - x) / 10, 0, 1)[..., None])
        o = o * (1 - m * rows) + middle * m * rows
        o = bigger(o * dark, W * 3 // 2, H * 3 // 2)
        o += (blur(rng.normal(size=o.shape[:2]), .7) * 5)[..., None] * np.clip(o.mean(2, keepdims=True) / 90, 0, 1)
        save(to, o, np.ones(o.shape[:2]))


    spread('HPStoryTextureBackground', 'page-story.png', 84, 60)
    spread('FEFolioBackTexture', 'page-folio.png', 40, 16)
    spread('FEFolioHarryTexture', 'page-harry.png', 40, 16)
    # the wooden frame of the Quidditch pages: only its plain beams grow
    c, _ = page(menu, 'FEQuidBackTexture')
    at = np.interp(np.arange(W * 3 // 2) / 1.5, [0, 118, 272, 588, 742, 860], [0, 118, 162, 478, 522, 640])
    c = bigger(c, 960, 720)
    save('page-quidditch.png', c[:, np.clip((at * 1.5).round().astype(int), 0, 959)], np.ones((720, W * 3 // 2)))


def first_title():
    # --- the title: golden letters from the logo it has on black, and the second line from its British title ---
    logo = pictures('HP_Logo.utx')
    big = np.zeros((512, 512, 3))
    for n, (oy, ox) in (('hplogo01', (0, 0)), ('hplogo02', (0, 256))):
        c, _ = logo[n]()
        big[oy:oy + 256, ox:ox + 256] = c
    top = big[96:256]
    top[:, 252:256] = top[:, 248:252]  # a seam between the pieces
    art = pictures('MenuArt.utx')
    line = np.concatenate([art['logo1']()[0], art['logo2']()[0]], 1)[:112]
    gold = np.clip((np.minimum(line[..., 0], line[..., 1] * 1.35) - line[..., 2] * 1.02 - 8) / 30, 0, 1)
    keep = np.zeros_like(gold, bool)  # above it hang the feet of the great letters
    keep[11:, 140:246], keep[24:, 240:300], keep[36:, 122:] = True, True, True
    gold = gold * keep
    line = np.where((line[..., 2] > line[..., 0] * .55)[..., None], line.mean(2, keepdims=True) * [1, .72, .34], line)  # no violet sky in their shadows


    def letters(c, a):  # three times as fine, and firm at the edges
        h, w = a.shape
        a = bigger(a, w * 3, h * 3)
        return bigger(c, w * 3, h * 3), np.clip((blur(a, 1.2) - .5) * 3 + .5, 0, 1)


    c1, a1 = letters(top, np.clip((top.max(2) - 34) / 50, 0, 1))
    c2, a2 = letters(line, np.clip(blur(gold, .8) * 1.6 - .2, 0, 1))
    sheet, alpha = np.zeros((c1.shape[0] + 260, 1536, 3)), np.zeros((c1.shape[0] + 260, 1536))
    sheet[:c1.shape[0]], alpha[:a1.shape[0]] = c1, a1
    at = a1.shape[0] - 96
    part = slice(at, at + a2.shape[0])
    new = a2[..., None]
    sheet[part] = sheet[part] * (1 - new) + c2 * new
    alpha[part] = np.maximum(alpha[part], a2)
    dark = np.clip(blur(alpha, 9) * 1.5, 0, 1) * .8  # their shadow on whatever is behind
    save('title.png', sheet * alpha[..., None] / np.maximum(np.maximum(alpha, dark), 1e-3)[..., None], np.maximum(alpha, dark))


# --- the title of the second game lies on black already ---
def second_title():
    art = pictures('HP_Titles.utx')
    c = np.concatenate([art['coslogo1']()[0], art['coslogo2']()[0]], 1)
    a = np.clip((c.max(2) - 26) / 50, 0, 1)
    h, w = a.shape
    a = bigger(a, w * 3, h * 3)
    a = np.clip((blur(a, 1.2) - .5) * 3 + .5, 0, 1)
    c = bigger(c, w * 3, h * 3)
    dark = np.clip(blur(a, 9) * 1.5, 0, 1) * .8
    save('title.png', c * (a / np.maximum(np.maximum(a, dark), 1e-3))[..., None], np.maximum(a, dark))


first_pages() if LOOK['pages'] else None
first_title() if LOOK['pages'] else second_title()


# --- the wall our pages hang on: Hogwarts' own stone by night, with its crest cut into it ---
def find(name):  # wherever it is
    for f in sorted(game.glob('Textures/*')):
        try:
            t = pictures(f.name)
        except Exception:
            continue
        if name.lower() in t:
            return t[name.lower()]()
    raise SystemExit(f'no picture {name}')


W2, H2 = 1720, 960
stone, _ = find(LOOK['stone'])
stone = bigger(stone, 640, 640)
stone *= 170 / stone.mean()
wall = np.tile(stone, (2, 3, 1))[:H2, :W2]
high = wall.mean(2)
crest, _ = find(LOOK['crest'])
red = (crest[..., 0] > 200) & (crest[..., 1] < 40) & (crest[..., 2] < 40)
form = np.where(red, 0, crest @ [.4, .45, .15])
if LOOK['cut']:  # only the middle of it; what is outside goes over into the wall
    n = LOOK['cut']
    form = form[n:-n, n:-n]
form = bigger(form, 900, 900)
if LOOK['cut']:
    yy, xx = np.mgrid[0:900, 0:900] / 450 - 1
    solid = np.clip((1.02 - np.maximum(np.abs(yy), np.abs(xx))) * 5, 0, 1) * np.clip((1.3 - np.hypot(xx, yy)) * 4, 0, 1)
else:
    solid = np.clip(blur(bigger((~red).astype(float), 900, 900), 3), 0, 1)
soft = blur(form, 2.2 if not LOOK["cut"] else 8)
gy, gx = np.gradient(soft)
cut = np.clip((-gx * .8 - gy) * (9 if not LOOK["cut"] else 30), -95, 120)  # light from above at the left
cut += (soft - soft.mean()) * (.0 if not LOOK['cut'] else .55)
relief, there = np.zeros((H2, W2)), np.zeros((H2, W2))
oy, ox = 40, W2 - 960
relief[oy:oy + 900, ox:ox + 900], there[oy:oy + 900, ox:ox + 900] = cut * solid, solid
warm = np.array(LOOK['light'])
night = (blur(wall, 1) * .5 + wall * .5) / 255
night = night.mean(2, keepdims=True) * warm * .75 + night * .25
yy, xx = np.mgrid[0:H2, 0:W2]
fall = .30 + .34 * np.exp(-(((xx - W2 * .5) / 1100) ** 2 + ((yy - 120) / 620) ** 2))
if LOOK['cut']:  # it is cut from one great block
    whole = blur(night, 26)
    night = whole + (night - whole) * (.62 - .47 * there[..., None])
o = night * fall[..., None] * (1 - .22 * there[..., None]) * 255 + relief[..., None] * warm * (.30 if not LOOK['cut'] else .52)
o += rng.normal(size=(H2, W2, 1)) * 1.6
save('wall.png', o * LOOK['night'], np.ones((H2, W2)))

# --- a golden frame, as the portraits in its corridors have ---
c, _ = find(LOOK['frame'])
c = c[LOOK['rim']:len(c) - LOOK['rim'], LOOK['rim']:len(c) - LOOK['rim']]
h, w = c.shape[:2]
yy, xx = np.mgrid[0:h, 0:w]
edge = np.minimum(np.minimum(yy, h - 1 - yy), np.minimum(xx, w - 1 - xx))
c = bigger(c, w * 3, h * 3)
soft = blur(c, 2.4)
c = np.clip(c + (c - soft) * 1.1, 0, 255)
lum = c.mean(2, keepdims=True) / 255
c = np.clip(np.array([255, 204, 108]) * lum ** .9 * 1.55 * .75 + c * .5, 0, 255) * LOOK['gild']
save('frame.png', c, np.clip((LOOK['wood'] * w * 3 - bigger(edge.astype(float), w * 3, h * 3) * 3) / 3 + .5, 0, 1))
