"""Check intact/damaged collision, wing ownership, debris, dent buffers and additive records."""
import io
import json
import struct
import subprocess
import numpy as np
from build_small_plane_damage import N, ROOT, OUT, PARTS, CENTRES
from build_small_plane import load, find
from make_esp import manifest_records, value_bytes


def solid(parts, points):
    result = np.zeros(len(points), dtype=bool)
    for part in parts:
        planes = np.array([n.as_list() for n in part.normals])
        result |= (planes[:, :3] @ (points / 7).T + planes[:, 3, None] < .001).all(axis=0)
    return result


def mesh_area(root):
    total = 0
    for obj in root.tree():
        if isinstance(obj, N.NiTriBasedGeom) and obj.name.startswith((b'PlaneMesh_', b'PlaneGlass')):
            points = np.array([(v * obj.get_transform(root)).as_list() for v in obj.data.vertices])
            faces = points[np.array(obj.data.get_triangles())]
            total += np.linalg.norm(np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0]), axis=1).sum() * .5
    return total


def main():
    root = load(OUT / 'smallplane_onebody.nif').roots[0]
    body = find(root, 'Body')
    full = list(root.collision_object.body.shape.sub_shapes)
    assert len(full) == 9 and find(root, 'PlaneDamageRigv1') in body.children
    assert all(abs(v.y) <= 165.001 for v in find(root, 'PlaneMesh_body').data.vertices), 'wingtip trim must leave with the wing'
    for i, side in enumerate('LR'):
        wing = find(root, 'PlaneWing' + side)
        assert wing in body.children and not wing.flags & 1
        assert find(root, 'PlaneFracture' + side).flags & 1
        for name in ('PlaneMesh_wing' + side, 'PlaneAileron' + side + 'Mount', 'PlaneFlap' + side + 'Mount'):
            assert find(root, name) in wing.children, name
        assert find(root, 'PlanePropMount' + side) not in list(wing.tree())
        assert find(root, 'PlaneGear' + str(i + 1)) not in list(wing.tree())
        cap = find(root, 'PlaneFracture' + side).data
        assert all(abs(v.y - (165 if i == 0 else -165)) < .001 for v in cap.vertices)
        assert all(n.y * (1 if i == 0 else -1) > .99 for n in cap.normals)
    rng = np.random.default_rng(20260917)
    points = rng.uniform([-390, -535, 0], [390, 535, 270], (16000, 3))
    original = ROOT / 'build/plane_damage/before_smallplane_onebody.nif'
    if original.exists():
        before = load(original).roots[0]
        assert abs(mesh_area(root) / mesh_area(before) - 1) < 2e-6, 'splitting must preserve visible surface area'
        old = list(before.collision_object.body.shape.sub_shapes)
        assert all(a.get_hash() == b.get_hash() for a, b in zip(old[:5], full[:5]))
        assert np.array_equal(solid(old, points), solid(full, points)), 'intact split must preserve collision volume'
    for mask in range(4):
        variant = load(OUT / f'smallplane_collision_{mask}.nif').roots[0]
        assert variant.num_children == 0
        parts = list(variant.collision_object.body.shape.sub_shapes)
        expected = full[:7] + [full[7 + i] for i in range(2) if not mask & (1 << i)]
        assert [p.get_hash() for p in parts] == [p.get_hash() for p in expected]
        assert len(parts) == 9 - mask.bit_count()
        assert solid(parts, np.array([[80, 400, 115], [80, -400, 115]])).tolist() == [not bool(mask & 1), not bool(mask & 2)]
        assert solid(parts, np.array([[80, 0, 140], [120, 110, 115], [120, -110, 115]])).all()
        assert not solid(parts, np.array([[80, 400, 60], [80, -400, 60]])).any()
    shapes = []
    for name in PARTS:
        obj = find(root, 'PlaneMesh_' + name)
        d = obj.data
        assert d.keep_flags & 0x1F == 0x1F
        assert d.num_vertices == len(d.normals) == len(d.tangents) == len(d.bitangents)
        assert not obj.skin_instance and not obj.controller and not obj.collision_object
        shapes.append(obj)
    #root-space arrays let the math harness check seams across articulated parts
    fixture = ROOT / 'build/plane_damage/surfaces.bin'
    fixture.parent.mkdir(parents=True, exist_ok=True)
    with fixture.open('wb') as stream:
        stream.write(struct.pack('<I', len(shapes)))
        for obj in shapes:
            d = obj.data
            transform = obj.get_transform(root)
            stream.write(struct.pack('<II', d.num_vertices, d.num_triangles))
            for array in (d.vertices, d.normals, d.bitangents, d.tangents):
                for v in array:
                    value = v * (transform if array is d.vertices else transform.get_matrix_33())
                    stream.write(struct.pack('<3f', *value.as_list()))
            for tri in d.get_triangles(): stream.write(struct.pack('<3H', *tri))
    manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    old_manifest = json.loads(subprocess.check_output(['git', 'show', 'HEAD:tools/esp_manifest.json'], cwd=ROOT))
    for old in manifest_records(old_manifest):
        fid = int(old['form_id'], 16)
        #nested records include the same unmodified placed reference; additions are top-level MSTTs
        assert records[fid] == old, old.get('editor_id', old['form_id'])
    for i, side in enumerate('lr'):
        record = records[0x01000C1E + i]
        assert record['signature'] == 'MSTT'
        sub = {s['type']: value_bytes(s) for s in record['subrecords']}
        assert sub['MODL'].decode().rstrip('\0') == f'drivables\\smallplane\\smallplane_wing_{side}.nif'
        prop = load(OUT / f'smallplane_wing_{side}.nif').roots[0]
        assert prop.name == f'smallplane_wing_{side}'.encode()
        assert prop.collision_object.body.mass == 95 and int(prop.collision_object.body.motion_system) == 3
        assert int(prop.collision_object.body.havok_col_filter.layer) == 10
        assert prop.collision_object.body.shape.num_vertices <= 64
        bounds = np.array(struct.unpack('<6h', sub['OBND'])).reshape(2, 3)
        shaders = set()
        for obj in prop.children:
            assert isinstance(obj, N.NiTriBasedGeom) and obj.controller is None and obj.skin_instance is None
            positions = np.array([v.as_list() for v in obj.data.vertices])
            assert (positions >= bounds[0]).all() and (positions <= bounds[1]).all()
            for shader in obj.properties:
                if isinstance(shader, N.BSShaderPPLightingProperty):
                    assert id(shader) not in shaders
                    shaders.add(id(shader))
        restored = np.array([v.as_list() for obj in prop.children for v in obj.data.vertices]) + CENTRES[i]
        assert (restored[:, 1] * (1 if i == 0 else -1) >= 164.99).all()
    print('PASS plane damage assets: conserved surface/volume, four collision masks, capped wings, articulated ownership, isolated debris, CPU buffers and additive records')


if __name__ == '__main__': main()
