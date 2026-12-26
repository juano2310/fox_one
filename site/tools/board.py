"""Reads the board's EAGLE file: outline, parts, pads, silk and copper, all in millimetres with the origin at the
board's lower left corner, as the case model has them."""
import math
import xml.etree.ElementTree as ET
from collections import defaultdict

from paths import BRD

W, H = 70.0, 89.0


def _rot(e):
    r = e.get('rot') or 'R0'
    return float(r.lstrip('MSR') or 0)


def _place(x, y, ex, ey, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return ex + x * c - y * s, ey + x * s + y * c


def load():
    """{'pads': [(x0, y0, x1, y1, part)], 'holes': [(x, y, d)], 'silk': [((x, y), (x, y))],
        'top': {net: [segment]}, 'bottom': {net: [segment]}, 'vias': [(x, y, net)], 'drills': [(x, y, d)]}"""
    root = ET.parse(BRD).getroot()
    board = root.find('.//board')
    packs = {p.get('name'): p for p in board.findall('.//libraries/library/packages/package')}
    out = {'pads': [], 'holes': [], 'silk': [], 'top': defaultdict(list), 'bottom': defaultdict(list), 'vias': [], 'drills': []}
    for h in board.findall('plain/hole'):
        out['holes'].append((float(h.get('x')), float(h.get('y')), float(h.get('drill'))))
    for e in board.findall('elements/element'):
        ex, ey, deg = float(e.get('x')), float(e.get('y')), _rot(e)
        for it in packs[e.get('package')]:
            if it.tag == 'smd' and it.get('layer') == '1':
                x, y = _place(float(it.get('x')), float(it.get('y')), ex, ey, deg)
                dx, dy = float(it.get('dx')), float(it.get('dy'))
                if round((deg + _rot(it)) / 90) % 2:
                    dx, dy = dy, dx
                out['pads'].append((x - dx / 2, y - dy / 2, x + dx / 2, y + dy / 2, e.get('name')))
            elif it.tag == 'pad':
                x, y = _place(float(it.get('x')), float(it.get('y')), ex, ey, deg)
                d = float(it.get('diameter') or float(it.get('drill')) * 1.8)
                out['pads'].append((x - d / 2, y - d / 2, x + d / 2, y + d / 2, e.get('name')))
                out['drills'].append((x, y, float(it.get('drill'))))
            elif it.tag == 'wire' and it.get('layer') == '21':
                a = _place(float(it.get('x1')), float(it.get('y1')), ex, ey, deg)
                b = _place(float(it.get('x2')), float(it.get('y2')), ex, ey, deg)
                out['silk'].append((a, b))
    for s in board.findall('signals/signal'):
        net = s.get('name')
        for w in s.findall('wire'):
            seg = ((float(w.get('x1')), float(w.get('y1'))), (float(w.get('x2')), float(w.get('y2'))), float(w.get('width')))
            if w.get('layer') == '1':
                out['top'][net].append(seg)
            elif w.get('layer') == '16':
                out['bottom'][net].append(seg)
        for v in s.findall('via'):
            out['vias'].append((float(v.get('x')), float(v.get('y')), net))
    return out


def chains(segments):
    """Join segments that share an end into runs, so a trace is one stroke."""
    key = lambda p: (round(p[0], 3), round(p[1], 3))
    ends = defaultdict(list)
    for i, (a, b, *_) in enumerate(segments):
        ends[key(a)].append(i)
        ends[key(b)].append(i)
    used = [False] * len(segments)
    runs = []

    def grow(run):
        while True:
            tip = key(run[-1])
            nxt = [i for i in ends[tip] if not used[i]]
            if not nxt:
                return
            i = nxt[0]
            used[i] = True
            a, b = segments[i][0], segments[i][1]
            run.append(b if key(a) == tip else a)

    # start at loose ends, so a run goes from one end of a trace to the other
    order = sorted(range(len(segments)), key=lambda i: min(len(ends[key(segments[i][0])]), len(ends[key(segments[i][1])])))
    for i in order:
        if used[i]:
            continue
        used[i] = True
        a, b = segments[i][0], segments[i][1]
        run = [a, b] if len(ends[key(a)]) <= len(ends[key(b)]) else [b, a]
        grow(run)
        run.reverse()
        grow(run)
        runs.append(run)
    return runs
