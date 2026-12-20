#!/usr/bin/env python3
"""Fox One case: the artwork that is UV printed on the flat face.

The face is laid out like a Fox screen, in the style's own tokens: a top bar with the wordmark,
the wolf mark as the hero, legends in uppercase mono, a table closed by hairline rules. Every
legend sits where the thing it names really is: the wolf is over the NFC antenna, the corner
marks are the antenna's outline, the ticks on the top edge are the IR LED and receiver, the
words next to the four holes name the light pipes and pinholes.

  python uv_art.py [output folder]        (default: ../uv)

Reads face.json (written by fox_case.py) so the artwork follows the model.
Writes, all at true size (the page is the case's outline, 74.8 x 104.8 mm):
  fox_case_uv_color.png   the print, transparent background, 1200 dpi
  fox_case_uv_white.png   white-ink layer: black = lay white
  fox_case_uv_gloss.png   optional clear-coat layer: black = gloss. The wolf, plus a ghost of the board
                          that lies under the face (parts and antennas at their true positions),
                          which only shows when light rakes across the matt face
  fox_case_uv.svg / .pdf  the same artwork, text as outlines
Needs: pillow, numpy, opencv-python, fonttools, uharfbuzz, and rsvg-convert on the path.
"""
import base64, io, json, os, subprocess, sys
import cv2, numpy as np
import uharfbuzz as hb
from PIL import Image
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.boundsPen import BoundsPen

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(HERE), 'uv')
BUILD = os.path.join(HERE, 'build')
os.makedirs(OUT, exist_ok=True); os.makedirs(BUILD, exist_ok=True)
F = json.load(open(os.path.join(HERE, 'face.json')))
X0, X1, Y0, Y1 = F['X0'], F['X1'], F['Y0'], F['Y1']
W, H = X1 - X0, Y1 - Y0

# ----------------------------------------------------------------------------
# The Fox tokens (docs/DESIGN.md)
# ----------------------------------------------------------------------------
TEXT, MUTED, FAINT, LINE = '#F2F1EC', '#8E8D86', '#56554F', '#2A2A27'
PX = 0.22                          # one logical pixel of the type scale, in mm: the face is a 340 x 476 px screen
HAIR = 1 * PX                      # every rule
MARGIN = 24 * PX                   # page margin: text stays inside it, rules run past it
EDGE = 1.4                         # rules stop this far from the outer edge (the flat part starts at 1.2)
RULE = FAINT                       # rules are `line` on a screen; printed on black plastic that vanishes, so one step up
FONT_DIR = os.path.join(HERE, 'fonts')
STYLE = {                          # family file, size px, tracking px, uppercase
    'wordmark': ('Inter-Bold-subset.otf', 15, 3.2, True),
    'label':    ('RobotoMono-Medium-subset.ttf', 11, 1.6, True),
    'mono':     ('RobotoMono-Regular-subset.ttf', 14, 0.0, False),
}
DPI = 1200
WHITE_CHOKE = 0.03                 # the white layer is pulled in this much so it never peeks out, mm
GHOST = True                       # put the board's ghost in the gloss layer (False: gloss on the wolf only)
GHOST_LINE = 0.25                  # its line width, mm
NOT_FITTED = ('AE1', 'AE2', 'C45', 'J4', 'J5', 'J6', 'U7')     # left off the board as built, so left out of the ghost

# ----------------------------------------------------------------------------
# Layout (board coordinates, mm: x right, y up, origin at the board's bottom-left corner)
# ----------------------------------------------------------------------------
XL, XR = X0 + MARGIN, X1 - MARGIN                  # text column
BAR_RULE_Y = Y1 - EDGE - 32 * PX                   # top bar: 32 px here (52 on a phone)
WOLF_H = 28.0                                      # the hero mark
NFC = F['NFC_ZONE']
WOLF_C = (35.0, (NFC[1] + NFC[3]) / 2 + 1.1)       # on the NFC antenna, nudged so its clear space misses the bar and the LED
BRACKET = 16 * PX                                  # arm length of the antenna's corner marks
TICK = 8 * PX                                      # IR and port ticks
GAP = 8 * PX                                       # dot to label, as in a status tag
TABLE_TOP = 23.0                                   # first rule of the table
ROW = 20 * PX                                      # row pitch
PORT_Y = (F['USB_Y'] + F['SD_Y']) / 2              # USB-C is at 31 and microSD at 32: one line for both, 0.5 off each centre
BANDS = [('433 / 868 / 915 MHz', 'Sub-GHz'), ('13.56 MHz', 'NFC'), ('125 kHz', 'RFID'),
         ('940 nm', 'Infrared'), ('2.4 GHz', 'Bluetooth LE')]

