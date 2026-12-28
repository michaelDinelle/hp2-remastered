"""Packs a character of ours for the game: doll.py art/malfoid GAME OUT.u
art/malfoid is what art/malfoid.blood (a Bloodshot program) made: malfoid.txt, points tied to bones and triangles, and her
paintings. She stands as the girls of the game do; here she is put on the bones of the one she plays, so that all his moves,
his height and his scenes are hers. Bones, moves, his Quidditch kit and the strands of his hair, under our strokes in hers,
are read from the player's own HPModels.u.
doll.py --keep BAKED art/malfoid keeps what the Bloodshot program wrote; doll.py --joints art/malfoid GAME, with the second game,
writes joints.txt: every point as its joints see it, for the first game, whose people have other bones and stand otherwise."""

import pathlib, struct, sys

import numpy as np
from PIL import Image

from uc import Package, Reader, properties

args = sys.argv[1:]
if args[0] == '--keep':
    baked, kept = map(pathlib.Path, args[1:])
    kept.mkdir(parents=True, exist_ok=True)
    (kept / 'malfoid.txt').write_bytes((baked / 'malfoid.txt').read_bytes())
    look = lambda n: np.frombuffer((baked / f'{n}.rgba').read_bytes(), np.uint8).reshape(256, 256, 4)[..., :3]
    for a, b in (('0', 'body'), ('1', 'robe'), ('face', 'face')):
        Image.fromarray(look(a)).save(kept / f'{b}.png', optimize=True)
    black, white = look('black').astype(float), look('white').astype(float)
    solid = 1 - (white - black).mean(-1, keepdims=True).clip(0, 255) / 255
    Image.fromarray(np.concatenate([black / np.maximum(solid, 1 / 255), solid * 255], -1).round().clip(0, 255).astype(np.uint8)).save(
        kept / 'strokes.png', optimize=True
    )
    sys.exit()
JOINTS = args[0] == '--joints'
if JOINTS:
    args = [*args[1:], '-']
P = Package(pathlib.Path(args[1]) / 'System/HPModels.u')
FROM = {e[3].lower(): e[6] for e in P.exports}
FIRST = 'skdracomesh' not in FROM  # the first game: he is in another file, with bones of his own name
if FIRST:
    P = Package(pathlib.Path(args[1]) / 'System/HarryPotter.u')
    FROM = {e[3].lower(): e[6] for e in P.exports}
folder, out = pathlib.Path(args[0]), pathlib.Path(args[2])


# --- a model of the game ---
class Model:
    def __init__(self, name):
        r = self.r = Reader(P.d, FROM[name.lower()])
        properties(P, r)
        r.at += 41
        [self.array(4, True), self.array(20, True), self.array(0), self.array(8, True)]
        r.at += 41
        self.array(4, True)
        self.skins = [P.obj(r.idx(), True) for _ in range(r.idx())]
        self.boxes = len(self.array(25)) // 25
        self.array(16)
        r.at += 16 + 36 + 8
        [self.array(k) for k in (4, 2, 2)]
        self.faces = np.frombuffer(self.array(8), '<u2').reshape(-1, 4)
        self.array(2)
        self.wedges = np.frombuffer(self.array(4), [('v', '<u2'), ('u', 'u1'), ('w', 'u1')])
        self.flags = np.frombuffer(self.array(8), '<u4').reshape(-1, 2)
        self.array(8)
        self.scale = r.raw('iifffiff')[2]
        [self.array(2), r.raw('i'), self.array(12)]
        self.points = np.frombuffer(self.array(12), '<f4').reshape(-1, 3)
        self.bones = [(P.names[r.idx()], r.raw('I'), r.raw('4f'), r.raw('3f'), r.raw('4f'), *r.raw('ii')) for _ in range(r.idx())]
        heads, pairs = np.frombuffer(self.array(8), '<u2').reshape(-1, 4), np.frombuffer(self.array(4), '<u2').reshape(-1, 2)
        self.array(12)
        self.depth, self.moves, self.hand, self.grip = r.raw('i'), P.obj(r.idx()), r.raw('i'), r.raw('12f')
        self.ties = [[] for _ in self.points]
        for (n, *_), (at, count, _, _) in zip(self.bones, heads):
            for k, w in pairs[at : at + count]:
                self.ties[k].append((n.lower(), w / 65535))
        self.pose = {}
        for i, (n, _, q, p, _, _, up) in enumerate(self.bones):
            x, y, z, w = q
            m = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)], [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)], [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)]])  # fmt: skip
            a, b = self.pose[self.bones[up][0].lower()] if i else (None, None)
            self.pose[n.lower()] = (a @ m, a @ np.array(p) + b) if i else (m.T, np.array(p))

    def array(self, size, lazy=False):
        if lazy:
            self.r.raw('I')
        n = self.r.idx()
        self.r.at += n * size
        return P.d[self.r.at - n * size : self.r.at]


