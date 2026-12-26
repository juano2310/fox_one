"""Renders Fox One for the web site with Cycles (bpy).

    python site/tools/scene.py <shot> [--preview] [...]      # writes site/tools/work/render/<shot>.exr and <shot>.json

Shots: hero, top, back, apart. See site/README.md for the full run.

No photograph is involved. The case is the meshes hardware/case/src/fox_case.py leaves in src/build, the face is
the artwork that is UV printed on it, and the parts on the board are boxes of their real height at the positions
in board_parts.json. One render carries the studio light and each of the two lights of the device as a light
group of its own ('studio', 'status', 'charge'), so the page can lay a light over the picture and run it.
"""
import json, math, os, sys
import numpy as np
import bpy
import trimesh
from mathutils import Matrix, Vector
from bpy_extras.object_utils import world_to_camera_view

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import MESH, TEX, RENDER as OUT, BOARD_PARTS, FACE as FACE_JSON
D = json.load(open(os.path.join(MESH, 'dims.json')))        # X0 X1 Y0 Y1 T Z_PCB0 Z_PCB1
F = json.load(open(FACE_JSON))
MM = 0.001
X0, X1, Y0, Y1, T = D['X0'], D['X1'], D['Y0'], D['Y1'], D['T']
ZB = D['Z_PCB1']                                            # the top of the board
CENTRE = ((X0 + X1) / 2, (Y0 + Y1) / 2)
LEDS = {'status': F['LEDS'][0], 'charge': F['LEDS'][1]}     # x, y of the two light pipes
# Part heights, as in hardware/case/src/fox_case.py
HEIGHT = {'R_0402': 0.45, 'C_0402': 0.6, 'C_0603': 0.9, 'L_0603': 0.9, 'C_0805': 1.4, 'LED_0603': 0.7, 'SOT-23': 1.3,
          'D_SOD-123': 1.25, 'SW_SPST_B3U': 1.6, 'EBYTE_E07': 4.5, 'ESP32-S3-MINI': 2.4, 'ESP32-H2-MINI': 2.4,
          'USB_C_RECEPTACLE': 3.3, 'JST_PH_S2B': 6.0, 'DFN-8': 0.8, 'MICROSD': 1.5, 'HVQFN': 0.9, 'CRYSTAL': 0.8,
          'L_BOURNS-SRN4018': 1.8, 'SOIC-16': 1.75}
KIND = {'R_0402': 'chip_r', 'C_0402': 'chip_c', 'C_0603': 'chip_c', 'C_0805': 'chip_c', 'L_0603': 'chip_l', 'LED_0603': 'chip_led',
        'SOT-23': 'ic', 'D_SOD-123': 'ic', 'DFN-8': 'ic', 'HVQFN': 'ic', 'SOIC-16': 'ic', 'SW_SPST_B3U': 'ic', 'L_BOURNS-SRN4018': 'ferrite',
        'CRYSTAL': 'steel', 'USB_C_RECEPTACLE': 'steel', 'MICROSD': 'steel', 'JST_PH_S2B': 'cream'}
SPRINGS = {'AE1': (0.6, 1.5, 6.0, 21.5), 'AE2': (63.8, 4.2, 69.4, 18.5)}       # the two helical antennas, lying along the edges


# ---------------------------------------------------------------- materials
def principled(name, color=(0.8, 0.8, 0.8), rough=0.5, metallic=0.0, **more):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*color, 1)
    b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = metallic
    for k, v in more.items():
        b.inputs[k].default_value = v
    return m


def image_node(nt, path):
    n = nt.nodes.new('ShaderNodeTexImage')
    n.image = bpy.data.images.load(path)
    try:
        n.image.colorspace_settings.name = 'Non-Color'      # the numbers as stored; linear() undoes the sRGB curve
    except Exception:
        pass
    n.extension = 'EXTEND'
    return n


def linear(nt, socket):
    g = nt.nodes.new('ShaderNodeGamma')
    g.inputs['Gamma'].default_value = 2.2
    nt.links.new(socket, g.inputs['Color'])
    return g.outputs['Color']


