#!/usr/bin/env python3
"""Fox One case: parametric CadQuery model.

Two printed parts:
  shell  - the visible face and the four side walls, one piece. Printed face down.
  plate  - the back plate on the phone side, with the recess for the magnetic ring.

Coordinates are the board's own (origin at the board's bottom-left corner, x right,
y up towards the IR end), with z = 0 at the phone side and increasing to the face.

  python fox_case.py [output folder]        (default: the folder above this one)

Writes fox_case_shell / _plate as STL (print position) and STEP, the UV printing jig, runs a fit check
against the board (board_parts.json), and leaves assembly-position meshes in build/ for render.py.
Needs: cadquery, shapely. wolf_art.json comes from wolf_art.py.
"""
import json, math, os, sys
import cadquery as cq
from shapely.geometry import Point, Polygon

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(HERE)
BUILD = os.path.join(HERE, 'build')
os.makedirs(OUT, exist_ok=True); os.makedirs(BUILD, exist_ok=True)

# ----------------------------------------------------------------------------
# Parameters (mm). Change these, run again.
# ----------------------------------------------------------------------------
BOARD_W, BOARD_H, PCB_T = 70.0, 89.0, 1.6
HOLES = [(29.5, 2.2), (40.5, 2.2), (2.5, 86.5), (67.5, 86.5)]   # board mounting holes, 2.2 mm

WALL = 2.0            # side walls
FACE_T = 1.6          # the visible face
PLATE_T = 2.0         # back plate
BATTERY_BAY = 4.6     # height under the board for the cell (cell up to about 4.2 thick)
CAVITY_H = 8.0        # height above the board (TSOP38238 is the tallest part at 7.45)
GAP_SIDE = 0.4        # board edge to wall, left and right
GAP_BOTTOM = 3.0      # below the board's bottom edge: the battery wires come up here
IR_BAY = 10.8         # above the board's top edge: the IR LED lies here (tip about 8.1 past the edge). 2 mm more
                      # than it needs, so the ring sits 2 mm higher on the board and the camera notch's wall
                      # fits between the board and the phone's camera rim (see CAM_ below)
CORNER = 3.5          # 45-degree corners in plan
FACE_CHAMFER = 1.2    # edge between face and walls
RIM_CHAMFER = 0.5     # phone-side edge
PLATE_LIP = 1.0       # the plate sits this far into the wall, on a ledge
PLATE_GAP = 0.15      # clearance around the plate
POST_PLAY = 0.1       # plate posts stop this short of the board so the plate always seats flush
JIG_WALL, JIG_H, JIG_GAP = 5.0, 6.0, 0.2     # UV printing jig: a frame around the shell, face up

# Magnetic ring (MagSafe-style steel ring, 54 to 57 mm outside, 45 to 46 inside, 0.5 to 0.65 thick)
STEEL_RING_OD = 58.0  # the steel ring in use
RING_OD, RING_ID = STEEL_RING_OD + 0.4, 44.4
RING_DEPTH = 0.6
RING_FROM_TOP = 31.4  # ring centre below the case's top edge. Near the top, like a MagSafe wallet,
                      # so the case hangs below the phone's cameras. The board drawing's reference
                      # ring is at board y = 30; set RING_Y = 30.0 below to use that instead.

# The phone's camera bump, around the ring. Measured on a Galaxy S Ultra in a TORRAS MagSafe case (photo, scaled
# by the case's 56 mm printed ring): the outer edge of the raised camera rim, from the ring centre, seen from the
# case's face (the phone's back), with the IR end up.
CAM_BOTTOM = 21.8     # its bottom edge, this far above the ring centre
CAM_RIGHT = 11.6      # its right edge, this far left of the ring centre
CAM_NEAR = 29.6       # its rounded corner, this far from the ring centre at the nearest point
CAM_CLEAR = 0.8       # the notch stays this far from the rim along its straight edges
CAM_CLEAR_CORNER = 0.7  # and this far at the corner, where the notch is an arc around the ring
NOTCH_CORNER = 1.5    # the 45-degree corner where a notch's floor meets the side wall: smaller than CORNER,
                      # because the board's top corners are just inside it
# The right corner is cut the same way as the left, so the case is symmetric: the IR end becomes a nose

# Fasteners: 4 x M2 x 12 countersunk machine screws (M2 x 14 also fits), cut their own thread
SCREW_PILOT = 1.75; PILOT_DEPTH = 7.0
SCREW_CLEAR = 2.3; SCREW_HEAD = 4.4; SCREW_SINK = 1.05

