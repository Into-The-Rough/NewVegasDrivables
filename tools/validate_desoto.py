"""Check exported DeSoto geometry, wheel orientation, cabin and runtime contracts."""
import hashlib
import json
import math
import os
from pathlib import Path
import sys
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import numpy as np
from build_vehicle_onebody import load, NifFormat as N, CORE_NODES
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/desoto'
MESH=ROOT/'mod/meshes/drivables/desoto'

def points(shape,root):
    return np.array([(v*shape.get_transform(root)).as_list() for v in shape.data.vertices])

def ray_hits(triangles,origin,direction):
    a=triangles[:,0];e1=triangles[:,1]-a;e2=triangles[:,2]-a
    p=np.cross(direction,e2);det=np.einsum('ij,ij->i',e1,p)
    usable=np.abs(det)>1e-9
    inv=np.zeros_like(det);inv[usable]=1/det[usable]
    delta=origin-a;u=np.einsum('ij,ij->i',delta,p)*inv
    q=np.cross(delta,e1);v=q@direction*inv;t=np.einsum('ij,ij->i',e2,q)*inv
    return t[usable&(u>=-1e-7)&(v>=-1e-7)&(u+v<=1+1e-7)&(t>0)]

def wheel_coverage(shape,root,centre,radius):
    vertices=points(shape,root)-np.array(centre)
    triangles=vertices[np.array(list(shape.data.get_triangles()))]
    halfwidth=np.max(np.abs(vertices[:,1]));checks=0
    for angle in np.deg2rad(np.arange(0,360,2)+.37):
        radial=np.array((math.cos(angle),0,math.sin(angle)))
        for y in (-halfwidth*.3,0,halfwidth*.3):
            hits=ray_hits(triangles,np.array((0,y,0)),radial)
            assert np.any(hits>radius*.96),(shape.name,'missing tread',math.degrees(angle),y)
            checks+=1
        #the outside sidewall must also remain complete when the wheel rotates
        side=1 if centre[1]>0 else -1
        for fraction in (.5,.75,.92):
            origin=radial*radius*fraction;origin[1]=side*(halfwidth+10)
            hits=ray_hits(triangles,origin,np.array((0,-side,0)))
            assert np.any(hits<halfwidth+10),(shape.name,'missing sidewall',math.degrees(angle),fraction)
            checks+=1
    return checks

def cowl_coverage(body,root):
    triangles=points(body,root)[np.array(list(body.data.get_triangles()))]
    checks=0
    #source windscreen bottom in vehicle coordinates; probe the fixed strip ahead of it
    edge_y=[0,29.789,38.749,59.257,65.297]
    edge_x=[84.438,84.335,83.429,76.203,66.108]
    for y in (-60,-55,-45,-30,-15,0,15,30,45,55,60):
        start=max(77.7,np.interp(abs(y),edge_y,edge_x)+.2)
        for x in np.linspace(start,84.8,4):
            hits=ray_hits(triangles,np.array((x,y,90)),np.array((0,0,-1)))
            assert np.any(hits<16),(body.name,'missing fixed cowl',x,y)
            checks+=1
    return checks

def windscreen_shelf_coverage(shapes,root):
    #opaque fixed surfaces must close the area behind the glass rim, not just ahead of it
    triangles=[]
    for shape in shapes:
        if shape.name not in (b'DeSotoBody',b'DeSotoCowlShelf',b'DeSotoDashboard'):continue
        q=points(shape,root)[np.array(list(shape.data.get_triangles()))]
        n=np.cross(q[:,1]-q[:,0],q[:,2]-q[:,0])
        triangles.extend(q[n[:,2]>0])
    triangles=np.array(triangles);checks=0
    for y in np.linspace(-60,60,25):
        edge=np.interp(abs(y),[0,29.789,38.749,59.257,65.297],[84.438,84.335,83.429,76.203,66.108])
        for x in np.linspace(69.5,edge-.15,8):
            hits=ray_hits(triangles,np.array((x,y,90)),np.array((0,0,-1)))
            assert np.any(hits<15),('open shelf behind windscreen',x,y)
            checks+=1
    return checks

def rear_shelf_coverage(shapes,root):
    triangles=[]
    for shape in shapes:
        if shape.name not in (b'DeSotoBody',b'DeSotoRearShelf',b'DeSotoSeatBackRear'):continue
        q=points(shape,root)[np.array(list(shape.data.get_triangles()))]
        n=np.cross(q[:,1]-q[:,0],q[:,2]-q[:,0])
        triangles.extend(q[n[:,2]>0])
    triangles=np.array(triangles);checks=0
    for y in np.linspace(-68,68,35):
        edge=np.interp(abs(y),[0,9.922,36.335,54.715,65.186,70.444],
                             [-145.033,-144.778,-143.591,-139.633,-130.009,-115.957])
        for x in np.linspace(edge+.15,-97,12):
            hits=ray_hits(triangles,np.array((x,y,90)),np.array((0,0,-1)))
            assert np.any(hits<16),('open shelf below rear window',x,y)
            checks+=1
    return checks

