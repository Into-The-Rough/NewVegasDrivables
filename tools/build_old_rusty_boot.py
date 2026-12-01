"""Separate Old Rusty's rear lid and retain its original paint, handle and lock."""

import argparse
import io
import json
import subprocess
from pathlib import Path

import numpy as np
import build_highwayman_bonnet as bonnet
from build_vehicle_onebody import load, new_shape, set_bound
from build_old_rusty_bonnet import components, save
from build_fleet_bonnets import preview
from split_highwayman_door import make_node
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif'
WORK = ROOT/'assets/work/old-rusty-car-boot'
BASE_REVISION = '9ad98b96d428e297f11c64cd76087f73667fea56'
NODE = b'OldRustyBoot'
HINGE = (-143.7, 0, 94.2)
OUTLINE = ((-204,-55.85),(-200.74,-57.24),(-143.7,-53.37),
           (-143.7,53.37),(-200.74,57.24),(-204,55.85))


def surfaces(model, donor, parent, name, faces, moving=False, hinge=HINGE):
    faces = [face for face in faces if np.linalg.norm(np.cross(
        np.array(face[1])-face[0],np.array(face[2])-face[0])) > 1e-6]
    data = N.NiTriShapeData()
    data.num_vertices = sum(map(len,faces))
    data.has_vertices = data.has_normals = data.has_vertex_colors = True
    data.num_uv_sets = 1
    data.vertices.update_size();data.normals.update_size();data.uv_sets.update_size();data.vertex_colors.update_size()
    triangles=[];index=0
    for face in faces:
        a,b,c=map(np.array,face[:3]);normal=np.cross(b-a,c-a);normal/=np.linalg.norm(normal)
        for i,point in enumerate(face):
            local=np.array(point)-(np.array(hinge) if moving else 0)
            data.vertices[index+i].x,data.vertices[index+i].y,data.vertices[index+i].z=local
            data.normals[index+i].x,data.normals[index+i].y,data.normals[index+i].z=normal
            data.uv_sets[0][index+i].u=.45+(point[0]/70%1)*.025
            data.uv_sets[0][index+i].v=.82+(point[1]/70%1)*.025
            color=data.vertex_colors[index+i];color.r,color.g,color.b,color.a=.25,.27,.26,1
        triangles.extend((index,index+i,index+i+1) for i in range(1,len(face)-1))
        index+=len(face)
    data.set_triangles(triangles);set_bound(data)
    shape=new_shape(donor,name,data);bonnet.copy_properties(shape,donor,model)
    for prop in shape.properties:
        if isinstance(prop,N.BSShaderPPLightingProperty):prop.shader_flags_2.sf_2_vertex_colors=True
    parent.add_child(shape);shape.update_tangent_space()
    return shape


def boundary(data):
    edges={};points={};normals={}
    for t in data.get_triangles():
        keys=[]
        for i in t:
            p=np.array(data.vertices[i].as_list());key=tuple(np.round(p,4))
            keys.append(key);points[key]=p
            normals.setdefault(key,[]).append(np.array(data.normals[i].as_list()))
        for a,b in zip(keys,keys[1:]+keys[:1]):edges.setdefault(tuple(sorted((a,b))),[]).append((a,b))
    edge=[uses[0] for uses in edges.values() if len(uses)==1]
    following=dict(edge);assert len(following)==len(edge)
    ordered=[edge[0][0]]
    while following[ordered[-1]]!=ordered[0]:
        ordered.append(following[ordered[-1]]);assert len(ordered)<=len(edge)
    assert len(ordered)==len(edge), 'lid must have one continuous outer boundary'
    rim=[]
    for key in ordered:
        normal=np.mean(normals[key],axis=0);normal/=np.linalg.norm(normal)
        rim.append(points[key]-normal*1.3)
    return ordered,points,rim


