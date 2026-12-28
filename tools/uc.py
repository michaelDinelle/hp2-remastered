"""Reads Unreal packages (.u, .unr) and writes their classes as readable script. Usage: uc.py SYSTEM_FOLDER OUTDIR PACKAGE...
What it writes derives from your own copy of the game."""

import collections, pathlib, struct, sys

CAST = dict(zip(range(0x39, 0x5A), 'vector int bool float byte bool float byte int float byte int bool name bool bool byte int bool float vector rotator bool rotator bool string string string string string string string string'.split()))  # fmt: skip


class Reader:
    def __init__(self, d, at=0):
        self.d, self.at = d, at

    def raw(self, f):
        v = struct.unpack_from('<' + f, self.d, self.at)
        self.at += struct.calcsize('<' + f)
        return v[0] if len(v) == 1 else v

    def idx(self):
        b = self.raw('B')
        v, sign = b & 63, b & 128
        if b & 64:
            shift = 6
            while True:
                b = self.raw('B')
                v |= (b & 127) << shift
                shift += 7
                if not b & 128:
                    break
        return -v if sign else v


class Package:
    def __init__(self, path):
        self.name = path.stem
        self.d = d = path.read_bytes()
        r = Reader(d)
        assert r.raw('I') == 0x9E2A83C1, path
        self.version, _, _, nn, on, ne, oe, ni, oi = r.raw('HHIIIIIII')
        r.at = on
        self.names = []
        for _ in range(nn):
            n = r.idx()
            self.names.append(d[r.at : r.at + n - 1].decode('latin1'))
            r.at += n + 4
        r.at = oi
        self.imports = []
        for _ in range(ni):
            r.idx(), r.idx()
            outer = r.raw('i')
            self.imports.append((self.names[r.idx()], outer))
        r.at = oe
        self.exports = []
        for _ in range(ne):
            cls, sup, outer = r.idx(), r.idx(), r.raw('i')
            name, flags, size = self.names[r.idx()], r.raw('I'), r.idx()
            self.exports.append((cls, sup, outer, name, flags, size, r.idx() if size else 0))

    def obj(self, i, full=False):
        if not i:
            return 'None'
        n, outer = (self.exports[i - 1][3], self.exports[i - 1][2]) if i > 0 else self.imports[-i - 1]
        return f'{self.obj(outer, True)}.{n}' if full and outer else n

    def kind(self, e):
        return self.obj(e[0]) if e[0] else 'Class'


natives = {}  # number -> (name, flags)


