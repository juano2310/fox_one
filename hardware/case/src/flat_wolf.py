"""The wolf logo (wolf_mark.svg) flattened into plain filled shapes.

The logo paints 320 stroked outlines first and 258 filled facets over them. Here every outline becomes a
filled shape (its stroke expanded), the paint order is applied, and only what shows is kept: one
non-overlapping shape per colour, no strokes, no overlaps. Coordinates stay in the logo's own units.

  flat_wolf() -> list of (colour '#RRGGBB', shapely geometry), and how long it took
"""
import os, re, time
import numpy as np
import xml.etree.ElementTree as ET
from svgpathtools import parse_path
from shapely.geometry import Polygon, LineString, LinearRing, Point, MultiPolygon
from shapely.ops import unary_union
from shapely import affinity

HERE = os.path.dirname(os.path.abspath(__file__))
STEP = 0.25          # logo units between points along a curve (the logo is 1024 units; 0.25 is about 0.008 mm on the case)
TOL = 0.06           # simplification tolerance, logo units

def _pts(seg):
    n = max(1, int(np.ceil(sum(abs(seg.point(t1) - seg.point(t0)) for t0, t1 in zip(np.linspace(0, 1, 8)[:-1], np.linspace(0, 1, 8)[1:])) / STEP)))
    return [seg.point(t) for t in np.linspace(0, 1, n + 1)[:-1]]

def _subpaths(d):
    out = []
    path = parse_path(d)
    for sp in path.continuous_subpaths():
        if len(sp) == 0:
            continue
        pts = [p for seg in sp for p in _pts(seg)] + [sp[-1].end]
        xy = [(p.real, p.imag) for p in pts]
        closed = sp.isclosed()
        out.append((xy, closed))
    return out

def _fill_geom(d):
    g = None
    for xy, _ in _subpaths(d):
        if len(xy) < 3:
            continue
        r = Polygon(xy).buffer(0)
        g = r if g is None else g.symmetric_difference(r)
    return g

def _stroke_geom(d, width):
    parts = []
    for xy, closed in _subpaths(d):
        if len(xy) < 2:
            continue
        if closed and len(xy) >= 4:
            parts.append(LinearRing(xy).buffer(width / 2, join_style=2, mitre_limit=4.0))
        else:
            parts.append(LineString(xy).buffer(width / 2, cap_style=2, join_style=2, mitre_limit=4.0))
    return unary_union(parts) if parts else None

def flat_wolf(src=os.path.join(HERE, 'wolf_mark.svg')):
    t0 = time.time()
    root = ET.parse(src).getroot()
    layers = []                                   # paint order: (colour, geometry)
    def walk(el, style):
        st = dict(style)
        for k in ('fill', 'stroke', 'stroke-width'):
            if k in el.attrib:
                st[k] = el.attrib[k]
        tag = el.tag.split('}')[-1]
        if tag == 'path':
            d = el.attrib['d']
            if st.get('stroke', 'none') != 'none':
                g = _stroke_geom(d, float(st.get('stroke-width', 1)))
                if g is not None and not g.is_empty:
                    layers.append((st['stroke'].upper(), g))
            if st.get('fill', 'black') != 'none':
                g = _fill_geom(d)
                if g is not None and not g.is_empty:
                    layers.append((st.get('fill', '#000000').upper(), g))
        elif tag == 'ellipse':
            e = affinity.scale(Point(float(el.attrib.get('cx', 0)), float(el.attrib.get('cy', 0))).buffer(1, 64),
                               float(el.attrib['rx']), float(el.attrib['ry']))
            m = re.match(r'translate\(([-\d.]+),([-\d.]+)\)\s*rotate\(([-\d.]+)\)', el.attrib.get('transform', ''))
            if m:
                e = affinity.translate(affinity.rotate(e, float(m.group(3)), origin=(0, 0)), float(m.group(1)), float(m.group(2)))
            if st.get('fill', 'black') != 'none':
                layers.append((st.get('fill', '#000000').upper(), e))
        for ch in el:
            walk(ch, st)
    walk(root, {})
    # keep what shows: from the top layer down, each layer keeps only what nothing above it covers
    shown, covered = {}, None
    for colour, g in reversed(layers):
        vis = g if covered is None else g.difference(covered)
        covered = g if covered is None else covered.union(g)
        if not vis.is_empty:
            shown.setdefault(colour, []).append(vis)
    out = []
    for colour, gs in shown.items():
        u = unary_union(gs).simplify(TOL, preserve_topology=True)
        polys = [p for p in (u.geoms if hasattr(u, 'geoms') else [u]) if p.geom_type == 'Polygon' and p.area > 0.02]
        if polys:
            out.append((colour, MultiPolygon(polys)))
    return out, len(layers), time.time() - t0
