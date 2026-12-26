"""The artwork the renderer wraps onto the model.

    python site/tools/textures.py      # writes site/tools/work/tex/*.png

face_ink.png    the face as it is UV printed: colour, with the ink's coverage as alpha (hardware/case/uv)
face_gloss.png  where the print is varnished
pcb_top.png     the board's top: black mask, copper showing a shade lighter under it, gold pads, white silk
pcb_metal.png   where the board's top is bare metal
"""
import math, os, sys
import numpy as np
from PIL import Image
import cairocffi as cairo

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import UV, TEX
import board as B

Image.MAX_IMAGE_PIXELS = None


def face():
    ink = Image.open(os.path.join(UV, 'fox_case_uv_color.png')).convert('RGBA')
    size = (ink.width // 2, ink.height // 2)
    ink.resize(size, Image.LANCZOS).save(os.path.join(TEX, 'face_ink.png'))
    gloss = Image.open(os.path.join(UV, 'fox_case_uv_gloss.png')).convert('RGBA').getchannel('A')
    gloss.resize(size, Image.LANCZOS).save(os.path.join(TEX, 'face_gloss.png'))
    print('face', size)


def pcb(k=40):
    """k pixels per millimetre."""
    d = B.load()
    w, h = int(B.W * k), int(B.H * k)

    def surface():
        s = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
        c = cairo.Context(s)
        c.scale(k, -k)
        c.translate(0, -B.H)
        c.set_line_cap(cairo.LINE_CAP_ROUND)
        c.set_line_join(cairo.LINE_JOIN_ROUND)
        return s, c

    def save(s, name, mode='RGB'):
        a = np.ndarray((h, w, 4), np.uint8, s.get_data())
        rgb = a[..., [2, 1, 0]]
        im = Image.fromarray(np.ascontiguousarray(rgb))
        (im if mode == 'RGB' else im.getchannel(0)).save(os.path.join(TEX, name))

    s, c = surface()
    c.set_source_rgb(0.047, 0.052, 0.049)                 # black mask over laminate
    c.paint()
    c.set_source_rgb(0.082, 0.090, 0.085)                 # the same mask over copper
    for net, segs in d['top'].items():
        for a, b, width in segs:
            c.set_line_width(width)
            c.move_to(*a); c.line_to(*b); c.stroke()
    for x, y, net in d['vias']:
        c.arc(x, y, 0.3, 0, 7); c.fill()
    m, mc = surface()
    mc.set_source_rgb(0, 0, 0); mc.paint()
    mc.set_source_rgb(1, 1, 1)
    c.set_source_rgb(0.78, 0.62, 0.30)                    # gold on the pads
    for x0, y0, x1, y1, part in d['pads']:
        for ctx in (c, mc):
            ctx.rectangle(x0, y0, x1 - x0, y1 - y0); ctx.fill()
    for x, y, dia in d['holes']:
        for ctx in (c, mc):
            ctx.arc(x, y, dia / 2 + 0.55, 0, 7); ctx.fill()
    c.set_source_rgb(0.90, 0.90, 0.88)                    # white silk
    c.set_line_width(0.15)
    for a, b in d['silk']:
        c.move_to(*a); c.line_to(*b); c.stroke()
    c.set_source_rgb(0.01, 0.01, 0.01)
    for x, y, dia in d['drills']:
        c.arc(x, y, dia / 2, 0, 7); c.fill()
    save(s, 'pcb_top.png')
    save(m, 'pcb_metal.png', 'L')
    print('pcb', w, h)


if __name__ == '__main__':
    face()
    if os.path.exists(B.BRD):
        pcb()
    else:
        print('no board file at', B.BRD, '- set FOX_ONE_BRD; the board keeps the texture it has')