# ----------------------------------------------------------------------------
# Drawing: everything becomes a filled shape, so the same list gives colour, white and gloss
# ----------------------------------------------------------------------------
items = []       # dicts: svg (element text with {fill}), fill, box (x0, y0, x1, y1 in board mm), what
sx = lambda x: x - X0
sy = lambda y: Y1 - y

_fonts = {}
def _font(name):
    if name not in _fonts:
        path = os.path.join(FONT_DIR, name)
        tt = TTFont(path)
        _fonts[name] = (tt, tt.getGlyphSet(), hb.Font(hb.Face(hb.Blob.from_file_path(path))), tt['head'].unitsPerEm)
    return _fonts[name]

def text(x, y, s, style, fill, anchor='start', what=None):
    """Sets one line with its baseline at y. Returns its box. Text is shaped (kerning on) and drawn as outlines."""
    name, size_px, track_px, upper = STYLE[style]
    tt, glyphs, font, upm = _font(name)
    s = s.upper() if upper else s
    size, track = size_px * PX, track_px * PX
    buf = hb.Buffer(); buf.add_str(s); buf.guess_segment_properties()
    hb.shape(font, buf, {'kern': True, 'liga': False})
    k = size / upm
    pen_x, run = 0.0, []
    for info, pos in zip(buf.glyph_infos, buf.glyph_positions):
        run.append((tt.getGlyphName(info.codepoint), pen_x + pos.x_offset * k))
        pen_x += pos.x_advance * k + track
    width = pen_x - track
    x_start = x - (width if anchor == 'end' else width / 2 if anchor == 'middle' else 0)
    d, bp = [], BoundsPen(glyphs)
    for g, gx in run:
        t = (k, 0, 0, -k, sx(x_start + gx), sy(y))          # font units to page mm, y flipped
        p = SVGPathPen(glyphs, ntos=lambda v: f'{v:.4f}'.rstrip('0').rstrip('.'))
        glyphs[g].draw(TransformPen(p, t)); d.append(p.getCommands())
        glyphs[g].draw(TransformPen(bp, (k, 0, 0, k, x_start + gx, y)))
    b = bp.bounds or (x_start, y, x_start + width, y)
    items.append(dict(svg=f'<path d="{" ".join(d)}" fill="{{fill}}"/>', fill=fill, box=b, what=what or f'text "{s}"',
                      cap=tt['OS/2'].sCapHeight * k))
    return b

def cap(style):
    name, size_px, _, _ = STYLE[style]
    tt = _font(name)[0]
    return tt['OS/2'].sCapHeight / tt['head'].unitsPerEm * size_px * PX

def rect(x0, y0, x1, y1, fill, what):
    items.append(dict(svg=f'<rect x="{sx(x0):.4f}" y="{sy(y1):.4f}" width="{x1 - x0:.4f}" height="{y1 - y0:.4f}" fill="{{fill}}"/>',
                      fill=fill, box=(x0, y0, x1, y1), what=what))

def hrule(y, x0=None, x1=None, fill=RULE, what='rule'):
    rect(X0 + EDGE if x0 is None else x0, y - HAIR / 2, X1 - EDGE if x1 is None else x1, y + HAIR / 2, fill, what)

def vrule(x, y0, y1, fill, what):
    rect(x - HAIR / 2, y0, x + HAIR / 2, y1, fill, what)

