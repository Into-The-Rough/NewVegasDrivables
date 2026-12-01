"""Separate the rear deck lid and author a closed luggage tub without changing collision."""

import argparse
import hashlib
import io
import json
import os
import subprocess
import tempfile
from pathlib import Path

import numpy as np
import build_highwayman_bonnet as bonnet
from build_vehicle_onebody import load, new_shape, set_bound
from build_vehicle_door_props import rigid_owner
from repair_car_doors import bind
from split_highwayman_door import make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/highwayman-boot'
MODEL = ROOT/'mod/meshes/drivables/highwayman/highwayman_onebody.nif'
BASE_REVISION = 'c1ad929'
NODE = b'HighwaymanBoot'
HINGE = (-146.0, 0.0, 82.7)
OUTLINE = ((-215,-44),(-211,-49),(-151,-49),(-146,-44),
           (-146,44),(-151,49),(-211,49),(-215,44))


def height(data, x, y):
    for triangle in data.get_triangles():
        a,b,c = (data.vertices[i] for i in triangle)
        det = (b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y)
        if abs(det)<1e-8: continue
        u = ((b.y-c.y)*(x-c.x)+(c.x-b.x)*(y-c.y))/det
        v = ((c.y-a.y)*(x-c.x)+(a.x-c.x)*(y-c.y))/det
        if min(u,v,1-u-v)>=-1e-4: return u*a.z+v*b.z+(1-u-v)*c.z
    raise ValueError(('lid height missing',x,y))


def surfaces(model, parent, name, faces, moving=False):
    donor = next(b for b in model.get_global_iterator() if getattr(b,'name',None)==b'HighwaymanBody0')
    data = N.NiTriShapeData()
    data.num_vertices = sum(len(face) for face in faces)
    data.has_vertices = data.has_normals = data.has_vertex_colors = True
    data.num_uv_sets = 1
    data.vertices.update_size();data.normals.update_size();data.uv_sets.update_size();data.vertex_colors.update_size()
    triangles=[];index=0
    for face in faces:
        a,b,c = map(np.array,face[:3]);normal=np.cross(b-a,c-a)
        assert np.linalg.norm(normal)>1e-6
        normal=normal/np.linalg.norm(normal)
        for i,point in enumerate(face):
            local=np.array(point)-(np.array(HINGE) if moving else 0)
            data.vertices[index+i].x,data.vertices[index+i].y,data.vertices[index+i].z=local
            data.normals[index+i].x,data.normals[index+i].y,data.normals[index+i].z=normal
            data.uv_sets[0][index+i].u=.143+(point[0]/70%1)*.015
            data.uv_sets[0][index+i].v=.375+(point[1]/70%1)*.035
            color=data.vertex_colors[index+i];color.r,color.g,color.b,color.a=.32,.35,.33,1
        triangles.extend((index,index+i,index+i+1) for i in range(1,len(face)-1))
        index+=len(face)
    data.set_triangles(triangles);set_bound(data)
    shape=new_shape(donor,name,data);bonnet.copy_properties(shape,donor,model)
    for prop in shape.properties:
        if isinstance(prop,N.BSShaderPPLightingProperty):prop.shader_flags_2.sf_2_vertex_colors=True
    parent.add_child(shape)
    shape.update_tangent_space()
    return shape


