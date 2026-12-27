"""Plays roughly through the whole story: every chapter, with running, looking, jumping, casting and menus at random.
Two games at a time, unseen and silent. Usage: story.py PROGRAM GAME OUTDIR [SECONDS for each chapter]"""
import os, pathlib, random, resource, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
length = int(sys.argv[4]) if len(sys.argv) > 4 else 14
STORY = '''010 Adv1Willow 020 Entryhall_hub 030 Ch1Rictusempra 035 Grounds_hub 040 Quidditch 045 Grandstaircase_hub 050 Adv3DungeonQuest
060 Ch2Skurge 070 Duel01 080 Grounds_hub 090 Ch3Diffindo 095 Adv4Greenhouse 100 Grandstaircase_hub 110 Adv6Goyle 115 Adv7SlythComRoom
120 Grounds_hub 130 Ch4Spongify 140 Sepia_Hallway 145 Entryhall_hub 150 Grounds_Night 150 Adv8Forest 150 Adv9Aragog 160 Adv11aCorridor
170 Adv11bSecrets 170 Adv12Chamber 180 GreatHall_G'''.split()
chapters = list(zip(STORY[::2], STORY[1::2]))
out.mkdir(parents=True, exist_ok=True)


def play(k, part):
    r, t, lines = random.Random(k), 3000, []
    for state, level in part:
        lines += [(t, f'chapter GSTATE{state} {level}.unr'), (t + 3500, 'key 13'), (t + 5500, f'shot {out}/{state}-{level}-1.bmp')]
        now, end = t + 5600, t + length * 1000 - 600
        while now < end:
            now += r.choice([90, 160, 240, 320])
            x = r.random()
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
    env = os.environ | {'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_FPS': '1', 'COS_SCRIPT': str(script), 'COS_HOME': str(out / f'home{k}')}
    try:
        p = subprocess.run([program, game, 'PrivetDr.unr'], env=env, capture_output=True, timeout=t / 1000 + 40)
        text, code = p.stderr.decode('utf-8', 'replace'), p.returncode
    except subprocess.TimeoutExpired as e:
        text, code = (e.stderr or b'').decode('utf-8', 'replace'), 'too slow'
    (out / f'{k}.log').write_text(text)
    bad = next((x for x in text.splitlines() if x.startswith(('FATAL', 'crash:', 'unknown'))), '')
    return code, bad, text.count('LoadMap'), part


size = 7
parts = [chapters[i:i + size] for i in range(0, len(chapters), size)]
with ThreadPoolExecutor(2) as pool:
    results = list(pool.map(lambda x: play(*x), enumerate(parts)))
for code, bad, maps, part in results:
    print(f'{len(part)} chapters from {part[0][1]}, {maps} levels entered: {"well" if not (code or bad) else f"{code} {bad[:200]}"}')
print(f'most memory: {resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss / 2**20:.0f} MB')
sys.exit(any(c or b for c, b, _, _ in results))
