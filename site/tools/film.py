"""Renders the site's opening film: Fox One turns, snaps to the back of a phone, and the pair turns round to its screen.

    python site/tools/film.py [--frames 72] [--only 0,30,60] [--scale 0.5] [--samples 40]

Writes site/tools/work/film/f_000.exr ... and film.json: where the four corners of the phone's screen fall in every
frame, so the page can lay a live screen over it. film_post.py turns them into site/img/film/. The phone is no
particular one: a plain slab with a camera to the left, sized so Fox One's ring sits at its middle.
"""
import json, math, os, sys
import bpy
import numpy as np
import trimesh
from mathutils import Matrix, Vector
from bpy_extras.object_utils import world_to_camera_view
from shapely.geometry import box as sbox

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scene as S
from paths import WORK
OUT = os.path.join(WORK, 'film')
os.makedirs(OUT, exist_ok=True)

W, H = 1680, 1050
CX, RY = 35.0, 70.4                                  # the ring's centre, on the face
PW, PH, PT = 77.0, 160.0, 8.0                        # the phone
PY = RY - 1.0                                        # its middle
SW, SH, SR = 71.6, 154.6, 8.6                        # its screen
FOX = Vector((CX, (S.Y0 + S.Y1) / 2, S.T / 2))
PAIR = Vector((CX, PY, 3.0))
SNAP = 0.50


def ease(t):
    t = min(1, max(0, t))
    return t * t * t * (t * (6 * t - 15) + 10)


def span(t, a, b):
    return min(1, max(0, (t - a) / (b - a)))


def slab(cx, cy, w, h, r, z0, z1):
    p = sbox(cx - w / 2 + r, cy - h / 2 + r, cx + w / 2 - r, cy + h / 2 - r).buffer(r, quad_segs=24)
    m = trimesh.creation.extrude_polygon(p, z1 - z0)
    m.apply_translation((0, 0, z0))
    return m


def phone(M, rig):
    M['alu'] = S.principled('alu', (0.50, 0.49, 0.47), 0.30, 1.0)
    M['back'] = S.principled('back', (0.17, 0.168, 0.16), 0.46, **{'Coat Weight': 0.5, 'Coat Roughness': 0.22})
    M['front'] = S.principled('front', (0.004, 0.004, 0.004), 0.08)
    M['lens'] = S.principled('lens', (0.004, 0.004, 0.006), 0.16, **{'Specular IOR Level': 0.12})
    z = -0.15
    o = [S.add_mesh('p_body', slab(CX, PY, PW, PH, 11.5, z - PT, z), M['alu'], rig, bevel=1.5),
         S.add_mesh('p_back', slab(CX, PY, PW - 2.6, PH - 2.6, 10.2, z - 0.4, z + 0.02), M['back'], rig, bevel=0.1),
         S.add_mesh('p_front', slab(CX, PY, PW - 2.4, PH - 2.4, 10.3, z - PT - 0.06, z - PT + 0.4), M['front'], rig, bevel=0.1)]
    # the camera: a plain pill, clear of Fox One's cut corner
    cx, cy = 12.0, 116.5
    o.append(S.add_mesh('p_cam', slab(cx, cy, 21.0, 45.0, 10.4, z - 0.2, z + 2.2), M['back'], rig, bevel=0.5))
    for y in (cy + 11.8, cy - 11.8):
        ring = trimesh.creation.annulus(7.3, 8.3, 1.4, sections=72).apply_translation((cx, y, z + 2.6))
        o.append(S.add_mesh('p_ring', ring, M['alu'], rig, bevel=0.15))
        o.append(S.add_mesh('p_lens', trimesh.creation.cylinder(7.3, 0.9, sections=72).apply_translation((cx, y, z + 2.5)), M['lens'], rig, sharp=50))
    o.append(S.add_mesh('p_btn', slab(CX + PW / 2, PY + 26, 0.9, 16, 0.4, z - 5.4, z - 2.6), M['alu'], rig, bevel=0.2))
    return o


def pose(t):
    """yaw and tilt in degrees, the pivot, the camera's distance, and how far behind the phone still is."""
    a, b = ease(span(t, 0.0, 0.36)), ease(span(t, 0.56, 0.97))
    yaw = -30 + a * -26 + ease(span(t, 0.44, 0.60)) * 18 + b * 218          # ends at 180
    tilt = 16 - 8 * a - 8 * b
    roll = -7 * (1 - ease(span(t, 0.0, 0.5)))
    gap = 150 * (1 - span(t, 0.16, SNAP)) ** 2.2 if t < SNAP else 0
    c = ease(span(t, 0.12, 0.62))
    dist = 0.53 + 0.225 * c
    return yaw, tilt, roll, FOX.lerp(PAIR, c), dist, gap