def author(model):
    assert not any(getattr(b,'name',None)==NODE for b in model.get_global_iterator()), 'boot already authored'
    nodes={bonnet.name(b):b for b in model.get_global_iterator() if isinstance(b,N.NiNode)}
    source=next(b for b in model.get_global_iterator() if getattr(b,'name',None)==b'HighwaymanBody0')
    owners=rigid_owner(source);owned={key:[] for key in ('Body','DoorFL','DoorFR')}
    for t in source.data.get_triangles():
        names={bonnet.name(source.skin_instance.bones[owners[i]]) for i in t};assert len(names)==1
        owned[names.pop()].append(t)
    cutters=bonnet.planes(OUTLINE)[:-1]+[(0,0,1,-60)]
    selected,owned['Body']=bonnet.carve(source.data,owned['Body'],cutters)
    assert selected
    panel=bonnet.detached_data(source.data,selected)
    hinge=make_node(NODE.decode(),HINGE);nodes['Body'].add_child(hinge)
    outer=new_shape(source,'HighwaymanBootOuter',panel);bonnet.copy_properties(outer,source,model)
    hinge.add_child(outer)
    inner_faces=[]
    for t in panel.get_triangles():
        inner_faces.append([(panel.vertices[i].x,panel.vertices[i].y,panel.vertices[i].z-1.2) for i in reversed(t)])
    surfaces(model,hinge,'HighwaymanBootInner',inner_faces,True)
    top=[(x,y,height(panel,x,y)-1.5) for x,y in OUTLINE]
    bottom=[(-180+(x+180)*.94,y*.92,44) for x,y in OUTLINE]
    #closed tub: the upper surface of the floor and inward-facing walls are visible from above
    faces=[bottom]
    for i in range(len(top)):
        j=(i+1)%len(top)
        faces.append([top[i],top[j],bottom[j],bottom[i]])
    tub=make_node('HighwaymanBootTub',(0,0,0));nodes['Body'].add_child(tub)
    surfaces(model,tub,'HighwaymanBootTubInner',faces)
    surfaces(model,tub,'HighwaymanBootTubOuter',[list(reversed(f)) for f in faces])
    #small inward gutter hides the seam without overlapping the moving outer skin
    gutter=[]
    for i in range(len(top)):
        j=(i+1)%len(top)
        a,b=top[i],top[j]
        gutter.append([a,(-180+(a[0]+180)*.96,a[1]*.96,a[2]),
                       (-180+(b[0]+180)*.96,b[1]*.96,b[2]),b])
    surfaces(model,tub,'HighwaymanBootGutter',gutter)
    def solid(upper,lower):
        return [upper,list(reversed(lower))]+[
            [upper[j],upper[i],lower[i],lower[j]] for i,j in ((0,1),(1,2),(2,3),(3,0))]
    ribs=[]
    for y in (-30,-15,0,15,30):
        xy=((-204,y-.8),(-156,y-.8),(-156,y+.8),(-204,y+.8))
        ribs+=solid([(x,y,45.3) for x,y in xy],[(x,y,44) for x,y in xy])
    surfaces(model,tub,'HighwaymanBootFloorRibs',ribs)
    ribs=[]
    for y in (-25,25):
        xy=((-207,y-1.5),(-154,y-1.5),(-154,y+1.5),(-207,y+1.5))
        ribs+=solid([(x,y,height(panel,x,y)-1.2) for x,y in xy],
                    [(x,y,height(panel,x,y)-3.5) for x,y in xy])
    surfaces(model,hinge,'HighwaymanBootInnerRibs',ribs,True)
    #solid folded edge joins the original painted skin to its new underside
    edges={}
    for t in panel.get_triangles():
        for a,b in zip(t,t[1:]+t[:1]):
            key=tuple(sorted((a,b)));edges.setdefault(key,[]).append((a,b))
    edges_faces=[]
    for uses in edges.values():
        if len(uses)!=1: continue
        a,b=(panel.vertices[i] for i in uses[0])
        edges_faces.append([(a.x,a.y,a.z),(b.x,b.y,b.z),(b.x,b.y,b.z-1.2),(a.x,a.y,a.z-1.2)])
    surfaces(model,hinge,'HighwaymanBootHem',edges_faces,True)
    #the optional live dirt coating must travel with the lid, not float across the opening
    dirt=next((b for b in model.get_global_iterator() if getattr(b,'name',None)==b'DrvDirtBody'),None)
    if dirt:
        moving,rest=bonnet.carve(dirt.data,list(dirt.data.get_triangles()),cutters)
        if moving:
            part=bonnet.detached_data(dirt.data,moving)
            for v in part.vertices:v.x-=HINGE[0];v.y-=HINGE[1];v.z-=HINGE[2]
            set_bound(part)
            hinge.add_child(new_shape(dirt,'DrvDirtBoot',part))
            dirt.data=bonnet.detached_data(dirt.data,rest)
    bind(source,nodes,owned)
    for v in panel.vertices:v.x-=HINGE[0];v.y-=HINGE[1];v.z-=HINGE[2]
    set_bound(panel)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--input',type=Path,default=MODEL)
    parser.add_argument('--output',type=Path,default=WORK/'highwayman_boot.nif')
    parser.add_argument('--clean-base',action='store_true')
    args=parser.parse_args();WORK.mkdir(parents=True,exist_ok=True)
    if args.clean_base:
        model=N.Data();model.read(io.BytesIO(subprocess.check_output(
            ['git','show',BASE_REVISION+':mod/meshes/drivables/highwayman/highwayman_onebody.nif'],cwd=ROOT)))
    else:model=load(args.input)
    before=model.roots[0].collision_object.get_hash()
    author(model)
    assert model.roots[0].collision_object.get_hash()==before
    stream=io.BytesIO();model.write(stream);stream.seek(0)
    reread=N.Data();reread.read(stream)
    assert reread.roots[0].collision_object.get_hash()==before
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=args.output.parent,prefix=args.output.name+'.',delete=False) as pending:
        pending.write(stream.getvalue());temporary=Path(pending.name)
    try:os.replace(temporary,args.output)
    finally:temporary.unlink(missing_ok=True)
    bonnet.NODE=NODE;bonnet.HINGE=HINGE;bonnet.OUTLINE=OUTLINE
    bonnet.preview(reread,WORK/'preview_geometry.json')
    print(json.dumps({'input':str(args.input),'output':str(args.output),
        'sha256':hashlib.sha256(stream.getvalue()).hexdigest(),'collision_preserved':True,'hinge':HINGE,'outline':OUTLINE}))


if __name__=='__main__':main()
