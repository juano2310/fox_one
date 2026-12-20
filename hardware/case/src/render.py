#!/usr/bin/env python3
"""Pictures of the case, from the meshes fox_case.py leaves in build/ and the artwork uv_art.py leaves there.

  python render.py [output folder] [view ...]     (default: the folder above this one)

Writes fox_case_preview.png (six views on one sheet); the single views stay in build/.
Needs gcc (for rast.c), opencv-python and pillow. Run fox_case.py and uv_art.py first.
"""
import json, os, subprocess, sys
import cv2, numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps

HERE = os.path.dirname(os.path.abspath(__file__))
R = os.path.join(HERE, 'build')
D = json.load(open(f'{R}/dims.json'))
CX, CY, CZ = (D['X0'] + D['X1']) / 2, (D['Y0'] + D['Y1']) / 2, D['T'] / 2
subprocess.run(['gcc', '-O3', '-march=native', '-ffast-math', '-o', f'{R}/rast', f'{HERE}/rast.c', '-lm'], check=True)

BODY = (50, 50, 48, 0.12, 0)       # black filament, lifted a little so the form still reads
MATS = dict(shell=BODY, plate=(46, 46, 44, 0.12, 0), pcb=(20, 34, 26, 0.15, 0), parts=(120, 120, 114, 0.25, 0),
            irled=(40, 40, 60, 0.5, 0), battery=(150, 150, 146, 0.3, 0), ring=(190, 190, 186, 0.6, 0), screws=(90, 90, 88, 0.6, 0),
            pipe_green=(155, 213, 139, 0, 0.9), pipe_orange=(255, 106, 61, 0, 0.9), inlay=(242, 241, 236, 0.0, 0.25),
            jig=(150, 150, 146, 0.1, 0))
TEX = None
if os.path.exists(f'{R}/face_texture.rgba') and not os.path.exists(f'{R}/inlay.stl'):
    t = json.load(open(f'{R}/face_texture.json'))
    TEX = ['--tex', f'{R}/face_texture.rgba', t['w'], t['h'], D['X0'], D['Y0'], D['X1'], D['Y1'], D['T']]

def shot(name, items, az, el, scale, size=(1200, 1200), centre=None, ss=2):
    w, h = size[0] * ss, size[1] * ss
    c = centre or (CX, CY, CZ)
    cmd = [f'{R}/rast', f'{R}/_tmp.ppm', w, h, scale * ss, az, el, *c] + (TEX or [])
    for it in items:
        key, off = (it, (0, 0, 0)) if isinstance(it, str) else it
        cmd += [f'{R}/{key}.stl', *MATS[key.replace('cut_', '')], *off]
    subprocess.run([str(v) for v in cmd], check=True)
    img = cv2.resize(cv2.imread(f'{R}/_tmp.ppm'), size, interpolation=cv2.INTER_AREA)
    cv2.imwrite(f'{R}/{name}.png', img)
    os.remove(f'{R}/_tmp.ppm')
    print('wrote', name)

ALL = ['shell', 'plate', 'ring', 'screws', 'pipe_green', 'pipe_orange', 'pcb', 'parts', 'irled']
VIEWS = {
    'case_front':    lambda: shot('case_front', ALL, -90, 90, 9.6),
    'case_detail':   lambda: shot('case_detail', ALL, -90, 90, 20.0, centre=(CX, 58.0, CZ)),
    'case_hero':     lambda: shot('case_hero', ALL, -122, 38, 8.6),
    'case_sd_side':  lambda: shot('case_sd_side', ALL, -56, 30, 8.6),
    'case_back':     lambda: shot('case_back', ALL, 118, -40, 8.6),
    'case_in_jig':   lambda: shot('case_in_jig', ['shell', 'pipe_green', 'pipe_orange', ('jig', (0, 0, 200))], -118, 40, 7.6),
    'case_exploded': lambda: shot('case_exploded', [('shell', (0, 0, 34)), ('pipe_green', (0, 0, 34)), ('pipe_orange', (0, 0, 34)),
                                                   'pcb', 'parts', 'irled', ('battery', (0, 0, -14)), ('plate', (0, 0, -30)),
                                                   ('ring', (0, 0, -40)), ('screws', (0, 0, -52))],
                                  -128, 22, 6.6, centre=(CX, CY, CZ - 8)),
}
SHEET = [('case_front', 'FACE  /  UV PRINT'), ('case_detail', 'DETAIL'), ('case_hero', 'USB-C SIDE'),
         ('case_sd_side', 'MICROSD SIDE'), ('gloss', 'GLOSS LAYER  /  SHOWS IN RAKING LIGHT'), ('case_in_jig', 'IN THE PRINTING JIG')]
args = sys.argv[1:]
OUT = next((a for a in args if a not in VIEWS), os.path.dirname(HERE))      # a folder and view names, in any order
for v in ([a for a in args if a in VIEWS] or [n for n, _ in SHEET if n in VIEWS]):
    VIEWS[v]()

# the gloss layer as a diagram: what the clear coat draws on the face
gloss_path = os.path.join(OUT, 'uv', 'fox_case_uv_gloss.png')
if os.path.exists(gloss_path):
    g = ImageOps.invert(Image.open(gloss_path).convert('L'))
    s = 9.6 * 25.4 / 1200
    g = g.resize((int(g.width * s), int(g.height * s)), Image.LANCZOS)
    cell = Image.new('RGB', (1200, 1200), (10, 10, 9))
    cell.paste(Image.merge('RGB', [g.point(lambda v: 10 + v * 132 // 255)] * 3), ((1200 - g.width) // 2, (1200 - g.height) // 2))
    cell.save(f'{R}/gloss.png')

if all(os.path.exists(f'{R}/{n}.png') for n, _ in SHEET):
    C = 800
    sheet = Image.new('RGB', (3 * C, 2 * C), (10, 10, 9)); d = ImageDraw.Draw(sheet)
    font = ImageFont.truetype(os.path.join(HERE, 'fonts', 'RobotoMono-Medium-subset.ttf'), 16)
    for i, (n, label) in enumerate(SHEET):
        x, y = (i % 3) * C, (i // 3) * C
        sheet.paste(Image.open(f'{R}/{n}.png').convert('RGB').resize((C, C), Image.LANCZOS), (x, y))
        px = x + 28
        for ch in label:                       # wide tracking, as in the Label style
            d.text((px, y + 26), ch, font=font, fill=(142, 141, 134)); px += d.textlength(ch, font=font) + 2.4
    for k in (1, 2):
        d.line([(k * C, 0), (k * C, 2 * C)], fill=(42, 42, 39), width=1)
    d.line([(0, C), (3 * C, C)], fill=(42, 42, 39), width=1)
    sheet.save(f'{OUT}/fox_case_preview.png')
    print('wrote fox_case_preview')
