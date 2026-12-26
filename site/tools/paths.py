"""Where the site's tools find things.

The case comes from hardware/case (run src/fox_case.py and src/uv_art.py there first: the tools read its meshes
from src/build and the face artwork from uv). The board's layout is an EAGLE file that is not kept in this
repository: FOX_ONE_BRD points the tools at it. FOX_ONE_WORK moves the work folder, which is not committed.
"""
import os

TOOLS = os.path.dirname(os.path.abspath(__file__))
SITE = os.path.dirname(TOOLS)
REPO = os.path.dirname(SITE)
IMG = os.path.join(SITE, 'img')
FONTS = os.path.join(SITE, 'fonts')

CASE = os.path.join(REPO, 'hardware', 'case')
MESH = os.path.join(CASE, 'src', 'build')                  # shell.stl, plate.stl, ... and dims.json
UV = os.path.join(CASE, 'uv')                              # the face artwork, as printed
BOARD_PARTS = os.path.join(CASE, 'src', 'board_parts.json')
FACE = os.path.join(CASE, 'src', 'face.json')
BRD = os.environ.get('FOX_ONE_BRD', os.path.join(REPO, 'hardware', 'board', 'phone_flipper.brd'))

WORK = os.environ.get('FOX_ONE_WORK', os.path.join(TOOLS, 'work'))
TEX = os.path.join(WORK, 'tex')
RENDER = os.path.join(WORK, 'render')
for d in (WORK, TEX, RENDER, IMG):
    os.makedirs(d, exist_ok=True)


def ttf(name):
    """A font of the site as a TrueType file Pillow can open (the site ships WOFF2)."""
    out = os.path.join(WORK, name + '.ttf')
    if not os.path.exists(out):
        from fontTools.ttLib import TTFont
        f = TTFont(os.path.join(FONTS, name + '.woff2'))
        f.flavor = None
        f.save(out)
    return out