def grain(nt, bsdf, scale, strength, distance=0.00004):
    """The fine tooth of a printed surface."""
    tc = nt.nodes.new('ShaderNodeTexCoord')
    n = nt.nodes.new('ShaderNodeTexNoise')
    n.inputs['Scale'].default_value = scale
    n.inputs['Detail'].default_value = 3.0
    nt.links.new(tc.outputs['Object'], n.inputs['Vector'])
    b = nt.nodes.new('ShaderNodeBump')
    b.inputs['Strength'].default_value = strength
    b.inputs['Distance'].default_value = distance
    nt.links.new(n.outputs['Fac'], b.inputs['Height'])
    nt.links.new(b.outputs['Normal'], bsdf.inputs['Normal'])
    return b


BODY = (0.0165, 0.0165, 0.016)


def materials():
    M = {}
    m = principled('body', BODY, 0.56)
    grain(m.node_tree, m.node_tree.nodes['Principled BSDF'], 5200, 0.22)
    M['body'] = m

    # the face: the same plastic with the print on it. The ink covers by its alpha, and the varnish makes it glossier.
    m = principled('face', BODY, 0.56)
    nt = m.node_tree
    b = nt.nodes['Principled BSDF']
    ink = image_node(nt, os.path.join(TEX, 'face_ink.png'))
    gloss = image_node(nt, os.path.join(TEX, 'face_gloss.png'))
    mix = nt.nodes.new('ShaderNodeMix'); mix.data_type = 'RGBA'
    mix.inputs['A'].default_value = (*BODY, 1)
    nt.links.new(linear(nt, ink.outputs['Color']), mix.inputs['B'])
    nt.links.new(ink.outputs['Alpha'], mix.inputs['Factor'])
    nt.links.new(mix.outputs['Result'], b.inputs['Base Color'])
    r = nt.nodes.new('ShaderNodeMapRange')
    r.inputs['To Min'].default_value = 0.56; r.inputs['To Max'].default_value = 0.30
    cover = nt.nodes.new('ShaderNodeMath'); cover.operation = 'MAXIMUM'
    nt.links.new(ink.outputs['Alpha'], cover.inputs[0]); nt.links.new(gloss.outputs['Color'], cover.inputs[1])
    nt.links.new(cover.outputs[0], r.inputs['Value'])
    nt.links.new(r.outputs['Result'], b.inputs['Roughness'])
    g = grain(nt, b, 5200, 0.22)
    lift = nt.nodes.new('ShaderNodeBump')                   # the ink stands a little proud of the plastic
    lift.inputs['Strength'].default_value = 0.5; lift.inputs['Distance'].default_value = 0.00003
    nt.links.new(cover.outputs[0], lift.inputs['Height'])
    nt.links.new(g.outputs['Normal'], lift.inputs['Normal'])
    nt.links.new(lift.outputs['Normal'], b.inputs['Normal'])
    M['face'] = m

    m = principled('pcb', (0.03, 0.03, 0.03), 0.34, **{'Coat Weight': 0.35, 'Coat Roughness': 0.18})
    nt = m.node_tree
    b = nt.nodes['Principled BSDF']
    top = os.path.join(TEX, 'pcb_top.png')
    if os.path.exists(top):
        t = image_node(nt, top)
        nt.links.new(linear(nt, t.outputs['Color']), b.inputs['Base Color'])
        metal = image_node(nt, os.path.join(TEX, 'pcb_metal.png'))
        nt.links.new(metal.outputs['Color'], b.inputs['Metallic'])
    M['pcb'] = m

    M['ic'] = principled('ic', (0.022, 0.022, 0.023), 0.40)
    M['chip_r'] = principled('chip_r', (0.02, 0.02, 0.02), 0.5)
    M['chip_c'] = principled('chip_c', (0.42, 0.30, 0.19), 0.45)
    M['chip_l'] = principled('chip_l', (0.10, 0.10, 0.10), 0.5)
    M['chip_led'] = principled('chip_led', (0.75, 0.74, 0.62), 0.3)
    M['ferrite'] = principled('ferrite', (0.035, 0.035, 0.035), 0.7)
    M['steel'] = principled('steel', (0.62, 0.62, 0.61), 0.30, 1.0)
    M['shield'] = principled('shield', (0.70, 0.70, 0.68), 0.26, 1.0)
    M['module'] = principled('module', (0.012, 0.02, 0.014), 0.35, **{'Coat Weight': 0.3, 'Coat Roughness': 0.2})
    M['cream'] = principled('cream', (0.78, 0.74, 0.62), 0.45)
    M['spring'] = principled('spring', (0.83, 0.62, 0.28), 0.28, 1.0)
    M['irblack'] = principled('irblack', (0.012, 0.008, 0.016), 0.06, **{'Coat Weight': 0.6, 'Coat Roughness': 0.05})
    M['cell'] = principled('cell', (0.56, 0.57, 0.58), 0.33, 1.0)
    M['ring'] = principled('ring', (0.58, 0.58, 0.57), 0.34, 1.0)
    M['screw'] = principled('screw', (0.05, 0.05, 0.05), 0.40, 1.0)
    # a light pipe: clear plastic, frosted. Under it the lamp: white when off, and a light group of its own when on.
    M['pipe'] = principled('pipe', (0.93, 0.93, 0.91), 0.42, **{'Transmission Weight': 1.0, 'IOR': 1.46})
    for led in LEDS:
        m = principled('lamp_' + led, (0.72, 0.72, 0.70), 0.6)
        m.node_tree.nodes['Principled BSDF'].inputs['Emission Color'].default_value = (1, 1, 1, 1)
        m.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value = 30.0
        M['lamp_' + led] = m
    return M


