"""Measure the exported leg rotations, support and interpolation against native files."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from render_horse_motion_studies import clearance
from horse_canter_curves import blend
from fit_horse_shared_tack import GAITS


def main():
    install()
    work = ROOT/'build/horse-stance-inertia'
    _,_,_,attachment,_,_ = prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
    horse,rider = bpy.data.objects['Horse'],bpy.data.objects['Rider']
    files = {**GAITS,'Canter':'locomotion/mtdodgeforward','CanterLeft':'locomotion/mtjumploopleft',
             'CanterRight':'locomotion/mtjumploopright'}
    actions,report = {},{}
    for gait,file in files.items():
        relative = Path('meshes/characters/_male/idleanims/drivables/horse_pack')/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        paths = [work/'baseline/meshes/drivables/hap_horse'/(file+'.kf'),work/'baseline'/relative,work/'staged'/relative]
        actions[gait] = [composite.import_kf(actor,str(path),sample_fps=960) for actor,path in zip((horse,rider,rider),paths)]

    def sample(actor,action,phase):
        start,end = composite.frame_range(action)
        return composite.sample_basis(actor,action,start+(end-start)*phase)

    def empty(): return dict(clearance=1e9,baseline_clearance=1e9,foot_error=0,samples=0)

    def inspect(row,poses):
        composite.apply_basis(horse,poses[0])
        feet = []
        for index in (1,2):
            composite.apply_basis(rider,poses[index])
            attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
            feet.append([composite.bone_point(rider,'Bip01 Foot.'+side) for side in ('L','R')])
            value = min(clearance(rider,bpy.data.objects['UpperBody'],bpy.data.objects['Horse Body']).values())
            key = 'baseline_clearance' if index == 1 else 'clearance'
            row[key] = min(row[key],value)
        row['foot_error'] = max(row['foot_error'],max((a-b).length for a,b in zip(*feet)))
        row['samples'] += 1

    def pair(gait,phase): return [sample(actor,action,phase) for actor,action in zip((horse,rider,rider),actions[gait])]

    for gait in files:
        row = empty()
        for index in range(121): inspect(row,pair(gait,index/120))
        report[gait] = row
        print('STANCE READBACK',gait,row,flush=True)

    pairs = [(family,family+side) for family in ('Walk','Trot','Gallop','Sprint','Canter') for side in ('Left','Right')]
    pairs += [(family+'Left',family+'Right') for family in ('Walk','Trot','Gallop','Sprint','Canter')]
    pairs += [('Idle','Walk'),('Idle','WalkBack'),('Walk','Trot'),('Trot','Canter'),('Canter','Sprint')]
    for a,b in pairs:
        row = empty()
        for phase in (index/16 for index in range(16)):
            first,second = pair(a,phase),pair(b,phase)
            for weight in (.25,.5,.75): inspect(row,[blend([x,y],[1-weight,weight]) for x,y in zip(first,second)])
        report[a+'_'+b] = row
        print('STANCE BLEND',a,b,row,flush=True)

    for mode in ('Neutral','Drive','Brake','Recovery'):
        path = work/'staged/meshes/drivables/hap_horse/life'/('rider_Idle_'+mode+'.kf')
        action = composite.import_kf(rider,str(path),sample_fps=960)
        row = empty()
        for index in range(181):
            poses = pair('Idle',(index/180*9)%1)
            poses[2] = sample(rider,action,index/180)
            inspect(row,poses)
        report['Idle_'+mode] = row
        print('STANCE LIFE',mode,row,flush=True)
    (work/'stance-readback.json').write_text(json.dumps(report,indent=2)+'\n')
    assert all(row['clearance'] > 0 for row in report.values())
    assert all(row['foot_error'] < .01 for name,row in report.items()
               if name in files or name in ('Idle_Neutral','Idle_Drive','Idle_Brake','Idle_Recovery'))
    assert all(row['foot_error'] < .5 for row in report.values())
    print('STANCE READBACK PASS',flush=True)


if __name__ == '__main__': main()
