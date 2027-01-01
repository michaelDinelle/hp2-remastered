#!/usr/bin/env python3
"""An old Harry Potter game (which one: game.py), made native from your own copy.

  ./remaster "/path/to/your disc.iso"     the disc as a file, a drive with the disc in it, or a folder with the installed game
  ./remaster --for ipad                   mac, ipad or simulator (of an iPad); mac if left out
  ./remaster --check                      afterwards, let the finished game open every level, unseen

Nothing of the game comes with this project, and nothing leaves your computer: everything is made here, from the files you bring.
"""

import argparse
import hashlib
import os
import platform
import plistlib
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import game

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / 'build'
GAME, GEN, ART = (BUILD / d for d in ('game', 'translated', 'art'))
NAME, KEY = game.NAME, game.KEY
HOST = {'Darwin': 'mac', 'Windows': 'windows'}.get(platform.system(), platform.system())


def stop(*lines):
    sys.exit('\n' + '\n'.join(lines) + '\n')


def run(*a, **k):
    r = subprocess.run([str(x) for x in a], capture_output=True, text=True, errors='replace', **k)
    if r.returncode:
        stop(f'This step failed: {" ".join(str(x) for x in a)[:300]}', (r.stdout + r.stderr)[-3000:])
    return r.stdout


class step:
    """One line on the screen for each step, with the time it took. Some run side by side, so it appears when the step is done."""

    def __init__(self, what):
        self.what, self.t = what, time.time()

    def __enter__(self):
        return self

    def __exit__(self, kind, *_):
        print(f'  {self.what} … {"failed" if kind else "done"} ({time.time() - self.t:.1f} s)', flush=True)


# --- tools ---
HOW = {'7z': 'brew install sevenzip', 'unshield': 'brew install unshield', 'clang++': 'xcode-select --install'}


def need(*tools):
    missing = [t for t in tools if not shutil.which(t)]
    if not missing:
        return
    lines = [f'  {HOW.get(t, "install " + t)}' for t in missing]
    if HOST == 'mac' and any('brew' in x for x in lines) and not shutil.which('brew'):
        lines.insert(0, '  Homebrew first: https://brew.sh')
    if sys.stdin.isatty() and all(x.startswith('  brew') or x.startswith('  winget') for x in lines):
        print('These free tools are needed:', *lines, sep='\n')
        if input('Install them now? [Y/n] ').strip().lower() in ('', 'y', 'yes'):
            for x in lines:
                subprocess.run(x.split(), check=True)
            if all(shutil.which(t) for t in tools):
                return
            stop('Installed. Please close this window and start again, so that they are found.')
    stop('Some free tools are missing. Install them like this, then start again:', *lines)


def python():
    """A Python of our own with what the scripts need, so that nothing on the computer changes."""
    exe, want = BUILD / 'venv/bin/python', ['capstone', 'pefile', 'pillow', 'numpy']
    if not exe.exists():
        run(sys.executable, '-m', 'venv', '--without-pip', BUILD / 'venv')
    if subprocess.run([exe, '-c', 'import capstone, pefile, PIL, numpy'], capture_output=True).returncode:
        with step(f'Getting {", ".join(want)}'):
            get = ['install', '-q', '--disable-pip-version-check', *want]
            if subprocess.run(
                [sys.executable, '-m', 'pip', '--python', exe, *get], capture_output=True
            ).returncode:  # an old pip cannot do that: then one inside
                run(exe, '-m', 'ensurepip')
                run(exe, '-m', 'pip', *get)
    return exe


# --- your copy ---
def find_copy():
    if (BUILD / 'game.from').exists():
        return Path((BUILD / 'game.from').read_text())
    places = [ROOT, ROOT.parent, Path.home() / 'Downloads', Path.home() / 'Desktop']
    found = [f for p in places if p.is_dir() for f in sorted(p.glob('*.iso')) if game.FILE in f.name.lower()]
    if not found:
        stop(
            'Where is your copy of the game?',
            '  ./remaster "/path/to/your disc.iso"',
            '  A drive with the disc in it, or a folder with the installed game, will do as well.',
        )
    return found[-1]