# ---- the wolf: the logo itself, untouched, cropped to the head
src = Image.open(os.path.join(HERE, 'wolf_source_2048.png')).convert('RGBA')
a = np.asarray(src)
ys, xs = np.nonzero(a[..., 3] > 20)
head = src.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
WOLF_W = WOLF_H * head.width / head.height
wolf_box = (WOLF_C[0] - WOLF_W / 2, WOLF_C[1] - WOLF_H / 2, WOLF_C[0] + WOLF_W / 2, WOLF_C[1] + WOLF_H / 2)
CLEAR = WOLF_W / 4                                   # logo rule: a quarter of the mark's width free on every side
def data_uri(img):
    b = io.BytesIO(); img.save(b, 'PNG'); return 'data:image/png;base64,' + base64.b64encode(b.getvalue()).decode()
alpha = np.asarray(head)[..., 3]
solid = Image.fromarray(np.dstack([np.zeros_like(alpha)] * 3 + [np.where(alpha > 110, 255, 0).astype(np.uint8)]), 'RGBA')
wolf_svg = (f'<image x="{sx(wolf_box[0]):.4f}" y="{sy(wolf_box[3]):.4f}" width="{WOLF_W:.4f}" height="{WOLF_H:.4f}" '
            f'preserveAspectRatio="none" href="{{href}}"/>')

# ---- top bar: wordmark left, the IR end's legend at the true positions of the LED and the receiver
bar_mid = (BAR_RULE_Y + Y1 - EDGE) / 2
base = bar_mid - cap('wordmark') / 2
text(XL, base, 'Fox One', 'wordmark', TEXT)
for x, word in ((F['IR_TX_X'], 'IR TX'), (F['IR_RX_X'], 'IR RX')):
    vrule(x, Y1 - EDGE - TICK, Y1 - EDGE, TEXT, f'{word} tick')
    text(x, base, word, 'label', MUTED, 'middle')
hrule(BAR_RULE_Y)

# ---- NFC: corner marks on the antenna's real outline, the wolf in the middle of it
for cx, dx in ((NFC[0], 1), (NFC[2], -1)):
    for cy, dy in ((NFC[1], 1), (NFC[3], -1)):
        rect(min(cx, cx + dx * BRACKET), cy - HAIR / 2, max(cx, cx + dx * BRACKET), cy + HAIR / 2, MUTED, 'NFC corner')
        rect(cx - HAIR / 2, min(cy, cy + dy * BRACKET), cx + HAIR / 2, max(cy, cy + dy * BRACKET), MUTED, 'NFC corner')
inset = 9 * PX
text(NFC[0] + inset, NFC[3] - inset - cap('label'), 'NFC', 'label', MUTED)
text(NFC[2] - inset, NFC[3] - inset - cap('label'), 'Tap', 'label', MUTED, 'end')

# ---- the four holes: status tags whose dot is the LED itself, and the two pinholes
half = cap('label') / 2
(d1x, d1y), (d2x, d2y) = F['LEDS']
text(d1x + F['PIPE_D'] / 2 + GAP, d1y - half, 'Status', 'label', TEXT)
text(d2x + F['PIPE_D'] / 2 + GAP, d2y - half, 'Charge', 'label', TEXT)
(b1x, b1y), (b2x, b2y) = F['BUTTONS']
text(b1x - F['PIN_D'] / 2 - GAP, b1y - half, 'Boot', 'label', MUTED, 'end')
text(b2x + F['PIN_D'] / 2 + GAP, b2y - half, 'Reset', 'label', MUTED)

# ---- the ports, each a tick on the edge it is behind
rect(X0 + EDGE, PORT_Y - HAIR / 2, X0 + EDGE + TICK, PORT_Y + HAIR / 2, TEXT, 'USB-C tick')
text(XL, PORT_Y - half, 'USB-C', 'label', MUTED)
rect(X1 - EDGE - TICK, PORT_Y - HAIR / 2, X1 - EDGE, PORT_Y + HAIR / 2, TEXT, 'microSD tick')
text(XR, PORT_Y - half, 'microSD', 'label', MUTED, 'end')

