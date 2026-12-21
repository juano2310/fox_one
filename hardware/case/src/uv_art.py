#!/usr/bin/env python3
"""Fox One case: the artwork that is UV printed on the flat face.

The face is laid out like a Fox screen, in the style's own tokens: a top bar with the IR legend,
the wolf mark as the hero, legends in uppercase mono, a table closed by hairline rules, and the
wordmark in a footer bar. Every legend sits where the thing it names really is: the wolf is over
the NFC antenna, the corner marks are the antenna's outline, the ticks on the top edge are the IR
LED and receiver, the words next to the four holes name the light pipes and pinholes. The face's
outline (with the notch cut round the phone's camera) comes from face.json.

  python uv_art.py [output folder]        (default: ../uv)

Reads face.json (written by fox_case.py) so the artwork follows the model.
Everything that gets printed is pixels, in the same form as the wolf: one transparent RGBA image at
the wolf's own resolution (about 1545 dpi), with the text and lines drawn into it and the wolf copied
in pixel for pixel. There are no vector shapes and no fonts in the print files, because UV printer
software does not treat those the way it treats an image (the first version printed only the wolf).
Writes, all at true size (the page is the case's outline, 74.8 x 104.8 mm), all on one pixel grid:
  fox_case_uv_print.svg   the print: one page holding that one image, placed at true size (also as fox_case_uv.pdf)
  fox_case_uv_color.png   the same image on its own (its dpi tag gives the true size)
  fox_case_uv_white.png   white-ink layer, for printers that need one (the xTool O1 builds its own from the colour)
  fox_case_uv_gloss.png   optional varnish layer: the wolf, plus the ghost of the board that lies under
                          the face (parts, antennas and screw posts at their true positions), which the
                          colour image also prints in the faint grey (GHOST_INK)
  fox_case_uv_vector.svg  the same face as a vector file, for editing: nothing but filled shapes in solid colours. The
                          wolf comes from its own vector art (wolf_mark.svg, see flat_wolf.py) with its
                          outlines expanded into shapes and only the visible parts kept, one shape per colour.
                          No image, stroke, group, transform, mask, font or overlap. Same page, same positions. Do not print these
                          from xTool Studio: it does not lay white ink under vector shapes as it does under an image.
The white and varnish layers are white where the ink goes and transparent elsewhere, the way xTool Studio's
"Print by grayscale" reads them (bright = ink; black or transparent = none).
build/fox_case_uv_vector.svg keeps the text and lines as outlines, for editing only.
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
from shapely.geometry import LineString, Polygon
from shapely.geometry.polygon import orient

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
TEXT = '#FCFCFB'                   # in print, the wolf's own white (a fill in wolf_mark.svg): the printer gives the
                                   # wolf its white, so the text uses exactly the wolf's white. The screen's text
                                   # (#F2F1EC) printed without white beside it.
                                   # MUTED stays the screen's #8E8D86. It came out too dark only while Studio laid no
                                   # white under it; with the white layer (Spot color Ink 1) covering every label and
                                   # line it prints as the darker grey wanted (#BEBEBC, the wolf's light grey, was the
                                   # stopgap: too light once the white printed)
PX = 0.22                          # one logical pixel of the type scale, in mm: the face is a 340 x 476 px screen
HAIR = 0.25                        # every line, mm: the weight of the lettering's strokes (a screen's 1 px is 0.22)
MARGIN = 24 * PX                   # page margin: text stays inside it, rules run past it
EDGE = 1.4                         # rules stop this far from the outer edge (the flat part starts at 1.2)
RULE = MUTED                       # rules are `line` on a screen. On black plastic `line` vanishes and `faint` did not
                                   # print either (second test print), so they take the labels' grey, which does
DARKEST = MUTED                    # nothing printed may be darker than this, the wolf and the board's ghost apart
FONT_DIR = os.path.join(HERE, 'fonts')
WORDMARK_PX = 24                   # the screen's wordmark is 15 px; on the case it is the brand, so it is larger
WORDMARK_TRACK = 3.2 / 15          # its letter spacing as a share of its size (the screen's 3.2 px at 15 px)
STYLE = {                          # family file, size px, tracking px, uppercase
    'wordmark': ('Inter-Bold-subset.otf', WORDMARK_PX, WORDMARK_PX * WORDMARK_TRACK, True),
    'label':    ('RobotoMono-Medium-subset.ttf', 11, 1.6, True),
    'mono':     ('RobotoMono-Regular-subset.ttf', 14, 0.0, False),
}
WHITE_CHOKE = 0.03                 # the white layer is pulled in this much so it never peeks out, mm
GHOST = True                       # draw a ghost of the board that lies under the face: parts, antennas, screw posts
GHOST_INK = True                   # print it in colour too (False: only in the gloss layer, seen in raking light)
GHOST_COLOUR = FAINT               # the style's faint grey, quieter than the labels; it prints once the white layer goes
                                   # under it (the first prints laid no white under anything but the wolf)
GHOST_LINE = 0.25                  # its line width, mm
NOT_FITTED = ('AE1', 'AE2', 'C45', 'J4', 'J5', 'J6', 'U7')     # left off the board as built, so left out of the ghost

# ----------------------------------------------------------------------------
# Layout (board coordinates, mm: x right, y up, origin at the board's bottom-left corner)
# ----------------------------------------------------------------------------
OUTLINE = Polygon(F['OUTLINE'])                    # the case's outline in plan, camera notch included
XL, XR = X0 + MARGIN, X1 - MARGIN                  # text column
BAR_RULE_Y = Y1 - EDGE - 32 * PX                   # top bar: 32 px here (52 on a phone)
WOLF_H = 28.0                                      # the hero mark
NFC = F['NFC_ZONE']
WOLF_C = (35.0, (NFC[1] + NFC[3]) / 2 + 1.1)       # on the NFC antenna, nudged so its clear space misses the bar and the LED
BRACKET = 16 * PX                                  # arm length of the antenna's corner marks
TICK = 8 * PX                                      # IR and port ticks
GAP = 8 * PX                                       # dot to label, as in a status tag
FOOTER_RULE_Y = Y0 + EDGE + 32 * PX               # footer bar, as tall as the top bar: the wordmark lives here
ROW = 19 * PX                                      # row pitch
TABLE_TOP = FOOTER_RULE_Y + 5 * ROW                # first rule of the table; its last rule is the footer's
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
    items.append(dict(svg=f'<path d="{" ".join(d)}" fill="{{fill}}"/>', d=' '.join(d), fill=fill, box=b, what=what or f'text "{s}"',
                      cap=tt['OS/2'].sCapHeight * k))
    return b

def cap(style):
    name, size_px, _, _ = STYLE[style]
    tt = _font(name)[0]
    return tt['OS/2'].sCapHeight / tt['head'].unitsPerEm * size_px * PX

def rect(x0, y0, x1, y1, fill, what):
    items.append(dict(svg=f'<rect x="{sx(x0):.4f}" y="{sy(y1):.4f}" width="{x1 - x0:.4f}" height="{y1 - y0:.4f}" fill="{{fill}}"/>',
                      d=f'M{sx(x0):.4f} {sy(y1):.4f}H{sx(x1):.4f}V{sy(y0):.4f}H{sx(x0):.4f}Z',
                      fill=fill, box=(x0, y0, x1, y1), what=what))

def span(y, inset):
    """Where the face, pulled in by `inset`, starts and ends along the line at height y."""
    face = OUTLINE.buffer(-inset, join_style=2)
    lo, hi = face.bounds[0] - 1, face.bounds[2] + 1
    a, b = lo, hi                                    # both edges of the line must be inside, where the outline slants
    for yy in (y - HAIR / 2, y + HAIR / 2):
        cut = face.intersection(LineString([(lo, yy), (hi, yy)])).bounds
        a, b = max(a, cut[0]), min(b, cut[2])
    return a, b

def hrule(y, x0=None, x1=None, fill=RULE, what='rule'):
    a, b = span(y, EDGE)
    rect(a if x0 is None else x0, y - HAIR / 2, b if x1 is None else x1, y + HAIR / 2, fill, what)

# ---- the wolf: the logo itself, untouched, cropped to the head
src = Image.open(os.path.join(HERE, 'wolf_source_2048.png')).convert('RGBA')
a = np.asarray(src)
ys, xs = np.nonzero(a[..., 3] > 20)
head = src.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
HEAD_X0, HEAD_Y0 = int(xs.min()), int(ys.min())     # where the head sits in the 2048 px logo image
WOLF_W = WOLF_H * head.width / head.height
wolf_box = (WOLF_C[0] - WOLF_W / 2, WOLF_C[1] - WOLF_H / 2, WOLF_C[0] + WOLF_W / 2, WOLF_C[1] + WOLF_H / 2)
CLEAR = WOLF_W / 4                                   # logo rule: a quarter of the mark's width free on every side
def data_uri(img):
    b = io.BytesIO(); img.save(b, 'PNG'); return 'data:image/png;base64,' + base64.b64encode(b.getvalue()).decode()
wolf_svg = (f'<image x="{sx(wolf_box[0]):.4f}" y="{sy(wolf_box[3]):.4f}" width="{WOLF_W:.4f}" height="{WOLF_H:.4f}" '
            f'preserveAspectRatio="none" href="{{href}}"/>')

# ---- top bar: both top corners are cut away (the left one round the phone's camera, the right one to match), which
# leaves a nose at the IR end. The IR window wraps round the nose, so the nose is labelled IR, in its middle, and
# the bar's rule runs between the two notches
bar_mid = (BAR_RULE_Y + Y1 - EDGE) / 2
text(F['RING_X'], bar_mid - cap('label') / 2, 'IR', 'label', MUTED, 'middle')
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

# ---- footer: the wordmark, large, under the table's last rule
foot_mid = (Y0 + EDGE + FOOTER_RULE_Y) / 2
text(XL, foot_mid - cap('wordmark') / 2, 'Fox One', 'wordmark', TEXT)

# ----------------------------------------------------------------------------
# Checks: things a print cannot forgive
# ----------------------------------------------------------------------------
problems = []
flat = OUTLINE.buffer(-EDGE + 0.01, join_style=2)
holes = [(x, y, F['PIPE_D'] / 2) for x, y in F['LEDS']] + [(x, y, F['PIN_D'] / 2) for x, y in F['BUTTONS']]
clear = (wolf_box[0] - CLEAR, wolf_box[1] - CLEAR, wolf_box[2] + CLEAR, wolf_box[3] + CLEAR)
lum = lambda h: 0.2126 * int(h[1:3], 16) + 0.7152 * int(h[3:5], 16) + 0.0722 * int(h[5:7], 16)
for it in items:
    x0, y0, x1, y1 = it['box']
    if not flat.contains(Polygon([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])):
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
    if min(x1 - x0, y1 - y0) < HAIR - 1e-6 and 'text' not in it['what']:
        problems.append(f'{it["what"]} is thinner than {HAIR} mm')
    if lum(it['fill']) < lum(DARKEST) - 1e-6:
        problems.append(f'{it["what"]} is darker than {DARKEST}, which is the darkest grey that printed')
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
# Everything is printed from one image in the form the wolf had: an RGBA PNG at the wolf's own
# resolution, placed at true size. The text and lines are drawn into it as pixels and the wolf is
# copied in pixel for pixel, so the printer's software treats every part of the face as it treats
# the wolf (white ink is laid under whatever is not transparent).
PRINT_DPI = head.height * 25.4 / WOLF_H            # the wolf's own resolution: its pixels map 1:1
PW, PH = int(round(W * PRINT_DPI / 25.4)), int(round(H * PRINT_DPI / 25.4))
KX, KY = PW / W, PH / H                            # pixels per mm across and down (equal to 0.01 %)
px = PRINT_DPI / 25.4
Q = lambda x, y: (int(round(sx(x) * KX)), int(round(sy(y) * KY)))     # board mm to page pixel

def svg(mode):
    """The artwork as vector shapes, used only to draw the image. mode: 'color' (with the wolf) or 'graphics' (without)."""
    body = [it['svg'].format(fill=it['fill']) for it in items]
    if mode == 'color':
        body.append(wolf_svg.format(href=data_uri(head)))
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W:.3f}mm" height="{H:.3f}mm" viewBox="0 0 {W:.3f} {H:.3f}">\n'
            f'<!-- Fox One case face as vector shapes, for editing only: print fox_case_uv.pdf or .svg instead -->\n'
            + '\n'.join(body) + '\n</svg>\n')

def page_svg(img):
    """A true-size page holding one image, written exactly the way the wolf was written in the first version."""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W:.3f}mm" height="{H:.3f}mm" viewBox="0 0 {W:.3f} {H:.3f}">\n'
            f'<!-- Fox One case face, true size: one image, {img.width} x {img.height} px, {PRINT_DPI:.0f} dpi. '
            f'Origin: the case\'s outer corner. Made by uv_art.py -->\n'
            f'<image x="0" y="0" width="{W:.3f}" height="{H:.3f}" preserveAspectRatio="none" href="{data_uri(img)}"/>\n</svg>\n')

# the text and lines, drawn at the print resolution
open(os.path.join(BUILD, 'fox_case_uv_vector.svg'), 'w').write(svg('color'))
tmp = os.path.join(BUILD, '_uv_graphics.svg'); open(tmp, 'w').write(svg('graphics'))
subprocess.run(['rsvg-convert', '-w', str(PW), '-h', str(PH), '-o', os.path.join(BUILD, '_uv_graphics.png'), tmp], check=True)
color = Image.open(os.path.join(BUILD, '_uv_graphics.png')).convert('RGBA')
assert color.size == (PW, PH), color.size
# the wolf, copied in unchanged; nothing else is drawn where it goes (its clear space is checked above)
WX, WY = Q(wolf_box[0], wolf_box[3])
assert not np.asarray(color)[WY:WY + head.height, WX:WX + head.width, 3].any(), 'something is drawn where the wolf goes'
color.paste(head, (WX, WY))
if not np.array_equal(np.asarray(color)[WY:WY + head.height, WX:WX + head.width], np.asarray(head)):
    problems.append('the wolf did not go into the image unchanged')
alpha_all = np.asarray(color)[..., 3]              # the artwork and the wolf, before the ghost goes in

# ---- the ghost of the board under the face, and the wolf's solid area for the gloss layer
wolf_solid = np.zeros((PH, PW), np.uint8)
wolf_solid[WY:WY + head.height, WX:WX + head.width] = np.asarray(head)[..., 3] > 110
def ghost():
    m = np.zeros((PH, PW), np.uint8)
    t = max(1, int(round(GHOST_LINE * px)))
    # only in the open part of the face, between the top bar and the table, and inside the outline (camera notch)
    ZONE = (X0 + EDGE + 0.4, TABLE_TOP + 0.9, X1 - EDGE - 0.4, BAR_RULE_Y - 0.9)
    inside = OUTLINE.buffer(-(EDGE + 0.4), join_style=2)
    def zigzag(x0, y0, x1, y1, pitch):               # a spring or a meander, seen from above
        pts, y, left = [], y0, True
        while y <= y1 + 1e-6:
            pts += [Q(x0 if left else x1, y), Q(x1 if left else x0, y)]; y += pitch; left = not left
        cv2.polylines(m, [np.array(pts, np.int32)], False, 255, t, cv2.LINE_AA)
    for p in json.load(open(os.path.join(HERE, 'board_parts.json'))):
        if p['name'] in NOT_FITTED:
            continue
        if p['y0'] < ZONE[1] or p['y1'] > ZONE[3] or p['x0'] < ZONE[0] or p['x1'] > ZONE[2] or \
                not inside.contains(Polygon([(p['x0'], p['y0']), (p['x1'], p['y0']), (p['x1'], p['y1']), (p['x0'], p['y1'])])):
            continue                                 # whole shapes or none
        big = min(p['x1'] - p['x0'], p['y1'] - p['y0']) >= 2.5
        cv2.rectangle(m, Q(p['x0'], p['y1']), Q(p['x1'], p['y0']), 255, t if big else -1, cv2.LINE_AA)
    for hx, hy in F['HOLES']:
        cv2.circle(m, Q(hx, hy), int(round(2.2 * px)), 255, t, cv2.LINE_AA)
    for k in (1.3, 2.4, 3.5):                        # the NFC antenna's turns, inside the corner marks
        cv2.rectangle(m, Q(NFC[0] + k, NFC[3] - k), Q(NFC[2] - k, NFC[1] + k), 255, t, cv2.LINE_AA)
    zigzag(0.8, 42.0, 5.2, 58.0, 1.6)                # the ESP32's own antenna
    # keep it off everything that is printed in colour, off the holes, and out of the mark's clear space
    ink_now = (alpha_all > 60).astype(np.uint8)
    n = int(round(0.8 * px))
    block = cv2.dilate(ink_now, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * n + 1, 2 * n + 1)))
    a, b = Q(clear[0], clear[3]), Q(clear[2], clear[1]); block[a[1]:b[1], a[0]:b[0]] = 1
    for hx, hy, r in holes:
        cv2.circle(block, Q(hx, hy), int(round((r + 1.0) * px)), 1, -1)
    edge = np.ones_like(block); a, b = Q(ZONE[0], ZONE[3]), Q(ZONE[2], ZONE[1])
    edge[a[1]:b[1], a[0]:b[0]] = 0
    keep = np.zeros_like(block)
    cv2.fillPoly(keep, [np.array([Q(x, y) for x, y in inside.exterior.coords], np.int32)], 1)
    edge[keep == 0] = 1
    m[(block > 0) | (edge > 0)] = 0
    m = (m > 127).astype(np.uint8)
    n, cc, st, _ = cv2.connectedComponentsWithStats(m, connectivity=8)          # drop the crumbs the cut-outs leave
    m[np.isin(cc, [i for i in range(1, n) if st[i, cv2.CC_STAT_AREA] < 0.3 * px * px])] = 0
    return m
ghost_m = ghost() if GHOST else np.zeros_like(wolf_solid)
if GHOST and GHOST_INK:                            # the ghost, printed: it stays 0.8 mm off everything else
    a = np.array(color)
    on = ghost_m > 0
    assert not (alpha_all[on] > 0).any(), 'the ghost runs into the artwork'
    a[on] = tuple(int(GHOST_COLOUR[k:k + 2], 16) for k in (1, 3, 5)) + (255,)
    color = Image.fromarray(a, 'RGBA')

import re
for img, stem in ((color, 'fox_case_uv'),):
    img.save(f'{OUT}/{stem}_color.png', dpi=(PRINT_DPI, PRINT_DPI))
    open(f'{OUT}/{stem}_print.svg', 'w').write(page_svg(img))
    subprocess.run(['rsvg-convert', '-f', 'pdf', '-o', f'{OUT}/{stem}.pdf', f'{OUT}/{stem}_print.svg'], check=True)
    if re.findall(r'<(\w+)', open(f'{OUT}/{stem}_print.svg').read()) != ['svg', 'image']:
        problems.append(f'{stem}_print.svg holds something other than the one image')

def save_mask(m, name):
    """White where the ink goes, transparent elsewhere. That is how xTool Studio's "Print by grayscale" reads a
    white-ink or varnish layer: bright areas get ink, black and fully transparent areas get none."""
    on = np.where(m > 0, 255, 0).astype(np.uint8)
    Image.fromarray(np.dstack([on, on, on, on]), 'RGBA').save(f'{OUT}/{name}', dpi=(PRINT_DPI, PRINT_DPI))

# ---- white layer: under everything that is not transparent, pulled in by WHITE_CHOKE
def white_of(img):
    m = (np.asarray(img)[..., 3] > 127).astype(np.uint8)
    n = int(round(WHITE_CHOKE * px))
    return cv2.erode(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * n + 1, 2 * n + 1))) if n else m
white = white_of(color)
save_mask(white, 'fox_case_uv_white.png')

# ---- gloss layer: the wolf, and the ghost
gloss = np.maximum(wolf_solid, ghost_m)
save_mask(gloss, 'fox_case_uv_gloss.png')

# ---- flat vector versions
from flat_wolf import flat_wolf

def vector_wolf():
    """The wolf from its own vector art: wolf_source_2048.png is wolf_mark.svg drawn at 2 px per unit, so the
    flattened shapes land exactly where the image of the wolf goes."""
    shapes, _, _ = flat_wolf()
    k = src.width / 1024.0
    T = lambda x, y: ((WX + k * x - HEAD_X0) / KX, (WY + k * y - HEAD_Y0) / KY)
    paths = []
    for colour, g in shapes:
        d = []
        for p in g.geoms:
            p = orient(p, 1.0)
            for ring in [p.exterior] + list(p.interiors):
                d.append('M' + 'L'.join('%.3f %.3f' % T(x, y) for x, y in list(ring.coords)[:-1]) + 'Z')
        paths.append(dict(d=''.join(d), fill=colour, area=g.area))
    return paths, len(shapes)

def flat_svg(shapes):
    body = [f'<path d="{p["d"]}" fill="{p["fill"]}"/>' for p in shapes]
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W:.3f}mm" height="{H:.3f}mm" viewBox="0 0 {W:.3f} {H:.3f}">\n'
            + '\n'.join(body) + '\n</svg>\n')

def traced(mask, fill):
    """The mask's shapes as filled paths in page mm, traced along the pixel edges (for the flat vector file)."""
    cs, hier = cv2.findContours(mask.astype(np.uint8), cv2.RETR_CCOMP, cv2.CHAIN_APPROX_SIMPLE)
    out = []
    if hier is None:
        return out
    hier = hier[0]
    ring = lambda c: [((x + 0.5) / KX, (y + 0.5) / KY) for x, y in c[:, 0, :]]
    for i, c in enumerate(cs):
        if hier[i][3] != -1 or len(c) < 3:
            continue                                 # holes come with their outer ring
        holes, j = [], hier[i][2]
        while j != -1:
            if len(cs[j]) >= 3:
                holes.append(ring(cs[j]))
            j = hier[j][0]
        shape = Polygon(ring(c), holes).buffer(0.5 / KX, join_style=2)     # pixel centres out to pixel edges
        for q in getattr(shape, 'geoms', [shape]):
            q = orient(q, 1.0)
            out.append(dict(d=''.join('M' + 'L'.join('%.3f %.3f' % xy for xy in list(r.coords)[:-1]) + 'Z'
                                      for r in [q.exterior] + list(q.interiors)), fill=fill))
    return out