# Openings
USB_Y, USB_Z_ABOVE_PCB, USB_W, USB_H = 31.0, 1.58, 13.0, 7.2      # passes a full-size USB-C plug moulding
SD_Y, SD_W, SD_Z0, SD_Z1 = 32.0, 12.5, -0.1, 2.1                  # microSD slot, z relative to board top
SD_SCOOP_W, SD_SCOOP_H, SD_SCOOP_D = 17.0, 6.6, 1.0               # fingernail scoop around it
IR_Z0, IR_Z1 = 0.2, 6.6                                           # IR window, z relative to board top
IR_BAND = 13.5        # the IR window wraps round the nose this far either side of the centre line (the receiver
                      # sits under the nose's right shoulder, so it sees out through the side of the nose)
IR_BAND_Y0 = 92.0     # and starts this high, above the board and below the nose's walls
IR_RIB_X = (37.0, 38.2)                                           # light baffle between LED and receiver
IR_TX_X, IR_RX_X = 32.43, 45.46                                   # where the LED and the receiver sit along the top edge
NFC_ZONE = (6.0, 61.0, 64.0, 78.0)                                # the NFC antenna behind the face: x0, y0, x1, y1
LEDS = [(24.5, 49.0), (22.5, 33.5)]      # D1 status (green), D2 charge (orange)
BUTTONS = [(14.5, 37.4), (20.5, 37.4)]   # SW1 BOOT, SW2 RESET
PIPE_D, PIPE_TUBE, PIPE_ABOVE = 2.0, 4.0, 1.2      # light pipe: a stub of clear 1.75 mm filament
PIN_D, PIN_TUBE, PIN_ABOVE = 1.8, 3.6, 2.2         # paperclip pinhole with a guide tube

# Face graphics. The face is flat: the graphics are UV printed (uv_art.py draws them).
# FACE_RELIEF = True cuts the wolf, wordmark and hairline into the face instead (the first version of
# the case) and also writes fox_case_inlay.stl for a two-colour print.
FACE_RELIEF = False
ART_DEPTH = 0.4       # relief depth: two 0.2 mm layers
RULE_Y, RULE_W = 12.0, 0.6               # hairline, wraps onto both side walls
WOLF_CENTRE = (35.0, 67.0)               # wolf_art.json sets its size
WORD, WORD_CAP, WORD_TRACK = 'FOX ONE', 3.8, 0.213      # cap height mm, tracking in em (15 px, +3.2)
WORD_Y = 4.0                             # centre line of the wordmark
FONTS = ['/usr/share/fonts/opentype/inter/Inter-Bold.otf', 'C:/Windows/Fonts/arialbd.ttf',      # the first one found is used;
         '/System/Library/Fonts/Supplemental/Arial Bold.ttf',                                   # any bold grotesque works
         '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf']
FONT = next((f for f in FONTS if os.path.exists(f)), None)

# ----------------------------------------------------------------------------
X0, X1 = -GAP_SIDE - WALL, BOARD_W + GAP_SIDE + WALL
Y0, Y1 = -GAP_BOTTOM - WALL, BOARD_H + IR_BAY + WALL
Z_PCB0 = PLATE_T + BATTERY_BAY
Z_PCB1 = Z_PCB0 + PCB_T
Z_IN = Z_PCB1 + CAVITY_H                 # inside of the face
T = Z_IN + FACE_T                        # total thickness
RING_X = BOARD_W / 2
RING_Y = Y1 - RING_FROM_TOP
K = 2 - math.sqrt(2)
# The camera notch: the case's top-left corner (seen from the face) is cut away around the camera bump, and the
# top-right corner the same way, mirrored about the centre line
NOTCH_Y = RING_Y + CAM_BOTTOM - CAM_CLEAR          # the notches' floor
NOTCH_X = RING_X - CAM_RIGHT + CAM_CLEAR           # the left notch's step up to the nose (the right one mirrors it)
NOTCH_R = CAM_NEAR - CAM_CLEAR_CORNER              # their inner corners: arcs round the ring centre