# ---- the table: a label, a rule, rows each closed by a rule
text(XL, TABLE_TOP + 7 * PX, 'Bands', 'label', MUTED)
hrule(TABLE_TOP)
for i, (value, name) in enumerate(BANDS):
    top = TABLE_TOP - i * ROW
    b = top - ROW / 2 - cap('mono') / 2
    text(XL, b + (cap('mono') - cap('label')) / 2, f'{i + 1:02d}', 'label', MUTED)
    text(XL + 44 * PX, b, value, 'mono', TEXT)
    text(XR, b + (cap('mono') - cap('label')) / 2, name, 'label', MUTED, 'end')
    hrule(top - ROW)

# ----------------------------------------------------------------------------
# Checks: things a print cannot forgive
# ----------------------------------------------------------------------------
problems = []
flat = (X0 + EDGE - 0.01, Y0 + EDGE - 0.01, X1 - EDGE + 0.01, Y1 - EDGE + 0.01)
holes = [(x, y, F['PIPE_D'] / 2) for x, y in F['LEDS']] + [(x, y, F['PIN_D'] / 2) for x, y in F['BUTTONS']]
clear = (wolf_box[0] - CLEAR, wolf_box[1] - CLEAR, wolf_box[2] + CLEAR, wolf_box[3] + CLEAR)
for it in items:
    x0, y0, x1, y1 = it['box']
    if x0 < flat[0] or y0 < flat[1] or x1 > flat[2] or y1 > flat[3]:
        problems.append(f'{it["what"]} leaves the flat part of the face')
    if 'text' in it['what'] and (x0 < XL - 0.01 or x1 > XR + 0.01) and 'IR' not in it['what']:
        problems.append(f'{it["what"]} leaves the page margin')
    for hx, hy, r in holes:
        dx, dy = max(x0 - hx, 0, hx - x1), max(y0 - hy, 0, hy - y1)
        if (dx * dx + dy * dy) ** 0.5 < r + 0.8:
            problems.append(f'{it["what"]} is within 0.8 mm of a hole')
    if x0 < clear[2] and x1 > clear[0] and y0 < clear[3] and y1 > clear[1]:
        problems.append(f'{it["what"]} is inside the mark\'s clear space')
    if it.get('cap', 9) < 1.5:
        problems.append(f'{it["what"]} is under 1.5 mm cap height')
    if min(x1 - x0, y1 - y0) < 0.2 and 'text' not in it['what']:
        problems.append(f'{it["what"]} is thinner than 0.2 mm')
for i, p in enumerate(items):
    for q in items[i + 1:]:
        if 'text' in p['what'] and 'text' in q['what']:
            a_, b_ = p['box'], q['box']
            if a_[0] < b_[2] + 0.8 and b_[0] < a_[2] + 0.8 and a_[1] < b_[3] + 0.4 and b_[1] < a_[3] + 0.4:
                problems.append(f'{p["what"]} crowds {q["what"]}')
for hx, hy, r in holes:
    if clear[0] < hx < clear[2] and clear[1] - r < hy < clear[3] + r:
        problems.append(f'the hole at ({hx}, {hy}) is inside the mark\'s clear space')

# ----------------------------------------------------------------------------
# Output
# ----------------------------------------------------------------------------
def svg(mode):
    """mode: 'color', or 'ink' (every printed shape solid black, for the white layer), or 'gloss' (the wolf only)."""
    body = []
    if mode != 'gloss':
        for it in items:
            body.append(it['svg'].format(fill=it['fill'] if mode == 'color' else '#000000'))
    body.append(wolf_svg.format(href=data_uri(head if mode == 'color' else solid)))
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W:.3f}mm" height="{H:.3f}mm" viewBox="0 0 {W:.3f} {H:.3f}">\n'
            f'<!-- Fox One case face, true size. Origin: the case\'s outer corner. Made by uv_art.py -->\n' + '\n'.join(body) + '\n</svg>\n')

def raster(mode, path, dpi=DPI):
    tmp = os.path.join(BUILD, f'_uv_{mode}.svg'); open(tmp, 'w').write(svg(mode))
    subprocess.run(['rsvg-convert', '--dpi-x', str(dpi), '--dpi-y', str(dpi), '-o', path, tmp], check=True)
    return Image.open(path).convert('RGBA')