if FIRST:
    GIRL, FACE = None, []
else:
    GIRL = Model('skhermioneMesh')  # she was made on the bones all girls have
    FACE = [b[0].lower() for b in GIRL.bones[6:40]]  # from the head to the last brow
HAIR = {
    'bone01': 1,
    'bone02': 1,
    'bone03': 0.5,
    'bone04': 0,
    'bone05': 0,
    'bip01 ponytail1': 1,
    'bip01 ponytail2': 1,
    'bip01 ponytail11': 0.5,
    'bip01 ponytail21': 0.5,
}  # how much of it hangs on the head; the rest on the back

points, ties, faces = [], [], []
for line in (folder / 'malfoid.txt').read_text().splitlines():
    kind, rest = line.split(' ', 1)
    if kind == 'p':
        x, y, z, tie = rest.split(' ', 3)
        points.append((float(x), float(y), float(z)))
        t = [
            (n.lower() if FIRST or n.lower() in GIRL.pose else 'bip01 ' + n.lower(), float(w or 1))
            for n, _, w in (t.partition(':') for t in tie.split('|'))
        ]
        ties.append([(n, w / sum(x for _, x in t)) for n, w in t])
    else:
        a = rest.split()
        c = [(int(a[1 + k]), *(min(255, max(0, round(float(a[4 + 2 * k + j])))) for j in (0, 1))) for k in range(3)]
        faces.append((int(a[0]), c[0], c[2], c[1]))  # the engine sees them clockwise


# How her face shows a mood: how far these points of it move. y is outwards on both sides; a name with L or R is on her left or right only.
SPOTS = {
    'frown': (5.9, 0, 72.3), 'inner': (5.85, 0.95, 72.5), 'arch': (5.3, 2.7, 72.6), 'outer': (4.4, 3.8, 71.9),  # brows
    'lid': (5.15, 2.2, 71.6), 'under': (4.85, 2.2, 70.4), 'tail': (4.4, 3.35, 71.2), 'cheek': (5.0, 3.3, 69.2), 'wing': (5.55, 0.65, 69.05),
    'lip': (5.8, 0, 68.05), 'peak': (5.45, 0.7, 68.1), 'corner': (5.2, 1.0, 67.62), 'low': (5.6, 0, 66.68), 'side': (5.25, 0.75, 66.73), 'gum': (5.5, 0, 67.28),
}  # fmt: skip
MOODS = {
    'mad': {'frown': (0.07, 0, -0.32), 'inner': (0.1, -0.06, -0.6), 'arch': (0, 0, -0.2), 'outer': (0, 0, 0.18), 'lid': (0, 0, -0.15), 'under': (0, 0, 0.1), 'corner': (0, 0.05, -0.16)},
    'shocked': {'frown': (-0.1, 0, 0.5), 'inner': (-0.1, 0.1, 0.8), 'arch': (-0.1, 0, 0.62), 'outer': (0, 0, 0.22), 'lid': (0, 0, 0.38), 'under': (0, 0, -0.12), 'corner': (0.05, -0.1, -0.1), 'low': (0, 0, -0.25), 'side': (0, 0, -0.2), 'gum': (0, 0, -0.2)},
    'smug': {'inner': (0, 0, 0.08), 'archL': (0, 0, 0.32), 'outerL': (0, 0, 0.18), 'archR': (0, 0, 0.06), 'lid': (0, 0, -0.13), 'under': (0, 0, 0.1), 'cheek': (0.08, 0, 0.14), 'cornerL': (0, 0.24, 0.22), 'cornerR': (0, 0.2, 0.17), 'low': (0, 0, 0.1), 'side': (0, 0.05, 0.13), 'gum': (0, 0, 0.12)},
    'disgusted': {'frown': (0.05, 0, -0.18), 'inner': (0.05, 0, -0.3), 'archL': (0, 0, 0.12), 'archR': (0, 0, -0.08), 'lid': (0, 0, -0.2), 'under': (0, 0, 0.14), 'cheek': (0.06, 0, 0.12), 'wing': (0.03, 0.05, 0.12), 'peak': (0, 0, 0.1), 'corner': (0, 0.05, -0.15)},
}  # fmt: skip