def outline_segments(inset=0.0):
    """The case outline in plan, offset inwards by `inset`: a start point and segments ('L', end) or
    ('A', middle, end). 45-degree corners, and a notch in each top corner (the left one clears the camera, the
    right one mirrors it) with its corner an arc round the ring, which leaves a nose at the IR end."""
    c = CORNER - inset * K
    cn = max(0.0, NOTCH_CORNER - inset * K)
    x0, x1, y0, y1 = X0 + inset, X1 - inset, Y0 + inset, Y1 - inset
    ny, nr = NOTCH_Y - inset, NOTCH_R - inset
    half = RING_X - NOTCH_X - inset                     # the nose's half width at its steps
    tr0 = math.atan2(ny - RING_Y, math.sqrt(nr * nr - (ny - RING_Y) ** 2))   # right arc: from the floor ...
    tr1 = math.atan2(math.sqrt(nr * nr - half * half), half)                  # ... up to the step
    tl0, tl1 = math.pi - tr1, math.pi - tr0                                   # left arc: from the step down to the floor
    at = lambda t: (RING_X + nr * math.cos(t), RING_Y + nr * math.sin(t))
    assert at(tr1)[1] < y1 - c and at(tr0)[0] < x1 - cn, 'the notches do not fit the outline'
    right = [('L', (x1, ny - cn)), ('L', (x1 - cn, ny))] if cn > 0.001 else [('L', (x1, ny))]
    left = [('L', (x0 + cn, ny)), ('L', (x0, ny - cn))] if cn > 0.001 else [('L', (x0, ny))]
    return (x0 + c, y0), ([('L', (x1 - c, y0)), ('L', (x1, y0 + c))] + right +
                          [('L', at(tr0)), ('A', at((tr0 + tr1) / 2), at(tr1)),
                           ('L', (RING_X + half, y1 - c)), ('L', (RING_X + half - c, y1)),
                           ('L', (RING_X - half + c, y1)), ('L', (RING_X - half, y1 - c)),
                           ('L', at(tl0)), ('A', at((tl0 + tl1) / 2), at(tl1))] + left + [('L', (x0, y0 + c))])

def outline(inset=0.0, step=math.radians(1.0)):
    """The same outline as a list of points, the arc sampled every degree."""
    start, segs = outline_segments(inset)
    pts = [start]
    for seg in segs:
        if seg[0] == 'L':
            pts.append(seg[1])
        else:
            t0 = math.atan2(pts[-1][1] - RING_Y, pts[-1][0] - RING_X)
            t1 = math.atan2(seg[2][1] - RING_Y, seg[2][0] - RING_X)
            r = math.hypot(seg[2][0] - RING_X, seg[2][1] - RING_Y)
            n = max(2, int(abs(t1 - t0) / step) + 1)
            pts += [(RING_X + r * math.cos(t0 + (t1 - t0) * k / n), RING_Y + r * math.sin(t0 + (t1 - t0) * k / n)) for k in range(1, n + 1)]
    return pts

def outline_prism(inset, z0, z1):
    """The outline, offset inwards by `inset`, as a solid from z0 to z1 (the arc kept a true arc)."""
    start, segs = outline_segments(inset)
    wp = cq.Workplane('XY').workplane(offset=z0).moveTo(*start)
    for seg in segs:
        wp = wp.lineTo(*seg[1]) if seg[0] == 'L' else wp.threePointArc(seg[1], seg[2])
    return wp.close().extrude(z1 - z0)

def prism(pts, z0, z1):
    return cq.Workplane('XY').workplane(offset=z0).polyline(pts).close().extrude(z1 - z0)

def box(x0, y0, z0, x1, y1, z1):
    return cq.Workplane('XY').box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))

def cyl(x, y, z0, z1, d):
    return cq.Workplane('XY').workplane(offset=z0).center(x, y).circle(d / 2).extrude(z1 - z0)

def funnel(origin, inward, xdir, w_out, h_out, w_in, h_in, depth):
    """A chamfered mouth: rectangle w_out x h_out on the surface narrowing to w_in x h_in at `depth`."""
    o = tuple(a - 0.01 * b for a, b in zip(origin, inward))
    return (cq.Workplane(cq.Plane(origin=o, xDir=xdir, normal=inward))
            .rect(w_out, h_out).workplane(offset=depth + 0.01).rect(w_in, h_in).loft(combine=True))

def body(inset=0.0):
    s = outline_prism(inset, 0 if inset == 0 else -1, T - inset)
    s = s.faces('>Z').edges().chamfer(FACE_CHAMFER - inset * K)
    return s.faces('<Z').edges().chamfer(RIM_CHAMFER) if inset == 0 else s


