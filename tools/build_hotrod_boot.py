"""Detach the Hotrod's existing deck lid and handle without recutting its silhouette."""

import argparse
import io
import json
import subprocess
from pathlib import Path
import numpy as np

from build_vehicle_onebody import load, new_shape, set_bound
from build_vehicle_door_props import rigid_owner
from build_old_rusty_bonnet import components, save
from build_old_rusty_boot import boundary, surfaces
from build_highwayman_bonnet import detached_data, copy_properties
from build_fleet_bonnets import preview
from repair_car_doors import bind
from split_highwayman_door import make_node
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT=Path(__file__).resolve().parents[1]
MODEL=ROOT/'mod/meshes/drivables/hotrod/hotrod_onebody.nif'
WORK=ROOT/'assets/work/hotrod-boot'
BASE_REVISION='116351e'
NODE=b'HotrodBoot'
HINGE=(-63.0,0.0,86.15)


def selected(shape):
    result=[];counts=[]
    for group in components(shape.data):
        points=np.array([shape.data.vertices[v].as_list() for v in {v for t in group for v in t}])
        lo,hi=points.min(axis=0),points.max(axis=0)
        if shape.name==b'HotrodPrimary':
            hit=len(group)==46 and -107<lo[0]<-106 and -64<hi[0]<-63 and lo[2]>64 and hi[2]>86
        else:
            hit=lo[0]>-108 and hi[0]<-99 and max(abs(lo[1]),abs(hi[1]))<2.1 and lo[2]>67
        if hit:result+=group;counts.append(len(group))
    assert sorted(counts)==([46] if shape.name==b'HotrodPrimary' else [18,50,70]),(shape.name,counts)
    return result


def author(model):
    root=model.roots[0];nodes={n.name.decode():n for n in root.tree() if isinstance(n,N.NiNode)}
    assert NODE.decode() not in nodes, 'boot already authored'
    hinge=make_node(NODE.decode(),HINGE);nodes['Body'].add_child(hinge)
    primary=next(n for n in root.tree() if getattr(n,'name',b'')==b'HotrodPrimary')
    panel=None
    for name,part_name in ((b'HotrodPrimary','HotrodBootOuter'),(b'HotrodSecondary','HotrodBootHandle')):
        source=next(n for n in root.tree() if getattr(n,'name',b'')==name)
        assert source.get_transform().is_identity() and source.skin_instance.data.skin_transform.get_transform().is_identity()
        chosen=selected(source);owners=rigid_owner(source)
        assert all(source.skin_instance.bones[owners[v]].name==b'Body' for t in chosen for v in t)
        data=detached_data(source.data,chosen)
        part=new_shape(source,part_name,data);copy_properties(part,source,model);hinge.add_child(part)
        if source is primary:panel=data
        chosen=set(chosen);owned={bone.name.decode():[] for bone in source.skin_instance.bones}
        for t in source.data.get_triangles():
            if t in chosen:continue
            keys={source.skin_instance.bones[owners[v]].name.decode() for v in t}
            assert len(keys)==1
            owned[keys.pop()].append(t)
        bind(source,nodes,owned)
    #the original lid already has a folded hem; its sole open boundary is the inner edge
    keys,points,_=boundary(panel)
    positive=sorted([points[k] for k in keys if k[1]>0],key=lambda p:p[0])
    negative=sorted([points[k] for k in keys if k[1]<0],key=lambda p:p[0])
    assert len(positive)==len(negative)==8
    assert np.allclose(np.array(positive)*[1,-1,1],negative,atol=.0001)
    inner=[[positive[i],positive[i+1],negative[i+1],negative[i]] for i in range(7)]
    surfaces(model,primary,hinge,'HotrodBootInner',inner,True,HINGE)
    top=[points[k] for k in keys]
    if sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(top,top[1:]+top[:1]))<0:top.reverse()
    top=[np.array((-84+(p[0]+84)*1.02,p[1]*1.02,p[2]-.6)) for p in top]
    #the existing cabin pan extends under this compartment at z=46
    bottom=[np.array((-84+(p[0]+84)*.94,p[1]*.94,47.5)) for p in top]
    center=np.mean(bottom,axis=0);faces=[];gutter=[]
    for i in range(len(top)):
        j=(i+1)%len(top);a,b=top[i],top[j]
        faces.extend(([center,bottom[i],bottom[j]],[a,b,bottom[j],bottom[i]]))
        gutter.append([a,(-84+(a[0]+84)*.96,a[1]*.96,a[2]),
                       (-84+(b[0]+84)*.96,b[1]*.96,b[2]),b])
    tub=make_node('HotrodBootTub',(0,0,0));nodes['Body'].add_child(tub)
    surfaces(model,primary,tub,'HotrodBootTubInner',faces)
    surfaces(model,primary,tub,'HotrodBootTubOuter',[list(reversed(face)) for face in faces])
    surfaces(model,primary,tub,'HotrodBootGutter',gutter)
    ribs=[]
    for y in (-24,-12,0,12,24):
        upper=[np.array(p) for p in ((-99,y-.6,48.5),(-69,y-.6,48.5),(-69,y+.6,48.5),(-99,y+.6,48.5))]
        ribs.append(upper)
        for a,b in zip(upper,upper[1:]+upper[:1]):ribs.append([b,a,a-(0,0,1),b-(0,0,1)])
    surfaces(model,primary,tub,'HotrodBootFloorRibs',ribs)
    for part in hinge.children:
        if part.name==b'HotrodBootInner':continue
        for v in part.data.vertices:v.x-=HINGE[0];v.y-=HINGE[1];v.z-=HINGE[2]
        set_bound(part.data)
    print('hotrod boot: 46 original lid/hem triangles, 138 handle triangles; closed underside and lined tub')


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true');args=parser.parse_args()
    before=MODEL.read_bytes()
    original=subprocess.check_output(['git','show',BASE_REVISION+':'+str(MODEL.relative_to(ROOT))],cwd=ROOT)
    model=N.Data();model.read(io.BytesIO(original))
    if args.install:assert before==original, 'intact model changed; inspect before overwriting'
    collision=model.roots[0].collision_object.get_hash();author(model)
    output=MODEL if args.install else WORK/'hotrod_boot.nif'
    assert MODEL.read_bytes()==before, 'concurrent asset change'
    save(model,output);reread=load(output)
    assert reread.roots[0].collision_object.get_hash()==collision
    preview(reread,'hotrod',WORK)
    document=json.loads((WORK/'preview_geometry.json').read_text());document['hinge']=HINGE
    for record in document['meshes']:
        record['moving']=record['name'] in ('HotrodBootOuter','HotrodBootHandle','HotrodBootInner')
    write_atomic(WORK/'preview_geometry.json',json.dumps(document).encode())


if __name__=='__main__':main()
