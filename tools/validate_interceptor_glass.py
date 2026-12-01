"""Check the exported windscreen split against the unchanged source material batch."""
from collections import Counter
from pathlib import Path
import json
import numpy as np

from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load

ROOT = Path(__file__).resolve().parents[1]
MESH = ROOT / 'mod/meshes/drivables/interceptor'


def triangles(shape, include_uv=True):
    data = shape.data
    def vertex(i):
        values = tuple(data.vertices[i].as_tuple()) + tuple(data.normals[i].as_tuple())
        if include_uv:
            for uv in data.uv_sets:
                values += (uv[i].u, uv[i].v)
        if data.has_vertex_colors:
            c = data.vertex_colors[i]
            values += (c.r, c.g, c.b, c.a)
        return values
    return Counter(tuple(vertex(i) for i in t) for t in data.get_triangles())


def validate():
    original = load(MESH / 'interceptor.nif')
    source = next(s for s in original.roots[0].tree() if getattr(s, 'name', b'') == b'InterceptorLights')
    model = load(MESH / 'interceptor_onebody.nif')
    root = model.roots[0]
    parents = {id(c): n for n in root.tree() if isinstance(n, N.NiNode) for c in n.children if c}
    shapes = {s.name: s for s in root.tree() if isinstance(s, N.NiTriShape)}
    pane, lamps = shapes[b'InterceptorGlassFront'], shapes[b'InterceptorLights']
    assert pane.data.num_triangles == 184 and lamps.data.num_triangles == 727
    assert triangles(pane, False) + triangles(lamps, False) == triangles(source, False), 'source surface or winding changed'
    assert not (triangles(lamps) - triangles(source)), 'lamp UVs changed'
    assert parents[id(pane)].name == b'Body'
    assert pane.skin_instance is None and not pane.flags & 1
    assert pane.get_transform().as_list() == lamps.get_transform().as_list()
    donor_model = load(ROOT / 'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif')
    donor = next(s for s in donor_model.roots[0].tree() if getattr(s, 'name', b'') == b'OldRustyGlass')
    assert [p.get_hash() for p in pane.properties] == [p.get_hash() for p in donor.properties], 'working glass material changed'
    vertices = pane.data.vertices
    ymin, ymax = min(v.y for v in vertices), max(v.y for v in vertices)
    zmin, zmax = min(v.z for v in vertices), max(v.z for v in vertices)
    for vertex, uv in zip(vertices, pane.data.uv_sets[0]):
        assert abs(uv.u - (vertex.y - ymin) / (ymax - ymin)) < 1e-6
        assert abs(uv.v - (1 - (vertex.z - zmin) / (zmax - zmin))) < 1e-6
    stencil = [p for p in pane.properties if isinstance(p, N.NiStencilProperty)]
    assert len(stencil) == 1 and (int(stencil[0].flags) >> 10) & 3 == 3, 'glass must render both sides'
    assert any(isinstance(p, N.NiAlphaProperty) for p in pane.properties)
    for p in pane.properties:
        if isinstance(p, N.BSShaderPPLightingProperty):
            assert not p.shader_flags.sf_skinned
    validate_windows(root, parents, shapes, pane)
    print('Interceptor glass: 184 rigid windscreen triangles, Old Rusty material and pane UVs; 727 lamp triangles/UVs preserved, exact source surface/winding, two-sided and pickable')


def validate_windows(root, parents, shapes, donor):
    parts = json.loads((ROOT / 'assets/work/interceptor/parts_report.json').read_text())['parts']
    specs = {'DoorFL': ('DoorFL', 21), 'DoorFR': ('DoorFR', 21),
             'QuarterL': ('Body', 15), 'QuarterR': ('Body', 15)}
    assert {n.decode() for n in shapes if n.startswith(b'InterceptorGlass')} == {'InterceptorGlassFront', *('InterceptorGlass' + n for n in specs)}
    positions = {}
    for suffix, (parent, count) in specs.items():
        shape = shapes[('InterceptorGlass' + suffix).encode()]
        assert parents[id(shape)].name.decode() == parent
        assert shape.skin_instance is None and not shape.flags & 1 and shape.controller is None
        assert [p.get_hash() for p in shape.properties] == [p.get_hash() for p in donor.properties]
        assert shape.data.num_triangles == count
        matrix = shape.get_transform(root)
        vertices = np.array([(v * matrix).as_tuple() for v in shape.data.vertices])
        positions[suffix] = vertices
        sign = 1 if suffix.endswith('L') else -1
        for t in shape.data.get_triangles():
            a, b, c = vertices[list(t)]
            normal = np.cross(b - a, c - a)
            assert normal[1] * sign > .01, 'inward or degenerate side glass'
        uvs = np.array([(uv.u, uv.v) for uv in shape.data.uv_sets[0]])
        assert np.allclose(uvs.min(axis=0), (0, 0)) and np.allclose(uvs.max(axis=0), (1, 1))
        if parent.startswith('Door'):
            row = next(r for r in parts if r['node'] == parent)
            prop = load(ROOT / 'mod/meshes' / row['path'])
            detached = next(s for s in prop.roots[0].tree() if getattr(s, 'name', b'') == shape.name)
            center = np.array(row['pivot']) + row['center_offset']
            prop_vertices = np.array([v.as_tuple() for v in detached.data.vertices]) + center
            #detached_data reorders vertices; compare ordered triangle surfaces instead
            live = [vertices[list(t)] for t in shape.data.get_triangles()]
            loose = [prop_vertices[list(t)] for t in detached.data.get_triangles()]
            assert np.allclose(live, loose, atol=1e-4), 'loose door glass changed its fit'
    for left, right in (('DoorFL', 'DoorFR'), ('QuarterL', 'QuarterR')):
        assert np.allclose(positions[left] * (1, -1, 1), positions[right], atol=1e-4)
    for side in ('L', 'R'):
        door = positions['DoorF' + side]; quarter = positions['Quarter' + side]
        seam_a = sorted(map(tuple, door[np.isclose(door[:, 0], -48)]))
        seam_b = sorted(map(tuple, quarter[np.isclose(quarter[:, 0], -48)]))
        assert len(seam_a) == len(seam_b) == 2 and np.allclose(seam_a, seam_b, atol=1e-4)
    print('Interceptor side glass: four independent rigid panes, outward winding, matching door props and sealed quarter seams; rear stays open')


if __name__ == '__main__':
    validate()
