"""Fit existing dashboard, steering and pedal geometry to the Corvega cabin."""

import argparse
import io
from pathlib import Path

import numpy as np

from build_old_rusty_interior import ROOT, N, load, without_seats
from build_old_rusty_bonnet import components, cut_data
from build_highwayman_bonnet import copy_properties
from build_vehicle_onebody import new_shape, set_bound
from make_esp import write_atomic
from control_atlas import remap as remap_control_atlas


PARTS = {
    'CorvegaDashboard': ('highwayman', 'HighwaymanBody3', (3,), 800, (15, 0, -9)),
    'CorvegaInstruments': ('highwayman', 'HighwaymanBody1_Body', (0, 1, 2, 3), 832, (15, 0, -9)),
    'CorvegaSteering': ('highwayman', 'HighwaymanBody2', (2, 3, 4, 5, 6, 7, 8), 1068, (15, 0, -9)),
    'CorvegaPedals': ('buggy_736', 'Type73601Interior', (1, 2, 3, 5, 6, 7, 9), 162, (11, 11.6, -5)),
}


def author(model, parts=PARTS):
    root = model.roots[0]
    before = without_seats(root, parts)
    for parent in list(root.tree()):
        if isinstance(parent, N.NiNode):
            for child in list(parent.children):
                if child and child.name.decode() in parts:
                    parent.remove_child(child)
    body = next((n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body'), root)
    inverse = np.linalg.inv(np.array(body.get_transform(root).as_list()).T) if body != root else np.eye(4)
    donors = {}
    for name, (vehicle, mesh, groups, count, offset) in parts.items():
        if vehicle not in donors:
            donors[vehicle] = load(ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
        donor = donors[vehicle]
        source = next(n for n in donor.roots[0].tree() if getattr(n, 'name', b'').decode() == mesh)
        assert not source.skin_instance and not source.controller
        connected = components(source.data)
        triangles = [t for i in groups for t in connected[i]]
        assert len(triangles) == count, (mesh, len(triangles))
        data = cut_data(source.data, triangles)
        transform = np.array(source.get_transform(donor.roots[0]).as_list()).T
        transform[:3, 3] += offset
        transform = inverse @ transform
        rotation = transform[:3, :3]
        assert np.linalg.det(rotation) > 0
        for vertex in data.vertices:
            vertex.x, vertex.y, vertex.z = rotation @ np.array(vertex.as_list()) + transform[:3, 3]
        for vectors in (data.normals, data.tangents, data.bitangents):
            for vector in vectors:
                value = rotation @ np.array(vector.as_list())
                vector.x, vector.y, vector.z = value / np.linalg.norm(value)
        set_bound(data)
        shape = new_shape(source, name, data)
        copy_properties(shape, source, donor)
        remap_control_atlas(shape)
        body.add_child(shape)
    assert without_seats(root, parts) == before


def main(parts=PARTS, vehicle='corvega'):
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    if bool(args.output) == args.install:
        parser.error('choose --output or --install')
    model = load(args.model)
    before = without_seats(model.roots[0], parts)
    author(model, parts)
    stream = io.BytesIO()
    model.write(stream)
    payload = stream.getvalue()
    stream.seek(0)
    check = N.Data()
    check.read(stream)
    assert without_seats(check.roots[0], parts) == before
    author(check, parts)
    repeat = io.BytesIO()
    check.write(repeat)
    assert payload == repeat.getvalue(), 'control authoring is not byte-idempotent'
    output = args.model if args.install else args.output
    write_atomic(output, payload)
    print(output)


if __name__ == '__main__':
    main()
