#!/usr/bin/env python3
"""Separate the patrol car's authored bonnet without changing its damaged bodywork."""

import argparse
import io
import json
import math
import mmap
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_old_rusty_bonnet import components, cut_data, save
from build_vehicle_onebody import load, new_shape, set_bound, copy_vertex_data
from build_vehicle_door_props import box_body
from build_corvega_bonnet import ceiling
from build_highwayman_bonnet import copy_properties
from split_corvega_hood import make_node
from repair_car_doors import name
from make_esp import write_atomic
from shared_engine_bays import apply as optimise_bay, refresh_crush
from extract_patrol_car import bsa_entries, extract

ROOT=Path(__file__).resolve().parents[1]
MODEL=ROOT/'mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'
PROP=MODEL.with_name('patrol_car_bonnetprop.nif')
HEADER=ROOT/'drivables/PatrolBonnetProfile.h'
WORK=ROOT/'assets/work/patrol-car-bonnet'
HINGE=(64,0,104)
PROP_LOW=0x000B9A
MASS=35


def bonnet_triangles(data):
    selected=[];counts=[]
    for group in components(data):
        used={v for t in group for v in t}
        low=[min(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        high=[max(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        shell=len(group)==238 and 64<low[0]<65 and 174<high[0]<175 and low[2]>79
        vent=len(group)==48 and 64<low[0]<65 and 71<high[0]<72 and low[2]>99
        if shell or vent:selected.extend(group);counts.append(len(group))
    assert sorted(counts)==[48,238],counts
    return selected


def add_panel(model):
    root=model.roots[0]
    hood=next((n for n in root.tree() if getattr(n,'name',b'')==b'Hood'),None)
    if hood:return hood
    source=next(n for n in root.tree() if getattr(n,'name',b'')==b'PatrolCarBody')
    parent=next(n for n in root.tree() if isinstance(n,N.NiNode) and source in n.children)
    assert not source.skin_instance and name(parent)=='Body'
    hood=make_node('Hood',HINGE);parent.add_child(hood)
    triangles=bonnet_triangles(source.data);moved=set(triangles)
    for inner in (False,True):
        selected=triangles if not inner else next(g for g in components(source.data)
            if len(g)==238 and min(source.data.vertices[v].x for t in g for v in t)>64)
        data=cut_data(source.data,[(a,c,b) for a,b,c in selected] if inner else selected)
        if inner:
            for v,n in zip(data.vertices,data.normals):
                for axis in 'xyz':
                    setattr(v,axis,getattr(v,axis)-.5*getattr(n,axis))
                    setattr(n,axis,-getattr(n,axis))
            data.has_vertex_colors=True;data.vertex_colors.update_size()
            for c in data.vertex_colors:c.r=c.g=c.b=.28;c.a=1
        set_bound(data)
        part=new_shape(source,'PatrolBonnetInner' if inner else 'PatrolBonnetPanel',data)
        copy_properties(part,source,model);part.set_transform(source.get_transform())
        for i,axis in enumerate('xyz'):setattr(part.translation,axis,getattr(part.translation,axis)-HINGE[i])
        if inner:
            for p in part.properties:
                if isinstance(p,N.BSShaderPPLightingProperty):p.shader_flags_2.sf_2_vertex_colors=True
        part.update_tangent_space();hood.add_child(part)
    source.data=cut_data(source.data,[t for t in source.data.get_triangles() if t not in moved])
    return hood


def add_bay(model,hood):
    root=model.roots[0]
    body=next(n for n in root.tree() if getattr(n,'name',b'')==b'Body')
    for child in list(body.children):
        if child and child.name==b'PatrolEngineBay':body.remove_child(child)
    donor=load(ROOT/'mod/meshes/drivables/highwayman/highwayman_onebody.nif')
    bay=next(n for n in donor.roots[0].tree() if getattr(n,'name',b'')==b'HighwaymanEngineBay')
    bay.name=b'PatrolEngineBay'
    source_low,source_high=(72.5,-53.5,32),(169,53.5,89.4)
    #the original wreck has a closed tub; keep the machinery inside its sloping walls
    target_low,target_high=(70,-40,51),(163,34,99)
    scales=[(target_high[a]-target_low[a])/(source_high[a]-source_low[a]) for a in range(3)]
    panel=hood.children[0];matrix=panel.get_transform(body)
    points=[(v*matrix).as_tuple() for v in panel.data.vertices]
    triangles=list(panel.data.get_triangles())
    for shape in bay.children:
        shape.name=shape.name.replace(b'Highwayman',b'Patrol')
        assert shape.get_transform().is_identity()
        for v in shape.data.vertices:
            for a,axis in enumerate('xyz'):
                setattr(v,axis,target_low[a]+(getattr(v,axis)-source_low[a])*scales[a])
            v.y=-3+(v.y+3)*(1-.018*max(0,v.x-135))
            cap=ceiling(points,triangles,v.x,v.y)
            assert cap is not None,(v.x,v.y)
            v.z=min(v.z,cap-3)
        for normal in shape.data.normals:
            values=[getattr(normal,axis)/scales[a] for a,axis in enumerate('xyz')]
            length=math.sqrt(sum(v*v for v in values))
            for a,axis in enumerate('xyz'):setattr(normal,axis,values[a]/length)
        set_bound(shape.data);shape.update_tangent_space()
    body.add_child(bay)


def debris(model,hood,install):
    transforms=[s.get_transform(hood) for s in hood.children]
    points=[(v*t).as_tuple() for s,t in zip(hood.children,transforms) for v in s.data.vertices]
    low=[min(p[a] for p in points) for a in range(3)]
    high=[max(p[a] for p in points) for a in range(3)]
    offset=[(a+b)*.5 for a,b in zip(low,high)]
    root=N.BSFadeNode();root.name=b'PatrolBonnetDebris';root.flags=14
    root.rotation.set_identity();root.scale=1
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2|64|256;root.add_extra_data(flags)
    for source,transform in zip(hood.children,transforms):
        data=copy_vertex_data(source.data,list(range(source.data.num_vertices)),list(source.data.get_triangles()))
        for v in data.vertices:
            p=v*transform
            v.x,v.y,v.z=[getattr(p,axis)-offset[a] for a,axis in enumerate('xyz')]
        rotation=source.rotation
        for n in data.normals:
            value=n*rotation;n.x,n.y,n.z=value.as_tuple()
        set_bound(data)
        part=new_shape(source,name(source),data);copy_properties(part,source,model)
        part.update_tangent_space();root.add_child(part)
    donor=load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    co=N.bhkCollisionObject();co.target=root;co.flags=13
    co.body=box_body(donor.roots[0].collision_object.body,MASS,[b-a for a,b in zip(low,high)])
    co.body.restitution=.04;co.body.angular_damping=.2
    co.body.havok_col_filter.flags_and_part_number=0x40
    co.body.havok_col_filter_copy.flags_and_part_number=0x40
    root.collision_object=co;model.roots=[root]
    save(model,PROP if install else WORK/PROP.name)
    vec=lambda values:'{'+', '.join(f'{v:.6f}f' for v in values)+'}'
    header='\n'.join(('#pragma once','','namespace Drivables::PatrolBonnet','{',
        '\tconstexpr unsigned int kProfileLow = 0x000B10;',
        f'\tconstexpr unsigned int kPropLow = 0x{PROP_LOW:06X};',
        '\tconstexpr char kNode[] = "Hood";',
        f'\tconstexpr float kCenterOffset[3] = {vec(offset)};',
        f'\tconstexpr float kContactMinimumX = {low[0]+HINGE[0]-4:.6f}f;', '}', ''))
    write_atomic(HEADER if install else WORK/HEADER.name,header.encode())
    print('bonnet bounds',low,high,'offset',offset,'mass',MASS)


def preview(model):
    root=model.roots[0];hood=next(n for n in root.tree() if getattr(n,'name',b'')==b'Hood')
    moving={id(s) for s in hood.children};meshes=[];missing=set()
    for s in root.tree():
        if not isinstance(s,N.NiTriShape) or s.flags&1 or s.name.startswith(b'HeadlightCone'):continue
        shader=next((p for p in s.properties if isinstance(p,N.BSShaderPPLightingProperty)),None)
        if not shader:continue
        matrix=s.get_transform(root);colour=[1,1,1]
        if s.data.has_vertex_colors and shader.shader_flags_2.sf_2_vertex_colors:
            colour=[getattr(s.data.vertex_colors[0],a) for a in 'rgb']
        texture=shader.texture_set.textures[0].decode().replace('\\','/').lower()
        if not (ROOT/'mod'/texture).is_file() and not (WORK/'preview_textures'/texture).is_file():missing.add(texture)
        meshes.append(dict(name=name(s),moving=id(s) in moving,
            vertices=[(v*matrix).as_list() for v in s.data.vertices],normals=[v.as_list() for v in s.data.normals],
            triangles=list(s.data.get_triangles()),uv=[v.as_list() for v in s.data.uv_sets[0]],colour=colour,texture=texture))
    for archive in ('Fallout - Textures.bsa','Fallout - Textures2.bsa'):
        if not missing:break
        path=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')/archive
        with path.open('rb') as file,mmap.mmap(file.fileno(),0,access=mmap.ACCESS_READ) as data:
            entries,flags=bsa_entries(data)
            available={folder+'\\'+name for folder,name,*_ in entries}
            for texture in list(missing):
                key=texture.replace('/','\\')
                if key in available:
                    write_atomic(WORK/'preview_textures'/texture,extract(data,entries,flags,key));missing.remove(texture)
    assert not missing,missing
    write_atomic(WORK/'preview_geometry.json',json.dumps(dict(hinge=HINGE,meshes=meshes)).encode())


def build():
    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true');args=parser.parse_args()
    model=load(MODEL);collision=model.roots[0].collision_object.get_hash()
    add_panel(model)
    #derive bay clearance and prop offsets from serialized floats on every rebuild
    stream=io.BytesIO();model.write(stream);stream.seek(0)
    model=N.Data();model.read(stream)
    hood=next(n for n in model.roots[0].tree() if getattr(n,'name',b'')==b'Hood')
    add_bay(model,hood)
    assert collision==model.roots[0].collision_object.get_hash()
    output=MODEL if args.install else WORK/'patrol_bonnet.nif'
    optimise_bay(model, "patrol_car", authored=True)
    save(model,output)
    if args.install:refresh_crush("patrol_car")
    model=load(output);preview(model)
    hood=next(n for n in model.roots[0].tree() if getattr(n,'name',b'')==b'Hood')
    debris(model,hood,args.install);print(output)


if __name__=='__main__':build()