# ---------------------------------------------------------------- geometry
def add_mesh(name, tm, mat, rig, uv=None, sharp=32, bevel=0.0):
    tm.merge_vertices()
    me = bpy.data.meshes.new(name)
    me.from_pydata(tm.vertices.tolist(), [], tm.faces.tolist())
    me.update()
    for p in me.polygons:
        p.use_smooth = True
    me.set_sharp_from_angle(angle=math.radians(sharp))
    if uv is not None:
        layer = me.uv_layers.new(name='uv')
        z0, (ux0, uy0, ux1, uy1) = uv
        for poly in me.polygons:
            up = poly.normal.z > 0.9
            for li in poly.loop_indices:
                v = me.vertices[me.loops[li].vertex_index].co
                layer.data[li].uv = ((v.x - ux0) / (ux1 - ux0), (v.y - uy0) / (uy1 - uy0)) if up and v.z > z0 else (-1.0, -1.0)
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    ob.parent = rig
    me.materials.append(mat)
    if bevel:
        b = ob.modifiers.new('bevel', 'BEVEL')
        b.width = bevel; b.segments = 2; b.limit_method = 'ANGLE'
    return ob


def stl(name):
    return trimesh.load(os.path.join(MESH, name + '.stl'), process=True)


def box(x0, y0, z0, x1, y1, z1):
    return trimesh.creation.box(extents=(x1 - x0, y1 - y0, z1 - z0), transform=trimesh.transformations.translation_matrix(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)))


def helix(x0, y0, x1, y1, wire=0.75, pitch=1.9):
    """A helical spring lying along y in the footprint given, standing on the board."""
    r = (x1 - x0) / 2 - wire / 2
    cx, cz = (x0 + x1) / 2, ZB + r + wire / 2
    turns = (y1 - y0 - wire) / pitch
    n, sides = int(turns * 28), 10
    ts = np.linspace(0, turns * 2 * math.pi, n)
    verts, faces = [], []
    for t in ts:
        c = np.array((cx + r * math.cos(t), y0 + wire / 2 + pitch * t / (2 * math.pi), cz + r * math.sin(t)))
        out = np.array((math.cos(t), 0.0, math.sin(t)))                      # away from the axis
        tan = np.array((-r * math.sin(t), pitch / (2 * math.pi), r * math.cos(t)))
        side = np.cross(tan / np.linalg.norm(tan), out)
        for a in np.linspace(0, 2 * math.pi, sides, endpoint=False):
            verts.append(c + wire / 2 * (math.cos(a) * out + math.sin(a) * side))
    for i in range(n - 1):
        for j in range(sides):
            a, b = i * sides + j, i * sides + (j + 1) % sides
            faces += [(a, b, b + sides), (a, b + sides, a + sides)]
    for base, flip in ((0, True), ((n - 1) * sides, False)):                 # close the two ends
        for j in range(1, sides - 1):
            f = (base, base + j, base + j + 1)
            faces.append(f[::-1] if not flip else f)
    tm = trimesh.Trimesh(np.array(verts), np.array(faces), process=False)
    tm.fix_normals()
    return tm


