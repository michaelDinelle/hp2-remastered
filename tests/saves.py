"""Is a game saved in its own folder, and does Continue find it? Unseen and silent. Usage: saves.py PROGRAM GAME OUTDIR"""
import os, pathlib, subprocess, sys, tempfile

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
out.mkdir(parents=True, exist_ok=True)
out = pathlib.Path(tempfile.mkdtemp(dir=out))  # always from nothing


def play(name, lines):
    script = out / f'{name}.txt'
    script.write_text(''.join(f'{t} {what}\n' for t, what in lines))
    art = str(pathlib.Path(__file__).resolve().parent.parent / 'build/art') + '/'
    env = {'COS_ART': art} | os.environ | {'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_SCRIPT': str(script), 'COS_HOME': str(out / 'home')}
    return subprocess.run([program, game], env=env, capture_output=True, timeout=60).stderr.decode('utf-8', 'replace')


# New Game (the second one asks how hard, the first one opens its story book), past the scene, save
play('new', [(4000, 'key 13'), (4600, 'key 13'), (6500, 'key 27'), (10000, 'key 13'), (14000, 'exec SaveGame 0'), (17000, 'quit')])
saved = list((out / 'home/Save/Game 1').glob('*.usa'))
stray = list((out / 'home/Save').glob('*.usa'))
again = play('continue', [(4000, 'key 13'), (9000, 'quit')])  # Continue
found = any('LoadMap' in l and 'save0' in l.lower() for l in again.splitlines())
print(f'saved in its own folder: {bool(saved)}, elsewhere: {bool(stray)}, Continue goes on there: {found}')
sys.exit(not (saved and not stray and found))
