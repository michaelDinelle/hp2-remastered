"""Plays roughly through the whole story: every chapter, with running, looking, jumping, casting and menus at random.
Two games at a time, unseen and silent; every other one with fingers instead of keys. Usage: story.py PROGRAM GAME OUTDIR [SECONDS for each chapter]"""
import os, pathlib, random, re, resource, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
length = int(sys.argv[4]) if len(sys.argv) > 4 else 14
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import game as this

chapters = [tuple(c.split('/')) for c in this.STORY.split()]  # state/level, or only /level
out.mkdir(parents=True, exist_ok=True)


def play(k, part):
    r, t, lines = random.Random(k), 3000, []
    for state, level in part:
        lines += [(t, f'chapter GSTATE{state} {level}.unr' if state else f'exec open {level}.unr'), (t + 3500, 'key 13'), (t + 5500, f'shot {out}/{state}-{level}-1.bmp')]
        now, end = t + 5600, t + length * 1000 - 600
        while now < end:
            now += r.choice([90, 160, 240, 320])
            x = r.random()
            if k % 2 and x < .3:  # a tap: on the wand, on the way to jump, or on something in the picture
                at = r.choice(['790 366', '735 385', f'{r.randint(200, 650)} {r.randint(80, 300)}'])
                lines += [(now, f'down 1 {at}'), (now + 70, f'up 1 {at}')]
                continue
            if k % 2 and x < .5:  # the stick
                lines += [(now, 'down 2 75 350'), (now + 30, f'drag 2 {r.randint(30, 130)} {r.randint(290, 400)}'), (now + 800, 'up 2 75 350')]
                continue
            if x < .35:
                lines.append((now, f'mouse {r.randint(-260, 260)} {r.randint(-40, 40)}'))
            elif x < .62:
                v = r.choice([87, 87, 87, 87, 83, 65, 68])
                lines += [(now, f'press {v}'), (now + 900, f'release {v}')]
            elif x < .8:
                lines.append((now, 'click 0'))
            elif x < .92:
                lines.append((now, 'click 1'))
            elif x < .94:
                lines += [(now, 'key 27'), (now + 400, 'key 27')]
            elif x < .96:
                lines += [(now, 'key 9'), (now + 400, 'key 27')]
            else:
                lines.append((now, 'key ' + r.choice('49 50 51 81 13'.split())))
        lines += [(end + 100, f'shot {out}/{state}-{level}-2.bmp'), (end + 200, 'where')] + [(end + 150, f'release {v}') for v in (87, 83, 65, 68)]
        t += length * 1000
    lines.append((t, 'quit'))
    script = out / f'{k}.txt'
    script.write_text(''.join(f'{a} {b}\n' for a, b in sorted(lines, key=lambda x: x[0])))
    env = {'COS_ART': str(pathlib.Path(__file__).resolve().parent.parent / 'build/art') + '/'} | os.environ | {'COS_TOUCH': str(k % 2), 'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_FPS': '1', 'COS_SCRIPT': str(script), 'COS_HOME': str(out / f'home{k}')}
    home = pathlib.Path(env['COS_HOME'])
    home.mkdir(parents=True, exist_ok=True)
    (home / 'settings.txt').write_text(f'malfoid = {k // 2 % 2}\n')  # she brings files of her own
    try:
        p = subprocess.run([program, game, f'{chapters[0][1]}.unr'], env=env, capture_output=True, timeout=t / 1000 + 40)
        text, code = p.stderr.decode('utf-8', 'replace'), p.returncode
    except subprocess.TimeoutExpired as e:
        text, code = (e.stderr or b'').decode('utf-8', 'replace'), 'too slow'
    (out / f'{k}.log').write_text(text)
    bad = next((x for x in text.splitlines() if x.startswith(('FATAL', 'crash:', 'unknown', '| Property  of Class'))), '')
    if not bad and (slow := max(map(int, re.findall(r'the longest (\d+) ms', text)), default=0)) > 5000:
        bad = f'one picture took {slow / 1000:.0f} seconds'
    return code, bad, text.count('LoadMap'), part


size = 7
parts = [chapters[i:i + size] for i in range(0, len(chapters), size)]
with ThreadPoolExecutor(2) as pool:
    results = list(pool.map(lambda x: play(*x), enumerate(parts)))
for code, bad, maps, part in results:
    print(f'{len(part)} chapters from {part[0][1]}, {maps} levels entered: {"well" if not (code or bad) else f"{code} {bad[:200]}"}')
print(f'most memory: {resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss / 2**20:.0f} MB')
sys.exit(any(c or b for c, b, _, _ in results))