def moved():
    """For every point of hers that takes part in a mood: how far it goes in each."""
    at, go = np.array(points), {}
    for m, spots in enumerate(MOODS.values()):
        for spot, (dx, dy, dz) in spots.items():
            sides = (1, -1) if spot[-1] not in 'LR' else (1,) if spot[-1] == 'L' else (-1,)
            x, y, z = SPOTS[spot.rstrip('LR')]
            for s in sides:
                far = np.linalg.norm(at - (x, s * y, z), axis=1)
                k = int(far.argmin())
                assert far[k] < 0.5, spot
                go.setdefault(k, np.zeros((len(MOODS), 3)))[m] = dx, s * dy, dz
    return go


def simple(n):
    """A joint as the first game has it: one for the head, one for a finger, and the skirt of a robe."""
    n = n.removeprefix('bip01 ')
    return n[:-1] if 'finger' in n and n[-2:] in ('01', '11', '21') else 'skirt' if n.startswith('cloak') else n


if JOINTS:
    lines, frame = [], {simple(n): GIRL.pose[n] for n in GIRL.pose if simple(n) == n.removeprefix('bip01 ')}
    frame['skirt'] = frame['pelvis']
    for p, tie in zip(points, ties):
        t = {}
        for n, w in tie:
            k = HAIR.get(n, 1)
            for m, x in ({'head': 1} if n in FACE else {'head': k, 'spine2': 1 - k} if n in HAIR else {simple(n): 1}).items():
                if x:
                    t[m] = t.get(m, 0) + w * x
        lines.append('p ' + ' '.join(f'{m.replace(" ", "_")}:{w:.4g}:' + ','.join(f'{v:.3f}' for v in frame[m][0].T @ (np.array(p) - frame[m][1])) for m, w in t.items()))
    for k, g in sorted(moved().items()):
        lines.append(f'g {k} ' + ' '.join(f'{v:.3f}' for v in (g @ frame['head'][0]).ravel()))
    (folder / 'joints.txt').write_text('\n'.join(lines) + '\n')
    sys.exit()


