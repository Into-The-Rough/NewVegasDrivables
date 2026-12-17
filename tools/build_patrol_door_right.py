#!/usr/bin/env python3
"""Give the patrol car the right front door the wreck lost, mirrored from its left door and fitted to the right doorway."""

import argparse
import io
from pathlib import Path
import numpy as np
from scipy.spatial import cKDTree
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, new_shape, set_bound
from build_old_rusty_bonnet import cut_data, save
from build_highwayman_bonnet import copy_properties
from split_highwayman_door import make_node
from repair_car_doors import name
from build_patrol_door import MODEL, WORK

#the shell's mirror plane, from vertices that share a uv across the two sides
CENTRE=-3.3
PARTS=(('PatrolDoorPanel','PatrolDoorPanelFR'),('PatrolCarBadge','PatrolCarBadgeFR'),
    ('DrvDirtPatrolDoorPanel','DrvDirtPatrolDoorPanelFR'))
#the left door's skin ahead of its carve plane stays on the body, the right doorway has none
JAMB=((53.5,61.6),(44,76),(30,97))
#right doorway against the mirrored left: B pillar forward, rocker out, A pillar crushed back, roof rail lower
REAR=1.0
ROCKER=.8
PILLAR=4.4
PILLAR_DIRECTION=(-.77,-.64)
ROOF=((-29,-15,0),(.5,.5,0))
#below the right floor the door's lower edge sits in the rocker, as the left one sits in its sill
ROCKER_BOX=(41,-77.5)
HULK=MODEL.with_name('patrol_car_hulk.nif')
HULK_PARTS=(('PatrolDoorPanelFR','NV_NHP-Patrol-CarAltC:2'),('PatrolCarBadgeFR','NV_NHP-Patrol-CarAltC:4'),
    ('PatrolDoorJambFR','NV_NHP-Patrol-CarAltC:2'))


def smooth(t):
    t=np.clip(t,0,1);return t*t*(3-2*t)


def fit(p):
    x,y,z=p[...,0],p[...,1],p[...,2]
    pillar=PILLAR*smooth((z-90)/11.5)*smooth((x-17)/18)
    return np.stack([x+REAR*smooth((-18-x)/11)+PILLAR_DIRECTION[0]*pillar,y-ROCKER*smooth((37-z)/5),
        z-np.interp(x,*ROOF)*smooth((z-100)/24)+PILLAR_DIRECTION[1]*pillar],-1)


def place(p):
    p=np.array(p,float);p[...,1]=2*CENTRE-p[...,1];return fit(p)


def jacobian(p,step=.01):
    return np.stack([(place(p+d)-place(p-d))/(2*step) for d in np.eye(3)*step],-1)


def mirrored(model,source,label,triangles=None,flip_u=False,origin=(0,0,0)):
    root=model.roots[0]
    triangles=list(source.data.get_triangles()) if triangles is None else triangles
    data=cut_data(source.data,[(a,c,b) for a,b,c in triangles])
    matrix=source.get_transform(root)
    points=np.array([(v*matrix).as_tuple() for v in data.vertices])
    rotation=np.array(matrix.get_matrix_33().as_list())
    for i,(vertex,point) in enumerate(zip(data.vertices,points)):
        jac=jacobian(point);vertex.x,vertex.y,vertex.z=place(point).tolist()
        for vectors,cotangent in ((data.normals,True),(data.tangents,False),(data.bitangents,False)):
            if not vectors:continue
            v=np.array(vectors[i].as_tuple())@rotation
            v=np.linalg.solve(jac.T,v) if cotangent else jac@v
            vectors[i].x,vectors[i].y,vectors[i].z=(v/np.linalg.norm(v)).tolist()
    if flip_u:
        #flip the mirrored lettering back, bitangents carry dP/du here
        us=[t.u for t in data.uv_sets[0]];low,high=min(us),max(us)
        for t in data.uv_sets[0]:t.u=low+high-t.u
        for v in data.bitangents:v.x,v.y,v.z=-v.x,-v.y,-v.z
    set_bound(data)
    shape=new_shape(source,label,data);copy_properties(shape,source,model)
    shape.flags=source.flags
    for i,a in enumerate('xyz'):setattr(shape.translation,a,-origin[i])
    return shape


