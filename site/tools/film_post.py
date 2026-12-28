"""From the film's frames to the pictures the page plays: python site/tools/film_post.py [preview | objects | stills]

Writes site/img/film/<width>/000.webp ... and film.json (the size, the count, the screen's corners in each frame).
Every frame stands on the page's own ground, so the film has no edge.

objects  work/objects/<band>.exr to img/with-<band>-<width>.webp and .avif
stills   the snapped pair for the end of the page (img/pair-*) and the share picture (img/og.jpg)"""
import glob, json, os, sys
import numpy as np
import OpenEXR
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import IMG, WORK, ttf
SRC = os.path.join(WORK, 'film')
PAGE = np.array([10, 10, 9], np.float32) / 255
EXPOSURE = 0.30


def frame(path):
    ch = OpenEXR.File(path).channels()
    if 'RGBA' in ch:
        a = np.asarray(ch['RGBA'].pixels, np.float32)
    else:
        a = np.stack([np.asarray(ch[c].pixels, np.float32) for c in 'RGBA'], -1)
    x = np.maximum(a[..., :3] * EXPOSURE, 0)
    y = np.clip((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0, 1)
    y = np.where(y <= 0.0031308, y * 12.92, 1.055 * np.power(y, 1 / 2.4) - 0.055)
    al = np.clip(a[..., 3:4], 0, 1)
    out = np.where(al > 0, y, 0) + PAGE * (1 - al)
    return Image.fromarray((np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8))


def save(im, name, widths):
    for w in widths:
        small = im if w == im.width else im.resize((w, round(im.height * w / im.width)), Image.LANCZOS)
        small.save(os.path.join(IMG, f'{name}-{w}.webp'), quality=82, method=6)
        small.save(os.path.join(IMG, f'{name}-{w}.avif'), quality=62, speed=4)


def objects():
    for f in sorted(glob.glob(os.path.join(WORK, 'objects', '*.exr'))):
        im = frame(f)
        save(im, 'with-' + os.path.basename(f)[:-4], (800, im.width) if im.width > 800 else (im.width,))


def stills(n=40):
    """The pair just after the snap, status light on."""
    from PIL import ImageDraw, ImageFont
    im = frame(os.path.join(SRC, f'f_{n:03d}.exr'))
    save(im, 'pair', (840, 1680))
    # 1200 by 630: the pair at the right, the line at the left
    og = Image.new('RGB', (1200, 630), (10, 10, 9))
    part = im.resize((1200, 750), Image.LANCZOS)
    og.paste(part, (250, -60))
    font = ImageFont.truetype(ttf('ArchivoExpanded-Variable'), 92)
    font.set_variation_by_axes([400])
    d = ImageDraw.Draw(og)
    for i, t in enumerate(('Snap on.', 'Tune in.')):
        d.text((56, 372 + i * 100), t, font=font, fill=(242, 241, 236))
    og.save(os.path.join(IMG, 'og.jpg'), quality=90, optimize=True)


if __name__ == '__main__':
    for step in (objects, stills):
        if step.__name__ in sys.argv:
            step(); sys.exit()
    files = sorted(glob.glob(os.path.join(SRC, 'f_*.exr')))
    if 'preview' in sys.argv:
        for f in files:
            frame(f).save(f[:-3] + 'png')
        sys.exit()
    info = json.load(open(os.path.join(SRC, 'film.json')))
    total = {}
    for i, f in enumerate(files):
        im = frame(f)
        for w in (1680, 840):
            d = os.path.join(IMG, 'film', str(w)); os.makedirs(d, exist_ok=True)
            p = os.path.join(d, f'{i:03d}.webp')
            (im if w == im.width else im.resize((w, round(im.height * w / im.width)), Image.LANCZOS)).save(p, quality=80, method=6)
            total[w] = total.get(w, 0) + os.path.getsize(p)
    json.dump({'n': info['n'], 'w': info['w'], 'h': info['h'], 'snap': info['snap'], 'quads': [info['quads'][str(i)] for i in range(info['n'])]},
              open(os.path.join(IMG, 'film', 'film.json'), 'w'), separators=(',', ':'))
    print(len(files), 'frames', {k: f'{v / 1e6:.2f} MB' for k, v in total.items()})
