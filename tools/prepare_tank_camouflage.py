"""Generate the net's original textile maps and extract the parked tank for fitting."""
import json
import math
import time
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy.ndimage import gaussian_filter

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/tank-camouflage'
BUILD = ROOT / 'build/tank-camouflage'
PERSHING = '--pershing' in sys.argv
if PERSHING:
    WORK = ROOT / 'assets/work/pershing-camouflage'
    BUILD = ROOT / 'build/pershing-camouflage'
TANK = 'pershing/pershing_hulk.nif' if PERSHING else 'fo4-tank/fo4_tank_hulk.nif'


def textures():
    size = 2048
    rng = np.random.default_rng(736)
    yy, xx = np.mgrid[:size, :size]
    field = np.zeros((size, size))
    for cells, gain in ((9, 1), (23, .36), (59, .13)):
        noise = Image.fromarray(rng.integers(0, 256, (cells, cells), dtype=np.uint8))
        field += np.asarray(noise.resize((size, size), Image.Resampling.BICUBIC)) * gain
    palette = np.array(((115, 113, 85), (159, 144, 110), (137, 121, 89), (95, 91, 72)))
    indices = np.digitize(field, np.percentile(field, (22, 56, 82)))
    rgb = palette[indices].astype(float)
    weave = (np.sin(xx * math.pi / 2) + np.sin(yy * math.pi / 2)) * 2
    grain = rng.normal(0, 2.0, (size, size))
    rgb += (weave + grain)[..., None]

    mask = Image.new('L', (size, size))
    draw = ImageDraw.Draw(mask)
    pitch = 45
    for row, cy in enumerate(range(-pitch, size + pitch, pitch)):
        for col, cx in enumerate(range(-pitch, size + pitch, pitch)):
            cx += (row % 2) * pitch / 2
            #thin diamond cord survives where the larger fabric lobes are torn away
            for dx in (-pitch / 2, pitch / 2):
                draw.line((cx, cy, cx + dx, cy + pitch), fill=255, width=3)
            if rng.random() < .055:
                continue
            angle = rng.uniform(-math.pi, math.pi)
            radius = rng.uniform(23, 29)
            points = []
            for a in np.linspace(0, math.tau, 28, endpoint=False):
                r = radius * (1 + .22 * math.cos(4 * a + .6) + .08 * math.sin(7 * a))
                x, y = math.cos(a) * r, math.sin(a) * r * .61
                points.append((cx + x * math.cos(angle) - y * math.sin(angle),
                    cy + x * math.sin(angle) + y * math.cos(angle)))
            draw.polygon(points, fill=255)
            #a short irregular slit gives the lobes the cut-fabric net appearance
            if rng.random() < .65:
                p = [(cx + math.cos(angle + a) * 10, cy + math.sin(angle + a) * 7)
                    for a in np.linspace(-1.1, 1.1, 7)]
                draw.line(p, fill=0, width=3)
    for cx, cy, radius in ((270, 960, 54), (1320, 1750, 41), (1775, 640, 31)):
        points = [(cx + math.cos(a) * radius * rng.uniform(.7, 1.2),
            cy + math.sin(a) * radius * rng.uniform(.7, 1.2))
            for a in np.linspace(0, math.tau, 18, endpoint=False)]
        draw.polygon(points, fill=0)
    alpha = np.asarray(mask.filter(ImageFilter.GaussianBlur(.45)))
    #colour bleed into the cutouts prevents pale mipmap fringes
    rgba = np.dstack((np.clip(rgb, 0, 255).astype(np.uint8), alpha))
    Image.fromarray(rgba).save(WORK / 'tank_camouflage_d.png')
    height = gaussian_filter(alpha.astype(float) / 255, 1.0) * 1.2 + weave * .025
    dy, dx = np.gradient(height)
    normal = np.dstack((-dx, dy, np.ones_like(dx)))
    normal /= np.linalg.norm(normal, axis=2)[..., None]
    normal = np.uint8(np.clip(normal * 127.5 + 127.5, 0, 255))
    Image.fromarray(np.dstack((normal, np.zeros_like(alpha)))).save(WORK / 'tank_camouflage_n.png')
    (WORK / 'texture_report.json').write_text(json.dumps({
        'size': [size, size], 'seed': 736,
        'opaque_fraction_at_128': float(np.mean(alpha >= 128)),
        'normal_gloss_alpha': 0, 'origin': 'original procedural fabric; no downloaded imagery'
    }, indent=2) + '\n')


def tank_geometry():
    data = N.Data()
    with (ROOT / 'mod/meshes/drivables' / TANK).open('rb') as stream:
        data.read(stream)
    root = data.roots[0]
    meshes = []
    for shape in root.tree():
        if not isinstance(shape, N.NiTriBasedGeom) or shape.flags & 1:
            continue
        transform = shape.get_transform(root)
        meshes.append({'name': shape.name.decode(),
            'vertices': [(v * transform).as_list() for v in shape.data.vertices],
            'triangles': list(shape.data.get_triangles()),
            'uv': [(uv.u, 1 - uv.v) for uv in shape.data.uv_sets[0]]})
    (BUILD / 'tank_geometry.json').write_text(json.dumps(meshes))


if __name__ == '__main__':
    WORK.mkdir(parents=True, exist_ok=True)
    BUILD.mkdir(parents=True, exist_ok=True)
    if not PERSHING:
        textures()
    tank_geometry()
