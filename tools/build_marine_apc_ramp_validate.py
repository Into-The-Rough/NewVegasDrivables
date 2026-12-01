"""Validate the rear ramp endpoints and an unobstructed hollow cargo compartment."""
import hashlib
import json
import os
import sys
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import numpy as np
from scipy.spatial import cKDTree
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import load,set_rows
from build_marine_apc import ROOT,SOURCE,WORK,OUT,shape_geometry
from build_marine_apc_ramp import measure,OPEN_ROTATION,hollow_parts,floor_z


def shapes(body):
    return list(body.shape.sub_shapes) if isinstance(body.shape,N.bhkListShape) else [body.shape]


def planes(shape):
    result=np.array([v.as_list() for v in shape.normals]);result[:,3]*=7
    return result


def inside(point,shape):
    p=planes(shape)
    return np.max(p[:,:3]@point+p[:,3])<=1e-4


def vertical_interval(x,y,shape):
    p=planes(shape);a=p[:,2];b=p[:,0]*x+p[:,1]*y+p[:,3]
    if np.any(b[abs(a)<1e-7]>1e-4):return None
    low=np.max(-b[a< -1e-7]/a[a< -1e-7],initial=-np.inf)
    high=np.min(-b[a>1e-7]/a[a>1e-7],initial=np.inf)
    return (low,high) if low<=high+1e-4 else None


def route(main,opened):
    samples=[]
    for y in (-18.,0.,18.):
        for x in np.arange(-340.,30.01,1.):
            intervals=[interval for shape in [*main,*opened] if (interval:=vertical_interval(x,y,shape)) is not None]
            floors=[interval[1] for interval in intervals if interval[1]<80]
            assert floors,('walk route has no floor',x,y)
            floor=max(floors)
            roofs=[interval[0] for interval in intervals if interval[0]>floor+.01]
            roof=min(roofs,default=float('inf'))
            samples.append((float(x),float(y),float(floor),float(roof-floor)))
    finite=[row for row in samples if np.isfinite(row[3])]
    limiting=min(finite,key=lambda row:row[3])
    return dict(samples=len(samples),minimum_headroom=limiting[3],limiting_point=limiting[:3],
        max_one_unit_floor_step=max(abs(b[2]-a[2]) for a,b in zip(samples,samples[1:]) if a[1]==b[1]),
        first_sample_floor=samples[0][2],sampling_lateral_offsets=[-18,0,18],sampling_longitudinal_step=1)


def main():
    data=load(OUT/'marine_apc_onebody.nif');root=data.roots[0];blocks=list(data.get_global_iterator())
    markers=[b for b in blocks if isinstance(b,N.NiNode) and b.name==b'MarineAPCRampRigv1']
    assert len(markers)==1 and markers[0] in root.children
    marker=markers[0]
    assert marker.num_children==0 and marker.controller is None and marker.collision_object is None
    assert marker.rotation.is_identity() and marker.translation.as_tuple()==(0,0,0) and marker.scale==1
    node=next(b for b in blocks if isinstance(b,N.NiNode) and b.name==b'RearRamp')
    shape=next(b for b in node.children if isinstance(b,N.NiTriShape))
    spec=measure(json.loads((SOURCE/'geometry.json').read_text()))
    assert node.rotation.is_identity() and np.allclose(node.translation.as_tuple(),spec['pivot'],atol=1e-4)
    assert shape.data.num_triangles==228 and shape.skin_instance is None
    closed=next(p for p in shape_geometry(root) if p['name']=='MarineAPCRearRamp')
    assert np.max(abs(np.array(closed['vertices'])-spec['closed_points']))<1e-4
    set_rows(node,OPEN_ROTATION.T)
    opened=shape_geometry(root);ramp=next(p for p in opened if p['name']=='MarineAPCRearRamp')
    expected=(np.array(spec['closed_points'])-spec['pivot'])@OPEN_ROTATION.T+spec['pivot']
    assert np.max(abs(np.array(ramp['vertices'])-expected))<1e-4
    error=cKDTree(spec['open_reference_points']).query(ramp['vertices'])[0].max()
    assert error<.12
    bound=next(b for b in root.get_extra_datas() if isinstance(b,N.BSBound))
    low=np.array(bound.center.as_tuple())-np.array(bound.dimensions.as_tuple());high=np.array(bound.center.as_tuple())+np.array(bound.dimensions.as_tuple())
    all_vertices=np.vstack([part['vertices'] for part in opened])
    assert np.all(all_vertices.min(axis=0)>=low-.001) and np.all(all_vertices.max(axis=0)<=high+.001)
    (WORK/'ramp_open_geometry.json').write_text(json.dumps(opened,separators=(',',':')))
    node.rotation.set_identity()
    main_shapes=shapes(root.collision_object.body);assert len(main_shapes)==17
    for _,points in hollow_parts():assert np.isfinite(points).all()
    for shape in main_shapes:
        p=planes(shape);vertices=np.array([v.as_list()[:3] for v in shape.vertices])*7
        assert np.max(vertices@p[:,:3].T+p[:,3])<.002
        assert np.all(vertices[:,2]>=floor_z(vertices[:,0])-.01),'drive hull reaches below the track floor'
    assert all(any(inside(np.array((-120.,y,73.)),shape) for shape in main_shapes) for y in (-75.,75.))
    samples=0
    for x in np.arange(-218,31,4):
        for y in (-30.,0.,30.):
            for z in np.arange(36,177,4):
                assert not any(inside(np.array((x,y,z)),shape) for shape in main_shapes[:-1]),(x,y,z)
                samples+=1
    #the original solid wreck uses the same drive mass/inertia and stays closed.
    wreck=load(OUT/'marine_apc_hulk.nif').roots[0].collision_object.body;body=root.collision_object.body
    assert body.mass==wreck.mass==26000
    assert body.center.as_tuple()==wreck.center.as_tuple() and body.inertia.as_tuple()==wreck.inertia.as_tuple()
    proxies={}
    for state in ('closed','open'):
        proxy=load(OUT/f'marine_apc_hull_{state}.nif');r=proxy.roots[0];b=r.collision_object.body
        assert not any(isinstance(n,N.NiGeometry) for n in proxy.get_global_iterator())
        assert b.mass==0 and b.motion_system==7 and b.quality_type==1 and b.havok_col_filter.layer==1
        assert r.rotation.is_identity() and r.translation.as_tuple()==(0,0,0) and r.scale==1
        assert b.translation.as_tuple()==(0,0,0,0)
        proxies[state]=shapes(b)
        assert len(proxies[state])==17
        if state=='closed':assert b.shape.get_hash()==body.shape.get_hash()
    #the closed panel blocks the centreline; the open panel leaves it traversable.
    assert any(inside(np.array((-218.,0.,100.)),s) for s in proxies['closed'])
    assert not any(inside(np.array((-218.,0.,100.)),s) for s in proxies['open'])
    walk=route(proxies['open'],[])
    report=dict(status='passed',hollow_interior_samples=samples,source_open_match_max_error=float(error),
        exact_open_degrees=spec['open_degrees'],pivot=spec['pivot'],walk_route=walk,
        standing_clearance='not asserted without verified actor controller dimensions',
        files={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in OUT.glob('*.nif')})
    (WORK/'ramp_validation_report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
if __name__=='__main__':main()
