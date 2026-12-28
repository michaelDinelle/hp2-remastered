"""Packs a character of ours for the game: doll.py MODEL_DIR GAME OUT.u NAME
Before that, doll.py --painting GAME DIR takes the painting of Draco's head out of the player's copy, as DIR/2.rgba, for
art/malfoid.blood (a Bloodshot program) to paint her hair with.
MODEL_DIR is what that program writes: malfoid.txt (points tied to bones, triangles) and three paintings. Bones and movements are not ours: the
skeleton is read from the player's own HPModels.u, and the movements stay there."""

import pathlib, struct, sys

import numpy as np
from PIL import Image

sys.argv, args = [sys.argv[0], '.', '.'], sys.argv[1:]
exec(pathlib.Path(__file__).with_name('uc.py').read_text().replace('\nmain()\n', '\n'))
if args[0] == '--painting':
    P = Package(pathlib.Path(args[1]) / 'System/HPModels.u')
    at = {e[3].lower(): e[6] for e in P.exports}
    r = Reader(P.d, at['skdracotex2'])
    colours = dict(properties(P, r))['Palette'].split('.')[-1].lower()
    r.idx(), r.raw('I')
    px = np.frombuffer(P.d, np.uint8, r.idx(), r.at)
    r = Reader(P.d, at[colours])
    properties(P, r)
    pal = np.frombuffer(P.d, np.uint8, r.idx() * 4, r.at).reshape(-1, 4)[px].copy()
    pal[:, 3] = 255
    pathlib.Path(args[2]).mkdir(parents=True, exist_ok=True)
    (pathlib.Path(args[2]) / '2.rgba').write_bytes(pal.tobytes())
    sys.exit()
folder, game, out, title = pathlib.Path(args[0]), pathlib.Path(args[1]), pathlib.Path(args[2]), args[3]
LIKE = 'skhermioneMesh'  # whose bones she has: those of every girl in the school


def idx(n):
    b, n = (128 if n < 0 else 0), abs(n)
    o = [b | n & 63 | (64 if n > 63 else 0)]
    n >>= 6
    while o[-1] & (64 if len(o) == 1 else 128):
        o.append(n & 127 | (128 if n > 127 else 0))
        n >>= 7
    return bytes(o)


def array(a, size):
    b = a.tobytes()
    return idx(len(b) // size) + b


# --- the skeleton of the original ---
P = Package(game / 'System/HPModels.u')
r = Reader(P.d, next(e[6] for e in P.exports if e[3].lower() == LIKE.lower()))


def skip(size, lazy=False):
    if lazy:
        r.raw('I')
    n = r.idx()
    r.at += n * size
    return n


properties(P, r)
r.at += 41
[skip(4, True), skip(20, True), skip(0), skip(8, True)]
r.at += 41
skip(4, True)
[r.idx() for _ in range(r.idx())]
boxes = skip(25)
skip(16)
r.at += 16 + 36 + 8
[skip(k) for k in (4, 2, 2, 8, 2, 4, 8, 8)]
scale = r.raw('iifffiff')
[skip(2), r.raw('i'), skip(12), skip(12)]
bones = [(P.names[r.idx()], r.raw('I'), r.raw('4f'), r.raw('3f'), r.raw('4f'), *r.raw('ii')) for _ in range(r.idx())]
[skip(8), skip(4), skip(12)]
depth, moves, hand, grip = r.raw('i'), P.obj(r.idx()), r.raw('i'), r.raw('12f')


def turn(q):
    x, y, z, w = q
    return np.array(
        [
            [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)],
            [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)],
            [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)],
        ]
    )


pose = []
for i, (_, _, q, p, _, _, up) in enumerate(bones):
    pose.append((turn(q).T, np.array(p)) if not i else (pose[up][0] @ turn(q), pose[up][0] @ np.array(p) + pose[up][1]))
bone = {n.lower(): i for i, (n, *_) in enumerate(bones)}