wolf_paths, n_colours = vector_wolf()
art_paths = [dict(d=it['d'], fill=it['fill']) for it in items]
ghost_paths = traced(ghost_m, GHOST_COLOUR) if GHOST and GHOST_INK else []
open(f'{OUT}/fox_case_uv_vector.svg', 'w').write(flat_svg(art_paths + ghost_paths + sorted(wolf_paths, key=lambda p: -p['area'])))
import xml.etree.ElementTree as ET
for name in ('fox_case_uv_vector.svg',):
    root = ET.parse(f'{OUT}/{name}').getroot()
    kids = list(root)
    if any(k.tag.split('}')[-1] != 'path' or set(k.attrib) != {'d', 'fill'} or len(k) for k in kids):
        problems.append(f'{name} holds something other than plain filled paths')
    # drawn back to pixels, the flat file must look like the image version
    subprocess.run(['rsvg-convert', '-w', str(PW), '-h', str(PH), '-o', os.path.join(BUILD, '_flat.png'), f'{OUT}/{name}'], check=True)
    ref = np.asarray(color).astype(np.float32)
    got = np.asarray(Image.open(os.path.join(BUILD, '_flat.png')).convert('RGBA')).astype(np.float32)
    on_black = lambda x: x[..., :3] * (x[..., 3:] / 255) + 10 * (1 - x[..., 3:] / 255)
    diff = np.abs(on_black(ref) - on_black(got)).max(axis=2)
    print(f'{name}: {len(kids)} shapes; against the image version: mean difference {diff.mean():.2f}/255, '
          f'{100 * (diff > 100).mean():.3f}% of pixels off by more than 100')
    if diff.mean() > 1.0 or (diff > 100).mean() > 0.001:
        problems.append(f'{name} does not look like the image version')
