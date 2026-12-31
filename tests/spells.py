"""What answers to spells vanishes while the wand looks for it: does the game live on? Unseen and silent. Usage: spells.py PROGRAM GAME OUTDIR LEVEL..."""
import os, pathlib, subprocess, sys

program, game, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
out.mkdir(parents=True, exist_ok=True)
failed = False
for level in sys.argv[4:]:
    script = out / 'spells.txt'
    script.write_text('5000 hush\n6000 aim\n' + ''.join(f'{7000 + 530 * i} remove spellTrigger\n' for i in range(4)) + '9500 aim all\n9800 quit\n')
    art = str(pathlib.Path(__file__).resolve().parent.parent / 'build/art') + '/'
    env = {'COS_ART': art} | os.environ | {'COS_HIDDEN': '1', 'COS_LOG': '1', 'COS_SCRIPT': str(script), 'COS_HOME': str(out / 'home')}
    log = subprocess.run([program, game, level], env=env, capture_output=True, timeout=60).stderr.decode('utf-8', 'replace').splitlines()
    before = next((l for l in log if l.startswith('aim:')), 'nothing was looked for')
    bad = [l for l in log if l.startswith(('crash:', 'FATAL'))] or [l for l in log if l.startswith('answers: spellTrigger')]
    failed |= bool(bad) or 'aim:' not in before
    print(f'{level}: {before[:60]}; {bad[0][:100] if bad else "all well"}')
sys.exit(failed)