# --- our model ---
points, ties, faces, wedges, seen = [], [], [], [], {}
for line in (folder / 'malfoid.txt').read_text().splitlines():
    kind, rest = line.split(' ', 1)
    if kind == 'p':
        x, y, z, tie = rest.split(' ', 3)
        points.append((float(x), float(y), float(z)))
        ties.append([((n if n.lower() in bone else 'bip01 ' + n).lower(), float(w or 1)) for n, _, w in (t.partition(':') for t in tie.split('|'))])
    else:
        a = rest.split()
        corner = []
        for k in range(3):
            c = (int(a[1 + k]), *(min(255, max(0, round(float(a[4 + 2 * k + j])))) for j in (0, 1)))
            corner.append(seen.setdefault(c, len(seen)))
        faces.append((corner[0], corner[2], corner[1], int(a[0])))  # the engine sees them clockwise
wedges = np.array([(v, u, w) for v, u, w in seen], dtype=[('v', '<u2'), ('u', 'u1'), ('w', 'u1')])
points = np.array(points)
heads, pairs, local = [], [], []
for i, (rot, at) in enumerate(pose):
    mine = [(k, w / sum(x for _, x in t)) for k, t in enumerate(ties) for n, w in t if bone[n] == i]
    heads.append((len(pairs) if mine else 0, len(mine), 0, 0))
    for k, w in mine:
        pairs.append((k, int(w * 65535)))
        local.append(rot.T @ (points[k] - at))
assert sum(len(t) for t in ties) == len(pairs)

# --- the package ---
names, imports, exports = ['None'], [], []


def name(s):
    if s not in names:
        names.append(s)
    return names.index(s)


def bring(package, cls, outer, what):
    row = (name(package), name(cls), outer, name(what))
    if row not in imports:
        imports.append(row)
    return -imports.index(row) - 1


engine, core = bring('Core', 'Package', 0, 'Engine'), bring('Core', 'Package', 0, 'Core')
cls = {n: bring('Core', 'Class', engine, n) for n in ('Texture', 'Palette', 'SkeletalMesh', 'Animation')}
theirs = bring('Core', 'Package', 0, 'HPModels')
moves = bring('Engine', 'Animation', theirs, moves)


def prop(what, kind, data, struct_name=None):
    size = {1: 0, 2: 1, 4: 2, 12: 3, 16: 4}.get(len(data), 5)
    return idx(name(what)) + bytes([kind | size << 4]) + (idx(name(struct_name)) if struct_name else b'') + (bytes([len(data)]) if size == 5 else b'') + data


def export(kind, what, make):
    exports.append((cls[kind], name(what), make))  # make(place in the file): a picture knows where it ends
    return len(exports)


