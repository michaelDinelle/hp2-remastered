"""Can one always get back? Wanders through all menus with random keys, then presses Esc: that has to lead to the start menu,
or to the game. Unseen and silent, a minute. Usage: menus.py PROGRAM GAME OUTDIR"""
import concurrent.futures, os, pathlib, random, re, subprocess, sys, tempfile

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
out.mkdir(parents=True, exist_ok=True)
DO = [['key 38'], ['key 40'], ['key 40'], ['key 40'], ['key 37'], ['key 39'], ['key 13'], ['key 13'], ['key 13'], ['key 27'],
      ['at 145 455', 'click 0'], ['at 708 446', 'click 0']]  # where the first game's own pages have their arrows


def wander(seed):
    dice, t, lines, steps = random.Random(seed), 4000, [(3500, 'exec set FEQuidMatchPage unlocked 2')], []
    for _ in range(5):
        steps.append(dice.randrange(4, 26))
        for _ in range(steps[-1]):
            lines += [(t + 40 * i, what) for i, what in enumerate(dice.choice(DO))] + [(t + 160, 'menu')]
            t += 180
        for _ in range(8):  # a story or a scene takes one of them, a level its time
            lines += [(t + 50, 'key 27'), (t + 450, 'menu')]
            t += 500
    lines.append((t + 200, 'quit'))
    here = pathlib.Path(tempfile.mkdtemp(prefix=f'{seed}-', dir=out))
    (here / 'script.txt').write_text(''.join(f'{t} {what}\n' for t, what in lines))
    art = str(pathlib.Path(__file__).resolve().parent.parent / 'build/art') + '/'
    env = {'COS_ART': art} | os.environ | {'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_SCRIPT': str(here / 'script.txt'), 'COS_HOME': str(here / 'home')}
    done = subprocess.run([program, game, 'title'], env=env, capture_output=True, timeout=100)
    log = done.stderr.decode('utf-8', 'replace')
    (here / 'log.txt').write_text(log)
    seen = re.findall(r'^menu (\w+): titled (\d) league (\d) book (\d) (\S+), paused (\d), in (\S+) with \d+ people, scenes(.*)$', log, re.M)
    bad = ['it crashed'] if 'crash:' in log or 'FATAL' in log or done.returncode else []
    at = 0
    for n in steps:  # what the wandering led to, and where each Esc did
        home = [(p == 'start' and titled == '1') or (p == 'none' and titled + book + paused == '000') for p, titled, _, book, _, paused, _, _ in seen[at + n:at + n + 8]]
        if not any(home): bad.append(f'no way back from {seen[at + n - 1] if at + n <= len(seen) else "where it ended"}')
        at += n + 8
    bad += [f'a scene behind the start menu: {s[7]}' for s in seen if s[1] == '1' and s[7].strip() and s[0] != 'loading']
    return seed, sorted({s[0] + ('/' + s[4] if s[3] == '1' else '') for s in seen}), len(steps), bad


with concurrent.futures.ThreadPoolExecutor(2) as two:
    results = list(two.map(wander, map(int, sys.argv[4:] or range(1, 5))))
for seed, pages, rounds, bad in results: print(f'{seed}: {rounds} rounds through {", ".join(pages)}: {"; ".join(bad[:3]) or "well"}')
sys.exit(any(r[3] for r in results))