def stage(s, w, h, spp):
    """Lights, camera and settings. The lights stand still, so they travel over the pair as it turns."""
    o = (0, 0, 0)
    S.area('key', (-0.42, 0.55, 0.52), o, 0.55, 11)
    S.area('front', (0.30, 0.10, 0.95), o, 0.70, 3.4)
    S.area('rim_l', (-0.62, 0.05, -0.34), o, 0.16, 13, size_y=1.0)
    S.area('rim_r', (0.62, 0.12, -0.26), o, 0.12, 12, size_y=1.0)
    S.area('top', (0.0, 0.80, -0.10), o, 0.5, 5)
    wd = bpy.data.worlds.new('w'); wd.use_nodes = True; s.world = wd
    wd.node_tree.nodes['Background'].inputs['Color'].default_value = (0.006, 0.006, 0.0057, 1)
    cd = bpy.data.cameras.new('film'); cam = bpy.data.objects.new('film', cd)
    s.collection.objects.link(cam); s.camera = cam
    cd.lens, cd.sensor_width, cd.clip_start, cd.clip_end = 88, 36, 0.01, 20
    r, c = s.render, s.cycles
    r.resolution_x, r.resolution_y, r.resolution_percentage = w, h, 100
    r.film_transparent, r.use_persistent_data = True, True
    c.samples, c.use_adaptive_sampling, c.use_denoising, c.denoiser = spp, False, True, 'OPENIMAGEDENOISE'
    c.denoising_input_passes = 'RGB_ALBEDO_NORMAL'
    c.max_bounces, c.diffuse_bounces, c.glossy_bounces, c.transmission_bounces = 6, 3, 3, 6
    c.caustics_reflective = c.caustics_refractive = False
    c.sample_clamp_indirect = 6.0
    r.image_settings.file_format, r.image_settings.color_mode, r.image_settings.color_depth = 'OPEN_EXR', 'RGBA', '16'
    return cam


def main():
    a = sys.argv[1:]
    opt = lambda f, d: type(d)(a[a.index(f) + 1]) if f in a else d
    n, k, spp = opt('--frames', 72), opt('--scale', 1.0), opt('--samples', 40)
    only = [int(v) for v in opt('--only', '').split(',') if v] or range(n)
    s, rig, M = S.build()
    parts = phone(M, rig)
    home = [p.location.copy() for p in parts]
    for led, colour in (('status', (0.10, 1.0, 0.22, 1)), ('charge', (1, 0.35, 0.05, 1))):
        M['lamp_' + led].node_tree.nodes['Principled BSDF'].inputs['Emission Color'].default_value = colour
    lamp = {led: M['lamp_' + led].node_tree.nodes['Principled BSDF'].inputs['Emission Strength'] for led in S.LEDS}
    lamp['charge'].default_value = 0
    cam = stage(s, round(W * k), round(H * k), spp)
    r = s.render
    path = os.path.join(OUT, 'film.json')
    info = json.load(open(path)) if os.path.exists(path) else {}
    if info.get('n') != n:
        info = {'n': n, 'w': W, 'h': H, 'snap': SNAP, 'quads': {}}
    for i in only:
        t = i / (n - 1)
        yaw, tilt, roll, pivot, dist, gap = pose(t)
        rig.matrix_world = (Matrix.Rotation(math.radians(roll), 4, 'Z') @ Matrix.Rotation(math.radians(tilt), 4, 'X')
                            @ Matrix.Rotation(math.radians(yaw), 4, 'Y') @ Matrix.Scale(S.MM, 4) @ Matrix.Translation(-pivot))
        for p, h in zip(parts, home):
            p.location = h + Vector((0, 0, -gap))
            p.hide_render = gap > 128
        lamp['status'].default_value = 26.0 * (1 if t >= SNAP else 0)
        cam.location, cam.rotation_euler = (0, 0, dist), (0, 0, 0)
        bpy.context.view_layer.update()
        zf, q = -0.15 - PT - 0.07 - gap, []
        for sx, sy in ((1, 1), (-1, 1), (-1, -1), (1, -1)):                # as seen from the front: upper left, then clockwise
            v = world_to_camera_view(s, cam, rig.matrix_world @ Vector((CX + sx * SW / 2, PY + sy * SH / 2, zf)))
            q += [round(v.x, 5), round(1 - v.y, 5)]
        nrm = (rig.matrix_world.to_3x3() @ Vector((0, 0, -1))).normalized()
        eye = (cam.location - rig.matrix_world @ Vector((CX, PY, zf))).normalized()
        info['quads'][str(i)] = q + [round(nrm.dot(eye), 3)]
        json.dump(info, open(path, 'w'))
        out = os.path.join(OUT, f'f_{i:03d}.exr')
        if os.path.exists(out) and '--resume' in a:
            continue
        r.filepath = out
        bpy.ops.render.render(write_still=True)
        print('FRAME', i, flush=True)


if __name__ == '__main__':
    main()