DROP = (
    'secdrv.sys',
    'drvmgt.dll',
    'game.exe',
    'hp.exe',
    'sx.exe',
    '*.tmp',
    '*.016',
    '*.256',
    '*.scc',
    '*.dsp',
)  # the copy protection and what it guards are never read


def known(system):
    files = [system / f'{n}.dll' for n in sorted(game.LIBRARIES)]
    if not all(f.exists() for f in files):
        return False
    return hashlib.sha256(''.join(hashlib.sha256(f.read_bytes()).hexdigest() for f in files).encode()).hexdigest() == game.KNOWN


def clone(a, b):
    b.parent.mkdir(parents=True, exist_ok=True)
    run('cp', '-cR', a, b)


def from_open_disc(disc, to):
    """The first game lies open on its disc; what is in English is in folders called 0."""
    for d in ('System', 'Maps', 'Music', 'Textures', 'Sounds', 'Save'):
        shutil.copytree(disc / (d if (disc / d).exists() else d.lower()), to / d, ignore=shutil.ignore_patterns('0', '1', '2', 'wavs'))
        if (disc / d / '0').is_dir():
            shutil.copytree(disc / d / '0', to / d, dirs_exist_ok=True)
    for f in [*to.glob('*/*.*')]:  # the British texts, voices and pictures take the place of the American ones
        if '.eng' in (kind := f.suffix.lower()):
            other = next((o for o in f.parent.iterdir() if o.name.lower() == f.stem.lower() + {'.eng': '.int'}.get(kind, '.' + kind[5:])), None)
            f.replace(other or f.with_suffix({'.eng': '.int'}.get(kind, '.' + kind[5:])))


def from_disc(disc, tmp, to):
    """InstallShield keeps the files in cabinets, in groups without names: each is known by what lies in it."""
    need('unshield')
    cabinets = [f for f in disc.rglob('*') if f.name.lower() == 'data1.cab'] or stop(f'There is no game in {disc}.')
    cabinet = max(
        cabinets, key=lambda c: sum(f.stat().st_size for f in c.parent.iterdir() if f.suffix.lower() == '.cab')
    )  # others hold small extras
    groups = {g for g in run('unshield', 'g', cabinet).splitlines() if g and not g.startswith('Cabinet:')}
    with ThreadPoolExecutor() as pool:
        list(pool.map(lambda g: run('unshield', '-d', tmp / 'groups', '-g', g, 'x', cabinet), groups))
    for d in sorted((tmp / 'groups').iterdir()):
        kinds = {f.suffix.lower() for f in d.iterdir()} if d.is_dir() else set()
        names = {f.name.lower() for f in d.iterdir()} if d.is_dir() else set()
        where = (
            'System'
            if 'core.dll' in names
            else 'Maps'
            if '.unr' in kinds
            else 'Music'
            if '.ogg' in kinds
            else 'Textures'
            if '.utx' in kinds
            else 'Sounds'
            if 'alldialog.uax' in names
            else None
        )
        if where:
            run('cp', '-cR', f'{d}/', to / where)
    for f in disc.rglob('*'):  # one package lies beside the cabinets
        if f.name.lower() == 'hgame.u':
            shutil.copy(f, to / 'System/HGame.u')


