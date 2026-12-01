#!/usr/bin/env python3
"""Separate the patrol car's surviving driver door, including its badge and frame."""

import argparse
import json
import math
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, new_shape, set_bound
from build_old_rusty_bonnet import cut_data, save
from build_highwayman_bonnet import copy_properties
from repair_car_doors import carve, name, same_surface
from split_truck_doors import area_moments
from split_highwayman_door import make_node
from make_esp import write_atomic
import build_patrol_bonnet as bonnet

ROOT=Path(__file__).resolve().parents[1]
MODEL=ROOT/'mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'
WORK=ROOT/'assets/work/patrol-car-door'
HINGE=(54,65,72)
PLANES=((0,1,0,-45),(1,0,0,29),(-1,0,0,54),(0,0,1,-32),
        (0,0,-1,124),(-1,0,-.72,121))


def add_sill(model,body,source):
    #the wreck's floor stops inboard of the skin; close that exposed cut with a fixed sill
    corners=[(x,y,z) for z in (30,41) for y in (53,66) for x in (-31,56)]
    faces=[(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]
    floor=min(range(source.data.num_vertices),key=lambda i:sum((getattr(source.data.vertices[i],a)-v)**2
        for a,v in zip('xyz',(10,45,38))))
    uv=source.data.uv_sets[0][floor]
    data=N.NiTriShapeData();data.num_vertices=len(faces)*8
    data.has_vertices=data.has_normals=data.has_uv=True;data.num_uv_sets=1
    data.vertices.update_size();data.normals.update_size();data.uv_sets.update_size()
    triangles=[]
    for face,indices in enumerate(faces):
        points=[corners[i] for i in indices]
        a,b,c=points[:3];u=[b[i]-a[i] for i in range(3)];v=[c[i]-a[i] for i in range(3)]
        normal=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]]
        length=math.sqrt(sum(n*n for n in normal));normal=[n/length for n in normal]
        for side in range(2):
            start=face*8+side*4
            for i,point in enumerate(points):
                vertex=data.vertices[start+i];vertex.x,vertex.y,vertex.z=point
                n=data.normals[start+i];n.x,n.y,n.z=[v*(-1 if side else 1) for v in normal]
                t=data.uv_sets[0][start+i];t.u,t.v=uv.u+point[0]*.0002,uv.v+point[1]*.0002
            triangles.extend([(start,start+2,start+1),(start,start+3,start+2)] if side
                else [(start,start+1,start+2),(start,start+2,start+3)])
    data.set_triangles(triangles);set_bound(data)
    sill=new_shape(source,'PatrolDoorSill',data);copy_properties(sill,source,model)
    sill.set_transform(source.get_transform());sill.update_tangent_space();body.add_child(sill)


def author(model):
    root=model.roots[0]
    existing=next((n for n in root.tree() if getattr(n,'name',b'')==b'DoorFL'),None)
    if existing:return existing
    body=next(n for n in root.tree() if getattr(n,'name',b'')==b'Body')
    source=next(n for n in root.tree() if getattr(n,'name',b'')==b'PatrolCarBody')
    assert source in body.children and not source.skin_instance
    before=area_moments(source.data)
    fixed={i:'Body' for i,t in enumerate(source.data.get_triangles())
        if max(source.data.vertices[v].z for v in t)<45
        and abs(sum(source.data.normals[v].z for v in t)/3)>.6}
    volumes=[PLANES+((0,0,1,-40),),PLANES+((0,0,-1,40),(0,1,0,-60))]
    owned=carve(source,{'DoorFL':volumes},fixed=fixed)
    assert not owned['DoorFR'] and owned['DoorFL'] and owned['Body']
    all_data=cut_data(source.data,owned['Body']+owned['DoorFL'])
    same_surface(before,area_moments(all_data))
    door=make_node('DoorFL',HINGE);body.add_child(door)
    data=cut_data(source.data,owned['DoorFL'])
    panel=new_shape(source,'PatrolDoorPanel',data);copy_properties(panel,source,model)
    panel.set_transform(source.get_transform())
    for i,a in enumerate('xyz'):setattr(panel.translation,a,getattr(panel.translation,a)-HINGE[i])
    door.add_child(panel)
    source.data=cut_data(source.data,owned['Body'])
    add_sill(model,body,source)
    badge=next(n for n in root.tree() if getattr(n,'name',b'')==b'PatrolCarBadge')
    assert badge in body.children and not badge.skin_instance
    body.remove_child(badge);door.add_child(badge)
    for i,a in enumerate('xyz'):setattr(badge.translation,a,getattr(badge.translation,a)-HINGE[i])
    print('door',data.num_triangles,'body',source.data.num_triangles)
    return door


def preview(model):
    bonnet.preview(model)
    data=json.loads((bonnet.WORK/'preview_geometry.json').read_text())
    door=next(n for n in model.roots[0].tree() if getattr(n,'name',b'')==b'DoorFL')
    names={name(n) for n in door.tree() if isinstance(n,N.NiTriShape)}
    data['hinge']=HINGE
    for mesh in data['meshes']:mesh['moving']=mesh['name'] in names
    write_atomic(WORK/'preview_geometry.json',json.dumps(data).encode())


def build():
    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true');args=parser.parse_args()
    model=load(MODEL);collision=model.roots[0].collision_object.get_hash()
    author(model)
    assert model.roots[0].collision_object.get_hash()==collision
    path=MODEL if args.install else WORK/'patrol_door.nif'
    save(model,path);preview(load(path));print(path)


if __name__=='__main__':build()
