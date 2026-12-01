#!/usr/bin/env python3
"""Check bonnet cuts against the approved cars, including door and tyre ownership."""

import argparse
import io
import math
import subprocess
from pyffi.formats.nif import NifFormat as N
from build_fleet_bonnets import ROOT, SPECS, model_path, work, panel_surface
from build_vehicle_onebody import load
from build_vehicle_door_props import door_parts
from validate_car_door_repairs import skin_contract
from split_truck_doors import area_moments
from repair_car_doors import name, same_surface
from build_corvega_bonnet import ceiling

BASELINE='3832e89'


def baseline(vehicle):
    from validate_vehicle_bumpers import BASELINES
    payload=subprocess.check_output(['git','show',f'{BASELINES.get(vehicle,BASELINE)}:{model_path(vehicle).relative_to(ROOT)}'],cwd=ROOT)
    model=N.Data();model.read(io.BytesIO(payload));return model,payload


def validate(vehicle,preview=False):
    from validate_pedestrian_bonnet_collision import validate_bonnet_collision
    spec=SPECS[vehicle];old,_=baseline(vehicle)
    path=work(vehicle)/(vehicle+'_bonnet.nif') if preview else model_path(vehicle)
    model=load(path);root=model.roots[0]
    before={name(n):n for n in old.roots[0].tree() if isinstance(n,N.NiAVObject)}
    after={name(n):n for n in root.tree() if isinstance(n,N.NiAVObject)}
    bumper_source=None
    if 'BumperFront' in after:
        from build_vehicle_bumpers import SPECS as BUMPERS
        from validate_vehicle_bumpers import validate as validate_bumpers
        assert not preview,'bumper authoring has its own preview validator'
        validate_bumpers(vehicle,True)
        bumper_source=BUMPERS[vehicle]['source']
    validate_bonnet_collision(old,model,'Hood')
    for key,a in before.items():
        b=after[key]
        assert a.get_transform().get_hash()==b.get_transform().get_hash() and a.flags==b.flags,key
        if isinstance(a,N.NiTriShape):
            assert tuple(p.get_hash() for p in a.properties)==tuple(p.get_hash() for p in b.properties),key
            if key not in (spec['source'],bumper_source):
                assert a.data.get_hash()==b.data.get_hash(),key
                assert bool(a.skin_instance)==bool(b.skin_instance),key
                if a.skin_instance:
                    assert a.skin_instance.data.get_hash()==b.skin_instance.data.get_hash(),key
                    assert a.skin_instance.skin_partition.get_hash()==b.skin_instance.skin_partition.get_hash(),key
                    assert [name(n) for n in a.skin_instance.bones]==[name(n) for n in b.skin_instance.bones],key
    source=after[spec['source']];skin_contract(source,root)
    outer=after[spec['stem']+'BonnetPanel'];hood=after['Hood']
    assert hood.translation.as_tuple()==spec['hinge'] and len(hood.children)==2
    extra=area_moments(outer.data)
    for i,axis in enumerate('xyz',1):extra[i]+=extra[0]*getattr(hood.translation,axis)
    if bumper_source==spec['source']:
        for part in BUMPERS[vehicle]['parts']:
            surface=area_moments(after[part['stem']+'Panel'].data)
            for i,a in enumerate('xyz',1):surface[i]+=surface[0]*getattr(after[part['node']].translation,a)
            extra=[a+b for a,b in zip(extra,surface)]
    same_surface(area_moments(before[spec['source']].data),[a+b for a,b in zip(area_moments(source.data),extra)])
    for side in ('DoorFL','DoorFR'):
        #a baseline before the door pass has nothing to hold the doors against
        if side not in before:continue
        old_hinge,old_parts,_=door_parts(old,side);hinge,parts,_=door_parts(model,side)
        assert old_hinge==hinge and len(parts)==len(old_parts)
        for a,b in zip(old_parts,parts):
            assert a.data.get_hash()==b.data.get_hash(),(vehicle,side,name(a))
    points,triangles=panel_surface(hood,root)
    bay=after[spec.get('bay',spec['stem'])+'EngineBay']
    assert len(bay.children)==7
    for shape in bay.children:
        assert not shape.skin_instance and not shape.collision_object
        assert all(math.isfinite(getattr(v,a)) for v in shape.data.vertices for a in 'xyz')
        if name(shape).endswith('BayEnclosure'):continue
        for v in shape.data.vertices:
            cap=ceiling(points,triangles,v.x,v.y)
            assert cap is not None and v.z<=cap-2.99,(vehicle,name(shape),v.as_tuple(),cap)
    assert len([b for b in model.get_global_iterator() if isinstance(b,N.bhkRigidBody)])==1
    prop_path=path.with_name(vehicle+'_bonnetprop.nif')
    prop=load(prop_path);rb=prop.roots[0].collision_object.body
    assert name(prop.roots[0])==spec['stem']+'BonnetDebris'
    assert rb.mass==spec['mass'] and rb.motion_system==4 and rb.quality_type==3
    assert rb.collision_response==1 and rb.havok_col_filter.layer==10
    assert rb.havok_col_filter.flags_and_part_number==rb.havok_col_filter_copy.flags_and_part_number==0x40
    assert abs(rb.restitution-.04)<1e-6 and abs(rb.angular_damping-.2)<1e-6
    _,parts,points=door_parts(model,'Hood')
    low=[min(p[a] for p in points) for a in range(3)]
    high=[max(p[a] for p in points) for a in range(3)]
    center=[(a+b)*.5 for a,b in zip(low,high)]
    spans=[(high[a]-low[a])/7 for a in range(3)]
    for i,axis in enumerate('xyz'):
        assert abs(getattr(rb.shape.dimensions,axis)*2-spans[i])<.00001
        inertia=spec['mass']/12*sum(spans[j]**2 for j in range(3) if j!=i)
        assert abs(getattr(rb.inertia,f'm_{i+1}{i+1}')-inertia)<.01
    assert len(parts)==len(prop.roots[0].children)==2
    for a,b in zip(parts,prop.roots[0].children):
        assert not b.skin_instance and b.get_transform().is_identity()
        assert list(a.data.get_triangles())==list(b.data.get_triangles())
        assert a.data.uv_sets.get_hash()==b.data.uv_sets.get_hash()
        for v,w in zip(a.data.vertices,b.data.vertices):
            assert max(abs(getattr(v,axis)-center[i]-getattr(w,axis)) for i,axis in enumerate('xyz'))<.00004
    hull=[v for b in model.get_global_iterator() if isinstance(b,N.bhkConvexVerticesShape) for v in b.vertices]
    radius=math.ceil(math.sqrt(sum(((high[a]-low[a])*.5)**2 for a in range(3))))
    print(vehicle,'surface conservation, unchanged doors/glass/tyres/chassis, native skin, covered bay, rigid debris PASS')
    print('clearance:',[radius,max(v.z*7 for v in hull),min(v.x*7 for v in hull),max(v.x*7 for v in hull),center[0],center[2]])


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--preview',action='store_true')
    parser.add_argument('vehicles',nargs='*',choices=tuple(SPECS));args=parser.parse_args()
    for vehicle in args.vehicles or SPECS:validate(vehicle,args.preview)
    #the fleet-wide hotrod, hinge and glass checks belong to the full pass, not a named vehicle's chain
    if args.vehicles:return
    model,original=baseline('hotrod');assert model_path('hotrod').read_bytes()==original
    root=model.roots[0]
    for shape in root.tree():
        if isinstance(shape,N.NiTriShape) and shape.skin_instance and shape in root.children:skin_contract(shape,root)
    for side in ('DoorFL','DoorFR'):
        hinge,parts,points=door_parts(model,side);sign=1 if side=='DoorFL' else -1
        x,y,_=min(points,key=lambda p:p[0]);x-=hinge[0];y-=hinge[1]
        angle=-math.radians(65)*sign
        assert sign*(math.sin(angle)*x+math.cos(angle)*y-y)>30
    for vehicle,label,count in [('hotrod','HotrodGlass',26),('truck_flatbed','FlatbedGlass',29),('death_car','DeathCarGlass',64)]:
        pane=next(n for n in load(model_path(vehicle)).roots[0].tree() if getattr(n,'name',b'')==label.encode())
        assert not pane.skin_instance and pane.data.num_triangles==count
        assert any(isinstance(p,N.NiAlphaProperty) for p in pane.properties)
    print('hotrod unchanged, outward door hinges, native skin; all three glass assets PASS')


if __name__=='__main__':main()