def unpack(copy):
    mark = BUILD / 'game.from'
    if mark.exists() and mark.read_text() == str(copy) and known(GAME / 'System'):
        return
    tmp = BUILD / 'unpacking'
    for d in (tmp, GAME):
        shutil.rmtree(d, ignore_errors=True)
    to = tmp / 'game'
    to.mkdir(parents=True)
    with step('Unpacking your copy'):
        if (copy / 'System/0/Default.ini').exists():
            from_open_disc(copy, to)
        elif (copy / 'System/Core.dll').exists():
            for d in ('System', 'Maps', 'Music', 'Textures', 'Sounds', 'Save'):
                if (copy / d).exists():
                    clone(copy / d, to / d)
        elif copy.is_dir():
            from_disc(copy, tmp, to)
        else:
            need('7z')
            run('7z', 'x', '-y', f'-o{tmp / "disc"}', copy)
            if (tmp / 'disc/System/0/Default.ini').exists():
                from_open_disc(tmp / 'disc', to)
            else:
                from_disc(tmp / 'disc', tmp, to)
    if not known(to / 'System'):
        stop(f'This is another edition of the game than the one that is understood so far (PC, United Kingdom, {game.YEAR}).')
    for f in list(to.rglob('*')):
        if any(Path(f.name.lower()).match(p) for p in DROP):
            f.unlink()
    to.rename(GAME)
    shutil.rmtree(tmp)
    mark.write_text(str(copy))


# --- from the program to something this computer runs ---
def newer(target, *sources):
    """Is target up to date?"""
    return target.exists() and all(s.stat().st_mtime <= target.stat().st_mtime for s in sources)


def translate(py):
    done, script = GEN / 'tables.cpp', ROOT / 'tools/recomp.py'
    if newer(done, script, ROOT / 'src/replaced.txt'):
        return
    with step('Translating the program into C++'):
        GEN.mkdir(parents=True, exist_ok=True)
        run(py, script, GAME / 'System', GEN)


SAME = ['-std=gnu++20', '-O2', '-fno-strict-aliasing', '-fwrapv', '-ffp-contract=off', '-w', f'-I{ROOT}/lib/include', f'-I{ROOT}/lib/vorbis', f'-I{ROOT}/src', f'-I{GEN}']  # fmt: skip
MACOS, IOS = '11.0', '16.0'


def compile_all(to, flags, first=False):
    """Every source to an object file; only what changed since the last time. first: only those that need nothing of the game."""
    to.mkdir(parents=True, exist_ok=True)
    headers = [*ROOT.glob('src/*.h'), ROOT / 'remaster.py']
    jobs, objects = [], []
    sources = [*ROOT.glob('src/*.cpp'), *ROOT.glob('src/*.mm'), *ROOT.glob('lib/vorbis/*.c'), *([] if first else GEN.glob('*.cpp'))]
    for f in sorted(sources, key=lambda f: -f.stat().st_size):
        o = to / (f.name + '.o')
        objects.append(o)
        theirs = f.parent == GEN or f.suffix != '.c' and '"native.h"' in f.read_text()
        if theirs and first:
            continue
        depends = (
            [f, GEN / 'protos.h', ROOT / 'src/cpu.h', ROOT / 'remaster.py']
            if f.parent == GEN
            else [f]
            if f.suffix == '.c'
            else [f, *headers, *([GEN / 'native.h'] if theirs else [])]
        )
        if not newer(o, *depends):
            same = [x for x in SAME if f.suffix != '.c' or '++' not in x]
            if (
                f.parent == GEN
            ):  # what hardly ever runs need not be fast; and the rest gains nothing from more than this, measured in the game
                same += ['-Oz'] if f.name.startswith('cold') else ['-O1', '-fno-vectorize', '-fno-slp-vectorize']
            jobs.append(
                [
                    'clang' if f.suffix == '.c' else 'clang++',
                    *same,
                    *flags,
                    *(['-fobjc-arc'] if f.suffix == '.mm' else []),
                    '-c',
                    f,
                    '-o',
                    o,
                ]
            )
    if jobs:
        with step(f'Compiling the {"remaster" if first else "game"}, {len(jobs)} files'), ThreadPoolExecutor(os.cpu_count()) as pool:
            list(pool.map(lambda j: run(*j), jobs))
    return objects