# ----------------------------------------------------------------------------
# Face graphics
# ----------------------------------------------------------------------------
def wolf_tool(z0, z1):
    art = json.load(open(os.path.join(HERE, 'wolf_art.json')))
    ox, oy = WOLF_CENTRE
    wire = lambda pts: cq.Wire.makePolygon([cq.Vector(x + ox, y + oy, z0) for x, y in pts], close=True)
    face = cq.Face.makeFromWires(wire(art['outline']), [wire(f) for f in art['facets']])
    return cq.Workplane('XY').add(cq.Solid.extrudeLinear(face, cq.Vector(0, 0, z1 - z0))), art

def wordmark_tool(z0, z1):
    """The name in the wordmark style: bold, uppercase, wide tracking. Letters are placed one by one."""
    def letters(size):
        t = cq.Workplane('XY').text(WORD, size, z1 - z0, fontPath=FONT, halign='left', valign='bottom', combine=False)
        return sorted(t.solids().vals(), key=lambda s: s.Center().x)
    probe = letters(10.0)[0].BoundingBox()                   # 'F': flat top and bottom
    size = 10.0 * WORD_CAP / (probe.ymax - probe.ymin)
    sol = letters(size)
    base = sol[0].BoundingBox().ymin
    track = WORD_TRACK * size
    idx = [k for k, ch in enumerate(WORD) if ch != ' ']        # a space takes one tracking step too
    assert len(sol) == len(idx), 'one solid per letter expected (no i, j or accents in the name)'
    out = [s.translate(cq.Vector(k * track, 0, 0)) for s, k in zip(sol, idx)]
    x_min = min(s.BoundingBox().xmin for s in out); x_max = max(s.BoundingBox().xmax for s in out)
    shift = cq.Vector(BOARD_W / 2 - (x_min + x_max) / 2, WORD_Y - WORD_CAP / 2 - base, z0)
    wp = cq.Workplane('XY')
    for s in out:
        wp = wp.add(s.translate(shift))
    return wp, x_max - x_min

def rule_tool():
    slab = box(X0 - 1, RULE_Y - RULE_W / 2, 0, X1 + 1, RULE_Y + RULE_W / 2, T + 1)
    return slab.intersect(body()).cut(body(ART_DEPTH))


# ----------------------------------------------------------------------------
# Shell
# ----------------------------------------------------------------------------
def make_shell_core():
    s = body()
    s = s.cut(outline_prism(WALL, -1, Z_IN))                               # the cavity
    s = s.cut(outline_prism(WALL - PLATE_LIP, -1, PLATE_T))                # ledge for the plate

    # Screw bosses: from the face down onto the board, one per mounting hole
    for x, y in HOLES:
        if y < BOARD_H / 2:   # bottom pair: slim, flat towards the coil pads between them, tied to the bottom wall
            side = 1 if x < BOARD_W / 2 else -1
            b = cyl(x, y, Z_PCB1, Z_IN + 0.01, 4.0).intersect(
                box(min(x - 3 * side, x + 1.45 * side), y - 3, Z_PCB1, max(x - 3 * side, x + 1.45 * side), y + 3, Z_IN + 0.01))
            b = b.union(box(x - 1.2, Y0 + WALL - 0.01, Z_PCB1, x + 1.2, y, Z_IN + 0.01))
        else:                 # top pair: tied to the side wall next to them
            b = cyl(x, y, Z_PCB1, Z_IN + 0.01, 5.0)
            xa, xb = (X0 + WALL - 0.01, x) if x < BOARD_W / 2 else (x, X1 - WALL + 0.01)
            b = b.union(box(xa, y - 1.2, Z_PCB1, xb, y + 1.2, Z_IN + 0.01))
        s = s.union(b)
    for x, y in HOLES:
        s = s.cut(cyl(x, y, Z_PCB1 - 0.01, Z_PCB1 + PILOT_DEPTH, SCREW_PILOT))

    # Light pipes over the two LEDs and pinholes over the two buttons
    for x, y in LEDS:
        s = s.union(cyl(x, y, Z_PCB1 + PIPE_ABOVE, Z_IN + 0.01, PIPE_TUBE))
    for x, y in BUTTONS:
        s = s.union(cyl(x, y, Z_PCB1 + PIN_ABOVE, Z_IN + 0.01, PIN_TUBE))
    for x, y in LEDS:
        s = s.cut(cyl(x, y, Z_PCB1, T + 1, PIPE_D))
    for x, y in BUTTONS:
        s = s.cut(cyl(x, y, Z_PCB1, T + 1, PIN_D))

    # IR: one window that wraps round the nose (its top and both shoulders), with a rib inside between the LED
    # and the receiver. The LED looks out of the top; the receiver sits under the right shoulder and looks out there
    s = s.cut(box(RING_X - IR_BAND, IR_BAND_Y0, Z_PCB1 + IR_Z0, RING_X + IR_BAND, Y1 + 1, Z_PCB1 + IR_Z1))
    s = s.union(box(IR_RIB_X[0], BOARD_H + 0.6, Z_PCB0, IR_RIB_X[1], Y1 - WALL + 0.01, Z_IN + 0.01))

    # USB-C in the left wall
    usb_z = Z_PCB1 + USB_Z_ABOVE_PCB
    s = s.cut(box(X0 - 1, USB_Y - USB_W / 2, usb_z - USB_H / 2, X0 + WALL + 0.5, USB_Y + USB_W / 2, usb_z + USB_H / 2))
    s = s.cut(funnel((X0, USB_Y, usb_z), (1, 0, 0), (0, 1, 0), USB_W + 1.6, USB_H + 1.6, USB_W, USB_H, 0.8))

    # microSD in the right wall: a slot inside a shallow scoop
    sd_zc = Z_PCB1 + (SD_Z0 + SD_Z1) / 2
    s = s.cut(box(X1 - WALL - 0.5, SD_Y - SD_W / 2, Z_PCB1 + SD_Z0, X1 + 1, SD_Y + SD_W / 2, Z_PCB1 + SD_Z1))
    s = s.cut(funnel((X1, SD_Y, sd_zc), (-1, 0, 0), (0, 1, 0), SD_SCOOP_W + 2 * SD_SCOOP_D, SD_SCOOP_H + 2 * SD_SCOOP_D,
                     SD_SCOOP_W, SD_SCOOP_H, SD_SCOOP_D))

    # Where the notch's arc runs close round the ring, the ring's recess carries on into the shell's rim
    s = s.cut(ring_recess())
    return s