def author(model):
    nodes={n.name:n for n in model.roots[0].tree() if isinstance(n,N.NiNode)}
    assert NODE not in nodes, 'boot already authored'
    source=next(n for n in model.roots[0].tree() if getattr(n,'name',b'')==b'OldRustyCarBody')
    assert not source.skin_instance and source.get_transform().is_identity()
    groups=components(source.data);shell=groups[0]
    assert len(shell)==1590, 'rear shell topology changed'
    trim=[]
    for group in groups[1:]:
        v=np.array([source.data.vertices[i].as_list() for i in {i for t in group for i in t}])
        if v[:,0].max()<-202 and np.abs(v[:,1]).max()<14 and v[:,2].min()>54:
            trim+=group
    assert len(trim)==29, 'handle/lock topology changed'
    cutters=bonnet.planes(OUTLINE)[:-1]+[(0,0,1,-52.43)]
    selected,rest=bonnet.carve(source.data,shell,cutters)
    panel=bonnet.detached_data(source.data,selected)
    key,points,rim=boundary(panel)
    hinge=make_node(NODE.decode(),HINGE);nodes[b'Body'].add_child(hinge)
    outer_data=bonnet.detached_data(source.data,selected+trim)
    outer=new_shape(source,'OldRustyBootOuter',outer_data);bonnet.copy_properties(outer,source,model)
    hinge.add_child(outer)
    inner=[]
    for t in panel.get_triangles():
        inner.append([np.array(panel.vertices[i].as_list())-np.array(panel.normals[i].as_list())*1.3 for i in reversed(t)])
    surfaces(model,source,hinge,'OldRustyBootInner',inner,True)
    hem=[]
    for i in range(len(key)):
        j=(i+1)%len(key)
        hem.append([points[key[i]],points[key[j]],rim[j],rim[i]])
    surfaces(model,source,hinge,'OldRustyBootHem',hem,True)
    tub=make_node('OldRustyBootTub',(0,0,0));nodes[b'Body'].add_child(tub)
    #the lid boundary runs clockwise from above; reverse it for the inward tub faces
    top=[p+np.array((.45,0,-.5)) for p in reversed(rim)]
    bottom=[np.array((-173+(p[0]+173)*.94,p[1]*.92,44)) for p in top]
    center=np.mean(bottom,axis=0)
    faces=[];gutter=[]
    for i in range(len(top)):
        j=(i+1)%len(top)
        faces.extend(([center,bottom[i],bottom[j]],[top[i],top[j],bottom[j],bottom[i]]))
        a,b=top[i],top[j]
        gutter.append([a,(-173+(a[0]+173)*.96,a[1]*.96,a[2]),
                       (-173+(b[0]+173)*.96,b[1]*.96,b[2]),b])
    surfaces(model,source,tub,'OldRustyBootTubInner',faces)
    surfaces(model,source,tub,'OldRustyBootTubOuter',[list(reversed(f)) for f in faces])
    surfaces(model,source,tub,'OldRustyBootGutter',gutter)
    ribs=[]
    for y in (-35,-17.5,0,17.5,35):
        a,b,c,d=[np.array(p) for p in ((-194,y-.7,45.2),(-151,y-.7,45.2),(-151,y+.7,45.2),(-194,y+.7,45.2))]
        ribs.append([a,b,c,d])
        for p,q in ((a,b),(b,c),(c,d),(d,a)):ribs.append([q,p,p-(0,0,1.2),q-(0,0,1.2)])
    surfaces(model,source,tub,'OldRustyBootFloorRibs',ribs)
    moved=set(shell+trim)
    source.data=bonnet.detached_data(source.data,rest+[t for t in source.data.get_triangles() if t not in moved])
    for v in outer_data.vertices:v.x-=HINGE[0];v.y-=HINGE[1];v.z-=HINGE[2]
    set_bound(outer_data)
    print('old rusty boot:',len(selected),'shell triangles;',len(trim),'handle/lock triangles;',len(rim),'rim vertices')


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true');args=parser.parse_args()
    before=MODEL.read_bytes()
    model=N.Data();model.read(io.BytesIO(subprocess.check_output(['git','show',
        BASE_REVISION+':'+str(MODEL.relative_to(ROOT))],cwd=ROOT)))
    if args.install:assert before==subprocess.check_output(['git','show',BASE_REVISION+':'+str(MODEL.relative_to(ROOT))],cwd=ROOT), 'intact car changed; inspect before replacing'
    collision=model.roots[0].collision_object.get_hash();author(model)
    output=MODEL if args.install else WORK/'old_rusty_boot.nif'
    assert MODEL.read_bytes()==before, 'concurrent asset change'
    save(model,output);reread=load(output)
    assert reread.roots[0].collision_object.get_hash()==collision
    preview(reread,'old_rusty_car',WORK)
    document=json.loads((WORK/'preview_geometry.json').read_text())
    document['hinge']=HINGE
    for record in document['meshes']:record['moving']=record['name'] in ('OldRustyBootOuter','OldRustyBootInner','OldRustyBootHem')
    write_atomic(WORK/'preview_geometry.json',json.dumps(document).encode())


if __name__=='__main__':main()
