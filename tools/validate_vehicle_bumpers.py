#!/usr/bin/env python3
"""Prove bumper cuts preserve the approved fleet and fit their dynamic props."""

import argparse
import io
import math
import subprocess
from build_vehicle_bumpers import *
from validate_car_door_repairs import skin_contract

BASELINE='adcd939'
#each car's last commit before its bumper pass, the trucks' is their phase one
BASELINES={'death_car':BASELINE,'truck_flatbed':BASELINE,'truck_army':'5c96b36e','truck_fire':'5c96b36e'}


def validate(car,installed=False):
    spec=SPECS[car];old=N.Data()
    baseline=BASELINES.get(car,'6f6f022')
    old.read(io.BytesIO(subprocess.check_output(['git','show',f'{baseline}:{model_path(car).relative_to(ROOT)}'],cwd=ROOT)))
    path=model_path(car) if installed else work(car)/(car+'_onebody.nif')
    model=load(path);root=model.roots[0]
    before={name(n):n for n in old.roots[0].tree() if isinstance(n,N.NiAVObject)}
    after={name(n):n for n in root.tree() if isinstance(n,N.NiAVObject)}
    sources=[spec['source'],*spec.get('extras',[])]
    assert root.collision_object.get_hash()==old.roots[0].collision_object.get_hash()
    assert len([n for n in model.get_global_iterator() if isinstance(n,N.bhkRigidBody)])==1
    for key,a in before.items():
        b=after[key]
        assert a.get_transform().get_hash()==b.get_transform().get_hash() and a.flags==b.flags,key
        if isinstance(a,N.NiTriShape):
            assert [p.get_hash() for p in a.properties]==[p.get_hash() for p in b.properties],key
            if key in sources or (car=='corvega' and key=='CorvegaInnerFrontShell'):continue
            assert a.data.get_hash()==b.data.get_hash(),key
            assert bool(a.skin_instance)==bool(b.skin_instance),key
            if a.skin_instance:
                assert a.skin_instance.data.get_hash()==b.skin_instance.data.get_hash(),key
                assert a.skin_instance.skin_partition.get_hash()==b.skin_instance.skin_partition.get_hash(),key
                assert [name(n) for n in a.skin_instance.bones]==[name(n) for n in b.skin_instance.bones],key
    for key in sources:
        if after[key].skin_instance:skin_contract(after[key],root)
    surface=[sum(area_moments(after[key].data)[i] for key in sources) for i in range(4)]
    for side in ('DoorFL','DoorFR','Hood','HighwaymanBonnet'):
        if side not in before:continue
        a,ap,_=door_parts(old,side);b,bp,_=door_parts(model,side)
        bp=[p for p in bp if not name(p).startswith('DrvDirt')]
        assert a==b and len(ap)==len(bp),side
        for x,y in zip(ap,bp):assert x.data.get_hash()==y.data.get_hash(),(car,side,name(x))
    if 'Hood' in after and 'Hood' not in before:
        #a baseline before the bonnet pass still owns the bonnet skin, add the hinged panel back
        hood=after['Hood']
        for outer in hood.children:
            if not name(outer).endswith('BonnetPanel'):continue
            extra=area_moments(outer.data)
            for i,a in enumerate('xyz',1):extra[i]+=extra[0]*getattr(hood.translation,a)
            surface=[a+b for a,b in zip(surface,extra)]
    for part in spec['parts']:
        node=after[part['node']]
        assert node.translation.as_tuple()==part['pivot'] and len(node.children)>=2
        assert not node.collision_object and all(not s.skin_instance and not s.collision_object for s in node.children)
        assert all(math.isfinite(getattr(v,a)) for s in node.children for v in s.data.vertices for a in 'xyz')
        for outer in node.children:
            if not name(outer).startswith(part['stem']+'Panel'):continue
            extra=area_moments(outer.data)
            for i,a in enumerate('xyz',1):extra[i]+=extra[0]*getattr(node.translation,a)
            surface=[a+b for a,b in zip(surface,extra)]
        filename=car+('_bumper_front.nif' if part['node']=='BumperFront' else '_bumper_rear.nif')
        prop=load(path.with_name(filename));rb=prop.roots[0].collision_object.body
        assert name(prop.roots[0])==part['stem']+'Debris'
        assert rb.mass==part['mass'] and rb.motion_system==4 and rb.quality_type==3
        assert rb.collision_response==1 and rb.havok_col_filter.layer==10
        assert rb.havok_col_filter.flags_and_part_number==rb.havok_col_filter_copy.flags_and_part_number==0x40
        assert abs(rb.restitution-.04)<1e-6 and abs(rb.angular_damping-.25)<1e-6
        _,parts,points=door_parts(model,part['node'])
        lo=[min(p[a] for p in points) for a in range(3)];hi=[max(p[a] for p in points) for a in range(3)]
        center=[(a+b)/2 for a,b in zip(lo,hi)];spans=[(b-a)/7 for a,b in zip(lo,hi)]
        for i,a in enumerate('xyz'):
            assert abs(getattr(rb.shape.dimensions,a)*2-spans[i])<.00001
            assert abs(getattr(rb.inertia,f'm_{i+1}{i+1}')-part['mass']/12*sum(spans[j]**2 for j in range(3) if j!=i))<.01
        assert len(parts)==len(prop.roots[0].children)==len(node.children)
        for a,b in zip(parts,prop.roots[0].children):
            assert not b.skin_instance and b.get_transform().is_identity()
            assert list(a.data.get_triangles())==list(b.data.get_triangles())
            assert a.data.uv_sets.get_hash()==b.data.uv_sets.get_hash()
            for v,w in zip(a.data.vertices,b.data.vertices):
                assert max(abs(getattr(v,axis)-center[i]-getattr(w,axis)) for i,axis in enumerate('xyz'))<.00004
    original=[sum(area_moments(before[key].data)[i] for key in sources) for i in range(4)]
    same_surface(original,surface)
    if car=='death_car':assert 'BumperRear' not in after
    if 'fender' in SPECS[car]:assert SPECS[car]['fender'] in after
    if car=='corvega':
        #the matching old liner triangles must leave with the chrome, not float behind it
        a=before['CorvegaInnerFrontShell'].data;b=after['CorvegaInnerFrontShell'].data
        assert a.num_triangles-b.num_triangles==after['CorvegaFrontBumperPanel'].data.num_triangles
    print(car,'bumper surface conservation; unchanged chassis, doors, bonnet, glass, tyres; debris bounds/mass/inertia PASS')


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--installed',action='store_true')
    parser.add_argument('--cars',nargs='+',choices=SPECS);args=parser.parse_args()
    for car in args.cars or SPECS:validate(car,args.installed)
