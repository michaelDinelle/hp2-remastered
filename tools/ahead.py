"""What each level reads, for src/pack.cpp to fetch ahead: ahead.py GAME NOTE... > ahead.txt. The notes come from tests with PACK_NOTE set.
An older ahead.txt may be among them, to be added to: put it first."""
import pathlib, re, sys

game = pathlib.Path(sys.argv[1])
real = {str(f.relative_to(game)).lower(): str(f.relative_to(game)) for f in game.glob('*/*')}  # a phone cares how a name is spelled
levels = {}
for path in sys.argv[2:]:
    level = None
    for line in open(path):
        if line[0] == '=':
            level = levels.setdefault(line[1:].strip(), {})
        elif level is not None:
            found = re.match(r'(.*?):?((?: -?\d+)+)$', line.rstrip())
            file, at = real.get('/'.join(found[1].split('/')[-2:]).lower()), 0
            for step in found[2].split() if file else ():
                at += int(step)
                level.setdefault((file, at), len(level))
always = levels.get('', {})
for name, places in sorted(levels.items()):
    out, last = [], None
    for file, at in sorted(places, key=places.get):
        if name and (file, at) in always:
            continue
        if file != last:
            out.append([file + ':'])
            before, last = 0, file
        out[-1].append(str(at - before))
        before = at
    if out:
        print('=' + name, *(' '.join(o) for o in out), sep='\n')