open(f'{OUT}/fox_case_uv.svg', 'w').write(svg('color'))
subprocess.run(['rsvg-convert', '-f', 'pdf', '-o', f'{OUT}/fox_case_uv.pdf', f'{OUT}/fox_case_uv.svg'], check=True)
color = raster('color', f'{OUT}/fox_case_uv_color.png'); color.save(f'{OUT}/fox_case_uv_color.png', dpi=(DPI, DPI))
px = DPI / 25.4
def mask(mode, name, choke):
    m = (np.asarray(raster(mode, os.path.join(BUILD, f'_uv_{mode}.png')))[..., 3] > 127).astype(np.uint8)
    n = int(round(choke * px))
    if n:
        m = cv2.erode(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * n + 1, 2 * n + 1)))
    Image.fromarray(np.where(m > 0, 0, 255).astype(np.uint8), 'L').save(f'{OUT}/{name}', dpi=(DPI, DPI))
    return m
white = mask('ink', 'fox_case_uv_white.png', WHITE_CHOKE)
wolf_solid = mask('gloss', 'fox_case_uv_gloss.png', 0)

# ---- gloss layer: the wolf, and a ghost of what is under the face
def ghost():
    m = np.zeros((color.height, color.width), np.uint8)
    t = max(1, int(round(GHOST_LINE * px)))
    # only in the open part of the face, between the top bar and the table
    ZONE = (X0 + EDGE + 0.4, TABLE_TOP + 0.9, X1 - EDGE - 0.4, BAR_RULE_Y - 0.9)
    Q = lambda x, y: (int(round(sx(x) * px)), int(round(sy(y) * px)))
    def zigzag(x0, y0, x1, y1, pitch):               # a spring or a meander, seen from above
        pts, y, left = [], y0, True
        while y <= y1 + 1e-6:
            pts += [Q(x0 if left else x1, y), Q(x1 if left else x0, y)]; y += pitch; left = not left
        cv2.polylines(m, [np.array(pts, np.int32)], False, 255, t, cv2.LINE_AA)
    for p in json.load(open(os.path.join(HERE, 'board_parts.json'))):
        if p['name'] in NOT_FITTED:
            continue
        if p['y0'] < ZONE[1] or p['y1'] > ZONE[3] or p['x0'] < ZONE[0] or p['x1'] > ZONE[2]:
            continue                                 # whole shapes or none
        big = min(p['x1'] - p['x0'], p['y1'] - p['y0']) >= 2.5
        cv2.rectangle(m, Q(p['x0'], p['y1']), Q(p['x1'], p['y0']), 255, t if big else -1, cv2.LINE_AA)
    for hx, hy in F['HOLES']:
        cv2.circle(m, Q(hx, hy), int(round(2.2 * px)), 255, t, cv2.LINE_AA)
    for k in (1.3, 2.4, 3.5):                        # the NFC antenna's turns, inside the corner marks
        cv2.rectangle(m, Q(NFC[0] + k, NFC[3] - k), Q(NFC[2] - k, NFC[1] + k), 255, t, cv2.LINE_AA)
    zigzag(0.8, 42.0, 5.2, 58.0, 1.6)                # the ESP32's own antenna
    # keep it off everything that is printed in colour, off the holes, and out of the mark's clear space
    ink_now = (np.asarray(Image.open(os.path.join(BUILD, '_uv_ink.png')).convert('RGBA'))[..., 3] > 60).astype(np.uint8)
    n = int(round(0.8 * px))
    block = cv2.dilate(ink_now, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * n + 1, 2 * n + 1)))
    a, b = Q(clear[0], clear[3]), Q(clear[2], clear[1]); block[a[1]:b[1], a[0]:b[0]] = 1
    for hx, hy, r in holes:
        cv2.circle(block, Q(hx, hy), int(round((r + 1.0) * px)), 1, -1)
    edge = np.ones_like(block); a, b = Q(ZONE[0], ZONE[3]), Q(ZONE[2], ZONE[1])
    edge[a[1]:b[1], a[0]:b[0]] = 0
    m[(block > 0) | (edge > 0)] = 0
    m = (m > 127).astype(np.uint8)
    n, cc, st, _ = cv2.connectedComponentsWithStats(m, connectivity=8)          # drop the crumbs the cut-outs leave
    m[np.isin(cc, [i for i in range(1, n) if st[i, cv2.CC_STAT_AREA] < 0.3 * px * px])] = 0
    return m
