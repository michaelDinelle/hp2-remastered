"""Do the things of a level still know each other after one has been away? From a saved game, twice round three levels, unseen
and silent: a chest whose event, or a scene whose chapter, has another name afterwards will never start. About 70 seconds.
Usage: names.py PROGRAM GAME OUTDIR"""
import os, pathlib, re, subprocess, sys, tempfile

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
out.mkdir(parents=True, exist_ok=True)
out = pathlib.Path(tempfile.mkdtemp(dir=out))
HOME, ROUND = 'Entryhall_hub', ['Grandstaircase_hub', 'Ch1Rictusempra', 'Entryhall_hub']


def play(name, lines):
    script = out / f'{name}.txt'
    script.write_text(''.join(f'{t} {what}\n' for t, what in lines))
    art = str(pathlib.Path(__file__).resolve().parent.parent / 'build/art') + '/'
    env = {'COS_ART': art} | os.environ | {'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_SCRIPT': str(script), 'COS_HOME': str(out / 'home')}
    return subprocess.run([program, game], env=env, capture_output=True, timeout=90).stderr.decode('utf-8', 'replace')


def names(log):
    return dict(re.findall(r'^NAMES (\S+) (.*)$', log, re.M))


# New Game, past the first scene, to the castle, save: only a game with a place of its own remembers its levels
start = [(4000, 'key 13'), (4600, 'key 13'), (6500, 'key 27'), (10000, 'key 13'), (13000, f'chapter GSTATE040 {HOME}.unr')]
before = names(play('new', start + [(19000, 'names'), (19500, 'exec SaveGame 0'), (22500, 'quit')]))
trip = [(9000 + 5500 * i, f'chapter GSTATE040 {l}.unr') for i, l in enumerate(ROUND * 2)]
log = play('round', [(4000, 'key 13'), *trip, (43500, 'names'), (44000, 'quit')])
after = names(log)
wrong = [k for k in before if k in after and before[k].lower() != after[k].lower()]
for k in wrong[:10]:
    print(f'  {k}: {before[k]} -> {after[k]}')
freed = log.count('\nFREED ')
print(f'{len(after)} things after {log.count("| LoadMap: ")} levels, renamed: {len(wrong)}, pointing at names the engine has freed: {freed}')
read = log.count('Starting to Load Persistent')
sys.exit(bool(wrong) or bool(freed) or read < 4 or len(after) < len(before) * .9)
