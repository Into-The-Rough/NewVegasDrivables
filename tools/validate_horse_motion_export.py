"""Reimport staged KFs and check the measured authoring contract in Blender."""
import json
import csv
import math
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Quaternion, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from render_horse_canter_sequence import prepare
from horse_motion_asset_fit import local_transforms
from horse_canter_curves import Cycle, CurveWeights, blend
from horse_riding_preview_frame import node_matrix, z_rotation
from horse_riding_posture_study import evaluated_points
from render_horse_motion_studies import pose_metrics, clearance
from horse_motion_import import install
import render_hap_horse_rider_composite as composite


def main():
    install()
    output=ROOT/'build/horse-motion-implementation'
    horse,rider,unused,attachment,supports,paths=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    supports.key.value=1
    staged=output/'staged/meshes'
    report={'clips':{},'sequence':{}}
    cycles={'horse':[],'rider':[]}
    for gait,file in [('Canter','mtdodgeforward.kf'),('CanterLeft','mtjumploopleft.kf'),('CanterRight','mtjumploopright.kf')]:
        expected=json.loads((output/'canter'/(gait+'.json')).read_text())
        actions={}
        for kind,actor,path in [('horse',horse,staged/'drivables/hap_horse/locomotion'/file),
                               ('rider',rider,staged/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf'))]:
            actions[kind]=composite.import_kf(actor,str(path),sample_fps=120)
        errors={'position':0,'rotation_degrees':0,'sole_tread':0,'clearance':1e9}
        poses={'horse':[],'rider':[]}
        for index in range(161):
            for kind,actor in [('horse',horse),('rider',rider)]:
                basis=composite.sample_basis(actor,actions[kind],index/8)
                composite.apply_basis(actor,basis)
                if index%2==0:
                    if index<160:
                        poses[kind].append(basis)
                    actual=local_transforms(actor)
                    for name,old in expected[index//2][kind].items():
                        if name in ('Bip01','Bip01 NonAccum'):
                            continue
                        new=actual[name]
                        errors['position']=max(errors['position'],(Vector(new['p'])-Vector(old['p'])).length)
                        errors['rotation_degrees']=max(errors['rotation_degrees'],
                            Quaternion(new['q']).rotation_difference(Quaternion(old['q'])).angle*180/3.141592653589793)
            saddle=node_matrix(horse,'DrvHorseSaddle')
            attachment.place_rider(rider,saddle)
            bpy.context.view_layer.update()
            errors['sole_tread']=max(errors['sole_tread'],max(supports.contact_errors().values()))
            errors['clearance']=min(errors['clearance'],min(clearance(rider,supports.body,bpy.data.objects['Horse Body']).values()))
        for kind in cycles:
            cycles[kind].append(Cycle.fitted(poses[kind]))
        report['clips'][gait]=errors
        print('READBACK',gait,errors,flush=True)
    trace=[{k:float(v) for k,v in row.items()} for row in csv.DictReader((ROOT/'build/horse-canter-sequence/trace.csv').open())]
    policy=CurveWeights()
    sequence=[]
    for frame,row in enumerate(trace):
        weights=policy.step(row['yaw_rate'],row['side'],1/60)[1]
        phase=row['time']/(2/3)
        for kind,actor in [('horse',horse),('rider',rider)]:
            composite.apply_basis(actor,blend([cycle.sample(phase) for cycle in cycles[kind]],weights))
        saddle=node_matrix(horse,'DrvHorseSaddle')
        attachment.place_rider(rider,saddle)
        bpy.context.view_layer.update()
        metrics=pose_metrics(rider,saddle)
        sequence.append({'pelvis':list(metrics['pelvis_saddle_local']),
                         'contact':supports.contact_errors(),
                         'clearance':clearance(rider,supports.body,bpy.data.objects['Horse Body'])})
    report['sequence']={'maximum_lateral_offset':max(abs(r['pelvis'][2]) for r in sequence),
                        'maximum_contact_error':max(max(r['contact'].values()) for r in sequence),
                        'minimum_clearance':min(min(r['clearance'].values()) for r in sequence)}
    for dt in (1/60,1/600):
        samples=[]
        for time in (-dt,0,dt):
            for kind,actor in [('horse',horse),('rider',rider)]:
                composite.apply_basis(actor,cycles[kind][0].sample(time/(2/3)))
            saddle=node_matrix(horse,'DrvHorseSaddle')
            attachment.place_rider(rider,saddle)
            samples.append(pose_metrics(rider,saddle)['points'])
        before,centre,after=samples
        report.setdefault('loop',[]).append({'dt':dt,'maximum_velocity_change':max(
            math.dist([(after[n][a]-centre[n][a])/dt for a in range(3)],
                      [(centre[n][a]-before[n][a])/dt for a in range(3)]) for n in centre)})
    print('SEQUENCE',report['sequence'],'LOOP',report['loop'],flush=True)
    (output/'roundtrip.json').write_text(json.dumps(report,indent=2)+'\n')
    assert all(v['position']<.002 and v['rotation_degrees']<.1 for v in report['clips'].values()), 'KF roundtrip differs'
    assert all(v['sole_tread']<1 and v['clearance']>0 for v in report['clips'].values()), 'export contact failed'
    assert report['sequence']['minimum_clearance']>0 and report['sequence']['maximum_contact_error']<1
    assert report['sequence']['maximum_lateral_offset']<.5
    assert report['loop'][0]['maximum_velocity_change']<81.4, 'loop regression'
    print('ROUNDTRIP PASS',flush=True)


if __name__=='__main__':
    main()
