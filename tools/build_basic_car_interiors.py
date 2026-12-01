"""Fit front benches to the Corvega and Flatbed Truck cabins."""

import argparse
import io
import json
from pathlib import Path
import numpy as np

from build_old_rusty_interior import author, load, N, ROOT, without_seats, seats
from prepare_deformation_fleet import prepare
from make_esp import write_atomic

WORK = ROOT/'build/corvega_truck_interiors_20260913'
SPECS = {
    'corvega': dict(seats={'CorvegaSeatFront': (1.25, 9.0, .98)}, floor=20.5,
                   cushion_top=31.0, padding_scale=.75),
    'truck_flatbed': dict(seats={'TruckSeatFront': (1.70, 124.0, 1.30)}, floor=137.3,
                         cushion_top=162.0, padding_scale=.80),
    'truck_army': dict(seats={'TruckSeatFront': (1.70, 124.0, 1.30)}, floor=137.3,
                       cushion_top=162.0, padding_scale=.80),
    'truck_fire': dict(seats={'TruckSeatFront': (1.70, 124.0, 1.30)}, floor=137.3,
                       cushion_top=162.0, padding_scale=.80),
}
#the corvega cabin deck is lowered by RECESS inside the in_cabin footprint
SHELL, DECK, RECESS = b'CorvegaBodyBody', 40.3, 20.0
#door shells list their front faces, then reversed copies inset along the normal by this
BACKING = .7


def in_cabin(points):
    return (points[...,0] > -40) & (points[...,0] < 67) & (np.abs(points[...,1]) < 69)


def on_deck(points, height=DECK):
    return np.abs(points[...,2]-height) < .03


def world_points(shape, root):
    matrix = np.array(shape.get_transform(root).as_list()).T
    return np.array([v.as_list() for v in shape.data.vertices])@matrix[:3,:3].T+matrix[:3,3]


def door_shells(model):
    #rigid door parts of the shell whose deck is recessed, one per door node
    root = model.roots[0]
    parents = {id(c): n for n in root.tree() if isinstance(n, N.NiNode) for c in n.children if c}
    return [s for s in root.tree() if isinstance(s, N.NiTriShape) and not s.skin_instance and id(s) in parents
            and parents[id(s)].name.startswith(b'Door') and s.name == SHELL+b'_'+parents[id(s)].name]


def deck_lining(triangles):
    #closed-pose door shell triangles lying flat on the original deck, with their backing copies
    points = np.array(triangles, dtype=float)
    half = len(points)//2
    front = [i for i in range(half) if in_cabin(points[i]).all() and on_deck(points[i]).all()]
    for i in front:
        back = points[i+half][[0, 2, 1]]
        assert np.abs(back[:,:2]-points[i,:,:2]).max() < .001 and on_deck(back, DECK-BACKING).all(), \
            ('deck lining has no backing copy', i)
    return front+[i+half for i in front]


def drop_door_lining(model):
    #the lining rode on the doors once the deck beneath it was recessed
    root = model.roots[0]
    removed = {}
    for shape in door_shells(model):
        data = shape.data
        world = world_points(shape, root)
        triangles = [tuple(t) for t in data.get_triangles()]
        assert len(triangles) % 2 == 0
        drop = set(deck_lining([world[list(t)] for t in triangles]))
        if not drop:
            continue
        kept = [t for i, t in enumerate(triangles) if i not in drop]
        used = sorted({v for t in kept for v in t})
        remap = {old: new for new, old in enumerate(used)}
        arrays = [a for a in (data.vertices, data.normals, data.tangents, data.bitangents) if len(a)]
        vectors = [[a[i].as_list() for i in used] for a in arrays]
        uvs = [[(s[i].u, s[i].v) for i in used] for s in data.uv_sets]
        colours = [data.vertex_colors[i].as_list() for i in used] if data.has_vertex_colors else []
        data.num_vertices = len(used)
        for array, values in zip(arrays, vectors):
            array.update_size()
            for vector, value in zip(array, values):
                vector.x, vector.y, vector.z = value
        data.uv_sets.update_size()
        for uv_set, values in zip(data.uv_sets, uvs):
            for uv, (u, v) in zip(uv_set, values):
                uv.u, uv.v = u, v
        if colours:
            data.vertex_colors.update_size()
            for colour, value in zip(data.vertex_colors, colours):
                colour.r, colour.g, colour.b, colour.a = value
        data.set_triangles([tuple(remap[v] for v in t) for t in kept])
        local = np.array([v.as_list() for v in data.vertices])
        assert np.linalg.norm(local-np.array(data.center.as_list()), axis=1).max() <= data.radius+1e-4
        removed[shape.name.decode()] = len(drop)
    return removed


