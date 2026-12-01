#!/usr/bin/env python3
"""Fit a seated operator to the shovel's two levers and floor pedals."""
import json
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation
from build_hoverbike_rider_kf import set_rotation
import build_small_plane_driver_kf
from validate_motorcycle_rider_kf import load_nif,animation_pose

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/bucket_loader'
SKELETON=WORK/'source/vanilla_skeleton.nif'
OUTPUT=ROOT/'mod/meshes/drivables/bucket_loader/SpecialIdle_DrvBucketLoader.kf'
ORIGIN=np.array((86.,-88.,128.))
PELVIS=np.array((86.,-88.,184.))
GRIP=(34.5,32.,44.)
FOOT=(25.,15.,-39.)


def main():
    build_small_plane_driver_kf.SKELETON=SKELETON
    build_small_plane_driver_kf.build(OUTPUT,b'SpecialIdle_DrvBucketLoader',GRIP,FOOT)
    data,skeleton=load_nif(OUTPUT),load_nif(SKELETON)
    clip=data.roots[0];pose=animation_pose(skeleton,clip)
    root_link=next(b for b in clip.controlled_blocks if b.get_node_name()==b'Bip01 NonAccum')
    #0x4a0c90 stores [cos,sin;-sin,cos]: the road publisher turns clockwise
    turn=Rotation.from_euler('z',-90,degrees=True).as_matrix()
    set_rotation(root_link,turn@np.array(pose(b'Bip01 NonAccum')[0]))
    root=root_link.interpolator
    for point in [root.translation]+[k.value for k in root.data.translations.keys]:
        point.x,point.y,point.z=turn@np.array((point.x,point.y,point.z))
    pose=animation_pose(skeleton,clip)
    delta=PELVIS-ORIGIN
    target=np.array((-delta[1],delta[0],delta[2]))
    shift=target-np.array(pose(b'Bip01 Pelvis')[1])
    for point in [root.translation]+[k.value for k in root.data.translations.keys]:
        point.x+=shift[0];point.y+=shift[1];point.z+=shift[2]
    with OUTPUT.open('wb') as stream:data.write(stream)
    pose=animation_pose(skeleton,load_nif(OUTPUT).roots[0])
    names=['Bip01 Pelvis','Bip01 Spine','Bip01 Neck','Bip01 Head']
    names +=[f'Bip01 {side} {part}' for side in ('L','R') for part in ('Clavicle','UpperArm','Forearm','Hand','Finger1','Thigh','Calf','Foot')]
    points={}
    for name in names:
        value=pose(name.encode())[1]
        points[name]=list(ORIGIN+np.array((value[1],-value[0],value[2])))
    expected={}
    for side,sign in [('L',1),('R',-1)]:
        expected[f'Bip01 {side} Finger1']=PELVIS+np.array((GRIP[0],sign*GRIP[1],GRIP[2]))
        expected[f'Bip01 {side} Foot']=PELVIS+np.array((FOOT[0],sign*FOOT[1],FOOT[2]))
    errors={name:float(np.linalg.norm(np.array(points[name])-wanted)) for name,wanted in expected.items()}
    assert max(errors.values())<.1,errors
    report={'idle_local_id':'000D4B','model':'drivables\\bucket_loader\\SpecialIdle_DrvBucketLoader.kf',
            'driver_root':list(ORIGIN),'pelvis':list(PELVIS),'pose_points':points,'contact_error_units':errors,
            'runtime_axis_degrees':-90,'seat_surface_z':178.,'pelvis_above_seat':6.,'runtime_tested':False}
    (WORK/'driver_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('bucket loader driver: hands and pedals fitted within0.1GU')


if __name__=='__main__':main()
