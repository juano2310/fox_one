"""Turn the wolf logo into printable line art for the case face.

The logo is a low-poly head: about 250 flat facets in nine greys. For a
single-colour print the greys are merged into a few tone groups, facets too
small to print join the neighbour they share the longest edge with, and a
groove then runs along every facet edge that separates two groups and around
the silhouette. The black parts of the logo (eyes, nose, inner ears) are sunk
whole. One half is mirrored so the art is exactly symmetric.

Output: wolf_art.json, millimetres, centred on the head, y up:
  outline - silhouette polygon;  facets - islands left standing inside it.

  python wolf_art.py [head height mm] [source png]

The source is the logo mark on a transparent background, 2048 px square
(wolf_source_2048.png here is assets/logo/wolf.svg rendered that way).
Needs: opencv-python, numpy, pillow, shapely.
"""
import json, os, sys
from collections import defaultdict
import cv2, numpy as np
from PIL import Image, ImageDraw
from shapely.geometry import Polygon

Image.MAX_IMAGE_PIXELS = None
HERE = os.path.dirname(os.path.abspath(__file__))
HEIGHT_MM = float(sys.argv[1]) if len(sys.argv) > 1 else 43.0   # of the logo itself; the outline groove adds 0.6 all round
SOURCE = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, 'wolf_source_2048.png')
SIDE = 'R'                                # which half of the logo is mirrored
GROUPS = [1, 1, 2, 2, 3, 3, 3, 4, 4]      # the logo's nine greys, light to dark, merged into four tone groups;
                                          # more groups give more lines (try [1, 1, 2, 2, 3, 3, 4, 5, 5])
GROOVE_MM = 0.60          # line width
MIN_REGION_MM2 = 4.0      # smaller tone regions join a neighbour
MIN_BLACK_MM2 = 0.8
MIN_ISLAND_MM2 = 2.2      # smaller islands would not stick to the bed on the first layer
BLACK, PANEL = 99, 98
MAX_SUNK_MM2 = 15.0       # black parts larger than this are outlined instead of sunk

N = 2048
im = Image.open(SOURCE).convert('RGBA').resize((N, N), Image.LANCZOS)
a = np.asarray(im); alpha = a[..., 3]
gray = (0.299 * a[..., 0] + 0.587 * a[..., 1] + 0.114 * a[..., 2]).astype(np.uint8)
inside = alpha > 140
disc = lambda mm, s: cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * int(round(mm * s)) + 1,) * 2)

sil = cv2.morphologyEx(inside.astype(np.uint8), cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (41, 41)))
big = max(cv2.findContours(sil, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)[0], key=cv2.contourArea)
sil = np.zeros((N, N), np.uint8); cv2.drawContours(sil, [big], -1, 1, cv2.FILLED)   # no holes: eyes and ears are handled as black parts
ys, xs = np.nonzero(sil)
S = (ys.max() - ys.min()) / HEIGHT_MM                      # px per mm
cx = int(round((xs.min() + xs.max()) / 2)); cy = (ys.min() + ys.max()) / 2

# 1. Facets: connected areas of one exact tone. fid = facet id per pixel.
tones = np.array([0xfc, 0xea, 0xd6, 0xbe, 0x9f, 0x92, 0x7c, 0x57, 0x35])
dist = np.abs(gray[..., None].astype(int) - tones[None, None, :])
q, exact = dist.argmin(axis=2), (dist.min(axis=2) <= 6) & inside
fid = np.zeros((N, N), np.int32); label = {}; nxt = 1
def add(mask, g, min_mm2):
    global nxt
    n, cc, st, _ = cv2.connectedComponentsWithStats(mask.astype(np.uint8), connectivity=4)
    remap = np.zeros(n, np.int32)
    for i in range(1, n):
        if st[i, cv2.CC_STAT_AREA] >= min_mm2 * S * S:
            remap[i] = nxt; label[nxt] = g; nxt += 1
    np.copyto(fid, remap[cc], where=remap[cc] > 0)
for t in range(9):
    add((q == t) & exact, GROUPS[t], 0.05)
blk = cv2.morphologyEx(((fid == 0) & (sil > 0)).astype(np.uint8), cv2.MORPH_OPEN, disc(0.20, S))
n, cc, st, _ = cv2.connectedComponentsWithStats(blk, connectivity=4)
wide = np.isin(cc, [i for i in range(1, n) if st[i, cv2.CC_STAT_AREA] > MAX_SUNK_MM2 * S * S])
add(blk & ~wide, BLACK, 0.3)      # eyes, nose, mouth: sunk whole
add(wide, PANEL, 0.3)             # inner ears: too wide to bridge cleanly face-down, so drawn as an outlined panel