print(f'flat SVG: the wolf in {n_colours} colours, {len(art_paths)} text and line shapes, {len(ghost_paths)} ghost shapes')

# previews on the page colour with the face's outline and holes, and a texture for render.py
S = 24                                                # px per mm
g = Image.fromarray(ghost_m * 255, 'L').resize((int(round(W * S)), int(round(H * S))), Image.LANCZOS)
def preview(img, name):
    prev = Image.new('RGBA', g.size, (10, 10, 9, 255))
    art = img.resize(prev.size, Image.LANCZOS)
    sheen = Image.new('RGBA', prev.size, (255, 255, 255, 0)); sheen.putalpha(g.point(lambda v: v * 22 // 255))  # gloss, drawn a shade lighter
    prev.alpha_composite(sheen); prev.alpha_composite(art)
    cvp = cv2.cvtColor(np.asarray(prev), cv2.COLOR_RGBA2BGRA)
    P = lambda x, y: (int(round(sx(x) * S)), int(round(sy(y) * S)))
    for ins, col in ((0, (64, 64, 62, 255)), (F['FACE_CHAMFER'], (40, 40, 38, 255))):
        ring = OUTLINE.buffer(-ins, join_style=2) if ins else OUTLINE
        cv2.polylines(cvp, [np.array([P(*p) for p in ring.exterior.coords], np.int32)], True, col, 2, cv2.LINE_AA)
    for (hx, hy, r), col in zip(holes, ((139, 213, 155, 255), (61, 106, 255, 255), (20, 20, 20, 255), (20, 20, 20, 255))):
        cv2.circle(cvp, P(hx, hy), int(round(r * S)), col, -1, cv2.LINE_AA)
    cv2.imwrite(os.path.join(BUILD, name), cvp)
    return art
preview(color, 'uv_preview.png')
art = color.resize(g.size, Image.LANCZOS)
tex = Image.new('RGBA', g.size, (255, 255, 255, 0)); tex.putalpha(g.point(lambda v: v * 30 // 255)); tex.alpha_composite(art); art = tex
art.save(os.path.join(BUILD, 'face_texture.png'))
json.dump(dict(w=art.width, h=art.height), open(os.path.join(BUILD, 'face_texture.json'), 'w'))
open(os.path.join(BUILD, 'face_texture.rgba'), 'wb').write(art.tobytes())

ink = white.mean() * 100
print(f'page {W:.1f} x {H:.1f} mm, one image {color.width} x {color.height} px at {PRINT_DPI:.0f} dpi (the wolf\'s own); wolf {WOLF_W:.1f} x {WOLF_H:.1f} mm, clear space {CLEAR:.1f}')
print(f'gloss layer covers {gloss.mean() * 100:.1f}% of the face (the wolf alone {wolf_solid.mean() * 100:.1f}%)')
print(f'ink covers {ink:.1f}% of the face; {len(items)} shapes; smallest lettering {min(i["cap"] for i in items if "cap" in i):.2f} mm cap height; lines {HAIR:.2f} mm; '
      f'colours used: {sorted(set(i["fill"] for i in items) | ({GHOST_COLOUR} if GHOST and GHOST_INK else set()))}')
print('checks:', 'clear' if not problems else '')
for p in sorted(set(problems)):
    print('   ' + p)
