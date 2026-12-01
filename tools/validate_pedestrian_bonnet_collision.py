#!/usr/bin/env python3
"""Check that only the excess collision above a bonnet was removed."""

import argparse
from pathlib import Path
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, body_summary
from build_vehicle_door_props import door_parts
from generate_pedestrian_bonnets import ROOT, SPECS


def shapes(body):
    result = list(body.shape.sub_shapes) if isinstance(body.shape,N.bhkListShape) else [body.shape]
    assert all(isinstance(s,N.bhkConvexVerticesShape) for s in result)
    return result


def occupied(parts, points):
    result = np.zeros(len(points), dtype=bool)
    for shape in parts:
        planes = np.array([[n.x,n.y,n.z,n.w*7] for n in shape.normals])
        result |= np.all(points @ planes[:,:3].T + planes[:,3] <= 1e-3, axis=1)
    return result


def validate_bonnet_collision(before, after, node):
    a,b = before.roots[0].collision_object, after.roots[0].collision_object
    if a.get_hash() == b.get_hash():
        return
    props_a,props_b = body_summary(a.body),body_summary(b.body)
    props_a.pop('hull');props_b.pop('hull')
    assert props_a == props_b and a.flags == b.flags
    old,new = shapes(a.body),shapes(b.body)
    assert all(s.radius == old[0].radius and s.material.material == old[0].material.material for s in new)
    assert isinstance(b.body.shape,N.bhkListShape)
    assert b.body.shape.num_sub_shapes == b.body.shape.num_unknown_ints
    assert all(v == 0 for v in b.body.shape.unknown_ints)
    _,_,hood = door_parts(after,node)
    rear = min(p[0] for p in hood);cap = max(p[2] for p in hood)+1
    original = np.array([[v.x*7,v.y*7,v.z*7] for s in old for v in s.vertices])
    vertices = np.array([[v.x*7,v.y*7,v.z*7] for s in new for v in s.vertices])
    assert occupied(old,vertices).all(), 'collision added outside the original hull'
    assert ((vertices[:,0] <= rear+1e-3) | (vertices[:,2] <= cap+1e-3)).all()
    keep = original[(original[:,0] <= rear+1e-3) | (original[:,2] <= cap+1e-3)]
    assert occupied(new,keep).all(), 'original rear or lower hull vertex lost'
    low,high = original.min(axis=0),original.max(axis=0)
    grid = np.array(np.meshgrid(*(np.linspace(low[i]+.05,high[i]-.05,n)
        for i,n in enumerate((61,17,31))),indexing='ij')).reshape(3,-1).T
    grid = grid[(abs(grid[:,0]-rear)>.02)&(abs(grid[:,2]-cap)>.02)]
    expected = occupied(old,grid) & ((grid[:,0]<rear)|(grid[:,2]<cap))
    assert np.array_equal(expected,occupied(new,grid)), 'hull changed outside the front upper cap'


if __name__ == '__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--before',type=Path,required=True)
    args=parser.parse_args()
    for vehicle,node,_ in SPECS:
        rel=Path(f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
        baseline=args.before/rel
        if baseline.exists():
            validate_bonnet_collision(load(baseline),load(ROOT/rel),node)
            print(vehicle,'PASS collision containment, lower/rear coverage, body properties and NIF shape metadata')