def inside(points,box):
    return np.all([(points[:,i]>box[i][0])&(points[:,i]<box[i][1]) for i in range(3)],axis=0)


def jamb(model,source,label):
    matrix=source.get_transform(model.roots[0])
    points=np.array([(v*matrix).as_tuple() for v in source.data.vertices]);keep=inside(points,JAMB)
    return mirrored(model,source,label,[t for t in source.data.get_triangles() if all(keep[i] for i in t)])


def triangles(model,names):
    root=model.roots[0];out=[]
    for s in root.tree():
        if isinstance(s,N.NiTriShape) and name(s) in names:
            m=s.get_transform(root);v=np.array([(p*m).as_tuple() for p in s.data.vertices])
            out.append(v[np.array(list(s.data.get_triangles()))])
    return np.concatenate(out)


def crossing(a,b):
    def hits(p,q,t):
        e1,e2,d=t[:,1]-t[:,0],t[:,2]-t[:,0],q-p;h=np.cross(d,e2);det=(e1*h).sum(1)
        ok=abs(det)>1e-9;f=np.where(ok,1/np.where(ok,det,1),0);s=p-t[:,0]
        u=f*(s*h).sum(1);c=np.cross(s,e1);v=f*(d*c).sum(1);w=f*(e2*c).sum(1)
        return ok&(u>1e-4)&(v>1e-4)&(u+v<1-1e-4)&(w>1e-4)&(w<1-1e-4)
    ca,cb=a.mean(1),b.mean(1);ra=np.linalg.norm(a-ca[:,None],axis=2).max(1)
    rb=np.linalg.norm(b-cb[:,None],axis=2).max(1);tree=cKDTree(cb);out=np.zeros(len(a),bool)
    for i in range(len(a)):
        near=np.array(tree.query_ball_point(ca[i],ra[i]+rb.max()),int)
        near=near[np.linalg.norm(cb[near]-ca[i],axis=1)<=ra[i]+rb[near]] if len(near) else near
        if not len(near):continue
        t=b[near];x=a[i]
        out[i]=any(hits(x[k][None],x[(k+1)%3][None],t).any() or hits(t[:,k],t[:,(k+1)%3],np.repeat(x[None],len(t),0)).any()
            for k in range(3))
    return out


def author(model):
    root=model.roots[0]
    existing=next((n for n in root.tree() if getattr(n,'name',b'')==b'DoorFR'),None)
    if existing:return existing
    body,left=find(model,'Body'),find(model,'DoorFL')
    assert {name(s) for s in left.children}=={a for a,_ in PARTS}
    hinge=place(np.array(left.translation.as_tuple()))
    door=make_node('DoorFR',hinge.tolist())
    for source,label in PARTS:
        door.add_child(mirrored(model,find(model,source),label,flip_u=source=='PatrolCarBadge',origin=hinge))
    body.add_child(door)
    body.add_child(jamb(model,find(model,'PatrolCarBody'),'PatrolDoorJambFR'))
    body.add_child(jamb(model,find(model,'DrvDirtPatrolCarBody'),'DrvDirtPatrolDoorJambFR'))
    fitted=triangles(model,{'PatrolDoorPanelFR','PatrolCarBadgeFR'})
    hits=crossing(fitted,triangles(model,{'PatrolCarBody','PatrolCarChassis'}))
    centres=fitted[hits].mean(1)
    assert np.all((centres[:,2]<ROCKER_BOX[0])&(centres[:,1]>ROCKER_BOX[1])),('door crosses the body',centres.round(1))
    print('door',sum(s.data.num_triangles for s in door.children),'hinge',hinge.round(3).tolist(),
        'rocker crossings',int(hits.sum()))
    return door


def find(model,label):
    return next(n for n in model.roots[0].tree() if getattr(n,'name',b'')==label.encode())


def world(model,shape):
    matrix=shape.get_transform(model.roots[0])
    return np.array([(v*matrix).as_tuple() for v in shape.data.vertices]),np.array(matrix.get_matrix_33().as_list())