def stand_first(to):
    """The same on the bones of the first game."""
    bone = {n.split(' ', 1)[-1]: n for n in to.pose}
    bone |= {m: bone[o] for m, o in (('spine2', 'spine1'), ('l finger2', 'l finger1'), ('r finger2', 'r finger1')) if m not in bone}
    cloth = [(np.array(p), t) for p, t in zip(to.points, to.ties) if t and any(n.startswith('bone_') for n, _ in t)]
    spots = np.array([p for p, _ in cloth])
    where, held = [], []
    for line in (folder / 'joints.txt').read_text().splitlines():
        kind, rest = line.split(' ', 1)
        if kind != 'p':
            continue
        q, t, skirt = np.zeros(3), {}, 0
        for part in rest.split():
            n, w, at = part.split(':')
            n, w, at = n.replace('_', ' '), float(w), np.array([float(v) for v in at.split(',')])
            rot, place = to.pose[bone['pelvis' if n == 'skirt' else n]]
            q += w * (rot @ at + place)
            if n == 'skirt':
                skirt += w
            else:
                t[bone[n]] = t.get(bone[n], 0) + w
        if skirt:  # what moves his robe there moves hers
            far = np.linalg.norm(spots - q, axis=1)
            near = far.argsort()[:3]
            share = 1 / (far[near] + 0.5) ** 2
            for k, s in zip(near, share / share.sum()):
                whole = sum(w for _, w in cloth[k][1])
                for n, w in cloth[k][1]:
                    t[n] = t.get(n, 0) + skirt * s * w / whole
        where.append(q), held.append([(n, w) for n, w in t.items() if w > 0.004])
    return where, held


def stand(to):
    """Her points and ties on the bones of another."""
    head = np.mean([to.pose[n][1] - GIRL.pose[n][1] for n in FACE if n.endswith('_end') and n in to.pose], 0)
    back = to.pose['bip01 spine2'][1] - GIRL.pose['bip01 spine2'][1]
    hip, his = GIRL.pose['bip01 pelvis'][1], to.pose['bip01 pelvis'][1]
    where, held = [], []
    for p, tie in zip(points, ties):
        p, q, t = np.array(p), np.zeros(3), {}
        for n, w in tie:
            if n in FACE or n in HAIR:
                k = HAIR.get(n, 1)
                q += w * (p + k * head + (1 - k) * back)
                new = {n: 1} if n in FACE else {'bip01 head': k, 'bip01 spine2': 1 - k}
            elif n.startswith('cloak'):
                q += w * np.array([p[0] + his[0] - hip[0], p[1], p[2] * his[2] / hip[2]])
                new = {f'~{n[:7]} {n[7:]}': 1}
            else:
                (a, b), (c, d) = GIRL.pose[n], to.pose[n]
                q += w * (c @ (a.T @ (p - b)) + d)
                new = {n: 1}
            for m, x in new.items():
                if x:
                    t[m] = t.get(m, 0) + w * x
        where.append(q), held.append(list(t.items()))
    return where, held


# --- the package ---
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


engine = bring('Core', 'Package', 0, 'Engine')
cls = {n: bring('Core', 'Class', engine, n) for n in ('Texture', 'Palette', 'SkeletalMesh', 'Animation')}
theirs = bring('Core', 'Package', 0, 'HarryPotter' if FIRST else 'HPModels')
skins = bring('Core', 'Package', theirs, 'Skins')


def prop(what, kind, data, struct_name=None):
    size = {1: 0, 2: 1, 4: 2, 12: 3, 16: 4}.get(len(data), 5)
    return (
        idx(name(what))
        + bytes([kind | size << 4])
        + (idx(name(struct_name)) if struct_name else b'')
        + (bytes([len(data)]) if size == 5 else b'')
        + data
    )


def export(kind, what, make):
    exports.append((cls[kind], name(what), make))  # make(place in the file): a picture knows where it ends
    return len(exports)


def his_painting():
    """The painting of Draco's head."""
    r = Reader(P.d, FROM['skdracotex0' if FIRST else 'skdracotex2'])
    colours = dict(properties(P, r))['Palette'].split('.')[-1].lower()
    r.idx(), r.raw('I')
    px = np.frombuffer(P.d, np.uint8, r.idx(), r.at)
    r = Reader(P.d, FROM[colours])
    properties(P, r)
    return np.frombuffer(P.d, np.uint8, r.idx() * 4, r.at).reshape(-1, 4)[px].reshape(256, 256, 4)[..., :3].astype(float)