def board_parts(M, rig):
    out = []
    for p in json.load(open(BOARD_PARTS)):
        n, pkg = p['name'], p['pkg']
        x0, y0, x1, y1 = p['x0'], p['y0'], p['x1'], p['y1']
        if n in ('J4', 'J5', 'J6', 'D5') or n in SPRINGS or pkg.startswith('ANT_FEED'):
            continue                                        # bare pads; the IR LED has a mesh of its own; springs below
        if n == 'U11':                                      # the infrared receiver stands, its lens towards the top edge
            out.append(add_mesh(n, box(42.0, 83.5, ZB, 48.9, 87.3, ZB + 7.45), M['ic'], rig, bevel=0.12))
            out.append(add_mesh(n + '_lens', trimesh.creation.icosphere(3, 2.5).apply_translation((45.46, 86.9, ZB + 4.9)), M['irblack'], rig))
            continue
        h = next(v for k, v in HEIGHT.items() if pkg.startswith(k))
        if pkg.startswith('ESP32'):                         # a module: its own small board, a can over the radio, the antenna left bare
            a = 5.4
            out.append(add_mesh(n + '_pcb', box(x0, y0, ZB, x1, y1, ZB + 0.8), M['module'], rig, bevel=0.04))
            cx0, cx1 = (x0 + a, x1 - 0.7) if (x0 + x1) / 2 < 35 else (x0 + 0.7, x1 - a)
            out.append(add_mesh(n, box(cx0, y0 + 0.7, ZB + 0.8, cx1, y1 - 0.7, ZB + h), M['shield'], rig, bevel=0.14))
        elif pkg.startswith('EBYTE'):
            out.append(add_mesh(n + '_pcb', box(x0, y0, ZB, x1, y1, ZB + 0.8), M['module'], rig, bevel=0.04))
            out.append(add_mesh(n, box(x0 + 1.0, y0 + 1.0, ZB + 0.8, x1 - 1.0, y1 - 1.0, ZB + 2.9), M['shield'], rig, bevel=0.14))
        else:
            kind = next(v for k, v in KIND.items() if pkg.startswith(k))
            out.append(add_mesh(n, box(x0, y0, ZB, x1, y1, ZB + h), M[kind], rig, bevel=min(0.1, h / 6)))
    for n, fp in SPRINGS.items():
        out.append(add_mesh(n, helix(*fp), M['spring'], rig, sharp=80))
    return out


TRAVEL = {'shell': 52, 'board': 16, 'cell': -4, 'plate': -26, 'ring': -44}       # mm along the device's normal, taken apart


def build(explode=0.0, only=None, flip=False):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = 'CYCLES'
    M = materials()
    rig = bpy.data.objects.new('rig', None)
    s.collection.objects.link(rig)
    m = Matrix.Scale(MM, 4)
    if flip:                                                # face down, the back plate and its ring up
        m = Matrix.Scale(MM, 4) @ Matrix.Translation((X0 + X1, 0, T)) @ Matrix.Rotation(math.pi, 4, 'Y')
    rig.matrix_world = m
    groups = {g: [] for g in TRAVEL}
    want = lambda g: not only or g == only
    if want('shell'):
        groups['shell'].append(add_mesh('shell', stl('shell'), M['face'], rig, uv=(T - 0.01, (X0, Y0, X1, Y1))))
        for led, (x, y) in LEDS.items():
            groups['shell'].append(add_mesh('pipe_' + led, stl('pipe_green' if led == 'status' else 'pipe_orange'), M['pipe'], rig, sharp=50))
            lamp = add_mesh('lamp_' + led, trimesh.creation.cylinder(radius=0.74, height=0.3, sections=32).apply_translation((x, y, T - 1.1)), M['lamp_' + led], rig)
            lamp.lightgroup = led
            groups['shell'].append(lamp)
    if want('board'):
        groups['board'].append(add_mesh('pcb', stl('pcb'), M['pcb'], rig, uv=(ZB - 0.01, (0, 0, 70, 89))))
        groups['board'].append(add_mesh('irled', stl('irled'), M['irblack'], rig, sharp=50))
        groups['board'] += board_parts(M, rig)
    if want('cell'):
        groups['cell'].append(add_mesh('cell', stl('battery'), M['cell'], rig, bevel=0.9))
    if want('plate'):
        groups['plate'].append(add_mesh('plate', stl('plate'), M['body'], rig))
    if want('ring'):
        groups['ring'].append(add_mesh('ring', stl('ring'), M['ring'], rig, bevel=0.08))
        groups['ring'].append(add_mesh('screws', stl('screws'), M['screw'], rig, sharp=50))
    for g, obs in groups.items():
        for ob in obs:
            ob.location = (0, 0, TRAVEL[g] * explode)
            ob.pass_index = 1
    return s, rig, M


