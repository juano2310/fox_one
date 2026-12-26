"""Writes the parts of index.html that follow from the pictures and the drawings.

    python site/tools/page.py

Between <!-- gen:name --> and <!-- /gen:name --> the page holds: the two lights of each picture as layers, the
bands drawn over the face where their antennas are, the frequency scale, and the layers of the device taken
apart. Everything comes from shots.json (post.py), img/bands.svg (drawings.py) and the case model's numbers.
"""
import json, math, os, re, sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import SITE, IMG, MESH, FACE

D = json.load(open(os.path.join(MESH, 'dims.json')))
F = json.load(open(FACE))
SHOTS = json.load(open(os.path.join(SITE, 'shots.json')))
X0, X1, Y0, Y1 = D['X0'], D['X1'], D['Y0'], D['Y1']


def f(v, n=1):
    s = f'{v:.{n}f}'.rstrip('0').rstrip('.')
    return s if s != '-0' else '0'


# ---------------------------------------------------------------- where each band lives on the face (mm, the board's origin)
def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def ring(cx, cy, r, n=56):
    return [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]


nz = F['NFC_ZONE']
BANDS = {
    # marks: closed outlines over the antenna. waves: where its signal starts, and how far the rings run
    'subghz': {'marks': [rect(0.6, 1.5, 6.0, 21.5), rect(63.8, 4.2, 69.4, 18.5)], 'waves': [(3.3, 11.5, 30), (66.6, 11.4, 30)]},
    'nfc': {'marks': [rect(*nz)], 'waves': [((nz[0] + nz[2]) / 2, (nz[1] + nz[3]) / 2, 36)]},
    'rfid': {'marks': [rect(17.0, -4.3, 53.0, 0.3)], 'waves': [(35.0, -2.0, 32)]},
    'infrared': {'marks': [ring(F['IR_TX_X'], 96.6, 2.7, 24), ring(F['IR_RX_X'], 96.6, 2.7, 24)], 'waves': [(F['IR_TX_X'], 98.0, 30)]},
    'ble': {'marks': [rect(0.35, 42.15, 5.75, 57.85), rect(64.4, 43.2, 69.8, 56.8)], 'waves': [(3.0, 50.0, 30), (67.1, 50.0, 30)]},
}


def homography(quad, w, h):
    """Face millimetres to picture pixels, from where the four corners of the face fall in the picture."""
    src = [(X0, Y1), (X1, Y1), (X1, Y0), (X0, Y0)]
    A, b = [], []
    for (x, y), (u, v) in zip(src, quad):
        u, v = u * w, v * h
        A.append([x, y, 1, 0, 0, 0, -u * x, -u * y]); b.append(u)
        A.append([0, 0, 0, x, y, 1, -v * x, -v * y]); b.append(v)
    m = np.append(np.linalg.solve(np.array(A, float), np.array(b, float)), 1).reshape(3, 3)

    def P(x, y):
        p = m @ np.array([x, y, 1.0])
        return p[0] / p[2], p[1] / p[2]
    return P


def layers(name, zones=True, on=None):
    s = SHOTS[name]
    w, h = s['w'], s['h']
    o = ['<span class="leds" aria-hidden="true">']
    for led, b in s['leds'].items():
        o.append(f'<i class="led" data-led="{led}" style="--x:{b["x"]};--y:{b["y"]};--w:{b["w"]};--h:{b["h"]};--m:url(img/{name}-{led}.webp)"></i>')
    o.append('</span>')
    if zones:
        P = homography(s['face'], w, h)
        path = lambda pts: 'M' + 'L'.join(f'{f(x)} {f(y)}' for x, y in (P(*p) for p in pts)) + 'Z'
        o.append(f'<svg class="zones" viewBox="0 0 {w} {h}" preserveAspectRatio="none" aria-hidden="true">')
        for band, z in BANDS.items():
            o.append(f'<g class="zone{" is-on" if band == on else ""}" data-band="{band}">')
            for cx, cy, r in z['waves']:
                c = P(cx, cy)
                for i in range(3):
                    o.append(f'<path class="zone__wave" style="--i:{i};transform-origin:{f(c[0])}px {f(c[1])}px" d="{path(ring(cx, cy, r))}"/>')
            for m in z['marks']:
                o.append(f'<path class="zone__mark" d="{path(m)}"/>')
            o.append('</g>')
        o.append('</svg>')
    return '\n      '.join(o)


def bands():
    svg = open(os.path.join(IMG, 'bands.svg')).read().strip()
    return svg.replace(' xmlns="http://www.w3.org/2000/svg"', '').replace('\n', '\n      ')


NAMES = [('shell', 'Shell'), ('board', 'Board'), ('cell', 'Cell'), ('plate', 'Back plate'), ('ring', 'Ring and screws')]      # top to bottom


def apart(width=1100):
    a = SHOTS['apart']
    nx, ny = a['normal']
    o = [f'<div class="apart__stage" id="apart-stage" style="--ratio:{a["w"] / a["h"]:.3f}" role="img" aria-label="Fox One taken apart: the shell with the printed face at the top, then the board with its parts and two spring antennas, the cell, the back plate, and the steel ring with four screws.">']
    p = a['parts']['0']
    o.append(f'<img class="apart__layer apart__whole" src="img/apart-0-{width}.webp" alt="" loading="lazy" decoding="async" style="--x:{p["x"]};--y:{p["y"]};--w:{p["w"]}">')
    for part, _ in reversed(NAMES):
        p, t = a['parts'][part], a['travel'][part]
        o.append(f'<img class="apart__layer" data-part="{part}" src="img/apart-{part}-{width}.webp" alt="" loading="lazy" decoding="async" style="--x:{p["x"]};--y:{p["y"]};--w:{p["w"]};--dx:{f(nx * t, 3)};--dy:{f(ny * t, 3)}">')
    for i, (part, name) in enumerate(NAMES, 1):
        p, t = a['parts'][part], a['travel'][part]
        o.append(f'<span class="apart__call" data-part="{part}" aria-hidden="true" style="--x:{f(p["at"][0] + 1.2, 3)};--y:{f(p["at"][1], 3)};--dx:{f(nx * t, 3)};--dy:{f(ny * t, 3)}"><b>{i:02d}</b> {name}</span>')
    o.append('</div>')
    return '\n    '.join(o)


def fill(doc, name, inner):
    pat = re.compile(r'(<!-- gen:' + name + r' -->).*?(<!-- /gen:' + name + r' -->)', re.S)
    assert len(pat.findall(doc)) == 1, name
    return pat.sub(lambda m: m.group(1) + '\n      ' + inner + '\n      ' + m.group(2), doc)


if __name__ == '__main__':
    path = os.path.join(SITE, 'index.html')
    doc = open(path, encoding='utf-8').read()
    doc = fill(doc, 'hero-layers', layers('hero', on='nfc'))      # the band that stands on the face before the script starts, or without it
    doc = fill(doc, 'top-layers', layers('top', on='nfc'))
    doc = fill(doc, 'link-layers', layers('top'))
    doc = fill(doc, 'bands', bands())
    if 'apart' in SHOTS:
        doc = fill(doc, 'apart', apart())
    open(path, 'w', encoding='utf-8', newline='\n').write(doc)
    print('index.html', len(doc))
