"""Check cabin aperture coverage and preservation of unrelated NIF content."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_vehicle_onebody import load
from pyffi.formats.nif import NifFormat as N
from fit_flatbed_glass import OUTLINES
from build_basic_car_interiors import deck_lining, door_shells, drop_door_lining
from build_corvega_sills import NAME, author


def payload(model):
    stream = io.BytesIO()
    model.write(stream)
    return stream.getvalue()


def points(shape, root):
    vertices, _ = shape.get_skin_deformation()
    matrix = np.array(shape.get_transform(root).as_list()).T
    return np.array([v.as_list() for v in vertices])@matrix[:3, :3].T+matrix[:3, 3]


def hit(origin, direction, triangles, front_only=False):
    a = triangles[:, 0]
    e1, e2 = triangles[:, 1]-a, triangles[:, 2]-a
    cross = np.cross(np.broadcast_to(direction, e2.shape), e2)
    determinant = np.sum(e1*cross, axis=1)
    valid = determinant > 1e-8 if front_only else np.abs(determinant) > 1e-8
    inverse = np.divide(1., determinant, out=np.zeros_like(determinant), where=valid)
    delta = origin-a
    u = np.sum(delta*cross, axis=1)*inverse
    q = np.cross(delta, e1)
    v = q@direction*inverse
    distance = np.sum(e2*q, axis=1)*inverse
    valid &= (u >= -1e-6) & (v >= -1e-6) & (u+v <= 1+1e-6) & (distance > 1e-5)
    return float(distance[valid].min()) if valid.any() else None


def opaque_triangles(model, doors_open=False):
    root = model.roots[0]
    parents = {id(c): n for n in root.tree() if isinstance(n, N.NiNode) for c in n.children if c}
    result = []
    for shape in root.tree():
        if not isinstance(shape, N.NiTriShape) or 'Glass' in shape.name.decode():
            continue
        node, hidden = shape, False
        while node:
            hidden |= bool(node.flags & 1) or node.scale == 0 or doors_open and node.name.startswith(b'Door')
            node = parents.get(id(node))
        if hidden:
            continue
        result.extend(points(shape, root)[np.array(shape.data.get_triangles())])
    return np.array(result)


def without_sill(model):
    model = load_bytes(payload(model))
    for node in list(model.roots[0].tree()):
        if isinstance(node, N.NiNode):
            for child in list(node.children):
                if child and child.name == NAME:
                    node.remove_child(child)
    return model


def load_bytes(raw):
    model = N.Data()
    model.read(io.BytesIO(raw))
    return model


def numeric(shape):
    data = shape.data
    v = np.array([p.as_list() for p in data.vertices])
    n = np.array([p.as_list() for p in data.normals])
    uv = np.array([(p.u, p.v) for p in data.uv_sets[0]])
    triangles = np.array(data.get_triangles())
    faces = np.cross(v[triangles[:, 1]]-v[triangles[:, 0]], v[triangles[:, 2]]-v[triangles[:, 0]])
    assert np.isfinite(v).all() and np.isfinite(n).all() and np.isfinite(uv).all()
    assert np.allclose(np.linalg.norm(n, axis=1), 1, atol=1e-5)
    assert np.all(np.linalg.norm(faces, axis=1) > .001)
    assert np.all(np.sum(faces*n[triangles].mean(1), axis=1) > 0)
    for array in (data.tangents, data.bitangents):
        values = np.array([p.as_list() for p in array])
        assert np.isfinite(values).all() and np.allclose(np.linalg.norm(values, axis=1), 1, atol=1e-5)
    assert np.linalg.norm(v-np.array(data.center.as_list()), axis=1).max() <= data.radius+.001
    assert not shape.skin_instance and not shape.controller and not shape.collision_object


def corvega(before, after):
    root = after.roots[0]
    sill, = [s for s in root.tree() if getattr(s, 'name', b'') == NAME]
    numeric(sill)
    owner = next(n for n in root.tree() if isinstance(n, N.NiNode) and sill in n.children)
    assert owner == root or owner.name == b'Body'
    rebuilt = load_bytes(payload(after))
    again = author(rebuilt)
    assert again.data.get_hash() == sill.data.get_hash(), 'sill is not the one its lining edge gives'
    #the lining the interior pass drops from the doors, measured on the model before it
    lining = []
    for shape in door_shells(before):
        triangles = points(shape, before.roots[0])[np.array(shape.data.get_triangles())]
        faces = deck_lining(triangles)
        lining.extend(triangles[i] for i in faces[:len(faces)//2])
    stepped = opaque_triangles(without_sill(before))
    surface = points(sill, root)[np.array(sill.data.get_triangles())]
    probes = []
    for side in (-1, 1):
        for x in (-35., 0., 35.):
            origin = np.array((x, side*60., 50.))
            direction = np.array((0., side*6., -20.))
            direction /= np.linalg.norm(direction)
            old = hit(origin, direction, stepped, True)
            repaired = hit(origin, direction, surface, True)
            assert repaired is not None and repaired < 20
            assert old is None or old > repaired+1, (x, side, old, repaired)
            probes.append({'x': x, 'side': side, 'old_hit': old, 'new_hit': repaired})
    #with the doors swung away, fixed geometry stands exactly where their lining lay
    fixed, previous = opaque_triangles(after, True), opaque_triangles(before, True)
    down = np.array((0., 0., -1.))
    slit = {'rays': 0, 'old_fell_through': 0, 'new_fell_through': 0}
    for triangle in lining:
        for bary in ((.6, .2, .2), (.2, .6, .2), (.2, .2, .6), (1/3, 1/3, 1/3)):
            point = np.array(bary)@triangle
            origin = point+(0, 0, 10)
            new, old = hit(origin, down, fixed), hit(origin, down, previous)
            slit['rays'] += 1
            slit['old_fell_through'] += old is None or old > 10.05
            slit['new_fell_through'] += new is None or abs(new-10) > .05
    assert not slit['new_fell_through'], slit
    assert not lining or slit['old_fell_through'], 'probes must reproduce the slit beside the old sill'
    replayed = without_sill(before)
    dropped = drop_door_lining(replayed)
    assert payload(without_sill(after)) == payload(replayed), 'change outside the sill mesh and the dropped door lining'
    return {'sill_triangles': sill.data.num_triangles, 'gap_probes': probes, 'slit_probes': slit,
            'dropped_lining_triangles': dropped, 'rest_of_nif_unchanged': True}


def flatbed(before, after):
    old = next(s for s in before.roots[0].tree() if getattr(s, 'name', b'') == b'FlatbedGlass')
    pane = next(s for s in after.roots[0].tree() if getattr(s, 'name', b'') == b'FlatbedGlass')
    numeric(pane)
    assert pane.data.num_vertices == 32 and pane.data.num_triangles == 29
    source = load(ROOT/'mod/meshes/drivables/truck_flatbed/truck_flatbed.nif')
    shell = next(s for s in source.roots[0].tree() if getattr(s, 'name', b'') == b'Body_CabBed')
    shell_points = points(shell, source.roots[0])
    for rim in OUTLINES:
        assert max(np.linalg.norm(shell_points-p, axis=1).min() for p in rim) < .009
    old_surface = points(old, before.roots[0])[np.array(old.data.get_triangles())]
    new_surface = points(pane, after.roots[0])[np.array(pane.data.get_triangles())]
    cameras = [(120., 55., 217.), (120., -55., 217.), (210., 0., 218.)]
    misses = 0
    tested = 0
    for rim in OUTLINES:
        rim = np.array(rim)
        centre = rim.mean(0)
        for i in range(len(rim)):
            for fraction in (.25, .5, .9, .98):
                target = centre+(((rim[i]+rim[(i+1) % len(rim)])/2)-centre)*fraction
                for camera in cameras:
                    origin = np.array(camera)
                    direction = target-origin
                    direction /= np.linalg.norm(direction)
                    distance = hit(origin, direction, new_surface)
                    assert distance is not None, ('uncovered window aperture', target, camera)
                    misses += hit(origin, direction, old_surface) is None
                    tested += 1
    assert misses > 0, 'probes must reproduce the old undersized-pane defect'
    pane.data = old.data
    assert payload(after) == payload(before), 'change outside FlatbedGlass geometry'
    return {'old_triangles': old.data.num_triangles, 'new_triangles': 29,
            'measured_frame_vertices': 29, 'aperture_rays': tested,
            'old_missed_rays': misses, 'new_missed_rays': 0, 'rest_of_nif_unchanged': True}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--work', type=Path, required=True)
    args = parser.parse_args()
    manifest = json.loads((args.work/'rollback-manifest.json').read_text())
    report = {'game_tested': False, 'models': []}
    checks = {'corvega_onebody': corvega, 'corvega_hulk': corvega, 'truck_flatbed_onebody': flatbed}
    for entry in manifest['entries']:
        path = Path(entry['path'])
        if not path.is_relative_to(ROOT/'mod') or path.stem not in checks or entry['before_sha256'] == entry['after_sha256']:
            continue
        relative = path.relative_to(ROOT/'mod')
        candidate = args.work/'candidate'/relative
        before, after = load(Path(entry['backup'])), load(candidate)
        result = checks[path.stem](before, after)
        result.update(file=str(relative), sha256=hashlib.sha256(candidate.read_bytes()).hexdigest())
        report['models'].append(result)
        print('PASS', path.name, result, flush=True)
    (args.work/'validation.json').write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
