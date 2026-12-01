"""Check serialized seat geometry, native shader ownership, fit and preserved car content."""

import argparse
from pathlib import Path
import sys
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from build_old_rusty_interior import N, load, seats, without_seats, MODEL, DONOR


def points(shape, root):
    matrix=shape.get_transform(root)
    return np.array([(p*matrix).as_list() for p in shape.data.vertices])


def support_height(vertices, triangles, point):
    heights=[]
    for triangle in triangles:
        a,b,c=vertices[list(triangle)]
        edges=np.column_stack((b[:2]-a[:2],c[:2]-a[:2]))
        if abs(np.linalg.det(edges)) < 1e-7:
            continue
        u,v=np.linalg.solve(edges,np.array(point[:2])-a[:2])
        if min(u,v,1-u-v) >= -1e-5:
            height=a[2]+u*(b[2]-a[2])+v*(c[2]-a[2])
            if height < point[2]:
                heights.append(height)
    assert heights, f'no seat beneath {point}'
    return max(heights)


def check(path, baseline=None):
    root=load(path).roots[0]
    found=seats(root)
    assert {s.name for s in found} == {b'OldRustySeatFront',b'OldRustySeatRear'} and len(found)==2
    if baseline:
        old=load(baseline).roots[0]
        assert without_seats(root)==without_seats(old), 'existing geometry, properties, rig or collision changed'
    body=next((n for n in root.tree() if isinstance(n,N.NiNode) and n.name==b'Body'),root)
    geometries=[n for n in root.tree() if isinstance(n,N.NiGeometry)]
    donor=load(DONOR).roots[0]
    source=next(n for n in donor.tree() if getattr(n,'name',b'')==b'DeathCarSeatRear')
    source_points=points(source,donor)
    for seat in found:
        assert seat in body.children and not seat.skin_instance and not seat.controller and not seat.collision_object
        assert not seat.flags&1
        data=seat.data
        assert data is not source.data and data.num_vertices > 0 and data.num_triangles > 0
        assert list(data.get_triangles())==list(source.data.get_triangles()), 'donor winding changed'
        assert data.uv_sets.get_hash()==source.data.uv_sets.get_hash(), 'upholstery UVs changed'
        shader=next(p for p in seat.properties if isinstance(p,N.BSShaderPPLightingProperty))
        assert not shader.shader_flags.sf_skinned
        assert sum(any(p is shader for p in g.properties) for g in geometries)==1, 'shared render-pass cache'
        v=points(seat,root)
        assert np.isfinite(v).all() and np.abs(v[:,1]).max()<49
        assert v[:,2].min()>=27.09 and v[:,2].max()<90
        normals=np.array([n.as_list() for n in data.normals])
        assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals,axis=1),1,atol=1e-4)
        local=np.array([p.as_list() for p in data.vertices])
        assert np.linalg.norm(local-np.array(data.center.as_list()),axis=1).max()<=data.radius+1e-4
        t=np.array(list(data.get_triangles()))
        before=np.cross(source_points[t[:,1]]-source_points[t[:,0]],source_points[t[:,2]]-source_points[t[:,0]])
        after=np.cross(v[t[:,1]]-v[t[:,0]],v[t[:,2]]-v[t[:,0]])
        valid=np.linalg.norm(before,axis=1)>1e-7
        assert np.all(np.sum(before[valid]*after[valid],axis=1)>0), 'face reversed during seat fit'
        targets=[(-10.657,29,56.85),(-10,-29,56.85)] if seat.name.endswith(b'Front') else [(-76.6,29,56.85),(-76.6,-29,56.85)]
        for point in targets:
            height=support_height(v,t,point)
            assert 4<point[2]-height<10, (seat.name,point,height)
            print(seat.name.decode(),'seated pelvis',point,'cushion',round(height,2))
    for door_name,side in ((b'OldRustyCarBody_DoorFL',1),(b'OldRustyCarBody_DoorFR',-1)):
        door=next((n for n in geometries if n.name==door_name),None)
        if door:
            door_points=points(door,root)
            door_side=door_points[:,1]*side
            seat_side=max((points(s,root)[:,1]*side).max() for s in found)
            assert door_side.min()-seat_side>1, (door_name,door_side.min()-seat_side)
            print(door_name.decode(),'closed lateral clearance',round(door_side.min()-seat_side,2))
            hinge_node=next(n for n in root.tree() if getattr(n,'name',b'')==door_name.rsplit(b'_',1)[1])
            hinge=np.array(hinge_node.get_transform(root).as_list()[3][:3])
            for angle in range(0,91,5):
                a=np.deg2rad(-side*angle)
                rotation=np.array([[np.cos(a),-np.sin(a),0],[np.sin(a),np.cos(a),0],[0,0,1]])
                swung=(door_points-hinge)@rotation.T+hinge
                assert (swung[:,1]*side).min()-seat_side>1, (door_name,angle)
            print(door_name.decode(),'outward swing 0..90 degrees clear')
    print(path.name,'PASS: private rigid seats, preserved car/collision, winding/UVs/bounds, cushion support and closed doors')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--model',type=Path,default=MODEL)
    parser.add_argument('--baseline',type=Path)
    args=parser.parse_args()
    check(args.model,args.baseline)