class Code:
    def __init__(self, p, r):
        self.p, self.r, self.mem = p, r, 0
        self.lines = []

    def idx(self, f=None):
        self.mem += 4
        return self.r.idx()

    def raw(self, f):
        self.mem += struct.calcsize('<' + f)
        return self.r.raw(f)

    def name(self):
        return self.p.names[self.idx()]

    def obj(self):
        return self.p.obj(self.idx())

    def params(self):
        a = []
        while True:
            x = self.expr()
            if x is None:
                return a
            a.append(x)

    def native(self, n):
        name, flags = natives.get(n, (f'native{n}', 0))
        a = self.params()
        if flags & 0x1000 and len(a) == 2:
            return f'({a[0]} {name} {a[1]})'
        if flags & 0x1000 and len(a) == 1:
            return f'{name}{a[0]}' if flags & 0x10 else f'{a[0]}{name}'
        return f'{name}({", ".join(a)})'

    def expr(self):
        t = self.raw('B')
        e = self.expr
        if t >= 0x70:
            return self.native(t)
        if t >= 0x60:
            return self.native((t - 0x60) * 256 + self.raw('B'))
        if t in CAST:
            return f'{CAST[t]}({e()})'
        if t in (0, 1, 0x29):
            return self.obj()
        if t == 2:
            return 'default.' + self.obj()
        if t == 4:
            x = e()
            return f'return {x}'
        if t == 5:
            self.raw('B')
            return f'switch ({e()})'
        if t == 6:
            return f'goto L{self.raw("H"):04X}'
        if t == 7:
            j = self.raw('H')
            return f'if (!({e()})) goto L{j:04X}'
        if t == 8:
            return 'stop'
        if t == 9:
            self.raw('H')
            return f'assert({e()})'
        if t == 0xA:
            j = self.raw('H')
            return 'default:' if j == 0xFFFF else f'case {e()}:   // else L{j:04X}'
        if t == 0xB:
            return ''
        if t == 0xC:
            a = []
            while True:
                n, o = self.name(), self.raw('I')
                if n == 'None':
                    return 'labels ' + ', '.join(a)
                a.append(f'{n}=L{o:04X}')
        if t == 0xD:
            return f'GotoLabel({e()})'
        if t == 0xE:
            return e()
        if t in (0xF, 0x14):
            a = e()
            return f'{a} = {e()}'
        if t in (0x10, 0x1A):
            i = e()
            return f'{e()}[{i}]'
        if t == 0x11:
            a = [e() for _ in range(4)]
            return f'new({a[0]}, {a[1]}, {a[2]}) {a[3]}'
        if t in (0x12, 0x19):
            a = e()
            self.raw('HB')
            return f'{a}{".static" if t == 0x12 else ""}.{e()}'
        if t == 0x13:
            c = self.obj()
            return f'class<{c}>({e()})'
        if t == 0x16:
            return None
        if t == 0x17:
            return 'Self'
        if t == 0x18:
            self.raw('H')
            return e()
        if t == 0x1B:
            n = self.name()
            return f'{n}({", ".join(self.params())})'
        if t == 0x38:
            n = self.name()
            return f'Global.{n}({", ".join(self.params())})'
        if t == 0x1C:
            i = self.idx()
            return f'{self.p.obj(i)}({", ".join(self.params())})'
        if t == 0x1D:
            return str(self.raw('i'))
        if t == 0x1E:
            return f'{self.raw("f"):g}'
        if t == 0x1F:
            s = b''
            while (c := self.raw('B')) != 0:
                s += bytes([c])
            return '"' + s.decode('latin1') + '"'
        if t == 0x34:
            s = ''
            while (c := self.raw('H')) != 0:
                s += chr(c)
            return '"' + s + '"'
        if t == 0x20:
            return f"'{self.p.obj(self.idx(), True)}'"
        if t == 0x21:
            return f"'{self.name()}'"
        if t == 0x22:
            return 'rot(%d,%d,%d)' % self.raw('iii')
        if t == 0x23:
            return 'vect(%g,%g,%g)' % self.raw('fff')
        if t in (0x24, 0x2C):
            return str(self.raw('B'))
        if t in (0x25, 0x26):
            return str(t - 0x25)
        if t in (0x27, 0x28):
            return ('True', 'False')[t - 0x27]
        if t == 0x2A:
            return 'None'
        if t == 0x2D:
            return e()
        if t == 0x2E:
            c = self.obj()
            return f'{c}({e()})'
        if t == 0x2F:
            x = e()
            return f'foreach {x} until L{self.raw("H"):04X}'
        if t in (0x30, 0x31):
            return ('break-foreach', 'next-foreach')[t - 0x30]
        if t in (0x32, 0x33):
            self.idx()
            a = e()
            return f'({a} {("==", "!=")[t - 0x32]} {e()})'
        if t == 0x36:
            m = self.obj()
            return f'{e()}.{m}'
        raise ValueError(f'token {t:#x}')

    def run(self, size):
        out = []
        try:
            while self.mem < size:
                at = self.mem
                x = self.expr()
                if x:
                    out.append((at, x))
        except (ValueError, struct.error, IndexError) as err:
            out.append((self.mem, f'// lost here: {err}'))
        return out


def properties(p, r):
    """The tagged values at the end of a class or object."""
    out = []
    while True:
        n = p.names[r.idx()]
        if n == 'None':
            return out
        info = r.raw('B')
        kind, size, arr = info & 15, info >> 4 & 7, info >> 7
        sname = p.names[r.idx()] if kind == 10 else ''
        size = {0: 1, 1: 2, 2: 4, 3: 12, 4: 16}.get(size) or r.raw({5: 'B', 6: 'H', 7: 'I'}[size])
        i = ''
        if arr and kind != 3:
            b = r.raw('B')
            if b & 0x80:
                b = (b & 0x7F) << 8 | r.raw('B')
            i = f'({b})'
        q = Reader(p.d, r.at)
        if kind == 1:
            v = q.raw('B')
        elif kind == 2:
            v = q.raw('i')
        elif kind == 3:
            v = bool(arr)
            size = 0
        elif kind == 4:
            v = f'{q.raw("f"):g}'
        elif kind == 5:
            v = p.obj(q.idx(), True)
        elif kind == 6:
            v = "'" + p.names[q.idx()] + "'"
        elif kind == 13:
            k = q.idx()
            v = '"' + (p.d[q.at : q.at + k - 1].decode('latin1') if k > 0 else p.d[q.at : q.at - 2 * k - 2].decode('utf-16le')) + '"'
        elif kind == 10 and sname in ('Vector', 'Rotator') and size == 12:
            v = q.raw('fff' if sname == 'Vector' else 'iii')
        elif kind == 10 and sname == 'Color':
            v = q.raw('BBBB')
        else:
            v = f'<{kind} {sname} {p.d[r.at : r.at + min(size, 24)].hex()}>'
        r.at += size
        out.append((n + i, v))