def her_head():
    """Her face, his hair laid over her brow and hung down her back, and our strokes on top."""
    his, K = np.pad(his_painting(), ((2, 2), (2, 2), (0, 0)), 'edge'), 4
    y, x = (np.mgrid[: 256 * K, : 256 * K] + 0.5) / K

    def at(u, w):  # between four points
        u, w = u.clip(0.5, 255.5) + 1.5, w.clip(0.5, 255.5) + 1.5
        i, j = u.astype(int), w.astype(int)
        a, b = (u - i)[..., None], (w - j)[..., None]
        return (his[j, i] * (1 - a) + his[j, i + 1] * a) * (1 - b) + (his[j + 1, i] * (1 - a) + his[j + 1, i + 1] * a) * b

    def step(a, b, v):
        t = ((v - a) / (b - a)).clip(0, 1)
        return t * t * (3 - 2 * t)

    def swing(v):
        return 1 - abs(v % 2 - 1)

    a = swing((x + 2.6 * step(80, 150, y) * np.sin((y - 84) * 0.105) - 169) / 44) * 44 - 22  # across the falling hair, and along it
    b = swing(y / 118) * 50 - 25
    fall = x >= 169
    if FIRST:  # his strands are at the left of his painting, as far as his ear; over her brow they are swept aside
        c, e = swing((x * 0.5 + y * 0.9) / 44) * 44 - 22, swing((x * 0.9 - y * 0.5) / 118) * 50 - 25
        front = np.where(fall[..., None], at(20 + a * 0.68, 57 + b * 1.6), at(20 + c * 0.68, 57 + e * 1.6))
        hair = np.maximum(fall, 1 - step(95, 106, y))
        return painted(front, hair, K)
    front = at(178 + (x - 84) / 1.5, (12 + (y - 58) / 0.92).clip(12, 118))  # what is hair in it, and not skin, the blue tells
    hair = np.maximum((1 - step(0.5, 0.62, front[..., 2] / front[..., 0].clip(1))) * (1 - step(126, 138, y)), 1 - step(96, 108, y))
    hair *= (y > 36) & (y < 142) & (x < 169)
    front[fall], hair[fall] = at(42 + a * 0.62 - b * 0.78, 74 + a * 0.78 + b * 0.62)[fall], 1

    return painted(front, hair, K)


def painted(front, hair, K):
    def small(v):
        return v.reshape(256, K, 256, K, -1).mean((1, 3))

    strokes = np.array(Image.open(folder / 'strokes.png'), float)
    solid = strokes[..., 3:] / 255
    under = np.array(Image.open(folder / 'face.png'), float) * (1 - small(hair)) + small(front * hair[..., None])
    return Image.fromarray((under * (1 - solid) + strokes[..., :3] * solid).round().clip(0, 255).astype(np.uint8))


