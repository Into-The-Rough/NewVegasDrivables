"""Check exported elbow direction as well as retained hand targets."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from fit_horse_shared_tack import GAITS
from horse_canter_curves import Cycle,blend


def points(rider):
    values={side:{part:composite.bone_point(rider,'Bip01 '+part+'.'+side)
                  for part in ('UpperArm','Forearm','Hand')} for side in ('L','R')}
    lateral=(values['R']['UpperArm']-values['L']['UpperArm']).normalized()
    bends={side:(row['Forearm']-row['UpperArm']).normalized().cross(
                    (row['Hand']-row['Forearm']).normalized()).dot(lateral) for side,row in values.items()}
    return values,bends


def main():
    install()
    w=ROOT/'build/horse-motion-implementation'
    horse,rider,_,attachment,_,_=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
    report={};cycles={}
    for gait in [*GAITS,'Canter','CanterLeft','CanterRight']:
        name='SpecialIdle_DrvHorse_Rider_'+gait+'.kf'
        before=w/'full-staged/meshes/characters/_male/idleanims/drivables/horse_pack'/name
        after=ROOT/'build/horse-motion-implementation/arm-staged/meshes/characters/_male/idleanims/drivables/horse_pack'/name
        actions=[composite.import_kf(rider,str(path),sample_fps=240) for path in (before,after)]
        rate=1920 if gait=='SprintRight' else 480
        start,end=composite.frame_range(actions[0]);count=round((end-start)*rate/30)
        value={'before_minimum_bend':1,'after_minimum_bend':1,'maximum_hand_change':0,'worst_after':None}
        for i in range(count):
            poses=[]
            for index,action in enumerate(actions):
                composite.apply_basis(rider,composite.sample_basis(rider,action,start+(end-start)*i/count))
                pose,bends=points(rider);poses.append(pose)
                key='after_minimum_bend' if index else 'before_minimum_bend'
                minimum=min(bends.values())
                if minimum<value[key]:
                    value[key]=minimum
                    if index:value['worst_after']={'phase':i/count,'side':min(bends,key=bends.get)}
            change=max((poses[0][s]['Hand']-poses[1][s]['Hand']).length for s in ('L','R'))
            if change>value['maximum_hand_change']:
                value['maximum_hand_change']=change;value['worst_hand_phase']=i/count
        report[gait]=value;print('ARM BEND',gait,value,flush=True)
        cycles[gait]=Cycle.fitted([composite.sample_basis(rider,actions[1],start+(end-start)*i/64) for i in range(64)])
    (w/'arm-bend.json').write_text(json.dumps(report,indent=2)+'\n')
    pairs=list(zip(('Idle','Walk','Trot','Canter','Gallop'),('Walk','Trot','Canter','Gallop','Sprint')))
    pairs += [(gait,gait+side) for gait in ('Walk','Trot','Canter','Gallop','Sprint') for side in ('Left','Right')]
    blends={}
    for first,second in pairs:
        minimum=1
        for phase in range(64):
            for step in range(11):
                composite.apply_basis(rider,blend([cycles[first].sample(phase/64),cycles[second].sample(phase/64)],[1-step/10,step/10]))
                minimum=min(minimum,*points(rider)[1].values())
        blends[first+'-'+second]=minimum
    (w/'arm-blends.json').write_text(json.dumps(blends,indent=2)+'\n')
    assert all(v['after_minimum_bend']>-.05 for v in report.values())
    assert all(v['maximum_hand_change']<.05 for v in report.values())
    assert min(blends.values())>-.05,blends
    print('ARM BEND PASS',flush=True)


if __name__=='__main__':main()
