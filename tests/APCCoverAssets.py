"""Validate the FNV cover, fixed collision and fit against the shipped parked APC."""
import json
import time
from pathlib import Path

import numpy as np
from matplotlib.tri import Triangulation, LinearTriInterpolator

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]


def load(path):
    data = N.Data()
    with path.open('rb') as stream:
        data.read(stream)
    return data


def main():
    path = ROOT / 'mod/meshes/drivables/clutter/covered_apc.nif'
    data = load(path)
    assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
    assert len(data.roots) == 1 and isinstance(data.roots[0], N.BSFadeNode)
    blocks = list(data.get_global_iterator())
    assert not any(isinstance(b, (N.NiTimeController, N.NiAlphaProperty)) for b in blocks)
    shapes = [b for b in blocks if isinstance(b, N.NiTriShape)]
    assert len(shapes) == 1 and shapes[0].skin_instance is None
    shape = shapes[0]
    vertices = np.array([v.as_tuple() for v in shape.data.vertices])
    normals = np.array([v.as_tuple() for v in shape.data.normals])
    triangles = np.array(shape.data.get_triangles())
    assert np.isfinite(vertices).all() and np.isfinite(normals).all()
    assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.002)
    cross = np.cross(vertices[triangles[:, 1]] - vertices[triangles[:, 0]], vertices[triangles[:, 2]] - vertices[triangles[:, 0]])
    assert np.min(np.linalg.norm(cross, axis=1)) > .001
    assert (np.sum(cross * normals[triangles].mean(1), axis=1) > 0).all()
    assert shape.data.has_vertex_colors
    for color in shape.data.vertex_colors:
        assert np.allclose([color.r, color.g, color.b, color.a], [.65, .65, .65, 1])
    for block in blocks:
        if isinstance(block, N.BSShaderPPLightingProperty):
            assert block.shader_flags_2.sf_2_vertex_colors
            assert not block.shader_flags.sf_specular and not block.shader_flags.sf_environment_mapping
            assert block.environment_map_scale == 0
        elif isinstance(block, N.NiMaterialProperty):
            assert block.glossiness == 1 and all(getattr(block.specular_color, c) == 0 for c in 'rgb')
        elif isinstance(block, N.BSShaderTextureSet):
            for texture in block.textures:
                if texture:
                    texture = texture.decode().replace('\\', '/')
                    assert texture.startswith('textures/drivables/clutter/')
                    assert (ROOT / 'mod' / texture).is_file()
    body = data.roots[0].collision_object.body
    assert (body.motion_system, body.quality_type, body.mass) == (7, 1, 0)
    assert isinstance(body.shape, N.bhkMoppBvTreeShape) and body.shape.mopp_data_size > 0
    assert body.shape.shape.data.num_triangles <= 300
    height = LinearTriInterpolator(Triangulation(vertices[:, 0], vertices[:, 1], triangles), vertices[:, 2])
    donor = load(ROOT / 'mod/meshes/drivables/marine-apc/marine_apc_hulk.nif')
    minimum_gap = float('inf')
    samples = 0
    for part in donor.roots[0].tree():
        if not isinstance(part, N.NiTriBasedGeom) or part.flags & 1:
            continue
        transform = part.get_transform(donor.roots[0])
        points = np.array([(v * transform).as_list() for v in part.data.vertices])
        faces = np.array(part.data.get_triangles())
        points = np.vstack((points, points[faces].mean(1)))
        roof = height(points[:, 0], points[:, 1])
        assert not np.ma.getmaskarray(roof).any(), 'cover must reach beyond the parked APC silhouette'
        gap = float(np.min(roof - points[:, 2]))
        assert gap > 0, f'APC protrudes through tarp: {gap}'
        minimum_gap = min(minimum_gap, gap)
        samples += len(points)
    report = json.loads((ROOT / 'docs/APC_COVER.json').read_text(encoding='utf-8'))
    report['validation'] = dict(samples=samples, minimum_clearance=minimum_gap,
        fixed_collision=True, matte_material=True, outward_winding=True)
    (ROOT / 'docs/APC_COVER.json').write_text(json.dumps(report, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    print(f'PASS APC cover: FNV NIF, matte opaque canvas, outward normals, fixed MOPP; {samples} body samples covered, minimum clearance {minimum_gap:.3f}')


if __name__ == '__main__':
    main()