def settle(model,hulk):
    #the wreck shell is the one-body shell tilted, matched through vertices with a unique uv
    def unique(shape):
        uv=np.round([(t.u,t.v) for t in shape.data.uv_sets[0]],5)
        keys,first,counts=np.unique(uv,axis=0,return_index=True,return_counts=True)
        return {tuple(k):i for k,i,c in zip(keys,first,counts) if c==1}
    a,b=world(model,find(model,'PatrolCarBody'))[0],world(hulk,find(hulk,'NV_NHP-Patrol-CarAltC:2'))[0]
    ua,ub=unique(find(model,'PatrolCarBody')),unique(find(hulk,'NV_NHP-Patrol-CarAltC:2'))
    pairs=np.array([(ua[k],ub[k]) for k in ua.keys()&ub.keys()]);a,b=a[pairs[:,0]],b[pairs[:,1]]
    ca,cb=a.mean(0),b.mean(0);u,_,vt=np.linalg.svd((a-ca).T@(b-cb))
    rotation=vt.T@np.diag([1,1,np.sign(np.linalg.det(vt.T@u.T))])@u.T;offset=cb-rotation@ca
    error=np.linalg.norm(a@rotation.T+offset-b,axis=1).max()
    assert len(pairs)>500 and error<.05,('wreck shell does not match',len(pairs),error)
    return rotation,offset


def author_hulk(hulk,model):
    root=hulk.roots[0]
    if any(name(s)==HULK_PARTS[0][0] for s in root.children if s):return
    rotation,offset=settle(model,hulk)
    for label,shell in HULK_PARTS:
        source=find(model,label);points,turn=world(model,source);turn=turn@rotation.T
        data=cut_data(source.data,list(source.data.get_triangles()))
        for i,(vertex,point) in enumerate(zip(data.vertices,points)):
            vertex.x,vertex.y,vertex.z=(rotation@point+offset).tolist()
            for vectors in (data.normals,data.tangents,data.bitangents):
                if vectors:vectors[i].x,vectors[i].y,vectors[i].z=(np.array(vectors[i].as_tuple())@turn).tolist()
        set_bound(data);shape=new_shape(find(hulk,shell),label,data);copy_properties(shape,find(hulk,shell),hulk)
        root.add_child(shape)
    door=triangles(hulk,{'PatrolDoorPanelFR','PatrolCarBadgeFR'})
    hits=crossing(door,triangles(hulk,{'NV_NHP-Patrol-CarAltC:1','NV_NHP-Patrol-CarAltC:2'}));centres=(door[hits].mean(1)-offset)@rotation
    assert np.all((centres[:,2]<ROCKER_BOX[0])&(centres[:,1]>ROCKER_BOX[1])),('wreck door crosses the shell',centres.round(1))
    print('wreck door rocker crossings',int(hits.sum()))


def build():
    from build_dynamic_wrecks import rebuild

    parser=argparse.ArgumentParser();parser.add_argument('--install',action='store_true')
    parser.add_argument('--output',type=Path,default=WORK);args=parser.parse_args()
    model,hulk=load(MODEL),load(HULK)
    def hashes(data):
        root=data.roots[0];collision=root.collision_object.get_hash() if root.collision_object else None
        return collision,{name(s):s.get_hash() for s in root.tree() if isinstance(s,N.NiTriShape)}
    keep={path:hashes(data) for path,data in ((MODEL,model),(HULK,hulk))}
    author(model);author_hulk(hulk,model)
    for path,data in ((MODEL,model),(HULK,hulk)):
        collision,shapes=hashes(data)
        assert collision==keep[path][0] and all(shapes[n]==h for n,h in keep[path][1].items()),path
    replay=load(MODEL);author(replay);again=load(HULK);author_hulk(again,replay)
    for built,rebuilt in ((model,replay),(hulk,again)):
        stream,check=io.BytesIO(),io.BytesIO();built.write(stream);rebuilt.write(check)
        assert check.getvalue()==stream.getvalue(),'right door rebuild not deterministic'
    for path,data in ((MODEL,model),(HULK,hulk)):
        path=path if args.install else args.output/path.name;save(data,path);print(path)
    rebuild("patrol_car", False, folder=MODEL.parent if args.install else args.output)


if __name__=='__main__':build()