def recess_corvega_floor(model):
    root = model.roots[0]
    shape = next(n for n in root.tree() if getattr(n, 'name', b'') in (SHELL+b'_Body', SHELL))
    data = shape.data
    assert not shape.skin_instance
    matrix = np.array(shape.get_transform(root).as_list()).T
    local = np.array([v.as_list() for v in data.vertices])
    world = local@matrix[:3,:3].T+matrix[:3,3]
    cabin = in_cabin(world)
    expected = 20 if shape.name.endswith(b'_Body') else 14
    selected = cabin & on_deck(world)
    if not selected.any():
        assert np.count_nonzero(cabin & on_deck(world, DECK-RECESS)) == expected
        return
    assert np.count_nonzero(selected) == expected
    world[selected,2] -= RECESS
    inverse = np.linalg.inv(matrix)
    changed = local.copy()
    changed[selected] = world[selected]@inverse[:3,:3].T+inverse[:3,3]
    triangles = np.array(data.get_triangles())
    affected = np.unique(triangles[np.any(selected[triangles], axis=1)])
    old_faces = np.cross(local[triangles[:,1]]-local[triangles[:,0]], local[triangles[:,2]]-local[triangles[:,0]])
    new_faces = np.cross(changed[triangles[:,1]]-changed[triangles[:,0]], changed[triangles[:,2]]-changed[triangles[:,0]])
    valid = np.linalg.norm(old_faces, axis=1) > 1e-7
    assert np.all(np.sum(old_faces[valid]*new_faces[valid], axis=1) > 0)
    for i in np.flatnonzero(selected):
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = changed[i].astype(np.float32).tolist()
    #rotate authored shading with the adjacent surfaces, preserving hard seam splits
    for i in affected:
        adjacent = np.any(triangles == i, axis=1)
        old = old_faces[adjacent].sum(0); old /= np.linalg.norm(old)
        new = new_faces[adjacent].sum(0); new /= np.linalg.norm(new)
        cross = np.cross(old, new)
        skew = np.array(((0,-cross[2],cross[1]), (cross[2],0,-cross[0]), (-cross[1],cross[0],0)))
        rotation = np.eye(3)+skew+skew@skew/(1+np.dot(old,new))
        for vectors in (data.normals, data.tangents, data.bitangents):
            if len(vectors):
                direction = rotation@np.array(vectors[i].as_list())
                vectors[i].x, vectors[i].y, vectors[i].z = direction.astype(np.float32).tolist()
    assert np.linalg.norm(changed-np.array(data.center.as_list()), axis=1).max() <= data.radius+1e-4


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicle', choices=SPECS)
    parser.add_argument('--model', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    if args.output and args.install:
        parser.error('choose --output or --install')
    path = args.model or ROOT/'mod/meshes/drivables'/args.vehicle/(args.vehicle+'_onebody.nif')
    spec = SPECS[args.vehicle]
    model = load(path)
    if args.vehicle == 'corvega':
        #onebody rebuilds still preserve this skin before the existing deformation preparation pass
        if any(getattr(n,'name',b'') == b'CorvegaBodyBody' and n.skin_instance for n in model.roots[0].tree()):
            prepare(model, 'corvega')
        recess_corvega_floor(model)
        drop_door_lining(model)
        from build_corvega_sills import author as seal_floor
        seal_floor(model)
    before = without_seats(model.roots[0], spec['seats'])
    options = (spec['seats'], spec['floor'], spec['cushion_top'], spec['padding_scale'])
    report = author(model, *options)
    stream = io.BytesIO(); model.write(stream)
    payload = stream.getvalue()
    stream.seek(0); check = N.Data(); check.read(stream)
    assert without_seats(check.roots[0], spec['seats']) == before
    assert len(seats(check.roots[0], spec['seats'])) == 1
    if args.vehicle == 'corvega':
        recess_corvega_floor(check)
        assert not drop_door_lining(check)
    author(check, *options)
    repeat = io.BytesIO(); check.write(repeat)
    assert payload == repeat.getvalue(), 'seat authoring is not byte-idempotent'
    output = path if args.install else args.output or WORK/path.name
    write_atomic(output, payload)
    write_atomic(WORK/(output.stem+'.seats.json'), (json.dumps(report, indent=2)+'\n').encode())
    print(output)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