def ring_recess():
    return cyl(RING_X, RING_Y, -0.01, RING_DEPTH, RING_OD).cut(cyl(RING_X, RING_Y, -1, RING_DEPTH + 1, RING_ID))


# ----------------------------------------------------------------------------
# Back plate
# ----------------------------------------------------------------------------
def make_plate():
    p = outline_prism(WALL - PLATE_LIP + PLATE_GAP, 0, PLATE_T)
    for x, y in HOLES:
        p = p.union(cyl(x, y, PLATE_T - 0.01, Z_PCB0 - POST_PLAY, 5.0))
    p = p.cut(ring_recess())
    for x, y in HOLES:
        p = p.cut(cyl(x, y, -1, Z_PCB0 + 1, SCREW_CLEAR))
        cone = cq.Solid.makeCone(SCREW_HEAD / 2 + 0.01, SCREW_CLEAR / 2, SCREW_SINK, cq.Vector(x, y, -0.01), cq.Vector(0, 0, 1))
        p = p.cut(cq.Workplane('XY').add(cone))
    # a nail notch on the bottom edge to lift the plate out; it opens onto the ledge, not into the case
    edge = Y0 + WALL - PLATE_LIP + PLATE_GAP
    p = p.cut(box(BOARD_W / 2 - 4, edge - 1, -1, BOARD_W / 2 + 4, edge + 0.9, PLATE_T + 1))
    return p


# ----------------------------------------------------------------------------
# UV printing jig
# ----------------------------------------------------------------------------
def make_jig():
    """A frame that holds the shell face up on the printer bed. Its outside is a plain rectangle, so it
    can sit against the bed's corner or rulers; the case's corner is JIG_WALL in from the jig's corner.
    The notch marks the IR end of the case."""
    j = box(X0 - JIG_WALL, Y0 - JIG_WALL, 0, X1 + JIG_WALL, Y1 + JIG_WALL, JIG_H)
    j = j.cut(outline_prism(-JIG_GAP, -1, JIG_H + 1))
    notch = [(BOARD_W / 2 - 3, Y1 + JIG_WALL + 0.01), (BOARD_W / 2 + 3, Y1 + JIG_WALL + 0.01), (BOARD_W / 2, Y1 + JIG_WALL - 2.5)]
    return j.cut(prism(notch, -1, JIG_H + 1))


