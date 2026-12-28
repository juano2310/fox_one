"""Renders one everyday thing beside Fox One for each of its five bands.

    python site/tools/objects.py [band ...] [--scale 0.5] [--samples 128]     # site/tools/work/objects/<band>.exr

The things are plain ones of no particular make: a gate remote, a card, a key tag, a TV remote, a light bulb.
The rings between them are the band's signal, drawn in light. objects_post in film_post.py writes the pictures."""
import math, os, sys
import bpy
import numpy as np
import trimesh
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import film as M_
import scene as S
from paths import WORK
OUT = os.path.join(WORK, 'objects')
os.makedirs(OUT, exist_ok=True)
W, H = 1600, 1200


def node(parent):
    e = bpy.data.objects.new('obj', None)
    bpy.context.scene.collection.objects.link(e)
    e.parent = parent
    return e


def cyl(r, h, x=0, y=0, z=0, n=96):
    return trimesh.creation.cylinder(r, h, sections=n).apply_translation((x, y, z))


def torus(R, r, n=96):
    return trimesh.creation.torus(R, r, major_sections=n, minor_sections=20)


def mats(M):
    M['bone'] = S.principled('bone', (0.62, 0.615, 0.585), 0.42)
    M['soft'] = S.principled('soft', (0.055, 0.055, 0.053), 0.62)
    M['mid'] = S.principled('mid', (0.16, 0.158, 0.15), 0.5)
    M['chrome'] = S.principled('chrome', (0.72, 0.72, 0.70), 0.18, 1.0)
    M['line'] = S.principled('line', (0.40, 0.40, 0.38), 0.5)
    g = S.principled('glow', (1, 0.93, 0.80), 0.6)
    b = g.node_tree.nodes['Principled BSDF']
    b.inputs['Emission Color'].default_value = (1, 0.86, 0.64, 1); b.inputs['Emission Strength'].default_value = 0.9
    M['glow'] = g
    for i in range(5):
        w = S.principled(f'wave{i}', (0, 0, 0), 1)
        b = w.node_tree.nodes['Principled BSDF']
        b.inputs['Emission Color'].default_value = (0.42, 0.66, 1.0, 1); b.inputs['Emission Strength'].default_value = (5.5, 4.0, 2.8, 1.8, 1.0)[i]
        M[f'wave{i}'] = w


def waves(M, rig, at, to, r0, step, n=4, spread=1.0):
    """Rings from `at` towards `to` (mm, on the face), each wider than the last."""
    a, b = Vector(at), Vector(to)
    d = (b - a)
    rot = d.normalized().to_track_quat('Z', 'Y').to_matrix().to_4x4()
    for i in range(n):
        f = (i + 0.6) / n
        ob = S.add_mesh(f'w{i}', torus(r0 + step * i * spread, 0.28), M[f'wave{i}'], rig, sharp=80)
        ob.matrix_local = Matrix.Translation(a + d * f) @ rot
        ob.visible_shadow = False


def place(e, loc, rx=0, ry=0, rz=0):
    e.matrix_local = Matrix.Translation(loc) @ Matrix.Rotation(math.radians(rz), 4, 'Z') @ Matrix.Rotation(math.radians(ry), 4, 'Y') @ Matrix.Rotation(math.radians(rx), 4, 'X')


def subghz(M, rig):
    e = node(rig)
    S.add_mesh('fob', M_.slab(0, 0, 36, 60, 13, 0, 12), M['bone'], e, bevel=3.0)
    S.add_mesh('fob_in', M_.slab(0, -1, 26, 42, 9, 11.6, 12.5), M['soft'], e, bevel=0.3)
    for y in (9.5, -9.5):
        S.add_mesh('btn', cyl(6.6, 1.6, 0, y, 13), M['mid'], e, bevel=0.5)
    S.add_mesh('kr', torus(9, 0.9).apply_transform(trimesh.transformations.rotation_matrix(0.35, (1, 0, 0))).apply_translation((0, 36, 5)), M['chrome'], e, sharp=80)
    place(e, (-66, 8, 22), rx=-6, ry=26, rz=16)
    waves(M, rig, (-3, 11, 9), (-46, 10, 22), 7, 4.2)
    return dict(yaw=24, tilt=12, roll=-3, at=(-6, 40, 10), dist=0.55)


def nfc(M, rig):
    e = node(rig)
    S.add_mesh('card', M_.slab(0, 0, 85.6, 54, 3.2, 0, 0.8), M['bone'], e, bevel=0.15)
    for k in range(4):
        o, i = M_.slab(0, 0, 74 - k * 4, 43 - k * 4, 4, 0, 1), M_.slab(0, 0, 73.2 - k * 4, 42.2 - k * 4, 3.6, -1, 2)
        import shapely.geometry as g
        ring = g.box(-(37 - 2 * k) + 4, -(21.5 - 2 * k) + 4, (37 - 2 * k) - 4, (21.5 - 2 * k) - 4).buffer(4)
        ring = ring.difference(ring.buffer(-0.45))
        S.add_mesh('coil', trimesh.creation.extrude_polygon(ring, 0.06).apply_translation((0, 0, 0.8)), M['line'], e)
    place(e, (62, 58, 78), rx=-16, ry=-20, rz=9)
    waves(M, rig, (35, 66, 19), (54, 60, 64), 10, 5.2)
    return dict(yaw=-46, tilt=14, roll=-4, at=(40, 50, 34), dist=0.55)


