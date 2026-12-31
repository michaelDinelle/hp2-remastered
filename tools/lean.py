"""Our pictures, smaller and the same to the point: lean.py FOLDER. No transparency is kept where there is none."""
import os, pathlib, sys
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageChops


def lean(f):
    old = Image.open(f)
    old.load()
    im = old.convert('RGB') if old.mode == 'RGBA' and old.getextrema()[3] == (255, 255) else old
    part = f.with_suffix('.part')
    im.save(part, 'PNG', optimize=True)
    assert ImageChops.difference(Image.open(part).convert('RGBA'), old.convert('RGBA')).getbbox(alpha_only=False) is None
    part.replace(f) if part.stat().st_size < f.stat().st_size else part.unlink()


with ThreadPoolExecutor(os.cpu_count()) as pool:
    list(pool.map(lean, pathlib.Path(sys.argv[1]).glob('*.png')))
