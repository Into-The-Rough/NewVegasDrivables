#!/usr/bin/env python3
"""Separate only the authored bumper steel; leave the calibrated chassis intact."""

import argparse
import io
import json
import math
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_fleet_bonnets import ROOT, model_path, preview
from build_old_rusty_bonnet import components, cut_data, save
from build_vehicle_onebody import load, new_shape, set_bound
from build_vehicle_door_props import rigid_owner, box_body, door_parts
from build_highwayman_bonnet import copy_properties
from repair_car_doors import name, carve, bind, same_surface
from split_truck_doors import area_moments
from split_highwayman_door import make_node
from make_esp import write_atomic

SPECS={
    'death_car':dict(profile=0x000B17,source='DeathCarTrim',parts=[
        #the lower collision nose is at x204.25, behind the thin strip at x221.48
        dict(node='BumperFront',stem='DeathFrontBumper',prop=0x000B9E,mass=18,pivot=(222,48,34),health=80,contactInset=24)]),
    'truck_flatbed':dict(profile=0x000AFE,source='Body_CabBed',fender='TruckFrontFenderInner',parts=[
        dict(node='BumperFront',stem='TruckFrontBumper',prop=0x000B9F,mass=75,pivot=(282,76,67),health=130),
        dict(node='BumperRear',stem='TruckRearBumper',prop=0x000BA0,mass=35,pivot=(-375,76,105),health=100)]),
    #the army truck is the flatbed cab and bed rear, so the same carve under its own names
    'truck_army':dict(profile=0x000CF7,source='Body_CabBed',fender='TruckArmyFrontFenderInner',parts=[
        dict(node='BumperFront',stem='TruckArmyFrontBumper',prop=0x000D12,mass=75,pivot=(282,76,67),health=130),
        dict(node='BumperRear',stem='TruckArmyRearBumper',prop=0x000D13,mass=35,pivot=(-375,76,105),health=100)]),
    #the fire engine's rear bumper is the same sixty triangles, narrower and twenty units lower under the hose bed
    'truck_fire':dict(profile=0x000CFC,source='Body_CabBed',fender='TruckFireFrontFenderInner',rear_box=(80,38,90),parts=[
        dict(node='BumperFront',stem='TruckFireFrontBumper',prop=0x000D14,mass=75,pivot=(282,76,67),health=130),
        dict(node='BumperRear',stem='TruckFireRearBumper',prop=0x000D15,mass=35,pivot=(-375,70,86),health=100)])}
#trucks carve their bumpers out of the skinned cab, a fender liner fills the single-sided arches
TRUCKS=tuple(car for car,spec in SPECS.items() if 'fender' in spec)

SPECS.update({
    'highwayman':dict(profile=0x000B03,source='HighwaymanBody0',extras=['HighwaymanBody3'],parts=[
        dict(node='BumperFront',stem='HighwaymanFrontBumper',prop=0x000BA1,mass=35,pivot=(169,50,39),health=100),
        dict(node='BumperRear',stem='HighwaymanRearBumper',prop=0x000BA2,mass=30,pivot=(-229,48,40),health=90)]),
    'old_rusty_car':dict(profile=0x000AF3,source='OldRustyCarBody',parts=[
        dict(node='BumperFront',stem='OldRustyFrontBumper',prop=0x000BA3,mass=30,pivot=(165,48,35),health=90),
        dict(node='BumperRear',stem='OldRustyRearBumper',prop=0x000BA4,mass=25,pivot=(-192,48,35),health=80)]),
    'patrol_car':dict(profile=0x000B10,source='PatrolCarBody',parts=[
        dict(node='BumperFront',stem='PatrolFrontBumper',prop=0x000BA5,mass=30,pivot=(164,45,34),health=100),
        dict(node='BumperRear',stem='PatrolRearBumper',prop=0x000BA6,mass=25,pivot=(-163,48,43),health=90)]),
    'buggy_736':dict(profile=0x000AF8,source='Type73607Body',parts=[
        dict(node='BumperFront',stem='Type736FrontBumper',prop=0x000BA7,mass=15,pivot=(132,24,23),health=70),
        dict(node='BumperRear',stem='Type736RearBumper',prop=0x000BA8,mass=20,pivot=(-139,40,27),health=80)]),
    'corvega':dict(profile=0x000AFB,source='CorvegaBodyBody',parts=[
        dict(node='BumperFront',stem='CorvegaFrontBumper',prop=0x000BA9,mass=35,pivot=(198,45,35),health=100)]),
    'hotrod':dict(profile=0x000ADF,source='HotrodPrimary',extras=['HotrodSecondary'],parts=[
        dict(node='BumperFront',stem='HotrodFrontBumper',prop=0x000BAB,mass=12,pivot=(126,22,24),health=65),
        dict(node='BumperRear',stem='HotrodRearBumper',prop=0x000BAC,mass=15,pivot=(-107,32,43),health=70)]),
})