def painting(i):
    im = her_head() if i == 2 else Image.open(folder / ('body.png', 'robe.png')[i]).convert('RGB')
    small = im.quantize(256, method=Image.MEDIANCUT, kmeans=4, dither=Image.NONE)
    colours = np.array(small.getpalette()[:768] + [0] * 768, np.uint8)[:768].reshape(256, 3)
    p = export('Palette', f'MalfoidColours{i}', lambda at: idx(0) + array(np.concatenate([colours, np.zeros((256, 1), np.uint8)], 1), 4))

    def picture(at):
        o = prop('Palette', 5, idx(p))
        for what in ('UBits', 'VBits'):
            o += prop(what, 1, b'\x08')
        for what in ('USize', 'VSize', 'UClamp', 'VClamp'):
            o += prop(what, 2, struct.pack('<i', 256))
        full = np.array(im).reshape(-1, 3)
        o += prop('MipZero', 10, bytes(full.mean(0).astype(np.uint8)) + b'\0', 'Color') + prop(
            'MaxColor', 10, bytes(full.max(0)) + b'\xff', 'Color'
        )
        o += idx(0) + idx(9)
        for k in range(9):
            n = 256 >> k
            a = np.array(im.resize((n, n), Image.BOX)).astype(int).reshape(-1, 1, 3)
            px = np.concatenate(
                [((b - colours.astype(int)[None]) ** 2).sum(-1).argmin(1) for b in np.array_split(a, max(1, len(a) // 8192))]
            ).astype(np.uint8)
            head = idx(len(px))
            o += struct.pack('<I', at + len(o) + 4 + len(head) + len(px)) + head + px.tobytes() + struct.pack('<IIBB', n, n, 8 - k, 8 - k)
        return o

    return export('Texture', f'MalfoidTex{i}', picture)


def pack(title, on, where, held, sides, mats, whose):
    """sides: (material, corner, corner, corner), a corner being (point, u, v); mats: (flags, picture); whose: which point of hers it is."""
    seen, shown = {}, []
    for m, *cs in sides:
        shown.append((*(seen.setdefault(c, len(seen)) for c in cs), m))
    wedges = np.array(list(seen), dtype=[('v', '<u2'), ('u', 'u1'), ('w', 'u1')])
    pts = np.array(where)
    heads, pairs, local, faces_of = [], [], [], []
    for n, *_ in on.bones:
        rot, at = on.pose[n.lower()]
        mine = [(k, w) for k, t in enumerate(held) for m, w in t if m == n.lower()]
        heads.append((len(pairs) if mine else 0, len(mine), 0, 0))
        for k, w in mine:
            pairs.append((k, int(w * 65535)))
            if whose[k] in go:
                faces_of.append(struct.pack('<I', len(pairs) - 1) + (go[whose[k]] @ (np.eye(3) if FIRST else rot)).astype('<f4').tobytes())
            local.append(rot.T @ (pts[k] - at))
    assert sum(len(t) for t in held) == len(pairs), title
    expressions[title] = struct.pack('<I3fI', len(pairs), *local[0], len(faces_of)) + b''.join(faces_of)
    moves = bring('Engine', 'Animation', theirs, on.moves)

    def model(at):
        lo, hi = pts.min(0), pts.max(0)
        box, ball = struct.pack('<6fB', *lo, *hi, 1), struct.pack('<4f', *((lo + hi) / 2), np.linalg.norm(hi - lo) / 2 * 1.5)
        o = idx(0) + box + ball

        def lazy(o):  # an empty array that is read later: the place where it ends, and nothing
            return o + struct.pack('<I', at + len(o) + 5) + idx(0)

        o = lazy(lazy(o)) + idx(0)
        o = lazy(o) + box + ball
        o = lazy(o) + idx(len(mats) + 1) + b''.join(idx(s) for _, s in mats) + idx(0)
        o += (
            idx(on.boxes)
            + box * on.boxes
            + idx(0)
            + struct.pack('<iiIi', len(pts), 0, 0xFFFFFFFF, 0)
            + struct.pack('<9f', 1, 1, 1, 0, 0, 0, 0, 0, 0)
            + struct.pack('<ii', 0, 0)
            + idx(0)
        )
        o += (
            array(np.maximum(np.arange(len(pts)) - 1, 0).astype('<u2'), 2)
            + array(np.zeros(len(shown), '<u2'), 2)
            + array(np.array(shown, '<u2'), 8)
        )
        o += array(np.arange(len(wedges), dtype='<u2'), 2) + array(wedges, 4)
        o += idx(len(mats)) + b''.join(struct.pack('<Ii', f, i) for i, (f, _) in enumerate(mats)) + idx(0)
        o += struct.pack('<iifffiff', len(pts), 0, on.scale, 0, 0, len(pts), 0, 0) + idx(0) + struct.pack('<i', 0)  # never simplified
        o += idx(0) + array(pts.astype('<f4'), 12) + idx(len(on.bones))
        for n, f, q, p, s, kids, up in on.bones:
            o += idx(name(n)) + struct.pack('<I4f3f4fii', f, *q, *p, *s, kids, up)
        o += array(np.array(heads, '<u2'), 8) + array(np.array(pairs, '<u2'), 4) + array(np.array(local, '<f4'), 12)
        return o + struct.pack('<i', on.depth) + idx(moves) + struct.pack('<i12f', on.hand, *on.grip)

    for n, *_ in on.bones:
        name(n)
    export('SkeletalMesh', title, model)
    print(f'  {title}: {len(pts)} points, {len(shown)} triangles, {len(on.bones)} bones')


def small_head(im):
    """Her head from the front, for the bar that shows how much of a fight is left in her: where the first game has Draco's."""
    n, where = 960, np.array(points)
    for k, g in moved().items():
        where[k] += 0.8 * g[list(MOODS).index('smug')]
    sides = np.array([[c[0] for c in f[1:]] for f in faces if f[0] == 2])
    spots = np.array([[c[1:] for c in f[1:]] for f in faces if f[0] == 2], float)
    flat = np.cross(where[sides[:, 1]] - where[sides[:, 0]], where[sides[:, 2]] - where[sides[:, 0]])
    out = np.zeros_like(where)
    for k in range(3):
        np.add.at(out, sides[:, k], flat)
    out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
    skin, unit = np.array(im, float), n / 17.4  # so many dots to one of her units
    seen, deep = np.zeros((n, n, 4)), np.full((n, n), -1e9)
    for t, uv in zip(sides, spots):
        x, y = n / 2 + where[t, 1] * unit, (81.5 - where[t, 2]) * unit
        area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])
        if abs(area) < 1e-6 or y.min() > n:
            continue
        j, i = np.mgrid[max(0, int(y.min())) : min(n, int(y.max()) + 2), max(0, int(x.min())) : min(n, int(x.max()) + 2)]
        b = ((x[1] - i) * (y[2] - j) - (x[2] - i) * (y[1] - j)) / area
        c = ((x[2] - i) * (y[0] - j) - (x[0] - i) * (y[2] - j)) / area
        w = np.stack([b, c, 1 - b - c], -1)
        z = w @ where[t, 0]
        there = (w > -1e-3).all(-1) & (z > deep[j, i])
        at = (w @ uv)[there].clip(0, 254.99)
        u, v = at.astype(int).T
        f, g = (at - at.astype(int)).T[..., None]
        colour = (skin[v, u] * (1 - f) + skin[v, u + 1] * f) * (1 - g) + (skin[v + 1, u] * (1 - f) + skin[v + 1, u + 1] * f) * g
        light = np.abs((w @ out[t])[there] @ (0.94, -0.12, 0.32)).clip(0, 1)[:, None]  # his has dark edges, too
        seen[j[there], i[there]] = np.concatenate([colour * (0.42 + 0.72 * light**0.8), np.full((len(at), 1), 255)], 1)
        deep[j[there], i[there]] = z[there]
    y, x = np.mgrid[:n, :n] / n
    seen *= ((1 - 1.9 * (np.abs(x - 0.5) - 0.22).clip(0) ** 2 - y) / 0.05).clip(0, 1)[..., None]  # her hair ends below her chin
    return Image.fromarray(seen.reshape(n // 2, 2, n // 2, 2, 4).mean((1, 3)).round().clip(0, 255).astype(np.uint8))


CLOTH = 0x100  # it has two sides
go, expressions = moved(), {}
hers = [(CLOTH, painting(i)) for i in range(3)]
if FIRST:
    small_head(her_head()).save(pathlib.Path(args[3]) / 'malfoid-head.png')
    stand, OUTFITS = stand_first, (('MalfoidMesh', 'skdracoMesh'),)
    for line in (folder / 'joints.txt').read_text().splitlines():
        if line[0] == 'g':
            k, *v = line[2:].split()
            go[int(k)] = np.array([float(x) for x in v]).reshape(-1, 3)
else:
    OUTFITS = (('MalfoidMesh', 'skDracoMesh'), ('MalfoidSnakeMesh', 'skdracosnakeMesh'))
for title, original in OUTFITS:
    on = Model(original)
    pack(title, on, *stand(on), faces, hers, range(len(points)))

# on the broom: his kit, her head. What is his head hangs on it alone; what is hers is painted with the head, and her neck.
on = Model('skremdracoMesh' if FIRST else 'skDracoQuidMesh')
where, held = stand(on)
own = {k for k, t in enumerate(on.ties) if t and all(n in FACE or n.endswith(' head') for n, _ in t)}
sides = [
    (int(m), *((int(on.wedges[c]['v']), int(on.wedges[c]['u']), int(on.wedges[c]['w'])) for c in (a, b, c))) for a, b, c, m in on.faces
]
sides = [s for s in sides if not all(c[0] in own for c in s[1:])]
kit = [(int(f), bring('Engine', 'Texture', skins, on.skins[int(i)].split('.')[-1])) for f, i in on.flags]
neck = {k for k, t in enumerate(ties) if any(simple(n) == 'neck' for n, _ in t)}
top = [f for f in faces if f[0] == 2] + [f for f in faces if f[0] == 0 and any(c[0] in neck for c in f[1:])]
n = len(on.points)
middle = np.mean([where[k] for k in neck], 0)
for k in {c[0] for f in top if f[0] == 0 for c in f[1:]} - neck:  # her neck stands on her own collar: here it goes down inside his
    if simple(ties[k][0][0]) == 'spine2':
        where[k] = np.array([*(middle[:2] + (where[k][:2] - middle[:2]) * 0.55), where[k][2] - 1.2])
sides += [(len(kit) + (m == 0), *((c[0] + n, c[1], c[2]) for c in cs)) for m, *cs in top]
used = sorted({c[0] for s in sides for c in s[1:]})
again = {k: i for i, k in enumerate(used)}
where, held = list(on.points) + where, on.ties + held
sides = [(m, *((again[c[0]], c[1], c[2]) for c in cs)) for m, *cs in sides]
total = [sum(w for _, w in held[k]) for k in used]
pack(
    'MalfoidQuidMesh',
    on,
    [where[k] for k in used],
    [[(b, w / t) for b, w in held[k]] for k, t in zip(used, total)],
    sides,
    [*kit, hers[2], hers[0]],
    [k - n for k in used],
)

for s in ('Palette', 'UBits', 'VBits', 'USize', 'VSize', 'UClamp', 'VClamp', 'MipZero', 'MaxColor', 'Color'):
    name(s)
HEAD = 36 + 16 + 4 + 8
table = b''.join(idx(len(n) + 1) + n.encode() + b'\0' + struct.pack('<I', 0x70010) for n in names)
body, places = b'', []
for _, _, make in exports:
    at = HEAD + len(table) + len(body)
    body += (b := make(at))
    places.append((len(b), at))
came = b''.join(idx(a) + idx(b) + struct.pack('<i', c) + idx(d) for a, b, c, d in imports)
gone = b''.join(
    idx(c) + idx(0) + struct.pack('<i', 0) + idx(n) + struct.pack('<I', 0xF0004) + idx(size) + idx(at)
    for (c, n, _), (size, at) in zip(exports, places)
)
at = HEAD + len(table) + len(body)
head = struct.pack('<IHHIIIIIII', 0x9E2A83C1, 76 if FIRST else 79, 0, 1, len(names), HEAD, len(exports), at + len(came), len(imports), at)
out.write_bytes(head + b'MalfoidMalfoid!!' + struct.pack('<III', 1, len(exports), len(names)) + table + body + came + gone)
print(f'  {out.name}: {out.stat().st_size // 1024} KB')
out.with_suffix('.faces').write_bytes(
    b''.join(expressions[t] for t in ('MalfoidMesh', 'MalfoidQuidMesh', 'MalfoidSnakeMesh') if t in expressions)
)  # src/malfoid.cpp moves her face with them
