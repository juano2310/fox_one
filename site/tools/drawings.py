"""Line drawings for the site, in the manner of the Risso Design plates: one hairline weight, two inks.

    python site/tools/drawings.py    # writes site/img/bands.svg and site/img/copper.svg

bands.svg   the five bands on one frequency scale, each a group of its own (data-part) so the page can light it
copper.svg  the copper of the board: the parts side in ink, the far side in the second ink. Each trace is one
            stroke from end to end, so the page can let the board route itself. Needs the board file (paths.BRD).
"""
import math, os, sys
import xml.etree.ElementTree as ET

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import IMG as OUT
import board as B


def f(v):
    s = f'{v:.1f}'.rstrip('0').rstrip('.')
    return s if s != '-0' else '0'


# ---------------------------------------------------------------- the bands
def bands():
    W, H = 456, 500
    AX, Y0, DEC = 132, 452, 68                 # the scale: its x, the y of 100 kHz, and the height of a decade
    y = lambda hz: Y0 - DEC * math.log10(hz / 1e5)
    o = [f'<svg class="rd-draw" viewBox="0 0 {W} {H}" xmlns="http://www.w3.org/2000/svg" role="img" aria-labelledby="bands-title">',
         '<title id="bands-title">A frequency scale from 100 kilohertz up to light. Marked on it: 125 kilohertz, 13.56 megahertz, 433, 868 and 915 megahertz, 2.4 gigahertz, and far above a break, infrared at 940 nanometres.</title>']
    # the scale: one stroke from the bottom to 10 GHz, a break, and a short stretch for light
    top, light = y(1e10), 46
    o.append('<g class="lyr lyr--1">')
    o.append(f'<path d="M{AX} {f(Y0)}V{f(top)}"/>')
    o.append(f'<path d="M{AX - 6} {f(top - 8)}l12 -5M{AX - 6} {f(top - 14)}l12 -5"/>')
    o.append(f'<path d="M{AX} {f(top - 20)}V{light - 12}"/>')
    for d, name in enumerate(('100 kHz', '1 MHz', '10 MHz', '100 MHz', '1 GHz', '10 GHz')):
        yy = Y0 - DEC * d
        o.append(f'<path d="M{AX - 12} {f(yy)}H{AX}"/>')
        o.append(f'<text x="{AX - 20}" y="{f(yy + 4)}" text-anchor="end">{name}</text>')
        if d < 5:
            o.append('<path class="is-2" d="' + ''.join(f'M{AX - (8 if k == 5 else 5)} {f(yy - DEC * math.log10(k))}H{AX}' for k in range(2, 10)) + '"/>')
    o.append(f'<text x="{AX - 20}" y="{light + 4}" text-anchor="end">Light</text>')
    o.append('</g>')

    def mark(part, yy, name, band, glyph, y2=None):
        """A band: a tick on the scale (or a bracket from yy to y2), a leader, its name and its frequency, and its antenna."""
        s = f'<g class="lyr lyr--2" data-part="{part}">'
        ym = yy if y2 is None else (yy + y2) / 2
        if y2 is None:
            s += f'<path d="M{AX} {f(yy)}H{AX + 14}"/>'
        else:
            s += f'<path d="M{AX} {f(yy)}H{AX + 8}V{f(y2)}H{AX}"/>'
        s += f'<path class="is-2" d="M{AX + (14 if y2 is None else 8)} {f(ym)}H{AX + 34}"/>'
        s += f'<text class="is-name" x="{AX + 42}" y="{f(ym - 2)}">{name}</text><text x="{AX + 42}" y="{f(ym + 12)}">{band}</text>'
        s += f'<g transform="translate(396 {f(ym)})">{glyph}</g></g>'
        return s

    coil = ''.join(f'<circle{" class=\"is-2\"" if i % 2 else ""} r="{r}"/>' for i, r in enumerate((15, 11.5, 8, 4.5)))
    spiral = '<path d="M-15 15V-15H15V15H-10V-10H10V10H-5V-5H5V5H0"/>'
    spring = '<path d="M-17 6V-2' + 'a3.4 5 0 0 1 6.8 0' * 5 + '"/><path class="is-2" d="M-17 6H17"/>'
    meander = '<path d="M-16 8V-6h6v8h6v-8h6v8h6v-8h6v14"/><path class="is-2" d="M-16 8H18"/>'
    emitter = '<path d="M-5 8V0a5 5 0 0 1 10 0V8Z"/><path class="is-2" d="M-8 -9a11 11 0 0 1 16 0M-12 -14a17 17 0 0 1 24 0"/>'
    o.append(mark('rfid', y(125e3), 'RFID', '125 kHz', coil))
    o.append(mark('nfc', y(13.56e6), 'NFC', '13.56 MHz', spiral))
    o.append(mark('subghz', y(433.92e6), 'Sub-GHz', '433 / 868 / 915 MHz', spring, y2=y(915e6)))
    o.append(mark('zigbee', y(2.4e9), 'Bluetooth LE / Zigbee', '2.4 GHz', meander))
    o.append(mark('infrared', light, 'Infrared', '940 nm', emitter))
    o.append('</svg>')
    open(os.path.join(OUT, 'bands.svg'), 'w', newline='\n').write('\n'.join(o) + '\n')
    print('bands.svg', sum(len(x) for x in o))


