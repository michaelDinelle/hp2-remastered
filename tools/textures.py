"""Contact sheet of the pictures in a texture package. Usage: textures.py FILE.utx OUT.png [name part]"""
import pathlib, sys
sys.argv, args = [sys.argv[0], '.', '.'], sys.argv[1:]
src = pathlib.Path(__file__).with_name('uc.py').read_text().replace('\nmain()\n', '\n')
exec(src)
from PIL import Image, ImageDraw
import numpy as np

p = Package(pathlib.Path(args[0]))
pals = {}


def palette(i):
    if i not in pals:
        e = p.exports[i - 1]
        r = Reader(p.d, e[6])
        properties(p, r)
        n = r.idx()
        pals[i] = np.frombuffer(p.d, np.uint8, n * 4, r.at).reshape(-1, 4)
    return pals[i]


found = []
for i, e in enumerate(p.exports):
    if p.kind(e) != 'Texture' or not e[5]:
        continue
    name = p.obj(i + 1, True)
    if len(args) > 2 and args[2].lower() not in name.lower():
        continue
    try:
        r = Reader(p.d, e[6])
        q = dict(properties(p, r))
        n = r.idx()
        r.raw('I')
        size = r.idx()
        px = np.frombuffer(p.d, np.uint8, size, r.at)
        r.at += size
        w, h = r.raw('II')
        pal = [j + 1 for j, x in enumerate(p.exports) if q.get('Palette') and p.obj(j + 1, True) == q['Palette']]
        rgb = palette(pal[0])[px.reshape(h, w)] if pal and size == w * h else np.zeros((h, w, 4), np.uint8) + 90
        found.append((name, Image.fromarray(rgb[..., :3].copy()), (w, h)))
    except Exception as err:
        found.append((name + ' ' + str(err)[:20], Image.new('RGB', (64, 64), 'red'), (0, 0)))
cell, cols = 150, 12
sheet = Image.new('RGB', (cols * cell, (len(found) // cols + 1) * (cell + 26)), (40, 40, 48))
d = ImageDraw.Draw(sheet)
for k, (n, im, s) in enumerate(found):
    x, y = k % cols * cell, k // cols * (cell + 26)
    im.thumbnail((cell - 6, cell - 6))
    sheet.paste(im, (x + 3, y + 3))
    d.text((x + 3, y + cell), n[-24:], fill='white')
    d.text((x + 3, y + cell + 11), f'{s[0]}x{s[1]}', fill='#8f8')
sheet.save(args[1])
print(args[0].split('/')[-1], len(found), 'pictures', sheet.size)