def flags_for(target, universal):
    """Where the object files go and how they are made, for each processor."""
    if target == 'mac':
        for a in ('arm64', 'x86_64') if universal else (platform.machine(),):
            yield (
                BUILD / 'mac' / a,
                [
                    '-arch',
                    a,
                    f'-mmacosx-version-min={MACOS}',
                    '-DGL_SILENCE_DEPRECATION',
                    '-mcpu=apple-m1' if a == 'arm64' else '-march=x86-64-v2',
                ],
            )
    else:
        need('xcrun')
        sim = target == 'simulator'
        sdk = run('xcrun', '--sdk', 'iphonesimulator' if sim else 'iphoneos', '--show-sdk-path').strip()
        yield BUILD / 'ipad' / ('simulator' if sim else 'objects'), ['-target', f'arm64-apple-ios{IOS}' + ('-simulator' if sim else ''), '-isysroot', sdk, '-mcpu=apple-a12', '-DGLES_SILENCE_DEPRECATION']  # fmt: skip


def link_mac(built):
    sdl = BUILD / 'mac/SDL3.framework'  # a copy, because macOS does not let a program load what came with a downloaded ZIP
    if not sdl.exists():
        shutil.copytree(ROOT / 'lib/mac/SDL3.framework', sdl, symlinks=True)
    thin = []
    for to, flags, objects in built:
        exe = to / KEY
        blood = ROOT / 'lib/blood/mac.a'  # made for a newer macOS than ours, but pack.cpp fills the gap
        if not newer(exe, *objects, blood):
            system = [x for f in ('OpenGL', 'AppKit', 'CoreText', 'CoreGraphics') for x in ('-framework', f)] + ['-lcompression']
            paths = ['-Wl,-rpath,@executable_path/../Frameworks', f'-Wl,-rpath,{BUILD}/mac']
            run('clang++', *flags[:3], '-o', exe, *objects, *([blood, '-Wl,-w'] if 'arm64' in flags[:2] else []), f'-F{BUILD}/mac', '-framework', 'SDL3', *system, *paths)
        thin.append(exe)
    exe = BUILD / 'mac' / KEY
    run('lipo', '-create', *thin, '-output', exe)
    return exe


# --- pictures ---
def draw(py):
    malfoid = GAME / 'System/Malfoid.u'
    if newer(ART / 'done', *(ROOT / 'art').rglob('*'), *(ROOT / f'tools/{t}.py' for t in (game.ICON, 'doll', 'skin', 'lean'))) and malfoid.exists():
        return
    with step('Drawing the new pictures'):
        shutil.rmtree(ART, ignore_errors=True)
        shutil.copytree(ROOT / 'art', ART, ignore=shutil.ignore_patterns('malfoid*'))
        with ThreadPoolExecutor() as side:
            doll = side.submit(run, py, ROOT / 'tools/doll.py', ROOT / 'art/malfoid', GAME, malfoid, ART)
            skin = side.submit(run, py, ROOT / 'tools/skin.py', GAME, ART)
            run(py, ROOT / f'tools/{game.ICON}.py', GAME, ART / 'icon.png')
            doll.result(), skin.result()
        run(py, ROOT / 'tools/lean.py', ART)
        (ART / 'done').touch()


# --- the finished app ---
def fill(to):
    for a, b in ((GAME, 'game'), (ART, 'art')):
        shutil.rmtree(to / b, ignore_errors=True)
        clone(a, to / b)
    trim(to)


def trim(to, packed=True):
    """What the app holds, smaller by a third and the same to the bit: big files packed, other languages and doubled icons left out."""
    for f in [to / 'art/done', *(to / 'art').glob('icon.*'), *(f for f in (to / 'game/Textures').glob('*_utx') if not f.suffix.startswith(('.int', '.eng')))]:
        f.unlink(missing_ok=True)
    if packed:  # half as large, and the same to the bit: see blood/small in the King's Quest repository
        small = shutil.copy(ROOT / 'lib/blood/small', BUILD)  # a copy, because macOS does not let a program run that came with a downloaded ZIP
        run(small, '--unreal', to / 'game', ROOT / 'art/ahead.txt', 'grounds_night', 'lev_tut1')  # what is seen behind the start menus