# 2. Mirror one half, then give the thin black strokes between facets to the nearest facet.
OFF = 100000
w = min(cx, N - 1 - cx)
if SIDE == 'R':
    src = fid[:, cx + w:cx:-1]; fid[:, cx - w:cx] = np.where(src > 0, src + OFF, 0); sil[:, cx - w:cx] = sil[:, cx + w:cx:-1]
else:
    src = fid[:, cx - 1:cx - w - 1:-1]; fid[:, cx + 1:cx + w + 1] = np.where(src > 0, src + OFF, 0); sil[:, cx + 1:cx + w + 1] = sil[:, cx - 1:cx - w - 1:-1]
for f in list(label): label[f + OFF] = label[f]
_, lab = cv2.distanceTransformWithLabels((fid == 0).astype(np.uint8), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
lut = np.zeros(lab.max() + 1, np.int32); z = fid > 0; lut[lab[z]] = fid[z]
fid = np.where(sil > 0, lut[lab], 0)

# 3. Facet graph: areas, how thin each facet is, shared edge lengths.
ids, area_px = np.unique(fid[fid > 0], return_counts=True); area = dict(zip(ids.tolist(), (area_px / S / S).tolist()))
bnd = np.zeros((N, N), bool)
bnd[:, 1:] |= fid[:, 1:] != fid[:, :-1]; bnd[:, :-1] |= fid[:, 1:] != fid[:, :-1]
bnd[1:, :] |= fid[1:, :] != fid[:-1, :]; bnd[:-1, :] |= fid[1:, :] != fid[:-1, :]
dt = cv2.distanceTransform((~bnd & (fid > 0)).astype(np.uint8), cv2.DIST_L2, 3)
inr = np.zeros(int(fid.max()) + 1, np.float32); np.maximum.at(inr, fid.ravel(), dt.ravel()); inr /= S
border = defaultdict(float)
for A, B in ((fid[:, 1:], fid[:, :-1]), (fid[1:, :], fid[:-1, :])):
    m = (A != B) & (A > 0) & (B > 0)
    pa, pb = A[m].astype(np.int64), B[m].astype(np.int64)
    k, c = np.unique(np.minimum(pa, pb) * 1000003 + np.maximum(pa, pb), return_counts=True)
    for kk, n in zip(k.tolist(), c.tolist()):
        border[(kk // 1000003, kk % 1000003)] += n / S
nbr = defaultdict(dict)
for (p, r), L in border.items(): nbr[p][r] = L; nbr[r][p] = L

def regions():
    seen, out = set(), []
    for f in area:
        if f in seen: continue
        comp, stack = [], [f]; seen.add(f)
        while stack:
            u = stack.pop(); comp.append(u)
            for v in nbr[u]:
                if v not in seen and label[v] == label[u]: seen.add(v); stack.append(v)
        out.append(comp)
    return out
def best_neighbour(members):
    ms, tally = set(members), defaultdict(float)
    for u in members:
        for v, L in nbr[u].items():
            if v not in ms and label[v] != label[u]: tally[label[v]] += L
    ok = {g: L for g, L in tally.items() if g not in (BLACK, PANEL)} or tally
    return max(ok, key=ok.get) if ok else None

# 4. Slivers take the side they touch most; small regions join their main neighbour.
for _ in range(2):
    for f in sorted(area, key=area.get):
        if label[f] not in (BLACK, PANEL) and inr[f] < 0.32:
            own = sum(L for v, L in nbr[f].items() if label[v] == label[f])
            tally = defaultdict(float)
            for v, L in nbr[f].items():
                if label[v] not in (label[f], BLACK, PANEL): tally[label[v]] += L
            if tally and max(tally.values()) > own: label[f] = max(tally, key=tally.get)
for _ in range(400):
    small = [(sum(area[u] for u in c), c) for c in regions()]
    small = [(A, c) for A, c in small if A < (MIN_BLACK_MM2 if label[c[0]] == BLACK else MIN_REGION_MM2)]
    if not small: break
    A, c = min(small, key=lambda t: t[0]); g = best_neighbour(c)
    if g is None: break
    for u in c: label[u] = g

# 5. Grooves: borders between groups, the silhouette edge, and the black parts.
lutg = np.zeros(int(fid.max()) + 1, np.uint8)
for f, g in label.items():
    if f <= fid.max(): lutg[f] = g
G = lutg[fid]
edge = np.zeros((N, N), np.uint8)
edge[:, 1:] |= ((G[:, 1:] != G[:, :-1]) & (G[:, 1:] > 0) & (G[:, :-1] > 0)).astype(np.uint8)
edge[1:, :] |= ((G[1:, :] != G[:-1, :]) & (G[1:, :] > 0) & (G[:-1, :] > 0)).astype(np.uint8)
groove = cv2.dilate(edge, disc(GROOVE_MM / 2, S))
sil_out = cv2.dilate(sil, disc(GROOVE_MM, S))               # the outline groove runs just outside the logo's edge,
groove |= ((sil_out > 0) & (sil == 0)).astype(np.uint8)      # so thin rims such as the ear edges survive
groove |= (G == BLACK).astype(np.uint8)
land = ((sil > 0) & (groove == 0)).astype(np.uint8)
land = cv2.morphologyEx(land, cv2.MORPH_OPEN, disc(0.35, S))  # islands at least 0.7 mm wide everywhere

to_mm = lambda pts: [((x - cx) / S, -(y - cy) / S) for x, y in pts]
def vec(mask, eps):
    out = []
    for c in cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)[0]:
        p = cv2.approxPolyDP(c, eps * S, True)[:, 0, :]
        if len(p) >= 3:
            g = Polygon(to_mm(p)).buffer(0)
            if g.geom_type == 'Polygon' and not g.is_empty: out.append(g)
    return out
outline = max(vec(sil_out, 0.10), key=lambda p: p.area)
limit = outline.buffer(-GROOVE_MM + 0.05, join_style=2)
final, taken = [], None
for p in sorted(vec(land, 0.07), key=lambda p: -p.area):
    p = p.intersection(limit)
    if taken is not None:
        p = p.difference(taken.buffer(GROOVE_MM - 0.10, join_style=2))
    for r in ([p] if p.geom_type == 'Polygon' else list(getattr(p, 'geoms', []))):
        if r.geom_type == 'Polygon' and r.area >= MIN_ISLAND_MM2 and not r.buffer(-0.35).is_empty:
            r = Polygon(r.exterior); final.append(r); taken = r if taken is None else taken.union(r)
coords = lambda p: [[round(x, 3), round(y, 3)] for x, y in list(p.exterior.coords)[:-1]]
json.dump(dict(height=HEIGHT_MM, groove=GROOVE_MM, outline=coords(outline), facets=[coords(p) for p in final]),
          open(os.path.join(HERE, 'wolf_art.json'), 'w'))
g_area = outline.area - sum(p.area for p in final)
gaps = [final[i].distance(final[j]) for i in range(len(final)) for j in range(i + 1, len(final)) if final[i].distance(final[j]) < 2]
print(f'{HEIGHT_MM} mm tall x {outline.bounds[2]-outline.bounds[0]:.1f} wide; outline {len(outline.exterior.coords)-1} pts; '
      f'{len(final)} islands ({sum(len(p.exterior.coords)-1 for p in final)} pts); groove {g_area:.0f} of {outline.area:.0f} mm2; '
      f'closest islands {min(gaps):.2f} mm apart; smallest island {min(p.area for p in final):.1f} mm2')

P = 16; W = int((outline.bounds[2] - outline.bounds[0] + 8) * P); H = int((HEIGHT_MM + 8) * P)
def draw(bg, line):
    img = Image.new('RGB', (W, H), bg); d = ImageDraw.Draw(img)
    T = lambda pts: [(W / 2 + x * P, H / 2 - y * P) for x, y in pts]
    d.polygon(T(outline.exterior.coords), fill=line)
    for p in final: d.polygon(T(p.exterior.coords), fill=bg)
    return img
sheet = Image.new('RGB', (W * 2, H), (10, 10, 9))
sheet.paste(draw((26, 26, 25), (6, 6, 6)), (0, 0)); sheet.paste(draw((14, 14, 13), (242, 241, 236)), (W, 0))
os.makedirs(os.path.join(HERE, 'build'), exist_ok=True)
sheet.save(os.path.join(HERE, 'build', 'wolf_art_preview.png'))