def work(car):return ROOT/f'assets/work/{car.replace("_","-")}-bumpers'
def merge_profile_blocks(path,blocks,fresh):
    #the header is shared with other authoring passes, only this run's profiles are replaced
    if not path.exists():
        write_atomic(path,'\n'.join(fresh).encode());return
    lines=path.read_text().split('\n')
    for profile,block in blocks.items():
        prefix='{0x%06X,'%profile
        starts=[i for i,l in enumerate(lines) if l.lstrip().startswith(prefix)]
        if starts:
            start=starts[0];end=next(i for i in range(start,len(lines)) if lines[i].lstrip().startswith('}}'))
            lines[start:end+1]=block
        else:
            open_=next(i for i,l in enumerate(lines) if l.rstrip().endswith('kProfiles[] = {'))
            close=next(i for i in range(open_,len(lines)) if lines[i].strip()=='};')
            lines[close:close]=block
    write_atomic(path,'\n'.join(lines).encode())


def selected(car,data):
    chosen=[]
    for group in components(data):
        used={v for t in group for v in t}
        lo=[min(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        hi=[max(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        if car=='death_car':hit=len(group)==204 and lo[0]>220 and hi[2]<41
        else:
            half,low,high=SPECS[car].get('rear_box',(83,60,108))
            hit=hi[0]<-340 and lo[1]>-half and hi[1]<half and lo[2]>low and hi[2]<high
        if hit:chosen.extend(group)
    assert len(chosen)==(204 if car=='death_car' else 60),(car,len(chosen))
    return chosen


def author(model,car):
    root=model.roots[0];spec=SPECS[car]
    nodes={name(n):n for n in root.tree() if isinstance(n,N.NiNode)}
    if 'BumperFront' in nodes:return
    if car!='death_car' and car not in TRUCKS:
        author_fleet(model,car,nodes)
        return
    source=next(s for s in root.tree() if getattr(s,'name',b'')==spec['source'].encode())
    assert source.skin_instance and source.get_transform().is_identity()
    owners=rigid_owner(source);original=area_moments(source.data)
    chosen=set(selected(car,source.data))
    fixed={i:name(source.skin_instance.bones[owners[t[0]]]) for i,t in enumerate(source.data.get_triangles())}
    for i,t in enumerate(source.data.get_triangles()):
        if t in chosen:
            assert fixed[i]=='Body';fixed[i]='BumperFront' if car=='death_car' else 'BumperRear'
    if car in TRUCKS:
        fixed={i:o for i,o in fixed.items() if o!='Body'}
        owned=carve(source,{'BumperFront':[((1,0,0,-249.17),(0,0,-1,65.84),(0,1,0,100),(0,-1,0,100))],'BumperRear':[]},fixed=fixed)
    else:
        owned={key:[] for key in ('Body','DoorFL','DoorFR','BumperFront')}
        for i,t in enumerate(source.data.get_triangles()):owned[fixed[i]].append(t)
    same_surface(original,area_moments(cut_data(source.data,[t for group in owned.values() for t in group])))
    if car in TRUCKS:
        #the original lower fenders are single-sided where the bumper used to conceal them
        ts=[t for t in owned['Body'] if all(source.data.vertices[v].x>200 and source.data.vertices[v].z<90
            and abs(source.data.vertices[v].y)>96 for v in t)]
        data=cut_data(source.data,[(a,c,b) for a,b,c in ts])
        for v,n in zip(data.vertices,data.normals):
            for a in 'xyz':
                setattr(v,a,getattr(v,a)-.15*getattr(n,a));setattr(n,a,-getattr(n,a))
        set_bound(data);shape=new_shape(source,spec['fender'],data)
        copy_properties(shape,source,model);shape.update_tangent_space();nodes['Body'].add_child(shape)
    for part in spec['parts']:
        node=make_node(part['node'],part['pivot']);nodes['Body'].add_child(node)
        ts=owned.pop(part['node']);assert ts
        for inner in (False,True):
            data=cut_data(source.data,[(a,c,b) for a,b,c in ts] if inner else ts)
            for v,n in zip(data.vertices,data.normals):
                for i,a in enumerate('xyz'):
                    setattr(v,a,getattr(v,a)-part['pivot'][i]-(.15*getattr(n,a) if inner else 0))
                    if inner:setattr(n,a,-getattr(n,a))
            set_bound(data)
            shape=new_shape(source,part['stem']+('Inner' if inner else 'Panel'),data)
            copy_properties(shape,source,model);shape.update_tangent_space();node.add_child(shape)
        print(car,part['node'],len(ts),'triangles')
    bind(source,nodes,owned)
    for bone,weights in zip(source.skin_instance.bones,source.skin_instance.data.bone_list):
        if not weights.num_vertices:
            for a in 'xyz':setattr(weights.skin_transform.translation,a,-getattr(bone.translation,a))


def fleet_groups(car,source):
    fixed={};data=source.data
    owners=rigid_owner(source) if source.skin_instance else None
    for group in components(data):
        used={v for t in group for v in t}
        lo=[min(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        hi=[max(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        side='Body'
        if car=='old_rusty_car':
            if lo[0]>150 and (hi[2]<42 or (len(group)==98 and lo[0]>177 and hi[2]<46)):side='BumperFront'
            elif (len(group)==200 and hi[0]<-176 and hi[2]<39) or (len(group) in (98,10) and hi[0]<-205 and hi[2]<46):side='BumperRear'
        elif car=='patrol_car':
            if (len(group)==236 and lo[0]>151 and hi[2]<40) or (len(group)==160 and lo[0]>176 and hi[2]<45):side='BumperFront'
            elif (len(group)==216 or len(group)==4) and hi[0]<-149 and hi[2]<52:side='BumperRear'
        elif car=='buggy_736':
            if len(group)==738 and lo[0]>128 and hi[2]<29:side='BumperFront'
            elif len(group)==882 and hi[0]<-112 and hi[2]<36:side='BumperRear'
        elif car=='highwayman':
            if name(source)=='HighwaymanBody3':
                if lo[0]>150 and hi[2]<54:side='BumperFront'
            elif (len(group)==346 or len(group)==60) and lo[0]>173 and hi[2]<53:side='BumperFront'
            elif hi[0]<-219 and hi[2]<48:side='BumperRear'
            elif len(group)==5049:
                #paint occupies the upper-left atlas quarter; chrome shares welded seams
                for t in group:
                    if all(0<=data.uv_sets[0][v].u<=.5 and 0<=data.uv_sets[0][v].v<=.5 for v in t):fixed[t]='Body'
                continue
        elif car=='corvega':
            if len(group) in (98,37,40) and lo[0]>172 and hi[2]<60:side='BumperFront'
        elif car=='hotrod':
            if lo[0]>121 and hi[2]<41:side='BumperFront'
            elif name(source)=='HotrodSecondary' and len(group)==316 and lo[0]>110 and hi[2]<23:side='BumperFront'
            elif name(source)=='HotrodPrimary' and len(group)==112 and hi[0]<-103 and hi[2]<47:side='BumperRear'
        for t in group:
            target=side
            if owners:
                owner=name(source.skin_instance.bones[owners[t[0]]])
                assert all(owners[v]==owners[t[0]] for v in t)
                assert side=='Body' or owner=='Body',(car,side,owner)
                if owner!='Body':target=owner
            fixed[t]=target
    if owners:
        for t in data.get_triangles():
            owner=name(source.skin_instance.bones[owners[t[0]]])
            if owner!='Body':fixed[t]=owner
    return fixed


def author_fleet(model,car,nodes,extra=None):
    spec=SPECS[car]
    source=next(s for s in model.roots[0].tree() if getattr(s,'name',b'')==(extra or spec['source']).encode())
    original=area_moments(source.data)
    fixed=fleet_groups(car,source)
    cutters={p['node']:[] for p in spec['parts']}
    if car=='highwayman' and not extra:
        cutters['BumperFront']=[((1,0,0,-130),(0,0,-1,54))]
        cutters['BumperRear']=[((-1,0,0,-219),(0,0,-1,47.5))]
    owned=carve(source,cutters,fixed={i:fixed[t] for i,t in enumerate(source.data.get_triangles()) if t in fixed})
    same_surface(original,area_moments(cut_data(source.data,[t for group in owned.values() for t in group])))
    if car=='corvega':
        liner=next(s for s in model.roots[0].tree() if getattr(s,'name',b'')==b'CorvegaInnerFrontShell')
        key=lambda points:tuple(sorted(tuple(round(v,3) for v in p) for p in points))
        removed={key([tuple(getattr(source.data.vertices[v],a)-.7*getattr(source.data.normals[v],a)
            for a in 'xyz') for v in t]) for t in owned['BumperFront']}
        keep=[];count=0
        for t in liner.data.get_triangles():
            if key([liner.data.vertices[v].as_tuple() for v in t]) in removed:count+=1
            else:keep.append(t)
        assert count==len(owned['BumperFront']),(count,len(owned['BumperFront']))
        liner.data=cut_data(liner.data,keep);liner.update_tangent_space()
    transform=source.get_transform(nodes['Body']) if not source.skin_instance else None
    for part in spec['parts']:
        ts=owned.pop(part['node'])
        if extra and not ts:continue
        assert ts,(car,part['node'])
        node=nodes.get(part['node'])
        if node is None:
            node=make_node(part['node'],part['pivot']);nodes['Body'].add_child(node);nodes[part['node']]=node
        for inner in (False,True):
            data=cut_data(source.data,[(a,c,b) for a,b,c in ts] if inner else ts)
            for v,n in zip(data.vertices,data.normals):
                if transform:
                    point=v*transform;v.x,v.y,v.z=point.as_tuple()
                for i,a in enumerate('xyz'):
                    setattr(v,a,getattr(v,a)-part['pivot'][i]-(.15*getattr(n,a) if inner else 0))
                    if inner:setattr(n,a,-getattr(n,a))
            set_bound(data);shape=new_shape(source,part['stem']+('Inner' if inner else 'Panel')+('Detail' if extra else ''),data)
            shape.rotation.set_identity();shape.translation.x=shape.translation.y=shape.translation.z=0;shape.scale=1
            copy_properties(shape,source,model);shape.update_tangent_space();node.add_child(shape)
        print(car,part['node'],len(ts),'triangles')
    if source.skin_instance:
        for bone in source.skin_instance.bones:owned.setdefault(name(bone),[])
        bind(source,nodes,owned)
    else:
        source.data=cut_data(source.data,[t for group in owned.values() for t in group])
        source.update_tangent_space()
    if not extra:
        for label in spec.get('extras',[]):author_fleet(model,car,nodes,label)


def debris(model,car,part,install):
    hinge,parts,points=door_parts(model,part['node'])
    low=[min(p[a] for p in points) for a in range(3)];high=[max(p[a] for p in points) for a in range(3)]
    center=[(a+b)*.5 for a,b in zip(low,high)]
    root=N.BSFadeNode();root.name=(part['stem']+'Debris').encode();root.flags=14;root.rotation.set_identity();root.scale=1
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2|64|256;root.add_extra_data(flags)
    for p in parts:
        for v in p.data.vertices:
            v.x-=center[0];v.y-=center[1];v.z-=center[2]
        set_bound(p.data);p.update_tangent_space();root.add_child(p)
    co=N.bhkCollisionObject();co.target=root;co.flags=13
    donor=load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    co.body=box_body(donor.roots[0].collision_object.body,part['mass'],[b-a for a,b in zip(low,high)])
    co.body.restitution=.04;co.body.angular_damping=.25
    co.body.havok_col_filter.flags_and_part_number=co.body.havok_col_filter_copy.flags_and_part_number=0x40
    root.collision_object=co
    #a new data container avoids changing the intact model used for the other bumper
    out=load(model_path(car));out.roots=[root]
    filename=car+('_bumper_front.nif' if part['node']=='BumperFront' else '_bumper_rear.nif')
    save(out,(model_path(car).parent if install else work(car))/filename)
    return dict(part, pivot=list(hinge), minimum=low,maximum=high,offset=[center[i]-hinge[i] for i in range(3)],center=center,filename=filename)


def build(install,cars=None):
    profiles=[]
    for car,spec in SPECS.items():
        if cars and car not in cars:continue
        model=load(model_path(car));collision=model.roots[0].collision_object.get_hash();author(model,car)
        assert collision==model.roots[0].collision_object.get_hash()
        path=model_path(car) if install else work(car)/(car+'_onebody.nif')
        save(model,path);model=load(path)
        parts=[debris(model,car,p,install) for p in spec['parts']]
        preview(model,car,work(car))
        write_atomic(work(car)/'bumper_parts.json',json.dumps(parts,indent=2).encode())
        profiles.append((car,spec,parts))
    #cars outside this run keep their rows from the saved part reports
    done={car for car,_,_ in profiles}
    for car,spec in SPECS.items():
        if car not in done and (work(car)/'bumper_parts.json').exists():
            profiles.append((car,spec,json.loads((work(car)/'bumper_parts.json').read_text())))
    profiles.sort(key=lambda row:list(SPECS).index(row[0]))
    vec=lambda v:'{'+', '.join(f'{x:.6f}f' for x in v)+'}'
    header=['#pragma once','','namespace Drivables::BumperProfiles','{',
        '\tstruct Part { unsigned propLow; const char* node; const char* marker; float pivot[3], offset[3], minimum[3], maximum[3], looseRotation[9]; float health; float contactInset = 16; };',
        '\tstruct Profile { unsigned profileLow; unsigned count; Part parts[2]; };',
        '\tinline constexpr Profile kProfiles[] = {']
    blocks={}
    for car,spec,parts in profiles:
        block=[f'\t\t{{0x{spec["profile"]:06X}, {len(parts)}, {{']
        for p in parts:
            x=.1;z=-.04 if p['node']=='BumperRear' else .04;c=math.cos(z);s=math.sin(z);cx=math.cos(x);sx=math.sin(x)
            rotation=[c,-s*cx,s*sx,s,c*cx,-c*sx,0,sx,cx]
            inset=f', {p["contactInset"]}.0f' if 'contactInset' in p else ''
            block.append(f'\t\t\t{{0x{p["prop"]:06X}, "{p["node"]}", "{p["stem"]}Debris", {vec(p["pivot"])}, {vec(p["offset"])}, {vec(p["minimum"])}, {vec(p["maximum"])}, {vec(rotation)}, {p["health"]}.0f{inset}}},')
        block.append('\t\t}},')
        header+=block
        if car in done:blocks[spec['profile']]=block
    header+=['\t};','\tinline const Profile* Find(unsigned profile) {',
        '\t\tfor (const auto& p : kProfiles) if (p.profileLow == (profile & 0x00FFFFFF)) return &p;',
        '\t\treturn nullptr;','\t}', '\tinline const Part* FindProp(unsigned prop) {',
        '\t\tfor (const auto& p : kProfiles) for (unsigned i=0; i<p.count; ++i) if (p.parts[i].propLow==prop) return &p.parts[i];',
        '\t\treturn nullptr;','\t}', '}', '']
    merge_profile_blocks(ROOT/'drivables/BumperProfiles.h' if install else work('truck_flatbed')/'BumperProfiles.h',blocks,header)


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true')
    parser.add_argument('--cars',nargs='+',choices=SPECS);args=parser.parse_args();build(args.install,args.cars)
