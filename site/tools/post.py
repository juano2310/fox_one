"""From the rendered layers to the pictures the site uses.

    python site/tools/post.py preview <name>      # site/tools/work/render/<name>_*.png, to look at
    python site/tools/post.py site [shot ...]     # site/img/*, site/shots.json
    python site/tools/post.py og                  # site/img/og.jpg, the picture a link to the site shows

The denoiser is Open Image Denoise through the `oidn` package. If Python cannot load it, run this script with
LD_LIBRARY_PATH set to a folder that holds the package's libtbb under the name libtbb.so.12.

The picture itself shows the device with both lights off, on the page's own ground. Each light is a layer of its
own: white, with its light as the alpha channel. The page lays the layer over the picture, colours it and runs it.
"""
import json, os, sys
import numpy as np
import cv2
import OpenEXR
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import SITE, IMG, RENDER as R, ttf
PAGE = np.array([10, 10, 9], np.float32) / 255          # rd-bg
LEDS = ['status', 'charge']
STATUS, CHARGE = (104, 232, 126), (255, 138, 46)        # --led-status, --led-charge in src/site.css


def read(name):
    f = OpenEXR.File(os.path.join(R, name + '.exr'))
    out = {}
    for p in f.parts:
        for k, ch in p.channels.items():
            out[k.replace('ViewLayer.', '')] = np.asarray(ch.pixels, np.float32)
    n = np.stack([out['Denoising Normal.X'], out['Denoising Normal.Y'], out['Denoising Normal.Z']], -1)
    out['normal'] = np.ascontiguousarray(n)
    out['albedo'] = np.ascontiguousarray(out['Denoising Albedo'][..., :3])
    out['index'] = out['Object Index.X']
    return out


_dev = None
_lib = None


def _set1b(f, name, value):
    # the binding leaves this call out
    import ctypes, oidn
    global _lib
    if _lib is None:
        _lib = ctypes.CDLL(os.path.join(os.path.dirname(oidn.__file__), 'lib.linux.x64', 'libOpenImageDenoise.so.1.4.3'))
        _lib.oidnSetFilter1b.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_bool]
        _lib.oidnSetFilter1b.restype = None
    _lib.oidnSetFilter1b(f, name, value)


def denoise(img, albedo=None, normal=None, hdr=True):
    import oidn
    global _dev
    if _dev is None:
        _dev = oidn.NewDevice()
        oidn.CommitDevice(_dev)
    h, w = img.shape[:2]
    src = np.ascontiguousarray(img[..., :3], np.float32)
    dst = np.zeros_like(src)
    f = oidn.NewFilter(_dev, 'RT')
    oidn.SetSharedFilterImage(f, 'color', src, oidn.FORMAT_FLOAT3, w, h)
    if albedo is not None:
        oidn.SetSharedFilterImage(f, 'albedo', albedo, oidn.FORMAT_FLOAT3, w, h)
        oidn.SetSharedFilterImage(f, 'normal', normal, oidn.FORMAT_FLOAT3, w, h)
    oidn.SetSharedFilterImage(f, 'output', dst, oidn.FORMAT_FLOAT3, w, h)
    _set1b(f, b'hdr', hdr)
    oidn.CommitFilter(f)
    oidn.ExecuteFilter(f)
    oidn.ReleaseFilter(f)
    return dst


def tone(x, exposure=1.0):
    """Scene light to the screen: a filmic curve (Narkowicz's fit), then the sRGB curve."""
    x = np.maximum(x * exposure, 0)
    y = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14)
    y = np.clip(y, 0, 1)
    return np.where(y <= 0.0031308, y * 12.92, 1.055 * np.power(y, 1 / 2.4) - 0.055)


def lum(x):
    return x[..., 0] * 0.2126 + x[..., 1] * 0.7152 + x[..., 2] * 0.0722