# ---------------------------------------------------------------- the copper
def copper(k=6.0, margin=4.0):
    d = B.load()
    X = lambda x: (x + margin) * k
    Y = lambda yy: (B.H + margin - yy) * k
    W, H = (B.W + 2 * margin) * k, (B.H + 2 * margin) * k
    o = [f'<svg class="rd-draw" viewBox="0 0 {f(W)} {f(H)}" xmlns="http://www.w3.org/2000/svg" role="img" aria-labelledby="copper-title">',
         '<title id="copper-title">The copper of the board: the traces of the parts side over the traces of the far side.</title>']
    o.append('<g class="lyr lyr--1">')
    o.append(f'<path d="M{f(X(0))} {f(Y(B.H))}H{f(X(B.W))}V{f(Y(0))}H{f(X(0))}Z"/>')
    for x, yy, dia in d['holes']:
        o.append(f'<circle cx="{f(X(x))}" cy="{f(Y(yy))}" r="{f(dia / 2 * k)}"/>')
    # where copper is kept away, for the antennas
    root = ET.parse(B.BRD).getroot()
    seen = set()
    for r in root.findall('.//board/plain/rectangle'):
        box = tuple(float(r.get(a)) for a in ('x1', 'y1', 'x2', 'y2'))
        if box in seen:
            continue
        seen.add(box)
        x1, y1, x2, y2 = box
        o.append(f'<path class="is-dash" d="M{f(X(x1))} {f(Y(y2))}H{f(X(x2))}V{f(Y(y1))}H{f(X(x1))}Z"/>')
    o.append('</g>')

    def layer(nets, cls, lyr):
        o.append(f'<g class="lyr lyr--{lyr}">')
        n = 0
        for net in sorted(nets):
            runs = B.chains(nets[net])
            dd = ''.join('M' + 'L'.join(f'{f(X(x))} {f(Y(yy))}' for x, yy in run) for run in runs)
            o.append(f'<path{cls} d="{dd}"/>')
            n += len(runs)
        o.append('</g>')
        return n

    nb = layer(d['bottom'], ' class="is-2"', 2)
    nt = layer(d['top'], '', 3)
    o.append('</svg>')
    text = '\n'.join(o) + '\n'
    open(os.path.join(OUT, 'copper.svg'), 'w', newline='\n').write(text)
    print('copper.svg', len(text), 'bytes;', nt, 'runs on the parts side,', nb, 'on the far side')


if __name__ == '__main__':
    bands()
    if os.path.exists(B.BRD):
        copper()
    else:
        print('no board file at', B.BRD, '- set FOX_ONE_BRD; copper.svg is left as it is')
