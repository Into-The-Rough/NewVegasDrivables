#!/usr/bin/env python3
"""Separate the authored bonnet and badge without replacing the original engine bay."""

import io
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, copy_vertex_data, new_shape, set_bound
from build_vehicle_door_props import rigid_owner, box_body
from build_highwayman_bonnet import copy_properties
from repair_car_doors import bind, name
from split_corvega_hood import make_node
from make_esp import write_atomic

ROOT=Path(__file__).resolve().parents[1]
MODEL=ROOT/'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif'
PROP=MODEL.with_name('old_rusty_car_bonnetprop.nif')
WORK=ROOT/'assets/work/old-rusty-car-bonnet'
HEADER=ROOT/'drivables/OldRustyBonnetProfile.h'
HINGE=(58.66,0,96.35)
PROP_LOW=0x000B99
MASS=35


def components(data):
    parent=list(range(data.num_vertices))
    def find(i):
        while parent[i]!=i:
            parent[i]=parent[parent[i]];i=parent[i]
        return i
    def union(a,b): parent[find(a)]=find(b)
    weld={}
    for i,v in enumerate(data.vertices):
        key=tuple(round(x,3) for x in v.as_tuple())
        if key in weld: union(i,weld[key])
        else: weld[key]=i
    for a,b,c in data.get_triangles():
        union(a,b);union(a,c)
    groups={}
    for t in data.get_triangles(): groups.setdefault(find(t[0]),[]).append(t)
    return list(groups.values())


