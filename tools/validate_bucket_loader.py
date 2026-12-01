#!/usr/bin/env python3
"""Validate loader articulation, open collision, operator space and audio contracts."""
import hashlib
import configparser
import json
import math
import os
import sys
import wave
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load,world_map,transform_point

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/bucket_loader'
MESH=ROOT/'mod/meshes/drivables/bucket_loader'


def require(condition,message):
    if not condition:raise AssertionError(message)


def inside(shape,p):
    return all(n.x*p[0]/7+n.y*p[1]/7+n.z*p[2]/7+n.w<=.002 for n in shape.normals)


def elevation(a):
    c,s=math.cos(a),math.sin(a)
    return np.array([[c,0,-s],[0,1,0],[s,0,c]])


def main():
    r=json.loads((WORK/'build_report.json').read_text())
    data=load(MESH/'bucket_loader_onebody.nif');root=data.roots[0]
    allblocks=list(root.tree());nodes={b.name.decode():b for b in allblocks if isinstance(b,N.NiNode)}
    shapes={b.name.decode():b for b in allblocks if isinstance(b,N.NiTriShape)}
    parents={id(c):p for p in allblocks for c in getattr(p,'children',[]) if c}
    required={'Bip01','Base','RotControl','Body','BucketLoaderRigv1','LoaderCabinYaw','LoaderBoomPitch','LoaderBucketCurl','DriverSeat','DriverView'}
    require(required<=nodes.keys(),'missing core loader rig node')
    for name,parent in [('LoaderCabinYaw','RotControl'),('LoaderBoomPitch','LoaderCabinYaw'),('LoaderBucketCurl','LoaderBoomPitch'),('DriverSeat','LoaderCabinYaw'),('DriverView','LoaderCabinYaw')]:
        require(parents[id(nodes[name])] is nodes[parent],f'{name} parent differs from runtime contract')
    for name in ['LoaderCabinYaw','LoaderBoomPitch','LoaderBucketCurl']:
        n=nodes[name];co=n.collision_object
        require(n.rotation.is_identity(),name+' rest rotation')
        require(int(n.flags)&0x10,name+' missing native selective rigid update flag')
        require(co is not None and co.target is n,name+' native collision target')
        require(int(co.flags)==0x21,name+' must use active velocity-driven collision')
        require(co.body.motion_system==4,name+' native motion must be keyframed4')
        require(co.body.quality_type==6,name+' continuous keyframe collision quality')
        require(co.body.havok_col_filter.layer==35,name+' vehicle collision layer')
        require(int(co.body.havok_col_filter.flags_and_part_number)&0x40,name+' duplicate travel collision must start disabled')
    bodies=[b for b in allblocks if isinstance(b,N.bhkRigidBody)]
    require(len(bodies)==4,'exactly one chassis and three articulated bodies')
    require(root.collision_object.body.motion_system==3,'chassis must be dynamic3')
    require(abs(root.collision_object.body.mass-26000)<.1,'chassis mass')
    config=configparser.ConfigParser(interpolation=None)
    config.read(ROOT/'config/NewVegasDrivables.ini')
    travel=max(config.getfloat('Vehicle50','springTravelF'),config.getfloat('Vehicle50','springTravelR'))
    clearance=1e9
    for filename in ['bucket_loader_onebody.nif','bucket_loader.nif','skeleton.nif',
                     'bucket_loader_hull_travel.nif','bucket_loader_hull_work.nif']:
        chassis=load(MESH/filename).roots[0].collision_object.body.shape
        floor=min(min(v.z for v in child.vertices)*7-child.radius*7 for child in chassis.sub_shapes)
        require(floor>=travel+5,filename+' track hull grounds before suspension compression is exhausted')
        clearance=min(clearance,floor)
    travel_shape=load(MESH/'bucket_loader_hull_travel.nif').roots[0].collision_object.body.shape
    work_shape=load(MESH/'bucket_loader_hull_work.nif').roots[0].collision_object.body.shape
    require(work_shape.num_sub_shapes==3,'work chassis must leave room for moving parts')
    expected=[]
    for s in work_shape.sub_shapes:
        expected.append(np.array([[v.x,v.y,v.z] for v in s.vertices])*7)
    for name in ['LoaderCabinYaw','LoaderBoomPitch','LoaderBucketCurl']:
        for s in nodes[name].collision_object.body.shape.sub_shapes:
            expected.append(np.array([[v.x,v.y,v.z] for v in s.vertices])*7+np.array(r['pivots'][name]))
    for filename in ['bucket_loader_onebody.nif','bucket_loader.nif','skeleton.nif','bucket_loader_hull_travel.nif']:
        body=load(MESH/filename).roots[0].collision_object.body
        require(body.shape.num_sub_shapes==len(expected),'travel chassis must include tracks, cab, boom and bucket')
        for child,points in zip(body.shape.sub_shapes,expected):
            actual=np.array([[v.x,v.y,v.z] for v in child.vertices])*7
            require(actual.shape==points.shape and np.allclose(actual,points,atol=.001),'travel collision does not match articulated rest pose')
        require(np.allclose(body.center.as_list()[:3],np.array([86,0,51.5])/7,atol=.001),'travel hull changed chassis centre of mass')
    for co in [n.collision_object for n in [root,nodes['LoaderCabinYaw'],nodes['LoaderBoomPitch'],nodes['LoaderBucketCurl']]]:
        require(isinstance(co.body.shape,N.bhkListShape),'compound collision list required')
        for shape in co.body.shape.sub_shapes:
            require(isinstance(shape,N.bhkConvexVerticesShape),'native convex child required')
            verts=np.array([[v.x,v.y,v.z] for v in shape.vertices])
            for p in shape.normals:
                distances=verts@np.array([p.x,p.y,p.z])+p.w
                require(max(distances)<.003 and min(abs(distances))<.003,'convex plane does not support its vertices')
    bucket=nodes['LoaderBucketCurl'].collision_object.body.shape
    require(bucket.num_sub_shapes==4,'bucket floor, back and two sides only')
    bp=np.array(r['pivots']['LoaderBucketCurl'])
    for point in [(820,0,100),(850,0,90),(880,0,75),(920,0,85),(850,0,250)]:
        require(not any(inside(s,np.array(point)-bp) for s in bucket.sub_shapes),'bucket cavity or opening filled')
        require(not any(inside(s,np.array(point)) for s in travel_shape.sub_shapes),'travel bucket cavity or opening filled')
    for point in [(820,0,37),(720,0,55),(800,62,90),(800,-62,90)]:
        require(any(inside(s,np.array(point)) for s in travel_shape.sub_shapes),'travel bucket panel has no collision')
    cabin=nodes['LoaderCabinYaw'].collision_object.body.shape
    cp=np.array(r['pivots']['LoaderCabinYaw'])
    for point in [r['driver_view'],(144,-88,263),(86,-88,190),(86,-145,275)]:
        require(not any(inside(s,np.array(point)-cp) for s in cabin.sub_shapes),'operator space/window aperture blocked')
    for side in 'LR':
        for i in range(56):require(f'Trk{side}{i:02d}' in nodes,'missing track link')
        for i in range(1,8):
            name=f'TrkWhl{side}{i:02d}'
            require(name in nodes and any(isinstance(c,N.NiGeometry) for c in nodes[name].children),'wheel lacks movable geometry')
        bottom=[]
        for i in range(56):
            a=nodes[f'Trk{side}{i:02d}'];b=nodes[f'Trk{side}{(i+1)%56:02d}']
            if a.translation.z<10 and b.translation.z<10:bottom.append(b.translation.x-a.translation.x)
        require(bottom and all(d<0 for d in bottom),'track bottom must move aft in forward drive')
    for name in r['glass']:
        glass=shapes[name]
        require(parents[id(glass)] is nodes['LoaderCabinYaw'],'glass must rotate with cabin')
        alpha=next((p for p in glass.properties if isinstance(p,N.NiAlphaProperty)),None)
        material=next(p for p in glass.properties if isinstance(p,N.NiMaterialProperty))
        require(alpha is not None and int(alpha.flags)&1 and 0<material.alpha<.5,'glass must blend transparently')
    w=world_map(root)
    for name,expected in [('DriverSeat',r['driver_seat']),('DriverView',r['driver_view'])]:
        require(np.allclose(w[id(nodes[name])][1],expected,atol=.01),'driver marker drift')
    for cable in r['cables']:
        a=np.array(w[id(nodes[cable['start']])][1]);b=np.array(w[id(nodes[cable['end']])][1])
        n=nodes[cable['name']];rot,pos,scale=w[id(n)]
        end=np.array(pos)+np.array(rot)[:,0]*scale
        require(np.linalg.norm(end-b)<.01 and np.linalg.norm(np.array(pos)-a)<.01,'cable misses endpoint')
    verts=np.concatenate([np.array([transform_point(w[id(s)],v) for v in s.data.vertices]) for s in shapes.values()])
    low,high=verts.min(0),verts.max(0)
    require(np.isfinite(verts).all(),'non-finite vertices')
    require(np.allclose([low,high],r['bounds'],atol=.05),'visual bounds drift')
    bb=next(b for b in allblocks if isinstance(b,N.BSBound))
    require(np.allclose(bb.dimensions.as_list(),((high-low)/2)[[1,0,2]],atol=.05),'BSBound must use actor y-forward coordinates')
    verts=np.concatenate([np.array([[v.x,v.y,v.z] for v in s.vertices])*7 for s in bucket.sub_shapes])
    boom=np.array(r['pivots']['LoaderBoomPitch']);minimum=1e9
    for lift in np.linspace(.2,.32,25):
        for curl in np.linspace(0,.95,70):
            pose=(verts@elevation(-curl).T+bp-boom)@elevation(lift).T+boom
            minimum=min(minimum,float(pose[:,2].min()))
    require(minimum>=3,'dump sweep enters level ground')
    hulk=load(MESH/'bucket_loader_hulk.nif')
    require(len([b for b in hulk.roots[0].tree() if isinstance(b,N.bhkRigidBody)])==1,'wreck must have one combined body')
    require(all(int(b.flags)&1 for b in hulk.roots[0].tree() if isinstance(b,N.NiGeometry) and b.name.startswith(b'BucketLoaderGlass')),'wreck retains intact glass')
    from validate_motorcycle_rider_kf import load_nif,animation_pose
    driver=json.loads((WORK/'driver_report.json').read_text())
    pose=animation_pose(load_nif(WORK/'source/vanilla_skeleton.nif'),load_nif(MESH/'SpecialIdle_DrvBucketLoader.kf').roots[0])
    require(driver['runtime_axis_degrees']==-90,'driver must use native clockwise road axis')
    require(np.allclose(driver['driver_root'],r['driver_seat']),'driver origin and marker disagree')
    targets={'Bip01 L Finger1':(120.5,-56,228),'Bip01 R Finger1':(120.5,-120,228),
             'Bip01 L Foot':(111,-73,145),'Bip01 R Foot':(111,-103,145),'Bip01 Pelvis':(86,-88,184)}
    for name,wanted in targets.items():
        v=pose(name.encode())[1];actual=np.array(driver['driver_root'])+[v[1],-v[0],v[2]]
        require(np.linalg.norm(actual-wanted)<.1,'driver contact misses '+name)
    for name in ['SeatCushion','CabinInnerBulkhead']:
        shader=next(p for p in shapes[name].properties if isinstance(p,N.BSShaderPPLightingProperty))
        require(shader.shader_flags_2.sf_2_vertex_colors,'authored interior tint disabled')
    audio=json.loads((WORK/'audio_manifest.json').read_text())
    for entry in audio['files']:
        path=ROOT/'mod/sound/fx/drivables/bucket_loader'/entry['file']
        require(hashlib.sha256(path.read_bytes()).hexdigest()==entry['sha256'],'audio hash mismatch')
        with wave.open(str(path)) as f:
            require((f.getnchannels(),f.getsampwidth(),f.getframerate())==(1,2,44100),'audio format must be mono PCM16/44.1kHz')
            pcm=np.frombuffer(f.readframes(f.getnframes()),dtype='<i2')
        require(np.max(np.abs(pcm.astype(float)))<32700,'audio clipping')
        if entry['loop']:require(abs(int(pcm[0])-int(pcm[-1]))<2500,'loop has hard seam')
    alarm=json.loads((WORK/'reverse_alarm.json').read_text())
    path=ROOT/alarm['file']
    require(hashlib.sha256(path.read_bytes()).hexdigest()==alarm['sha256'],'reverse alarm hash mismatch')
    with wave.open(str(path)) as f:
        require((f.getnchannels(),f.getsampwidth(),f.getframerate(),f.getnframes())==(1,2,44100,44100),'reverse alarm PCM loop format')
        pcm=np.frombuffer(f.readframes(f.getnframes()),dtype='<i2')
    require(pcm[0]==0 and np.all(pcm[20000:]==0),'reverse alarm needs a silent gap and seamless boundary')
    require(np.max(abs(pcm))<32700 and np.sqrt(np.mean(pcm[1000:15000].astype(float)**2))>4000,'reverse alarm silent or clipped')
    result={'passed':True,'native_bodies':4,'triangles':sum(s.data.num_triangles for s in shapes.values()),
            'chassis_ground_clearance':clearance,
            'travel_convex_pieces':int(travel_shape.num_sub_shapes),'reverse_alarm':True,
            'minimum_dump_ground_clearance':minimum,'cavity_probes':5,'operator_aperture_probes':4,
            'track_links':112,'running_wheels':14,'glass_panels':2,'audio_assets':len(audio['files'])}
    (WORK/'validation_report.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result))


if __name__=='__main__':main()
