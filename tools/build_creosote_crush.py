"""Pose the paired creosote branch sheets with three hinges and bake the blend frames."""
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))

import numpy as np
from build_vehicle_onebody import load, NifFormat as N
from build_old_rusty_bonnet import components
from bsa_archive import BSAReader
from make_esp import write_atomic

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/creosote_crush_trial'
SPEC=json.loads(Path(__file__).with_name('creosote_crush_pose.json').read_text())


def unit(v):
    return v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True),1e-12)


def rotate(points,axis,angle):
    c,s=math.cos(angle),math.sin(angle)
    return points*c+np.cross(axis,points)*s+np.outer(points@axis,axis)*(1-c)


def frames(vertices,uv,groups,direction,amount):
    result=vertices.copy()
    push=np.array([math.cos(direction),math.sin(direction),0])
    for pair in range(0,len(groups),2):
        members=[]
        for group in groups[pair:pair+2]:
            ids=sorted({i for t in group for i in t})
            assert len(ids)==16
            grid=np.array([[next(i for i in ids if abs(uv[i,0]-u)<.01 and abs(uv[i,1]-v)<.01)
                            for u in (0,1/3,2/3,1)] for v in (1,2/3,1/3,0)])
            members.append(grid)
        #the front and back sheets share hinge axes and angles, keeping the material's two faces together
        primary=members[0]
        width=vertices[primary[0,-1]]-vertices[primary[0,0]];width[2]=0;axis=unit(width)
        bend=np.cross(axis,[0,0,1]);sign=1 if np.dot(bend,push)>=0 else -1
        for grid in members:
            floor=vertices[grid[0]].copy()
            above=floor[:,2]>0
            floor[above,2]=(1-amount)*floor[above,2]+amount*(SPEC['base_height_scale']*floor[above,2]+(pair//2%4)*SPEC['layer_height'])
            result[grid[0]]=floor
            for row in range(1,4):
                edge=vertices[grid[row]]-vertices[grid[row-1]]
                average=edge.mean(0)
                initial=math.atan2(sign*np.dot(average,bend),average[2])
                target=math.pi/2-math.radians(SPEC['row_angles_degrees'][row-1])
                angle=sign*amount*(target-initial)
                result[grid[row]]=result[grid[row-1]]+rotate(edge,axis,angle)
                #small card wrinkles must stay above the soil instead of disappearing through it
                raised=vertices[grid[row],2]>0
                result[grid[row][raised],2]=np.maximum(result[grid[row][raised],2],SPEC['minimum_leaf_height']*amount)
    roots=vertices[:,2]<=0
    result[roots]=vertices[roots]
    return result


def shading(vertices,uv,triangles,rest_normals):
    normal=np.zeros_like(vertices);tangent=np.zeros_like(vertices)
    for tri in triangles:
        a,b,c=vertices[tri];ab,ac=b-a,c-a;face=np.cross(ab,ac)
        if np.linalg.norm(face)<1e-8:continue
        q=uv[tri];du,dv=q[1]-q[0],q[2]-q[0];det=du[0]*dv[1]-du[1]*dv[0]
        t=(ab*dv[1]-ac*du[1])/det if abs(det)>1e-9 else ab
        for i in tri:normal[i]+=face;tangent[i]+=t*np.linalg.norm(face)
    missing=np.linalg.norm(normal,axis=1)<1e-9
    normal[missing]=rest_normals[missing]
    normal=unit(normal);tangent=unit(tangent-normal*np.sum(normal*tangent,axis=1)[:,None])
    return normal,tangent


def main():
    WORK.mkdir(parents=True,exist_ok=True)
    reports=[];preview=[]
    for suffix in ('sm','lg'):
        path=ROOT/f'mod/meshes/clutter/creosotebush/creosotebush{suffix}.nif'
        model=load(path);shape=next(s for s in model.roots[0].tree() if isinstance(s,N.NiTriStrips));d=shape.data
        vertices=np.array([v.as_list() for v in d.vertices]);uv=np.array([p.as_list() for p in d.uv_sets[0]])
        normals=np.array([v.as_list() for v in d.normals]);tangents=np.array([v.as_list() for v in d.tangents]);binormals=np.array([v.as_list() for v in d.bitangents])
        triangles=np.array(list(d.get_triangles()));groups=components(d)
        assert len(groups)==56 and len(vertices)==896 and len(d.points)==1
        poses=[];minimum_area=1.;maximum_height=0
        rest_cross=np.cross(vertices[triangles[:,1]]-vertices[triangles[:,0]],vertices[triangles[:,2]]-vertices[triangles[:,0]])
        rest_area=np.linalg.norm(rest_cross,axis=1);good=rest_area>1e-5
        for direction in range(SPEC['directions']):
            for step in range(1,SPEC['steps']+1):
                amount=step/SPEC['steps'];p=frames(vertices,uv,groups,direction*math.tau/SPEC['directions'],amount)
                n,t=shading(p,uv,triangles,normals);pose=np.concatenate((p,n,t),axis=1).astype('<f4')
                assert np.isfinite(pose).all() and np.array_equal(p[vertices[:,2]<=0],vertices[vertices[:,2]<=0])
                area=np.linalg.norm(np.cross(p[triangles[:,1]]-p[triangles[:,0]],p[triangles[:,2]]-p[triangles[:,0]]),axis=1)
                minimum_area=min(minimum_area,float(np.min(area[good]/rest_area[good])))
                assert np.min(area[good]/rest_area[good])>.08, 'a branch sheet collapsed'
                if step==SPEC['steps']:maximum_height=max(maximum_height,float(p[:,2].max()))
                poses.append(pose)
                if direction==0:preview.append(dict(variant=suffix,amount=amount,vertices=p.tolist(),normals=n.tolist(),triangles=triangles.tolist(),uv=uv.tolist()))
        assert maximum_height<27,'flattened bush reaches the cabin floor'
        #the nif field labelled bitangents contains the source u-direction tangent for these meshes
        rest=np.concatenate((vertices,normals,binormals),axis=1).astype('<f4')
        indices=np.array(list(d.points[0]),dtype='<u2')
        #store the exact source arrays too, so a conflicting replacement cannot receive these poses
        #the native loader reads the three vector arrays in nif order without rearranging them
        source=vertices.astype('<f4').tobytes()+np.concatenate((normals,tangents,binormals)).astype('<f4').tobytes()+uv.astype('<f4').tobytes()+indices.tobytes()
        radius=max(np.linalg.norm(np.array(d.center.as_list())-p[:,:3],axis=1).max() for p in [rest]+poses)+2
        blob=struct.pack('<4s5If',b'CRSH',2,len(vertices),len(indices),len(source),len(poses),radius)+source+rest.tobytes()+b''.join(p.tobytes() for p in poses)
        write_atomic(ROOT/f'mod/meshes/drivables/effects/creosote_{suffix}.crush',blob)
        preview.append(dict(variant=suffix,amount=0,vertices=vertices.tolist(),normals=normals.tolist(),triangles=triangles.tolist(),uv=uv.tolist()))
        reports.append(dict(variant=suffix,source_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),pose_sha256=hashlib.sha256(blob).hexdigest(),vertices=len(vertices),cards=len(groups),maximum_crushed_height=maximum_height,minimum_area_ratio=minimum_area,bound_radius=radius))
    for name in ('Fallout - Textures.bsa','Fallout - Textures2.bsa'):
        archive=BSAReader(str(Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')/name))
        texture=archive.extract('textures/clutter/creosotebush/creosotebush2.dds')
        if texture:
            (WORK/'creosote.dds').write_bytes(texture);break
    assert (WORK/'creosote.dds').is_file()
    (WORK/'preview.json').write_text(json.dumps(preview))
    (WORK/'poses.json').write_text(json.dumps(reports,indent=2)+'\n')
    root=load(ROOT/'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif').roots[0]
    car=[]
    for shape in root.tree():
        if not isinstance(shape,N.NiGeometry) or shape.flags&1:continue
        matrix=np.array(shape.get_transform(root).as_list())
        points=np.array([p.as_list() for p in shape.data.vertices])@matrix[:3,:3]+matrix[3,:3]
        car.append(dict(name=shape.name.decode(),vertices=points.tolist(),triangles=list(shape.data.get_triangles())))
    (WORK/'old_rusty.json').write_text(json.dumps(car))
    print(json.dumps(reports,indent=2))


if __name__=='__main__':main()