skins = []
for i in range(3):
    im = Image.frombytes('RGBA', (256, 256), (folder / f'{i}.rgba').read_bytes()).convert('RGB')
    small = im.quantize(256, method=Image.MEDIANCUT, kmeans=4, dither=Image.NONE)
    colours = np.array(small.getpalette()[:768] + [0] * 768, np.uint8)[:768].reshape(256, 3)
    pal = np.concatenate([colours, np.zeros((256, 1), np.uint8)], 1)
    p = export('Palette', f'{title}Colours{i}', lambda at, pal=pal: idx(0) + array(pal, 4))

    def picture(at, im=im, pal=colours, p=p):
        o = prop('Palette', 5, idx(p))
        for what, v in (('UBits', 8), ('VBits', 8)):
            o += prop(what, 1, bytes([v]))
        for what in ('USize', 'VSize', 'UClamp', 'VClamp'):
            o += prop(what, 2, struct.pack('<i', 256))
        full = np.array(im)
        o += prop('MipZero', 10, bytes(full.reshape(-1, 3).mean(0).astype(np.uint8)) + b'\0', 'Color') + prop('MaxColor', 10, bytes(full.reshape(-1, 3).max(0)) + b'\xff', 'Color')
        o += idx(0) + idx(9)
        for k in range(9):
            n = 256 >> k
            a = np.array(im.resize((n, n), Image.BOX)).astype(int).reshape(-1, 1, 3)
            px = np.concatenate([((b - pal.astype(int)[None]) ** 2).sum(-1).argmin(1) for b in np.array_split(a, max(1, len(a) // 8192))]).astype(np.uint8)
            head = idx(len(px))
            o += struct.pack('<I', at + len(o) + 4 + len(head) + len(px)) + head + px.tobytes() + struct.pack('<IIBB', n, n, 8 - k, 8 - k)
        return o

    skins.append(export('Texture', f'{title}Tex{i}', picture))


def model(at):
    lo, hi = points.min(0), points.max(0)
    box, ball = struct.pack('<6fB', *lo, *hi, 1), struct.pack('<4f', *((lo + hi) / 2), np.linalg.norm(hi - lo) / 2 * 1.5)
    o = idx(0) + box + ball

    def lazy(o):  # an empty array that is read later: the place where it ends, and nothing
        return o + struct.pack('<I', at + len(o) + 5) + idx(0)

    o = lazy(lazy(o)) + idx(0)
    o = lazy(o) + box + ball
    o = lazy(o) + idx(4) + b''.join(idx(s) for s in skins) + idx(0)
    o += idx(boxes) + box * boxes + idx(0) + struct.pack('<iiIi', len(points), 0, 0xFFFFFFFF, 0) + struct.pack('<9f', 1, 1, 1, 0, 0, 0, 0, 0, 0) + struct.pack('<ii', 0, 0) + idx(0)
    down = np.maximum(np.arange(len(points)) - 1, 0).astype('<u2')
    o += array(down, 2) + array(np.zeros(len(faces), '<u2'), 2) + array(np.array(faces, '<u2'), 8) + array(np.arange(len(wedges), dtype='<u2'), 2) + array(wedges, 4)
    o += idx(3) + b''.join(struct.pack('<Ii', 0x100, i) for i in range(3)) + idx(0)  # cloth and hair have two sides
    o += struct.pack('<iifffiff', len(points), 0, scale[2], 0, 0, len(points), 0, 0) + idx(0) + struct.pack('<i', 0)  # never simplified
    o += idx(0) + array(points.astype('<f4'), 12) + idx(len(bones))
    for n, f, q, p, s, kids, up in bones:
        o += idx(name(n)) + struct.pack('<I4f3f4fii', f, *q, *p, *s, kids, up)
    o += array(np.array(heads, '<u2'), 8) + array(np.array(pairs, '<u2'), 4) + array(np.array(local, '<f4'), 12)
    return o + struct.pack('<i', depth) + idx(moves) + struct.pack('<i12f', hand, *grip)


export('SkeletalMesh', f'{title}Mesh', model)
for n, *_ in bones:
    name(n)
for n in ('Palette', 'UBits', 'VBits', 'USize', 'VSize', 'UClamp', 'VClamp', 'MipZero', 'MaxColor', 'Color'):
    name(n)

HEAD = 36 + 16 + 4 + 8
table = b''.join(idx(len(n) + 1) + n.encode() + b'\0' + struct.pack('<I', 0x70010) for n in names)
body, places = b'', []
for _, _, make in exports:
    at = HEAD + len(table) + len(body)
    body += (b := make(at))
    places.append((len(b), at))
came = b''.join(idx(a) + idx(b) + struct.pack('<i', c) + idx(d) for a, b, c, d in imports)
gone = b''.join(idx(c) + idx(0) + struct.pack('<i', 0) + idx(n) + struct.pack('<I', 0xF0004) + idx(size) + idx(at) for (c, n, _), (size, at) in zip(exports, places))
at = HEAD + len(table) + len(body)
head = struct.pack('<IHHIIIIIII', 0x9E2A83C1, 79, 0, 1, len(names), HEAD, len(exports), at + len(came), len(imports), at)
out.write_bytes(head + (title.encode() * 16)[:16] + struct.pack('<III', 1, len(exports), len(names)) + table + body + came + gone)
print(f'{out.name}: {len(points)} points, {len(faces)} triangles, {len(wedges)} corners, {len(bones)} bones, {out.stat().st_size // 1024} KB')
