"""Opens every level for a few seconds, two at a time, unseen and silent. Usage: levels.py PROGRAM GAME OUTDIR [level...]"""
import os, pathlib, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
out.mkdir(parents=True, exist_ok=True)
levels = sys.argv[4:] or sorted(p.name for p in pathlib.Path(game, 'Maps').glob('*.unr'))


def play(level):
    name = level.split('.')[0]
    script = out / f'{name}.txt'
    script.write_text(f'2700 shot {out}/{name}.bmp\n3000 quit\n')
    env = {'COS_ART': str(pathlib.Path(__file__).resolve().parent.parent / 'build/art') + '/'} | os.environ | {'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_SCRIPT': str(script), 'COS_HOME': str(out / f'home-{name}')}
    try:
        p = subprocess.run([program, game, level], env=env, capture_output=True, timeout=25)
        text, code = p.stderr.decode('utf-8', 'replace'), p.returncode
    except subprocess.TimeoutExpired as e:
        text, code = (e.stderr or b'').decode('utf-8', 'replace'), 'too slow'
    (out / f'{name}.log').write_text(text)
    bad = next((x for x in text.splitlines() if x.startswith(('FATAL', 'crash:', 'unknown'))), '')
    return name, code, bad


with ThreadPoolExecutor(2) as pool:
    results = list(pool.map(play, levels))
for name, code, bad in results:
    if code or bad:
        print(f'{name}: {code} {bad[:200]}')
print(f'{sum(not (c or b) for _, c, b in results)} of {len(results)} levels open and close')