def frame_mac(pictures, packed):
    """The app without its program, put together while that is still being made."""
    new = BUILD / 'mac' / 'new.app'
    shutil.rmtree(new, ignore_errors=True)
    for d in ('MacOS', 'Frameworks', 'Resources'):
        (new / 'Contents' / d).mkdir(parents=True)
    ours = {'CFBundleExecutable': KEY, 'CFBundleIdentifier': f'local.{KEY}.native', 'CFBundleName': NAME, 'LSMinimumSystemVersion': MACOS}
    info = plistlib.loads((ROOT / 'platform/mac/Info.plist').read_bytes()) | ours
    (new / 'Contents/Info.plist').write_bytes(plistlib.dumps(info))
    shutil.copytree(ROOT / 'lib/mac/SDL3.framework', new / 'Contents/Frameworks/SDL3.framework', symlinks=True)
    clone(GAME, new / 'Contents/Resources/game')
    pictures.result()
    for f in (GAME / 'System').glob('Malfoid.*'):  # she was made in the meantime
        shutil.copy(f, new / 'Contents/Resources/game/System')
    clone(ART, new / 'Contents/Resources/art')
    trim(new / 'Contents/Resources', packed)
    shutil.copy(ART / 'icon.icns', new / 'Contents/Resources')
    return new


def thin(framework, exe):
    """Only for the processors the program itself is for."""
    lib = framework / 'Versions/A/SDL3'
    want, has = (run('lipo', '-archs', x).split() for x in (exe, lib))
    if set(want) < set(has):
        run('lipo', lib, *(y for a in want for y in ('-extract', a)), '-output', lib)
    run('codesign', '-s', '-', '-f', framework)


def pack_mac(new, exe):
    app = ROOT / f'{NAME}.app'
    with step(f'Putting together {app.name}'):
        shutil.copy(exe, new / 'Contents/MacOS' / KEY)
        run('install_name_tool', '-delete_rpath', f'{BUILD}/mac', new / 'Contents/MacOS' / KEY)
        thin(new / 'Contents/Frameworks/SDL3.framework', exe)
        run('codesign', '-s', '-', '-f', new)
        run('codesign', '--verify', '--deep', '--strict', new)
        shutil.rmtree(app, ignore_errors=True)
        new.rename(app)
    return app


