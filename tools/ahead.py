"""What each level reads, for src/pack.cpp to fetch ahead: ahead.py NOTE... > ahead.txt. The notes come from tests/levels.py with PACK_NOTE set."""
import os, re, sys

levels = {}
for path in sys.argv[1:]:
    level = None
    for line in open(path):
        if line[0] == '=':
            level = levels.setdefault(line[1:].strip(), {})
        elif level is not None:
            file, at = line.rsplit(' ', 1)
            file = '/'.join(file.split('/')[-2:])
            level[file, int(at)] = level.get((file, int(at)), len(level))
always = levels.get('', {})
for name, places in sorted(levels.items()):
    out, last = [], None
    for file, at in sorted(places, key=places.get):
        if name and (file, at) in always:
            continue
        if file != last:
            out.append([file])
            before, last = 0, file
        out[-1].append(str(at - before))
        before = at
    if out:
        print('=' + name, *(' '.join(o) for o in out), sep='\n')