def bonnet_triangles(data):
    selected=[]
    counts=[]
    for group in components(data):
        used={v for t in group for v in t}
        lo=[min(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        hi=[max(getattr(data.vertices[v],a) for v in used) for a in 'xyz']
        shell=len(group)==492 and 58<lo[0]<59 and 171<hi[0]<173 and hi[2]>96
        badge=len(group)==18 and 168<lo[0]<169 and 170<hi[0]<171 and 68<lo[2]<69
        if shell or badge:
            selected.extend(group);counts.append(len(group))
    assert sorted(counts)==[18,492], ('bonnet/badge topology changed',counts)
    return selected


def save(model,path):
    stream=io.BytesIO();model.write(stream)
    write_atomic(path,stream.getvalue())


def cut_data(data,triangles):
    used=sorted({v for t in triangles for v in t})
    remap={old:new for new,old in enumerate(used)}
    return copy_vertex_data(data,used,[tuple(remap[v] for v in t) for t in triangles])


def rigid_body(model):
    root=model.roots[0]
    body=next(s for s in root.tree() if getattr(s,'name',b'')==b'OldRustyCarBody')
    if not body.skin_instance:return
    skin=body.skin_instance;owners=rigid_owner(body)
    assert skin.data.skin_transform.get_transform().is_identity()
    assert body.get_transform().is_identity()
    parent=next(n for n in root.tree() if isinstance(n,N.NiNode) and body in n.children)
    for i,bone in enumerate(skin.bones):
        triangles=[t for t in body.data.get_triangles() if owners[t[0]]==i]
        assert all(owners[v]==i for t in triangles for v in t)
        if not triangles:continue
        part=new_shape(body,'OldRustyCarBody' if name(bone)=='Body' else 'OldRustyCarBody_'+name(bone),
            cut_data(body.data,triangles))
        copy_properties(part,body,model)
        #native triangle picking falls back to a sphere for skins; these weights are rigid
        transform=skin.data.bone_list[i].skin_transform
        part.set_transform(transform.get_transform())
        bone.add_child(part)
    parent.remove_child(body)


def build():
    model=load(MODEL);root=model.roots[0]
    collision=root.collision_object.get_hash()
    nodes={name(n):n for n in root.tree() if isinstance(n,N.NiNode)}
    if 'Hood' not in nodes:
        body=next(s for s in root.tree() if getattr(s,'name',b'')==b'OldRustyCarBody')
        selected=bonnet_triangles(body.data)
        owners=rigid_owner(body)
        assert all(name(body.skin_instance.bones[owners[v]])=='Body' for t in selected for v in t)
        hood=make_node('Hood',HINGE);nodes['Body'].add_child(hood)
        data=cut_data(body.data,selected)
        for v in data.vertices:
            for i,a in enumerate('xyz'):setattr(v,a,getattr(v,a)-HINGE[i])
        set_bound(data)
        panel=new_shape(body,'OldRustyBonnetPanel',data)
        copy_properties(panel,body,model);hood.add_child(panel)
        #the source shell is one-sided; retain a slightly inset, dark underside when it lifts
        shell=next(g for g in components(body.data) if len(g)==492 and
            min(body.data.vertices[v].x for t in g for v in t)>58)
        inner=cut_data(body.data,[(a,c,b) for a,b,c in shell])
        for v,n in zip(inner.vertices,inner.normals):
            for i,a in enumerate('xyz'):
                setattr(v,a,getattr(v,a)-HINGE[i]-.5*getattr(n,a))
                setattr(n,a,-getattr(n,a))
        inner.has_vertex_colors=True;inner.vertex_colors.update_size()
        for c in inner.vertex_colors:c.r=c.g=c.b=.35;c.a=1
        set_bound(inner)
        lining=new_shape(body,'OldRustyBonnetInner',inner)
        copy_properties(lining,body,model)
        for p in lining.properties:
            if isinstance(p,N.BSShaderPPLightingProperty):p.shader_flags_2.sf_2_vertex_colors=True
        lining.update_tangent_space();hood.add_child(lining)
        moved=set(selected)
        owned={name(b):[] for b in body.skin_instance.bones}
        for t in body.data.get_triangles():
            if t not in moved:owned[name(body.skin_instance.bones[owners[t[0]]])].append(t)
        bind(body,nodes,owned)
    else:hood=nodes['Hood']
    assert len(hood.children)==2 and max(abs(a-b) for a,b in zip(hood.translation.as_tuple(),HINGE))<.00001
    assert hood.rotation.is_identity() and hood.scale==1
    rigid_body(model)
    assert root.collision_object.get_hash()==collision
    save(model,MODEL)

    world_points=[tuple(getattr(v,a)+HINGE[i] for i,a in enumerate('xyz'))
        for s in hood.children for v in s.data.vertices]
    low=[min(p[a] for p in world_points) for a in range(3)]
    high=[max(p[a] for p in world_points) for a in range(3)]
    center=[(a+b)*.5 for a,b in zip(low,high)]
    offset=[center[a]-HINGE[a] for a in range(3)]
    debris=N.BSFadeNode();debris.name=b'OldRustyBonnetDebris';debris.flags=14
    debris.rotation.set_identity();debris.scale=1
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2|64|256;debris.add_extra_data(flags)
    for s in hood.children:
        data=copy_vertex_data(s.data,list(range(s.data.num_vertices)),list(s.data.get_triangles()))
        for v in data.vertices:
            for i,a in enumerate('xyz'):setattr(v,a,getattr(v,a)-offset[i])
        set_bound(data)
        part=new_shape(s,name(s),data);copy_properties(part,s,model);debris.add_child(part)
    donor=load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    co=N.bhkCollisionObject();co.target=debris;co.flags=13
    co.body=box_body(donor.roots[0].collision_object.body,MASS,[b-a for a,b in zip(low,high)])
    co.body.restitution=.04;co.body.angular_damping=.2
    co.body.havok_col_filter.flags_and_part_number=0x40
    co.body.havok_col_filter_copy.flags_and_part_number=0x40
    debris.collision_object=co;model.roots=[debris];save(model,PROP)
    vec=lambda values:'{'+', '.join(f'{v:.6f}f' for v in values)+'}'
    write_atomic(HEADER,('\n'.join(('#pragma once','','namespace Drivables::OldRustyBonnet','{',
        '\tconstexpr unsigned int kProfileLow = 0x000AF3;',
        f'\tconstexpr unsigned int kPropLow = 0x{PROP_LOW:06X};',
        '\tconstexpr char kNode[] = "Hood";',
        f'\tconstexpr float kCenterOffset[3] = {vec(offset)};',
        f'\tconstexpr float kContactMinimumX = {low[0]-4:.6f}f;', '}', ''))).encode())
    preview()
    print('Old Rusty bonnet:',dict(hinge=HINGE,minimum=low,maximum=high,mass=MASS,triangles=1002))


def preview():
    model=load(MODEL);root=model.roots[0]
    hood=next(n for n in root.tree() if getattr(n,'name',b'')==b'Hood')
    moving={id(s) for s in hood.children};meshes=[]
    for s in root.tree():
        if not isinstance(s,N.NiTriShape) or s.flags&1 or s.name.startswith(b'HeadlightCone'):continue
        shader=next((p for p in s.properties if isinstance(p,N.BSShaderPPLightingProperty)),None)
        if not shader:continue
        matrix=s.get_transform(root);colour=[1,1,1]
        if s.data.has_vertex_colors and shader.shader_flags_2.sf_2_vertex_colors:
            colour=[getattr(s.data.vertex_colors[0],a) for a in 'rgb']
        meshes.append(dict(name=name(s),moving=id(s) in moving,
            vertices=[(v*matrix).as_list() for v in s.data.vertices],normals=[v.as_list() for v in s.data.normals],
            triangles=list(s.data.get_triangles()),uv=[v.as_list() for v in s.data.uv_sets[0]],colour=colour,
            texture=shader.texture_set.textures[0].decode().replace('\\','/')))
    write_atomic(WORK/'preview_geometry.json',json.dumps(dict(hinge=HINGE,meshes=meshes)).encode())


if __name__=='__main__':build()