def blur(a, r):
    a = a.astype(np.float32)
    if r > 24:                                             # wide: at quarter size
        h, w = a.shape[:2]
        small = cv2.GaussianBlur(cv2.resize(a, (w // 4, h // 4), interpolation=cv2.INTER_AREA), (0, 0), r / 4)
        return cv2.resize(small, (w, h), interpolation=cv2.INTER_LINEAR)
    return cv2.GaussianBlur(a, (0, 0), r)


def to_img(a):
    return Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8))


def exposure_for(lin, mask, white, pct=99.0):
    """The exposure that brings the brightest part of the masked area to `white` on the screen."""
    v = np.percentile(lum(lin)[mask > 0.5], pct)
    lo, hi = 1e-4, 1e4
    for _ in range(60):
        mid = (lo * hi) ** 0.5
        if lum(tone(np.array([[[v, v, v]]], np.float32), mid))[0, 0] < white:
            lo = mid
        else:
            hi = mid
    return (lo * hi) ** 0.5


def layers(name, white=0.86, ground=PAGE, melt=0.10, desk=0.62, soft=1.2):
    """The picture (lights off) on its ground, and one alpha layer per light."""
    d = read(name)
    studio = denoise(d['Combined_studio'], d['albedo'], d['normal'])
    obj = (d['index'] > 0.5).astype(np.float32)
    ex = exposure_for(studio, obj, white)
    base = tone(studio, ex)
    # melt into the page: away from the device the desk fades to the ground colour, and it has faded completely
    # before the picture's edge, so the picture never shows where it ends
    h, w = base.shape[:2]
    near = np.clip(blur(obj, melt * w) * 2.2, 0, 1) ** 1.6
    yy, xx = np.mgrid[0:h, 0:w]
    edge = np.clip(np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy)) / (0.07 * w), 0, 1)
    edge = edge * edge * (3 - 2 * edge)
    solid = np.clip(blur(obj, soft) * 1.6, 0, 1)
    near = np.maximum(near * edge * desk, solid)
    base = ground + (base - ground) * near[..., None]
    out = {'base': base, 'obj': obj, 'exposure': ex}
    g = geo(name)
    q = np.array(g['face'], np.float32) * (w, h)
    mm = (np.hypot(*(q[1] - q[0])) / 74.8 + np.hypot(*(q[3] - q[0])) / 106.8) / 2      # pixels to a millimetre, on the face
    for k in LEDS:
        a = lum(denoise(d['Combined_' + k], d['albedo'], d['normal']))
        far = np.hypot(xx - g['leds'][k][0] * w, yy - g['leds'][k][1] * h) / mm           # millimetres from the light
        # full where the pipe's own top shines; what it throws on the face around it is far dimmer, and stays so
        ref = np.percentile(a[far < 0.6], 50)
        core = np.clip(a / max(ref, 1e-9), 0, 1) ** 0.8 * np.clip(3.0 - far / 2.5, 0, 1)
        # the eye and a lens both see a small bright light with a glow round it: add one, a few pipe widths wide
        glow = np.clip(blur(core, 1.1 * mm) * 1.9, 0, 1) * 0.75 + np.clip(blur(core, 3.6 * mm) * 4.2, 0, 1) * 0.30
        out[k] = np.clip(np.maximum(core, glow), 0, 1)
    return out


def composite(lay, colors, level=None):
    """What the page will show: the picture, then each light in its colour laid over it by its alpha."""
    img = lay['base'].copy()
    for g, c in colors.items():
        if c is None:
            continue
        a = lay[g][..., None] * (level.get(g, 1.0) if level else 1.0)
        img = img * (1 - a) + (np.array(c, np.float32) / 255) * a
    return np.clip(img, 0, 1)


def geo(name):
    return json.load(open(os.path.join(R, name + '.json')))


def save_picture(arr, name, widths, quality=70):
    """The picture in AVIF and WebP at each width."""
    im = to_img(arr)
    for w in widths:
        small = im if w >= im.width else im.resize((w, round(im.height * w / im.width)), Image.LANCZOS)
        small.save(os.path.join(IMG, f'{name}-{small.width}.webp'), quality=quality + 14, method=6)
        small.save(os.path.join(IMG, f'{name}-{small.width}.avif'), quality=quality, speed=4)
    return im.size


