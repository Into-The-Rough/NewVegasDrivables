"""Round-trip all ordinary gait fits and sample adjacent-pose transitions."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector,Quaternion

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from horse_motion_sources import SOURCE
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from horse_canter_curves import Cycle,blend
from horse_motion_asset_fit import local_transforms
from render_horse_motion_studies import pose_metrics,clearance,camera_at
from horse_riding_posture_study import evaluated_points
from fit_horse_shared_tack import GAITS
from horse_motion_import import install


def main():
    install()
    work = ROOT/'build/horse-motion-implementation'
    horse,rider,unused,attachment,supports,paths = prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    supports.key.value = 1
    gaits = {**GAITS,'Canter':'locomotion/mtdodgeforward','CanterLeft':'locomotion/mtjumploopleft',
             'CanterRight':'locomotion/mtjumploopright'}
    cycles,report = {},{'clips':{},'transitions':{}}
    for gait,file in gaits.items():
        horse_path = Path('meshes/drivables/hap_horse')/(file+'.kf')
        horse_path = work/'full-staged'/horse_path if (work/'full-staged'/horse_path).exists() else SOURCE/horse_path
        rider_path = work/'full-staged/meshes/characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        actions = [composite.import_kf(horse,str(horse_path),sample_fps=120),
                   composite.import_kf(rider,str(rider_path),sample_fps=120)]
        rows = json.loads((work/('canter' if gait.startswith('Canter') else 'shared-tack')/(gait+'.json')).read_text())
        count = len(rows)-1
        poses = [[],[]]
        measurement = {'position':0,'rotation_degrees':0,'sole_tread':0,'clearance':1e9,'lateral':0}
        for index in range(count*2+1):
            for actor,action,samples in zip((horse,rider),actions,poses):
                pose = composite.sample_basis(actor,action,index/8)
                composite.apply_basis(actor,pose)
                if index%2==0 and index<count*2:
                    samples.append(pose)
            attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
            if index%2==0:
                transforms = local_transforms(rider)
                for name,expected in rows[index//2]['rider'].items():
                    if name in ('Bip01','Bip01 NonAccum'):
                        continue
                    actual = transforms[name]
                    measurement['position'] = max(measurement['position'],(Vector(actual['p'])-Vector(expected['p'])).length)
                    measurement['rotation_degrees'] = max(measurement['rotation_degrees'],
                        Quaternion(actual['q']).rotation_difference(Quaternion(expected['q'])).angle*180/3.141592653589793)
            measurement['sole_tread'] = max(measurement['sole_tread'],max(supports.contact_errors().values()))
            measurement['clearance'] = min(measurement['clearance'],min(clearance(rider,supports.body,bpy.data.objects['Horse Body']).values()))
            measurement['lateral'] = max(measurement['lateral'],abs(pose_metrics(rider,node_matrix(horse,'DrvHorseSaddle'))['pelvis_saddle_local'][2]))
        cycles[gait] = [Cycle.fitted(samples) for samples in poses]
        report['clips'][gait] = measurement
        print('GAIT READBACK',gait,measurement,flush=True)
    for first,second in zip(('Idle','Walk','Trot','Canter','Gallop'),('Walk','Trot','Canter','Gallop','Sprint')):
        measured = {'sole_tread':0,'clearance':1e9,'lateral':0,'worst_contact':None}
        for phase in range(16):
            for step in range(11):
                for kind,actor in enumerate((horse,rider)):
                    composite.apply_basis(actor,blend([cycles[first][kind].sample(phase/16),cycles[second][kind].sample(phase/16)],
                                                     [1-step/10,step/10]))
                saddle = node_matrix(horse,'DrvHorseSaddle')
                attachment.place_rider(rider,saddle)
                contact = max(supports.contact_errors().values())
                if contact > measured['sole_tread']:
                    points,targets = evaluated_points(supports.body),supports.targets()
                    deltas = {side:list(sum((points[i] for i in ids),Vector())/len(ids)-targets[side]) for side,ids in supports.sole_indices.items()}
                    measured['worst_contact'] = {'phase':phase/16,'weight':step/10,'world_deltas':deltas}
                    if contact>1:
                        for view in ('side','rear'):
                            camera_at(bpy.context.scene.camera,view)
                            bpy.context.scene.render.filepath = str(work/'transition-inspection'/f'{first}-{second}-{view}.png')
                            bpy.ops.render.render(write_still=True)
                measured['sole_tread'] = max(measured['sole_tread'],contact)
                measured['clearance'] = min(measured['clearance'],min(clearance(rider,supports.body,bpy.data.objects['Horse Body']).values()))
                measured['lateral'] = max(measured['lateral'],abs(pose_metrics(rider,saddle)['pelvis_saddle_local'][2]))
        report['transitions'][first+'-'+second] = measured
        print('GAIT TRANSITION',first,second,measured,flush=True)
    (work/'shared-tack-roundtrip.json').write_text(json.dumps(report,indent=2)+'\n')
    assert all(row['position']<.002 and row['rotation_degrees']<.1 and row['sole_tread']<1 and row['clearance']>0 and row['lateral']<.5 for row in report['clips'].values())
    assert all(row['sole_tread']<1 and row['clearance']>0 and row['lateral']<.5 for row in report['transitions'].values())
    print('SHARED TACK ROUNDTRIP PASS',flush=True)


if __name__ == '__main__':
    main()