# ----------------------------------------------------------------------------
# The board and what goes with it: for the fit check and the pictures only
# ----------------------------------------------------------------------------
HEIGHT = {'R_0402': 0.45, 'C_0402': 0.6, 'C_0603': 0.9, 'L_0603': 0.9, 'C_0805': 1.4, 'LED_0603': 0.7, 'SOT-23': 1.3,
          'D_SOD-123': 1.25, 'SW_SPST_B3U': 1.6, 'EBYTE_E07': 4.5, 'ESP32-S3-MINI': 2.4, 'ESP32-H2-MINI': 2.4,
          'USB_C_RECEPTACLE': 3.3, 'JST_PH_S2B': 6.0, 'DFN-8': 0.8, 'MICROSD': 1.5, 'HVQFN': 0.9, 'CRYSTAL': 0.8,
          'L_BOURNS-SRN4018': 1.8, 'SOIC-16': 1.75}

def make_board():
    """Returns (pcb, [(name, solid)]) with every part as a box of its real height."""
    parts = json.load(open(os.path.join(HERE, 'board_parts.json')))
    pcb = box(0, 0, Z_PCB0, BOARD_W, BOARD_H, Z_PCB1)
    for x, y in HOLES:
        pcb = pcb.cut(cyl(x, y, Z_PCB0 - 1, Z_PCB1 + 1, 2.2))
    out = []
    for p in parts:
        n, pkg = p['name'], p['pkg']
        if n == 'D5':     # IR LED, lying flat, pointing out over the top edge
            led = (cq.Workplane(cq.Plane(origin=(32.43, 88.4, Z_PCB1 + 3.0), xDir=(1, 0, 0), normal=(0, 1, 0)))
                   .circle(2.9).extrude(1.0).faces('>Y').workplane().circle(2.5).extrude(5.2))
            dome = cq.Workplane('XY').sphere(2.5).translate((32.43, 94.6, Z_PCB1 + 3.0))
            out.append((n, led.union(dome).union(box(31.4, 86.2, Z_PCB1, 36.0, 88.4, Z_PCB1 + 3.4))))
        elif n == 'U11':  # IR receiver, standing, lens towards the top edge
            out.append((n, box(42.0, 83.5, Z_PCB1, 48.9, 87.3, Z_PCB1 + 7.45).union(
                cq.Workplane('XY').sphere(2.6).translate((45.46, 86.4, Z_PCB1 + 4.9)).intersect(
                    box(40, 86.4, Z_PCB1, 50, 90, Z_PCB1 + 7.45)))))
        elif n == 'AE1':  # antenna springs: fitted by hand along the edges
            out.append((n, box(0.6, 1.5, Z_PCB1, 6.0, 21.5, Z_PCB1 + 5.6)))
        elif n == 'AE2':
            out.append((n, box(63.8, 4.2, Z_PCB1, 69.4, 18.5, Z_PCB1 + 5.6)))
        elif n in ('J4', 'J5', 'J6'):
            continue      # bare pads
        else:
            h = next((v for k, v in HEIGHT.items() if pkg.startswith(k)), None)
            if h is None:
                raise SystemExit(f'no height for {n} ({pkg})')
            out.append((n, box(p['x0'], p['y0'], Z_PCB1, p['x1'], p['y1'], Z_PCB1 + h)))
    out.append(('J2 plug and wires', box(31.5, 30.5, Z_PCB1, 38.5, 35.7, Z_PCB1 + 6.0)))
    out.append(('microSD card', box(60.0, SD_Y - 5.5, Z_PCB1 + 0.3, 73.3, SD_Y + 5.5, Z_PCB1 + 1.3)))
    return pcb, out

BATTERY = (6.0, 6.0, 64.0, 78.0, 4.2)     # the largest cell that fits: x0, y0, x1, y1, thickness

def volume(wp):
    try:
        return sum(s.Volume() for s in wp.solids().vals())
    except Exception:
        return 0.0

def fit_check(shell, plate, pcb, parts):
    """Every part, grown by a clearance, must miss both printed parts."""
    bad = []
    grown = [('board', box(-0.2, -0.2, Z_PCB0 + 0.02, BOARD_W + 0.2, BOARD_H + 0.2, Z_PCB1 - 0.02))]
    for n, s in parts:
        bb = s.val().BoundingBox()
        if n in ('D5', 'U11'):
            g = s          # exact shapes; the visor and bay around them are checked as modelled
        elif n == 'microSD card':
            g = box(bb.xmin, bb.ymin - 0.3, bb.zmin - 0.2, bb.xmax, bb.ymax + 0.3, bb.zmax + 0.3)
        else:
            g = box(bb.xmin - 0.25, bb.ymin - 0.25, bb.zmin + 0.02, bb.xmax + 0.25, bb.ymax + 0.25, bb.zmax + 0.3)
        grown.append((n, g))
    x0, y0, x1, y1, h = BATTERY
    grown.append(('battery', box(x0, y0, PLATE_T + 0.02, x1, y1, PLATE_T + h)))
    for n, g in grown:
        for label, part in (('shell', shell), ('plate', plate)):
            v = volume(part.intersect(g))
            if v > 0.005:
                bad.append((n, label, v))
    return bad