def struct_head(p, e):
    r = Reader(p.d, e[6])
    if e[0]:
        properties(p, r)  # none, but the list still ends
    sup, _next, _text, children = r.idx(), r.idx(), r.idx(), r.idx()
    friendly = p.names[r.idx()]
    _line, _pos, size = r.raw('III')
    return r, sup, children, friendly, size


def body(p, r, size):
    c = Code(p, r)
    return c.run(size)


def show(lines, indent='    '):
    targets = set()
    import re

    for _, x in lines:
        targets |= {int(m, 16) for m in re.findall(r'\bL([0-9A-F]{4})\b', x)}
    return ''.join((f'  L{a:04X}:\n' if a in targets else '') + f'{indent}{x}\n' for a, x in lines)


def main():
    folder, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    packs = [Package(folder / f'{n}.u') for n in sys.argv[3:]]
    for p in packs:
        for e in p.exports:
            if p.kind(e) == 'Function':
                r, *_, friendly, size = struct_head(p, e)
                body(p, r, size)
                n = r.raw('H')
                r.raw('B')
                flags = r.raw('I')
                if n:
                    natives[n] = (friendly, flags)
    for p in packs:
        kids = collections.defaultdict(list)
        for i, e in enumerate(p.exports):
            kids[e[2]].append((i + 1, e))
        for i, e in enumerate(p.exports):
            if p.kind(e) != 'Class':
                continue
            t = [f'class {e[3]} extends {p.obj(e[1])};\n']

            def members(owner, indent):
                for j, k in kids[owner]:
                    kind = p.kind(k)
                    if kind.endswith('Property'):
                        t.append(f'{indent}var {kind[:-8].lower()} {k[3]};\n')
                    elif kind == 'Function':
                        r, _, _, friendly, size = struct_head(p, k)
                        lines = body(p, r, size)
                        r.raw('H')
                        r.raw('B')
                        flags = r.raw('I')
                        args = [x[3] for _, x in kids[j] if p.kind(x).endswith('Property')]
                        t.append(
                            f'\n{indent}{"native " if flags & 0x400 else ""}{"event" if flags & 0x800 else "function"} {k[3]}({", ".join(args)})\n{indent}{{\n{show(lines, indent + "    ")}{indent}}}\n'
                        )
                    elif kind == 'State':
                        r, sup, _, _, size = struct_head(p, k)
                        t.append(f'\nstate {k[3]}\n{{\n')
                        members(j, '    ')
                        t.append('  begin\n' + show(body(p, r, size)) + '}\n')

            members(i + 1, '')
            try:  # default values: behind the class's own code, dependencies and imports
                r, _, _, _, size = struct_head(p, e)
                body(p, r, size)
                r.raw('QQHI')  # state: probe, ignore, label table, flags
                r.raw('I16s')
                for _ in range(r.idx()):
                    r.idx(), r.raw('II')
                for _ in range(r.idx()):
                    r.idx()
                r.idx(), r.idx()
                t.append('\ndefaultproperties\n{\n' + ''.join(f'    {n}={v}\n' for n, v in properties(p, r)) + '}\n')
            except (struct.error, IndexError, KeyError, UnicodeDecodeError) as err:
                t.append(f'\n// default values unreadable: {err}\n')
            (out / p.name).mkdir(exist_ok=True)
            (out / p.name / f'{e[3]}.uc').write_text(''.join(t))
        print(p.name, 'version', p.version, sum(p.kind(e) == 'Class' for e in p.exports), 'classes')


def pictures(game, file):
    """The pictures in one of its files: name -> a function that gives colours 0-255 and where there is something."""
    import numpy as np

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


def find(game, name):
    """A picture, wherever it is."""
    for f in sorted(game.glob('Textures/*')):
        try:
            t = pictures(game, f.name)
        except Exception:
            continue
        if name.lower() in t:
            return t[name.lower()]()
    raise SystemExit(f'no picture {name}')


if __name__ == '__main__':
    main()