def area(name, loc, target, size, power, size_y=None):
    L = bpy.data.lights.new(name, 'AREA')
    L.shape = 'RECTANGLE' if size_y else 'SQUARE'
    L.size = size
    if size_y:
        L.size_y = size_y
    L.energy = power
    ob = bpy.data.objects.new(name, L)
    bpy.context.scene.collection.objects.link(ob)
    ob.location = loc
    ob.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    ob.lightgroup = 'studio'
    return ob


def away(target, az, el, dist):
    a, e = math.radians(az), math.radians(el)
    return Vector(target) + Vector((math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e))) * dist


def studio(s, c, az, floor=True, soft=False):
    """Lights placed from where the camera stands (az): a broad key behind and to the left that draws a sheen across
    the face, a strip that catches the near edges, a low fill and a top."""
    area('key', away(c, az - 128, 56, 0.62), c, 0.60, 15)
    area('rim', away(c, az + 125, 20, 0.55), c, 0.50, 10, size_y=0.10)
    area('fill', away(c, az + 40, 24, 0.60), c, 0.50, 1.6)
    area('side', away(c, az - 62, 16, 0.55), c, 0.40, 2.6, size_y=0.16)
    area('top', away(c, az - 20, 80, 0.70), c, 0.60, 2.4 if not soft else 5.0)
    w = bpy.data.worlds.new('w')
    w.use_nodes = True
    w.node_tree.nodes['Background'].inputs['Color'].default_value = (0.0035, 0.0035, 0.0033, 1)
    w.lightgroup = 'studio'
    s.world = w
    if floor:
        me = bpy.data.meshes.new('floor')
        k = 3.0
        me.from_pydata([(-k, -k, 0), (k, -k, 0), (k, k, 0), (-k, k, 0)], [], [(0, 1, 2, 3)])
        ob = bpy.data.objects.new('floor', me)
        s.collection.objects.link(ob)
        me.materials.append(principled('floor', (0.0024, 0.0024, 0.0023), 0.28, **{'Specular IOR Level': 0.3}))


def camera(s, name, target, az, el, dist, lens=85, ortho=None, shift=(0, 0)):
    cd = bpy.data.cameras.new(name)
    ob = bpy.data.objects.new(name, cd)
    s.collection.objects.link(ob)
    ob.location = away(target, az, el, dist)
    ob.rotation_euler = (Vector(target) - ob.location).to_track_quat('-Z', 'Y').to_euler()
    if ortho:
        cd.type = 'ORTHO'
        cd.ortho_scale = ortho
    else:
        cd.lens = lens
        cd.sensor_width = 36
    cd.shift_x, cd.shift_y = shift
    cd.clip_start, cd.clip_end = 0.01, 20
    s.camera = ob
    return ob


def top_camera(s, scale):
    """Straight down on the face, square to it."""
    cd = bpy.data.cameras.new('top')
    ob = bpy.data.objects.new('top', cd)
    s.collection.objects.link(ob)
    cd.type = 'ORTHO'
    cd.ortho_scale = scale
    ob.location = (CENTRE[0] * MM, CENTRE[1] * MM, 0.6)
    ob.rotation_euler = (0, 0, 0)
    cd.clip_start, cd.clip_end = 0.01, 5
    s.camera = ob
    return ob