# ----------------------------------------------------------------------------
if __name__ == '__main__':
    print(f'case {X1 - X0:.1f} x {Y1 - Y0:.1f} x {T:.1f} mm; board top at z {Z_PCB1:.1f}; ring centre ({RING_X:.1f}, {RING_Y:.1f})')
    print(f'notches: floor at y {NOTCH_Y:.2f} ({NOTCH_Y - WALL - BOARD_H:.2f} mm of air above the board inside a {WALL} mm wall), '
          f'steps at x {NOTCH_X:.2f} and {2 * RING_X - NOTCH_X:.2f}, corner arcs r {NOTCH_R:.2f}; ring recess r {RING_OD / 2:.2f}; '
          f'the steel ring overhangs the arc by {max(0, STEEL_RING_OD / 2 - NOTCH_R):.2f} mm')
    assert NOTCH_Y - WALL >= BOARD_H + 0.3, 'the notch wall would hit the board'
    core = make_shell_core()
    plate = make_plate()
    pcb, parts = make_board()
    bad = fit_check(core, plate, pcb, parts)
    print('fit check:', 'clear' if not bad else '')
    for n, label, v in bad:
        print(f'   {n} touches the {label}: {v:.2f} mm3')

    inlay = None
    if FACE_RELIEF:
        wolf, art = wolf_tool(T - ART_DEPTH, T + 0.5)
        word, word_w = wordmark_tool(T - ART_DEPTH, T + 0.5)
        rule = rule_tool()
        poly = Polygon([(x + WOLF_CENTRE[0], y + WOLF_CENTRE[1]) for x, y in art['outline']])
        for (x, y), name in zip(LEDS + BUTTONS, ('D1 light pipe', 'D2 light pipe', 'SW1 pinhole', 'SW2 pinhole')):
            print(f'   {name}: {poly.exterior.distance(Point(x, y)):.1f} mm from the wolf, inside={poly.contains(Point(x, y))}')
        print(f'   wolf spans y {poly.bounds[1]:.1f} to {poly.bounds[3]:.1f}; wordmark {word_w:.1f} mm wide')
        shell = core.cut(wolf).cut(rule)
        for s in word.vals():
            shell = shell.cut(cq.Workplane('XY').add(s))
        inlay = wolf.intersect(body()).union(rule.intersect(box(X0 - 1, Y0 - 1, T - ART_DEPTH - 0.001, X1 + 1, Y1 + 1, T + 1)))
        for s in word.vals():
            inlay = inlay.union(cq.Workplane('XY').add(s).intersect(body()))
    else:
        shell = core
    jig = make_jig()
    print(f'volumes: shell {volume(shell) / 1000:.1f} cm3, plate {volume(plate) / 1000:.1f} cm3, jig {volume(jig) / 1000:.1f} cm3')

    # What uv_art.py needs to know about the face
    json.dump(dict(X0=X0, X1=X1, Y0=Y0, Y1=Y1, CORNER=CORNER, FACE_CHAMFER=FACE_CHAMFER, LEDS=LEDS, BUTTONS=BUTTONS,
                   PIPE_D=PIPE_D, PIN_D=PIN_D, USB_Y=USB_Y, SD_Y=SD_Y, IR_TX_X=IR_TX_X, IR_RX_X=IR_RX_X, NFC_ZONE=NFC_ZONE,
                   JIG_WALL=JIG_WALL, HOLES=HOLES, BOARD_W=BOARD_W, BOARD_H=BOARD_H,
                   NOTCH_X=NOTCH_X, NOTCH_Y=NOTCH_Y, NOTCH_R=NOTCH_R, RING_X=RING_X, RING_Y=RING_Y,
                   OUTLINE=[(round(x, 4), round(y, 4)) for x, y in outline()]), open(os.path.join(HERE, 'face.json'), 'w'), indent=1)

    # Printable files: shell face down, plate phone side down, both sitting on z = 0
    def to_bed(wp):
        w = wp.rotate((0, 0, 0), (1, 0, 0), 180)
        bb = w.val().BoundingBox() if len(w.vals()) == 1 else cq.Compound.makeCompound(w.vals()).BoundingBox()
        return w, bb
    shell_p, bb = to_bed(shell)
    move = (-bb.xmin, -bb.ymin, T)          # the same move for the inlay, so the two stay registered
    stl = dict(tolerance=0.01, angularTolerance=0.1)
    cq.exporters.export(shell_p.translate(move), f'{OUT}/fox_case_shell.stl', **stl)
    if inlay is not None:
        cq.exporters.export(inlay.rotate((0, 0, 0), (1, 0, 0), 180).translate(move), f'{OUT}/fox_case_inlay.stl', **stl)
    os.makedirs(f'{OUT}/uv', exist_ok=True)
    cq.exporters.export(jig.translate((-(X0 - JIG_WALL), -(Y0 - JIG_WALL), 0)), f'{OUT}/uv/fox_case_uv_jig.stl', **stl)
    cq.exporters.export(plate.translate((-X0, -Y0, 0)), f'{OUT}/fox_case_plate.stl', **stl)
    cq.exporters.export(shell, f'{OUT}/fox_case_shell.step')
    cq.exporters.export(plate, f'{OUT}/fox_case_plate.step')

    # Assembly-position meshes for the pictures
    R = BUILD
    coarse = dict(tolerance=0.02, angularTolerance=0.15)
    cq.exporters.export(shell, f'{R}/shell.stl', **stl)
    cq.exporters.export(plate, f'{R}/plate.stl', **coarse)
    if inlay is not None:
        cq.exporters.export(inlay, f'{R}/inlay.stl', **stl)
    elif os.path.exists(f'{R}/inlay.stl'):
        os.remove(f'{R}/inlay.stl')
    cq.exporters.export(jig.translate((0, 0, -200)), f'{R}/jig.stl', **stl)
    cq.exporters.export(pcb, f'{R}/pcb.stl', **coarse)
    allparts = cq.Workplane('XY')
    for n, s in parts:
        if n not in ('AE1', 'AE2', 'J2 plug and wires', 'microSD card', 'D5'):
            allparts = allparts.add(s.vals()[0])
    cq.exporters.export(cq.Workplane('XY').add(cq.Compound.makeCompound(allparts.vals())), f'{R}/parts.stl', **coarse)
    cq.exporters.export(dict(parts)['D5'], f'{R}/irled.stl', **coarse)
    x0, y0, x1, y1, h = BATTERY
    cq.exporters.export(box(x0 + 2, y0 + 3, PLATE_T + 0.1, x1 - 2, y1 - 3, PLATE_T + 4.0), f'{R}/battery.stl', **coarse)
    cq.exporters.export(cyl(RING_X, RING_Y, 0, RING_DEPTH, STEEL_RING_OD).cut(cyl(RING_X, RING_Y, -1, 2, 45.5)), f'{R}/ring.stl', **coarse)
    screws = cq.Workplane('XY')
    for x, y in HOLES:
        head = cq.Solid.makeCone(1.9, 1.0, 1.0, cq.Vector(x, y, 0.05), cq.Vector(0, 0, 1))
        screws = screws.add(head).add(cyl(x, y, 1.0, 12.05, 1.9).vals()[0])
    cq.exporters.export(cq.Workplane('XY').add(cq.Compound.makeCompound(screws.vals())), f'{R}/screws.stl', **coarse)
    for (x, y), name in zip(LEDS, ('pipe_green', 'pipe_orange')):
        cq.exporters.export(cyl(x, y, Z_PCB1 + 0.9, T, 1.75), f'{R}/{name}.stl', **coarse)
    # a cut through the IR LED, battery connector and ring, for the section picture
    half = box(32.43, Y0 - 5, -5, X1 + 5, Y1 + 5, T + 5)
    for name, wp in (('shell', shell), ('plate', plate), ('pcb', pcb), ('irled', dict(parts)['D5']),
                     ('parts', cq.Workplane('XY').add(cq.Compound.makeCompound(allparts.vals())))):
        cq.exporters.export(wp.intersect(half), f'{R}/cut_{name}.stl', **coarse)
    cq.exporters.export(box(x0 + 2, y0 + 3, PLATE_T + 0.1, x1 - 2, y1 - 3, PLATE_T + 4.0).intersect(half), f'{R}/cut_battery.stl', **coarse)
    json.dump(dict(X0=X0, X1=X1, Y0=Y0, Y1=Y1, T=T, Z_PCB0=Z_PCB0, Z_PCB1=Z_PCB1, Z_IN=Z_IN, RING_Y=RING_Y),
              open(f'{R}/dims.json', 'w'))
    print('written to', os.path.abspath(OUT))
