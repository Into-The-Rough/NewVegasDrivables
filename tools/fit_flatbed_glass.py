"""Fit the three Flatbed panes to the original glass-border vertices."""

import argparse
import io
from pathlib import Path

import numpy as np

from build_vehicle_onebody import load
from build_boat02 import geometry
from build_highwayman_bonnet import copy_properties
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/truck_flatbed/truck_flatbed_onebody.nif'
CENTRE = ((175.569, -63.017, 206.688), (179.107, -13.692, 210.317),
          (179.107, 13.692, 210.317), (175.569, 63.017, 206.688),
          (160.706, 58.368, 230.568), (162.018, 41.072, 231.386),
          (165.236, 0, 232.895), (162.018, -41.072, 231.386),
          (160.706, -58.368, 230.568))
SIDE = ((152.20, 87.32, 219.14), (152.21, 89.49, 214.55),
        (159.55, 91.85, 204.06), (164.32, 93.39, 197.23),
        (169.42, 89.28, 198.96), (172.78, 78.80, 203.37),
        (175.23, 66.60, 206.34), (160.44, 61.93, 230.40),
        (158.02, 74.13, 227.29), (154.70, 84.72, 222.74))
OUTLINES = (CENTRE, SIDE, tuple((x, -y, z) for x, y, z in SIDE))
TRIANGLE_COUNT = sum(map(len, OUTLINES))


def build_data():
    vertices, triangles, uvs = [], [], []
    for outline in OUTLINES:
        rim = np.array(outline, dtype=float)
        centre = rim.mean(0)
        #extend slightly into the opaque trim and sit behind the original broken-glass border
        rim = centre+(rim-centre)*1.02
        rim[:, 0] -= .02
        centre = rim.mean(0)
        start = len(vertices)
        vertices.extend([centre.tolist(), *rim.tolist()])
        low, high = rim[:, 1:].min(0), rim[:, 1:].max(0)
        for point in [centre, *rim]:
            u, v = (point[1:]-low)/(high-low)
            uvs.append((u, 1-v))
        for i in range(len(rim)):
            a, b = rim[i]-centre, rim[(i+1) % len(rim)]-centre
            tri = (start, start+1+i, start+1+(i+1) % len(rim))
            cross = np.cross(a, b)
            assert abs(cross[0]) > .01, 'aperture is not star-shaped in the front projection'
            triangles.append(tri if cross[0] > 0 else (tri[0], tri[2], tri[1]))
    shape = geometry('FlatbedGlass', vertices, triangles, [])
    for uv, value in zip(shape.data.uv_sets[0], uvs):
        uv.u, uv.v = value
    shape.update_tangent_space()
    return shape.data


def author(model):
    root = model.roots[0]
    pane = next((s for s in root.tree() if getattr(s, 'name', b'') == b'FlatbedGlass'), None)
    if pane is None:
        donor = load(ROOT/'mod/meshes/drivables/hotrod/hotrod_onebody.nif')
        source = next(s for s in donor.roots[0].tree() if getattr(s, 'name', b'') == b'HotrodGlass')
        pane = N.NiTriShape()
        pane.name = b'FlatbedGlass'
        pane.flags = source.flags
        pane.rotation.set_identity()
        pane.scale = 1
        copy_properties(pane, source, donor)
        shader = next(p for p in pane.properties if isinstance(p, N.BSShaderPPLightingProperty))
        for i in range(shader.texture_set.num_textures):
            shader.texture_set.textures[i] = b''
        shader.texture_set.textures[0] = b'textures\\drivables\\vehicle_windshield_d.dds'
        shader.texture_set.textures[1] = b'textures\\drivables\\vehicle_windshield_n.dds'
        for prop in pane.properties:
            if isinstance(prop, N.NiMaterialProperty):
                prop.name = b'windshield'
        owner = next(n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body')
        owner.add_child(pane)
    assert not pane.skin_instance and pane.get_transform(root).is_identity()
    pane.data = build_data()
    return pane


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    if bool(args.output) == args.install:
        parser.error('choose --output or --install')
    model = load(args.model)
    author(model)
    stream = io.BytesIO()
    model.write(stream)
    output = args.model if args.install else args.output
    write_atomic(output, stream.getvalue())
    print(output)


if __name__ == '__main__':
    main()