def bbox(a, floor=0.012, pad=6):
    ys, xs = np.where(a > floor)
    h, w = a.shape
    return max(0, xs.min() - pad), max(0, ys.min() - pad), min(w, xs.max() + 1 + pad), min(h, ys.max() + 1 + pad)


def save_led(a, path, scale=1.0, quality=72, floor=0.03):
    """One light: white, its light as the alpha. Cut to where it shows; the page puts it back by the numbers returned."""
    h, w = a.shape
    a = np.clip((a - floor) / (1 - floor), 0, 1)
    x0, y0, x1, y1 = bbox(a, 0.004, 4)
    cut = a[y0:y1, x0:x1]
    rgba = np.dstack([np.ones(cut.shape + (3,), np.float32), cut])
    im = Image.fromarray((np.clip(rgba, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA')
    if scale != 1.0:
        im = im.resize((max(1, round(im.width * scale)), max(1, round(im.height * scale))), Image.LANCZOS)
    im.save(path, quality=quality, alpha_quality=80, method=6, exact=False)
    pc = lambda v, n: round(100 * v / n, 3)
    return {'x': pc(x0, w), 'y': pc(y0, h), 'w': pc(x1 - x0, w), 'h': pc(y1 - y0, h)}


def shot(name, widths, white=0.86, **how):
    lay = layers(name, white, **how)
    g = geo(name)
    w, h = save_picture(lay['base'], name, widths)
    info = {'w': w, 'h': h, 'face': g['face'], 'leds': {}}
    for k in LEDS:
        info['leds'][k] = save_led(lay[k], os.path.join(IMG, f'{name}-{k}.webp'))
    return info, lay


PARTS = ['shell', 'board', 'cell', 'plate', 'ring']        # top to bottom


def sprites(width=1100, white=0.86):
    """The device taken apart: each layer a picture of its own on a clear ground, all in one frame."""
    ref = read('apart_0')
    alpha0 = ref['Combined'][..., 3]
    ex = exposure_for(denoise(ref['Combined_studio'], ref['albedo'], ref['normal']), (alpha0 > 0.5).astype(np.float32), white)
    g = geo('apart_0')
    H, W = alpha0.shape
    nx, ny = g['normal']
    boxes, data = {}, {}
    for part in ['0'] + PARTS:
        d = read('apart_' + part)
        a = np.clip(d['Combined'][..., 3], 0, 1)
        rgb = tone(denoise(d['Combined_studio'], d['albedo'], d['normal']), ex)
        data[part] = (rgb, a)
        x0, y0, x1, y1 = bbox(a, 0.004, 3)
        t = g['travel'].get(part, 0)
        boxes[part] = (x0 + min(0, nx * t * W), y0 + min(0, ny * t * H), x1 + max(0, nx * t * W), y1 + max(0, ny * t * H))
    m = 26
    sx0 = int(max(0, min(b[0] for b in boxes.values()) - m)); sy0 = int(max(0, min(b[1] for b in boxes.values()) - m))
    sx1 = int(min(W, max(b[2] for b in boxes.values()) + m)); sy1 = int(min(H, max(b[3] for b in boxes.values()) + m))
    sx1 = sx1 + int(0.34 * (sx1 - sx0))                    # room at the right for the names of the layers
    sw, sh = sx1 - sx0, sy1 - sy0
    info = {'w': sw, 'h': sh, 'parts': {}, 'normal': [round(nx * W / sw * 100, 5), round(ny * H / sw * 100, 5)], 'travel': g['travel']}
    pc = lambda v, n: round(100 * v / n, 3)
    for part, (rgb, a) in data.items():
        x0, y0, x1, y1 = bbox(a, 0.004, 3)
        cut = np.dstack([rgb[y0:y1, x0:x1], a[y0:y1, x0:x1]])
        im = Image.fromarray((np.clip(cut, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA')
        k = width / sw
        im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS).save(os.path.join(IMG, f'apart-{part}-{width}.webp'), quality=84, alpha_quality=90, method=6)
        # the name of a layer starts at its right-hand corner, half way up its side
        col = np.where(a[:, min(x1 - 8, W - 1)] > 0.5)[0] if x1 - 8 > 0 else []
        edge = np.where(a.max(0) > 0.5)[0].max()
        rows = np.where(a[:, edge - 2] > 0.5)[0]
        info['parts'][part] = {'x': pc(x0 - sx0, sw), 'y': pc(y0 - sy0, sh), 'w': pc(x1 - x0, sw), 'h': pc(y1 - y0, sh),
                               'at': [pc(edge - sx0, sw), pc(rows.mean() - sy0, sh)]}
    return info


def og():
    """The picture a link to the site shows: the device with its light on, the name and the line."""
    from PIL import ImageDraw, ImageFont
    lay = layers('hero')
    lit = to_img(composite(lay, {'status': STATUS, 'charge': None}))
    W, H = 1200, 630
    im = Image.new('RGB', (W, H), tuple(int(v * 255 + 0.5) for v in PAGE))
    k = 740 / lit.height
    small = lit.resize((round(lit.width * k), 740), Image.LANCZOS)
    im.paste(small, (W - small.width + 30, -62))
    d = ImageDraw.Draw(im)
    ink, muted = (242, 241, 236), (142, 141, 134)

    def font(name, size, weight):
        f = ImageFont.truetype(ttf(name), size)
        f.set_variation_by_axes([weight])
        return f

    def tracked(x, y, text, f, fill, track):
        for ch in text:
            d.text((x, y), ch, font=f, fill=fill)
            x += f.getlength(ch) + track
        return x
    tracked(56, 54, 'FOX ONE', font('ArchivoExpanded-Variable', 19, 650), ink, 3.8)
    tracked(56, 372, 'POCKET RADIO TOOL', font('JetBrainsMono-Variable', 14, 500), muted, 2.0)
    big = font('ArchivoExpanded-Variable', 62, 400)
    d.text((53, 404), 'Five bands.', font=big, fill=ink)
    d.text((53, 470), 'No screen.', font=big, fill=ink)
    im.save(os.path.join(IMG, 'og.jpg'), quality=88, optimize=True, progressive=True)
    print('og.jpg', os.path.getsize(os.path.join(IMG, 'og.jpg')))


if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'preview':
        name = sys.argv[2]
        if os.path.exists(os.path.join(R, name + '.json')) and 'Combined_studio' in read(name) and not name.startswith('apart'):
            lay = layers(name)
            to_img(lay['base']).save(os.path.join(R, name + '_base.png'))
            to_img(composite(lay, {'status': STATUS, 'charge': CHARGE})).save(os.path.join(R, name + '_lit.png'))
            print('ok exposure', lay['exposure'])
        else:
            d = read(name)
            a = np.clip(d['Combined'][..., 3:4], 0, 1)
            rgb = denoise(d['Combined_studio'], d['albedo'], d['normal'])
            ex = exposure_for(rgb, a[..., 0], 0.86)
            to_img(PAGE + (tone(rgb, ex) - PAGE) * a).save(os.path.join(R, name + '_base.png'))
    elif cmd == 'site':
        which = sys.argv[2:] or ['hero', 'top', 'back', 'apart']
        path = os.path.join(SITE, 'shots.json')
        shots = json.load(open(path)) if os.path.exists(path) else {}
        if 'hero' in which:
            shots['hero'], lay = shot('hero', (960, 1440, 1920))
        if 'top' in which:
            shots['top'], lay = shot('top', (600, 900, 1200), melt=0.07, desk=0.5)
        if 'back' in which:
            shots['back'], lay = shot('back', (800, 1200, 1600))
            del shots['back']['leds']
            for k in LEDS:
                os.remove(os.path.join(IMG, f'back-{k}.webp'))
        if 'apart' in which:
            shots['apart'] = sprites()
        json.dump(shots, open(path, 'w'), indent=1)
        print('site pictures written:', ', '.join(which))
    elif cmd == 'og':
        og()