def main():
    report=json.loads((WORK/'build_report.json').read_text())
    archive=ROOT/'assets/source/desoto/source.zip'
    assert hashlib.sha256(archive.read_bytes()).hexdigest()=='660b749491c8e3e0cef92c5501fc0630a3b01fd8de79ccc2cf75ec52bd7f366b'
    results={}
    for filename in ('desoto.nif','desoto_onebody.nif','desoto_hulk.nif','skeleton.nif','desoto_physproxy.nif','desoto_parkedproxy.nif'):
        model=load(MESH/filename);root=model.roots[0];blocks=list(model.get_global_iterator())
        shapes=[b for b in blocks if isinstance(b,N.NiTriShape)]
        triangles=0
        for shape in shapes:
            data=shape.data;v=np.array([p.as_list() for p in data.vertices]);t=np.array(list(data.get_triangles()))
            assert np.isfinite(v).all(),shape.name
            assert len(t) and t.min()>=0 and t.max()<len(v),shape.name
            areas=np.linalg.norm(np.cross(v[t[:,1]]-v[t[:,0]],v[t[:,2]]-v[t[:,0]]),axis=1)
            assert (areas>1e-6).all(),(filename,shape.name,'degenerate triangles',int((areas<=1e-6).sum()))
            assert np.linalg.norm(v-np.array(data.center.as_list()),axis=1).max()<=data.radius+.01,(shape.name,'bound')
            triangles+=len(t)
        for b in blocks:
            if isinstance(b,N.BSShaderTextureSet):
                for texture in b.textures:
                    if texture:
                        path=texture.decode().replace('\\','/')
                        assert path.startswith('textures/'),path
                        assert (ROOT/'mod'/path).is_file(),path
        results[filename]=dict(triangles=triangles,sha256=hashlib.sha256((MESH/filename).read_bytes()).hexdigest())
        if filename=='desoto_onebody.nif':
            names=[b.name.decode() for b in blocks if isinstance(b,N.NiNode)]
            for name in CORE_NODES|{'HeadlightL','HeadlightR','BrakeLights','ReverseLights','EngineSmoke'}:
                assert names.count(name)==1,(name,names.count(name))
            bodies=[b for b in blocks if isinstance(b,N.bhkRigidBody)]
            assert len(bodies)==1 and bodies[0].mass==1800
            assert bodies[0].motion_system==3 and bodies[0].quality_type==5
            wheel_report={}
            for name,centre in report['wheel_centres'].items():
                node=next(b for b in blocks if getattr(b,'name',None)==name.encode())
                assert node.translation.z<.001 if name.startswith('WheelF') else abs(node.translation.z-centre[2])<.01
                shape=next(b for b in node.tree() if isinstance(b,N.NiTriShape))
                verts=points(shape,root);delta=verts-np.array(centre)
                radius=np.hypot(delta[:,0],delta[:,2]);tread=radius>report['wheel_radius']*.8
                assert np.max(np.abs(radius[tread]-report['wheel_radius']))<.01,name
                matrix=np.array(shape.get_transform(root).as_list()).T
                normals=np.array([n.as_list() for n in shape.data.normals])@np.linalg.inv(matrix[:3,:3])
                normals/=np.linalg.norm(normals,axis=1)[:,None]
                radial=np.column_stack((delta[:,0],np.zeros(len(delta)),delta[:,2]))
                radial/=np.maximum(np.linalg.norm(radial,axis=1)[:,None],1e-12)
                radial_surface=tread & (np.abs(normals[:,1])<.65)
                dots=np.sum(normals[radial_surface]*radial[radial_surface],axis=1)
                assert len(dots)>=8 and dots.min()>.35,(name,dots.min(),len(dots))
                coverage=wheel_coverage(shape,root,centre,report['wheel_radius'])
                wheel_report[name]=dict(minimum_outward_dot=float(dots.min()),radius=float(radius.max()),surface_probes=coverage)
            for name in ('DeSotoSeatFront','DeSotoSeatRear'):
                seat=next(b for b in shapes if b.name==name.encode());v=points(seat,root)
                assert abs(v[:,2].max()-44)<.01 and v[:,1].max()>50 and v[:,1].min()<-50
            panes=[b for b in shapes if b.name.startswith(b'DeSotoGlass_')]
            assert len(panes)==6
            for glass in panes:
                assert any(isinstance(p,N.NiAlphaProperty) and p.flags&1 for p in glass.properties)
            body=next(b for b in shapes if b.name==b'DeSotoBody');v=points(body,root)
            mids=np.array([v[list(t)].mean(0) for t in body.data.get_triangles()])
            assert not np.any((np.abs(mids[:,0])<30)&(np.abs(mids[:,1])<50)&(mids[:,2]>74)&(mids[:,2]<85)),'cabin filler remains'
            results['fixed_cowl_probes']=cowl_coverage(body,root)
            results['windscreen_shelf_probes']=windscreen_shelf_coverage(shapes,root)
            results['rear_shelf_probes']=rear_shelf_coverage(shapes,root)
            results['wheels']=wheel_report
    results['passed']=True
    (WORK/'validation_report.json').write_text(json.dumps(results,indent=2)+'\n')
    print(json.dumps(results,indent=2))
if __name__=='__main__':main()