SHOTS = {
    # name: (width, height, samples)
    'hero': (1920, 1080, 260),
    'top': (1200, 1600, 200),
    'back': (1600, 1200, 160),
    'apart': (1200, 1520, 110),
}
GROUPS = ['studio', 'status', 'charge']
VIEW = {'hero': -34, 'top': 0, 'back': -150, 'apart': -38}     # where the camera stands, for the lights


def setup_shot(shot, s):
    c = Vector((CENTRE[0] * MM, CENTRE[1] * MM, 0.009))
    if shot == 'hero':
        camera(s, 'hero', c, az=VIEW[shot], el=38, dist=0.56, lens=92, shift=(-0.168, -0.03))
    elif shot == 'top':
        top_camera(s, 0.1245)
    elif shot == 'back':
        camera(s, 'back', c, az=VIEW[shot], el=44, dist=0.56, lens=92)
    elif shot == 'apart':
        # no perspective: taking the device apart then only slides each layer, so the page can do it
        camera(s, 'apart', c + Vector((0, 0, 0.004)), az=VIEW[shot], el=29, dist=1.2, ortho=0.186)


def render(shot, preview=False, explode=0.0, tag='', samples=None, scale=None, only=None, floor=True, film=False):
    s, rig, M = build(explode, only, flip=(shot == 'back'))
    studio(s, Vector((CENTRE[0] * MM, CENTRE[1] * MM, 0.009)), VIEW[shot], floor=floor, soft=(shot == 'top'))
    setup_shot(shot, s)
    w, h, spp = SHOTS[shot]
    k = scale if scale else (0.4 if preview else 1.0)
    s.render.resolution_x, s.render.resolution_y = round(w * k), round(h * k)
    s.render.resolution_percentage = 100
    s.render.film_transparent = film
    vl = s.view_layers[0]
    for g in GROUPS:
        vl.lightgroups.add(name=g)
    vl.use_pass_object_index = True
    vl.cycles.denoising_store_passes = True
    c = s.cycles
    c.samples = samples or (40 if preview else spp)
    c.use_adaptive_sampling = False
    c.use_denoising = False
    c.max_bounces = 10
    c.diffuse_bounces = 4
    c.glossy_bounces = 4
    c.transmission_bounces = 8
    c.caustics_reflective = False
    c.caustics_refractive = False
    c.sample_clamp_indirect = 8.0
    ims = s.render.image_settings
    try:
        ims.media_type = 'MULTI_LAYER_IMAGE'
    except Exception:
        pass
    ims.file_format = 'OPEN_EXR_MULTILAYER'
    ims.color_depth = '32'
    ims.exr_codec = 'ZIP'
    name = shot + tag
    s.render.filepath = os.path.join(OUT, name + '.exr')
    bpy.ops.render.render(write_still=True)

    # where things are in the picture, for the page, as fractions of its width and height
    cam, m = s.camera, rig.matrix_world

    def project(x, y, z):
        v = world_to_camera_view(s, cam, m @ Vector((x, y, z)))
        return [round(v.x, 6), round(1 - v.y, 6)]

    geo = {'size': [s.render.resolution_x, s.render.resolution_y]}
    geo['face'] = [project(X0, Y1, T), project(X1, Y1, T), project(X1, Y0, T), project(X0, Y0, T)]      # upper left, then clockwise, seen from the front
    geo['leds'] = {k: project(x, y, T) for k, (x, y) in LEDS.items()}
    o, n = project(*CENTRE, 0), project(*CENTRE, 1)
    geo['normal'] = [round(n[0] - o[0], 6), round(n[1] - o[1], 6)]
    geo['travel'] = TRAVEL
    json.dump(geo, open(os.path.join(OUT, name + '.json'), 'w'), indent=1)
    print('rendered', name, geo['size'])


if __name__ == '__main__':
    a = sys.argv[1:]
    kw = {}

    def opt(flag, cast=str):
        return cast(a[a.index(flag) + 1]) if flag in a else None

    if '--preview' in a:
        kw['preview'] = True
    for flag, key, cast in (('--explode', 'explode', float), ('--tag', 'tag', str), ('--samples', 'samples', int), ('--scale', 'scale', float), ('--only', 'only', str)):
        v = opt(flag, cast)
        if v is not None:
            kw[key] = v
    if '--nofloor' in a:
        kw['floor'] = False
    if '--film' in a:
        kw['film'] = True
    render(a[0], **kw)