def pack_ipad(bundle, sim):
    work = BUILD / 'ipad'
    team = ''
    if not sim:
        known = subprocess.run(
            ['defaults', 'read', 'com.apple.dt.Xcode', 'IDEProvisioningTeamByIdentifier'], capture_output=True, text=True
        ).stdout
        team = next((x.split('=')[1].strip(' ;"') for x in known.splitlines() if 'teamID' in x), '')
        if not team:
            stop(
                'Xcode does not know you yet.',
                '  Open Xcode, Settings, Accounts, and add your Apple Account (a free one will do), then start again.',
            )
    remembered = BUILD / 'ipad.id'
    bundle = bundle or (remembered.read_text() if remembered.exists() and not sim else f'local.{team.lower() or "simulator"}.{KEY}')
    if not sim:
        remembered.write_text(bundle)  # the same next time, or it would be another app with other saved games
    icons = work / 'Assets.xcassets/AppIcon.appiconset'
    icons.mkdir(parents=True, exist_ok=True)
    shutil.copy(ART / 'icon.png', icons)
    (icons / 'Contents.json').write_text(
        '{"images":[{"filename":"icon.png","idiom":"universal","platform":"ios","size":"1024x1024"}],"info":{"author":"xcode","version":1}}'
    )
    (work / 'you.xcconfig').write_text(f'DEVELOPMENT_TEAM = {team}\nPRODUCT_BUNDLE_IDENTIFIER = {bundle}\nGAME_NAME = {NAME}\n')
    (work / 'resources').mkdir(exist_ok=True)
    kind = (
        ['-destination', 'generic/platform=iOS Simulator', 'ARCHS=arm64', 'CODE_SIGNING_ALLOWED=NO']
        if sim
        else ['-destination', 'generic/platform=iOS', '-allowProvisioningUpdates']
    )
    with step('Putting together the iPad app' + ('' if sim else ' and signing it')):
        fill(work / 'resources')
        run(
            'xcodebuild',
            '-quiet',
            '-project',
            ROOT / 'platform/ios/Game.xcodeproj',
            '-scheme',
            'Game',
            '-configuration',
            'Release',
            '-derivedDataPath',
            work / 'xcode',
            *kind,
            'build',
        )
    return work / f'xcode/Build/Products/Release-iphone{"simulator" if sim else "os"}/Game.app'


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('copy', nargs='?', type=Path, help='the disc as a file, a drive, or a folder with the installed game')
    a.add_argument('--for', dest='target', choices=('mac', 'ipad', 'simulator'), default='mac')
    a.add_argument('--universal', action='store_true', help='mac: for Apple silicon and Intel in one app')
    a.add_argument('--id', help='ipad: the bundle identifier to sign with')
    a.add_argument('--check', action='store_true', help='let the finished game open every level, unseen, and look for trouble')
    a.add_argument('--program', action='store_true', help='only the program itself, for tests')
    o = a.parse_args()
    if HOST != 'mac':
        stop('So far this needs a Mac.')
    start = time.time()
    BUILD.mkdir(exist_ok=True)
    copy = (o.copy or find_copy()).expanduser().resolve()
    if not copy.exists():
        stop(f'{copy} does not exist.')
    print(f'\n{NAME}, for {dict(mac="Mac", ipad="iPad", simulator="the iPad simulator")[o.target]}, from {copy.name}\n')
    need('clang++')
    builds = [*flags_for(o.target, o.universal)]
    with ThreadPoolExecutor() as side:  # what does not wait for something else runs beside it
        tools = side.submit(python)
        ours = [side.submit(compile_all, *b, True) for b in builds]
        unpack(copy)
        py = tools.result()
        pictures = side.submit(draw, py)
        frame = o.target == 'mac' and not o.program and side.submit(frame_mac, pictures, not o.universal and platform.machine() == 'arm64')  # Blood does not know Intel Macs
        translate(py)
        [f.result() for f in ours]
        built = [(*b, compile_all(*b)) for b in builds]
        if o.target == 'mac':
            exe = link_mac(built)
        else:
            lib = BUILD / 'ipad' / 'libgame.a'
            lib.unlink(missing_ok=True)
            run('libtool', '-static', '-no_warning_for_no_symbols', '-o', lib, *built[0][2], ROOT / 'lib/blood' / ('ios.a' if o.target == 'ipad' else 'simulator.a'))
        pictures.result()
    if o.target == 'mac':
        if o.program:
            return
        made = pack_mac(frame.result(), exe)
        if o.check:
            with step('Opening every level'):
                run(py, ROOT / 'tests/levels.py', made / 'Contents/MacOS' / KEY, made / 'Contents/Resources/game', BUILD / 'check')
    else:
        made = pack_ipad(o.id, o.target == 'simulator')
    print(f'\nDone in {time.time() - start:.0f} seconds:\n  {made}')
    if o.target == 'ipad':
        print(f'\nConnect your iPad and put it there:\n  xcrun devicectl device install app --device "NAME OF YOUR IPAD" "{made}"')
    print("\nIt holds the game's own files, so it is for you alone: please do not share it.\n")


if __name__ == '__main__':
    main()