ghost_m = ghost() if GHOST else np.zeros_like(wolf_solid)
gloss = np.maximum(wolf_solid, ghost_m)
Image.fromarray(np.where(gloss > 0, 0, 255).astype(np.uint8), 'L').save(f'{OUT}/fox_case_uv_gloss.png', dpi=(DPI, DPI))

# a preview on the page colour with the face's outline and holes, and a texture for render.py
S = 24                                                # px per mm
prev = Image.new('RGBA', (int(round(W * S)), int(round(H * S))), (10, 10, 9, 255))
art = color.resize(prev.size, Image.LANCZOS)
g = Image.fromarray(ghost_m * 255, 'L').resize(prev.size, Image.LANCZOS)        # gloss cannot be shown; it is drawn a shade lighter
sheen = Image.new('RGBA', prev.size, (255, 255, 255, 0)); sheen.putalpha(g.point(lambda v: v * 22 // 255))
prev.alpha_composite(sheen)
prev.alpha_composite(art)
tex = Image.new('RGBA', prev.size, (255, 255, 255, 0)); tex.putalpha(g.point(lambda v: v * 30 // 255)); tex.alpha_composite(art); art = tex
art.save(os.path.join(BUILD, 'face_texture.png'))
json.dump(dict(w=art.width, h=art.height), open(os.path.join(BUILD, 'face_texture.json'), 'w'))
open(os.path.join(BUILD, 'face_texture.rgba'), 'wb').write(art.tobytes())
cvp = cv2.cvtColor(np.asarray(prev), cv2.COLOR_RGBA2BGRA)
c, e = F['CORNER'], F['FACE_CHAMFER']
P = lambda x, y: (int(round(sx(x) * S)), int(round(sy(y) * S)))
for ins, col in ((0, (64, 64, 62, 255)), (e, (40, 40, 38, 255))):
    k = c - ins * (2 - 2 ** 0.5)
    pts = [(X0 + ins + k, Y0 + ins), (X1 - ins - k, Y0 + ins), (X1 - ins, Y0 + ins + k), (X1 - ins, Y1 - ins - k),
           (X1 - ins - k, Y1 - ins), (X0 + ins + k, Y1 - ins), (X0 + ins, Y1 - ins - k), (X0 + ins, Y0 + ins + k)]
    cv2.polylines(cvp, [np.array([P(*p) for p in pts], np.int32)], True, col, 2, cv2.LINE_AA)
for (hx, hy, r), col in zip(holes, ((139, 213, 155, 255), (61, 106, 255, 255), (20, 20, 20, 255), (20, 20, 20, 255))):
    cv2.circle(cvp, P(hx, hy), int(round(r * S)), col, -1, cv2.LINE_AA)
cv2.imwrite(os.path.join(BUILD, 'uv_preview.png'), cvp)

ink = white.mean() * 100
print(f'page {W:.1f} x {H:.1f} mm, {color.width} x {color.height} px at {DPI} dpi; wolf {WOLF_W:.1f} x {WOLF_H:.1f} mm, clear space {CLEAR:.1f}')
print(f'gloss layer covers {gloss.mean() * 100:.1f}% of the face (the wolf alone {wolf_solid.mean() * 100:.1f}%)')
print(f'ink covers {ink:.1f}% of the face; {len(items)} shapes; smallest lettering {min(i["cap"] for i in items if "cap" in i):.2f} mm cap height; rules {HAIR:.2f} mm')
print('checks:', 'clear' if not problems else '')
for p in sorted(set(problems)):
    print('   ' + p)
