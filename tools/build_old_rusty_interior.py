"""Fit worn bench seats to Old Rusty's existing driver and passenger poses."""

import argparse
import io
import json
import os
from pathlib import Path
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable]+sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, copy_vertex_data, new_shape, set_bound
from build_highwayman_bonnet import copy_properties
from build_old_rusty_bonnet import components
from make_esp import write_atomic

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/old_rusty_interior_20260913'
MODEL = ROOT/'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif'
DONOR = ROOT/'mod/meshes/drivables/death_car/death_car_onebody.nif'
SEATS = {'OldRustySeatFront': (1.45, 8.0, .80), 'OldRustySeatRear': (1.10, -67.0, .80)}
FLOOR = 27.1
CUSHION_TOP = 50.0


def seats(root, specs=SEATS):
    return [n for n in root.tree() if getattr(n, 'name', b'').decode() in specs]


def without_seats(root, specs=SEATS):
    owners = [(n, list(n.children)) for n in root.tree() if isinstance(n, N.NiNode)
              and any(c and c.name.decode() in specs for c in n.children)]
    try:
        for parent, children in owners:
            for child in children:
                if child and child.name.decode() in specs:
                    parent.remove_child(child)
        return root.get_hash()
    finally:
        for parent, children in owners:
            parent.num_children = len(children)
            parent.children.update_size()
            for i, child in enumerate(children):
                parent.children[i] = child


def author(model, specs=SEATS, floor=FLOOR, cushion_top=CUSHION_TOP, padding_scale=1.0):
    root = model.roots[0]
    before = without_seats(root, specs)
    for parent in list(root.tree()):
        if isinstance(parent, N.NiNode):
            for child in list(parent.children):
                if child and child.name.decode() in specs:
                    parent.remove_child(child)
    body = next((n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body'), root)
    donor = load(DONOR)
    donor_root = donor.roots[0]
    #the original mesh names are reversed: SeatRear is the front-facing front bench
    source = next(n for n in donor_root.tree() if getattr(n, 'name', b'') == b'DeathCarSeatRear')
    assert not source.skin_instance and not source.controller
    assert (source.data.num_vertices, source.data.num_triangles) == (726, 888)
    source_world = np.array(source.get_transform(donor_root).as_list()).T
    body_inverse = np.linalg.inv(np.array(body.get_transform(root).as_list()).T) if body != root else np.eye(4)
    original = np.array([v.as_list() for v in source.data.vertices])
    world = original@source_world[:3,:3].T+source_world[:3,3]
    cushion = next(group for group in components(source.data) if len(group) == 384)
    cushion_ids = sorted({i for tri in cushion for i in tri})
    cushion_low = world[cushion_ids,2].min()
    cushion_high = world[cushion_ids,2].max()
    shift_z = cushion_top-cushion_high
    bottom = world[:,2].min()
    assert 0 < padding_scale <= 1
    padding_low = cushion_low+shift_z if padding_scale == 1 else cushion_top+(cushion_low-cushion_high)*padding_scale
    leg_scale = (padding_low-floor)/(cushion_low-bottom)
    assert 0 < leg_scale < 1
    centre_y = (world[:,1].min()+world[:,1].max())*.5
    report = {}
    for name, (sx, dx, sy) in specs.items():
        data = copy_vertex_data(source.data, list(range(source.data.num_vertices)), list(source.data.get_triangles()))
        transformed = world.copy()
        transformed[:,0] = world[:,0]*sx+dx
        transformed[:,1] = (world[:,1]-centre_y)*sy
        transformed[:,2] += shift_z
        lower = world[:,2] < cushion_low
        padding = (world[:,2] >= cushion_low) & (world[:,2] < cushion_high)
        #raised cab bases can need thinner padding without lowering the backrest
        if padding_scale != 1:
            transformed[padding,2] = cushion_top+(world[padding,2]-cushion_high)*padding_scale
        #shorten the metal legs below the padding
        transformed[lower,2] = floor+(world[lower,2]-bottom)*leg_scale
        local = transformed@body_inverse[:3,:3].T+body_inverse[:3,3]
        for i, point in enumerate(local):
            data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = point
            sz = leg_scale if lower[i] else padding_scale if padding[i] else 1
            jacobian = body_inverse[:3,:3]@np.diag((sx,sy,sz))@source_world[:3,:3]
            assert np.linalg.det(jacobian) > 0
            normal = np.linalg.solve(jacobian.T, source.data.normals[i].as_list())
            normal /= np.linalg.norm(normal)
            data.normals[i].x, data.normals[i].y, data.normals[i].z = normal
            for old, new in ((source.data.tangents, data.tangents), (source.data.bitangents, data.bitangents)):
                if len(old):
                    direction = jacobian@np.array(old[i].as_list())
                    direction -= normal*np.dot(normal,direction)
                    length = np.linalg.norm(direction)
                    if length > 1e-8:
                        direction /= length
                    new[i].x, new[i].y, new[i].z = direction
        set_bound(data)
        shape = new_shape(source, name, data)
        copy_properties(shape, source, donor)
        body.add_child(shape)
        report[name] = dict(vertices=data.num_vertices, triangles=data.num_triangles,
            minimum=transformed.min(0).tolist(), maximum=transformed.max(0).tolist(),
            cushion_top=cushion_top, cushion_rear=float(transformed[cushion_ids,0].min()),
            cushion_front=float(transformed[cushion_ids,0].max()))
    assert without_seats(root, specs) == before, 'existing car content changed'
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    if args.output and args.install:
        parser.error('choose --output or --install')
    model = load(args.model)
    before = without_seats(model.roots[0])
    report = author(model)
    stream = io.BytesIO(); model.write(stream)
    payload = stream.getvalue()
    stream.seek(0); check = N.Data(); check.read(stream)
    assert without_seats(check.roots[0]) == before
    assert len(seats(check.roots[0])) == 2
    author(check)
    repeat = io.BytesIO(); check.write(repeat)
    assert payload == repeat.getvalue(), 'seat authoring is not byte-idempotent'
    path = args.model if args.install else args.output or WORK/'old_rusty_interior.nif'
    write_atomic(path,payload)
    write_atomic(WORK/(path.stem+'.seats.json'),(json.dumps(report,indent=2)+'\n').encode())
    print(path)
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    main()