def rfid(M, rig):
    e = node(rig)
    import shapely.geometry as g
    from shapely.ops import unary_union
    p = unary_union([g.Point(0, 0).buffer(17, 48), g.Polygon([(-9, 10), (9, 10), (5.5, 27), (-5.5, 27)]).buffer(2)]).buffer(-2).buffer(3).difference(g.Point(0, 23).buffer(2.6, 24))
    S.add_mesh('tag', trimesh.creation.extrude_polygon(p, 6), M['bone'], e, bevel=1.4)
    S.add_mesh('disc', cyl(11, 0.5, 0, 0, 6), M['mid'], e, bevel=0.15)
    S.add_mesh('kr', torus(10, 0.85).apply_transform(trimesh.transformations.rotation_matrix(1.0, (0, 1, 0))).apply_translation((0, 32, 3)), M['chrome'], e, sharp=80)
    place(e, (30, -50, 30), rx=20, ry=-14, rz=-24)
    waves(M, rig, (35, -5, 10), (31, -36, 25), 8, 4.4)
    return dict(yaw=-22, tilt=-12, roll=5, at=(33, 18, 12), dist=0.60)


def infrared(M, rig):
    e = node(rig)
    S.add_mesh('rem', M_.slab(0, 0, 40, 150, 10, 0, 13), M['bone'], e, bevel=3.0)
    S.add_mesh('pw', cyl(4.6, 1.6, 0, 62, 13), M['mid'], e, bevel=0.4)
    S.add_mesh('dpad', trimesh.creation.annulus(8, 14.5, 1.6, sections=96).apply_translation((0, 34, 13)), M['soft'], e, bevel=0.4)
    S.add_mesh('ok', cyl(6.4, 1.8, 0, 34, 13), M['mid'], e, bevel=0.4)
    for r in range(4):
        for c in (-11, 0, 11):
            S.add_mesh('b', M_.slab(c, 6 - r * 11, 8, 6, 2.4, 12.4, 13.9), M['soft'], e, bevel=0.3)
    place(e, (-52, 156, 6), rx=8, ry=16, rz=205)
    waves(M, rig, (32, 101, 12), (-24, 118, 13), 4, 3.6)
    return dict(yaw=20, tilt=16, roll=4, at=(2, 100, 6), dist=0.98)


def ble(M, rig):
    e = node(rig)
    prof = [(0, 34)] + [(29 * math.sin(a), 5 + 29 * math.cos(a)) for a in np.linspace(0.06, 2.1, 30)] + [(17.5, -16), (15.5, -22)]
    S.add_mesh('glass', trimesh.creation.revolve(np.array(prof[::-1]), sections=96), M['glow'], e, sharp=60)
    S.add_mesh('neck', trimesh.creation.revolve(np.array([(0, -38), (13, -38), (16, -21.5), (0, -21.5)]), sections=96), M['bone'], e, sharp=30)
    S.add_mesh('base', cyl(12.6, 17, 0, 0, -46), M['chrome'], e, bevel=0.6)
    for k in range(4):
        S.add_mesh('thr', torus(12.6, 1.1).apply_translation((0, 0, -41 - 3.7 * k)), M['chrome'], e, sharp=80)
    place(e, (128, 74, 26), rx=-90 + 14, ry=0, rz=-20)
    waves(M, rig, (71, 52, 12), (98, 64, 21), 8, 4.6)
    return dict(yaw=-24, tilt=12, roll=-3, at=(66, 50, 10), dist=0.62)


if __name__ == '__main__':
    a = sys.argv[1:]
    opt = lambda f, d: type(d)(a[a.index(f) + 1]) if f in a else d
    k, spp = opt('--scale', 1.0), opt('--samples', 128)
    for band in [b for b in a if b in ('subghz', 'nfc', 'rfid', 'infrared', 'ble')] or ('subghz', 'nfc', 'rfid', 'infrared', 'ble'):
        s, rig, M = S.build()
        mats(M)
        M['lamp_charge'].node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value = 0
        b = M['lamp_status'].node_tree.nodes['Principled BSDF'].inputs
        b['Emission Color'].default_value, b['Emission Strength'].default_value = (0.10, 1.0, 0.22, 1), 26
        v = globals()[band](M, rig)
        cam = M_.stage(s, round(W * k), round(H * k), spp)
        rig.matrix_world = (Matrix.Rotation(math.radians(v['roll']), 4, 'Z') @ Matrix.Rotation(math.radians(v['tilt']), 4, 'X')
                            @ Matrix.Rotation(math.radians(v['yaw']), 4, 'Y') @ Matrix.Scale(S.MM, 4) @ Matrix.Translation(-Vector(v['at'])))
        cam.location = (0, 0, v['dist'])
        s.render.filepath = os.path.join(OUT, band + '.exr')
        bpy.ops.render.render(write_still=True)
        print('OBJECT', band, flush=True)
