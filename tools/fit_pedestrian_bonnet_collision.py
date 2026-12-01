#!/usr/bin/env python3
"""Lower the oversized front hull above closed bonnets, preserving the existing belly."""

import argparse
import io
import json
from pathlib import Path

import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from build_phys_proxy import convex_shape
from build_vehicle_onebody import load, body_summary
from build_vehicle_door_props import door_parts
from generate_pedestrian_bonnets import ROOT, SPECS, collision_top
from make_esp import write_atomic


def clipped(points, normal, distance):
    values = points @ normal + distance
    if np.all(values <= 1e-6):
        return points
    if np.all(values >= -1e-6):
        return None
    hull = ConvexHull(points)
    edges = {tuple(sorted((int(t[a]), int(t[b])))) for t in hull.simplices
             for a,b in ((0,1),(1,2),(2,0))}
    result = list(points[values <= 1e-6])
    for a,b in edges:
        if values[a]*values[b] < 0:
            result.append(points[a] + (points[b]-points[a])*values[a]/(values[a]-values[b]))
    result = np.unique(np.round(result, 7), axis=0)
    assert len(result) >= 4 and ConvexHull(result).volume > 0
    return result


def render_contract(model):
    return [(b.name, b.data.get_hash()) for b in model.roots[0].tree()
            if isinstance(b, N.NiTriShape)]


def fit(vehicle, node, before):
    path = ROOT / f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'
    model = load(path)
    body = model.roots[0].collision_object.body
    _, _, points = door_parts(model, node)
    rear = min(p[0] for p in points)
    top = max(p[2] for p in points) + 1
    shapes = list(body.shape.sub_shapes) if isinstance(body.shape, N.bhkListShape) else [body.shape]
    assert all(isinstance(s, N.bhkConvexVerticesShape) for s in shapes)
    old_top = collision_top(shapes, rear+24, 0)
    if old_top is None or old_top <= top+1:
        return dict(vehicle=vehicle, changed=False, old_surface=old_top)
    assert isinstance(body.shape, N.bhkListShape), vehicle
    saved = before / path.relative_to(ROOT)
    saved.parent.mkdir(parents=True, exist_ok=True)
    if not saved.exists():
        saved.write_bytes(path.read_bytes())
    graphics = render_contract(model)
    props = body_summary(body); props.pop('hull')
    output = []
    for shape in shapes:
        vertices = np.array([[v.x*7,v.y*7,v.z*7] for v in shape.vertices])
        if vertices[:,0].max() <= rear+1e-5 or vertices[:,2].max() <= top+1e-5:
            output.append(shape)
            continue
        back = clipped(vertices, np.array([1,0,0]), -rear)
        front = clipped(vertices, np.array([-1,0,0]), rear)
        if front is not None:
            front = clipped(front, np.array([0,0,1]), -top)
        for part in (back,front):
            if part is None:
                continue
            rebuilt,_,_ = convex_shape(part, shape.material.material)
            rebuilt.radius = shape.radius
            output.append(rebuilt)
    body.shape.num_sub_shapes = len(output)
    body.shape.sub_shapes.update_size()
    for i,shape in enumerate(output):
        body.shape.sub_shapes[i] = shape
    body.shape.num_unknown_ints = len(output)
    body.shape.unknown_ints.update_size()
    for i in range(len(output)):
        body.shape.unknown_ints[i] = 0
    stream = io.BytesIO();model.write(stream)
    check = N.Data();check.read(io.BytesIO(stream.getvalue()))
    assert render_contract(check) == graphics, vehicle
    check_body = check.roots[0].collision_object.body
    after = body_summary(check_body);after.pop('hull')
    assert props == after, vehicle
    checked_shapes = list(check_body.shape.sub_shapes)
    for x in np.linspace(rear+1, max(p[0] for p in points), 25):
        z = collision_top(checked_shapes, x, 0)
        assert z is not None and z <= top+0.36, (vehicle,x,z,top)
    #every original point below the cap, and every rear point, must remain in the union
    for shape in shapes:
        for v in shape.vertices:
            p = np.array([v.x,v.y,v.z])*7
            if p[0] <= rear or p[2] <= top:
                assert any(all(n.x*p[0]+n.y*p[1]+n.z*p[2]+n.w*7 <= 1e-3
                               for n in s.normals) for s in checked_shapes), (vehicle,p)
    write_atomic(path, stream.getvalue())
    return dict(vehicle=vehicle, changed=True, old_surface=old_top,
                new_surface=collision_top(checked_shapes,rear+24,0), shapes=len(output),
                rear_x=rear, cap_z=top, graphics_unchanged=True, body_properties_unchanged=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--evidence', type=Path, required=True)
    args = parser.parse_args()
    records = [fit(vehicle,node,args.evidence/'before') for vehicle,node,_ in SPECS]
    (args.evidence/'collision.json').write_text(json.dumps(records,indent=2)+'\n')
    print(json.dumps(records,indent=2))
