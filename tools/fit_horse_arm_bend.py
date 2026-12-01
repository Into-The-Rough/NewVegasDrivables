"""Bake natural elbow planes without moving authored hands or the lower body."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare
from horse_motion_import import install
from horse_motion_asset_fit import local_transforms
from horse_motion_grips import elbow_targets
from horse_riding_posture_study import _apply_arm_ik_targets
from fit_horse_shared_tack import GAITS


def main():
    install()
    work=ROOT/'build/horse-motion-implementation';output=work/'arm-fit';output.mkdir(exist_ok=True)
    _,rider,*_=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    names={'Bip01 '+side+' '+part for side in ('L','R') for part in ('UpperArm','Forearm','Hand')}
    for gait in [*GAITS,'Canter','CanterLeft','CanterRight']:
        path=work/'full-staged/meshes/characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        action=composite.import_kf(rider,str(path),sample_fps=240)
        rate=960 if gait=='SprintRight' else 240
        start,end=composite.frame_range(action);count=round((end-start)*rate/30);rows=[];error=0
        for index in range(count+1):
            composite.apply_basis(rider,composite.sample_basis(rider,action,start+(end-start)*(index%count)/count))
            wrists={side:rider.pose.bones['Bip01 Hand.'+side].head.copy() for side in ('L','R')}
            _apply_arm_ik_targets(rider,set(rider.pose.bones.keys()),wrists,elbow_targets(rider))
            error=max(error,max((rider.pose.bones['Bip01 Hand.'+side].head-target).length for side,target in wrists.items()))
            poses=local_transforms(rider)
            rows.append({'time':index/rate,'rider':{name:poses[name] for name in names}})
        assert error<.002,(gait,error)
        (output/(gait+'.json')).write_text(json.dumps(rows,separators=(',',':'))+'\n')
        print('ARM FIT',gait,'hand error',error,flush=True)
    print('ARM FIT COMPLETE',flush=True)


if __name__=='__main__':main()
