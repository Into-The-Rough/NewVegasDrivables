"""Fit a supported knee direction against the native horse and rider meshes."""
import argparse
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from horse_riding_posture_study import _apply_chain_ik_targets
from render_horse_motion_studies import clearance,pose_metrics,camera_at
from horse_motion_asset_fit import local_transforms
from fit_horse_shared_tack import GAITS

GAITS={**GAITS,'Canter':'locomotion/mtdodgeforward','CanterLeft':'locomotion/mtjumploopleft',
       'CanterRight':'locomotion/mtjumploopright'}
LEG_NAMES={'Bip01 '+side+' '+part for side in ('L','R') for part in ('Thigh','Calf','Foot')}


def fit(rider,saddle,amount):
    inverse=rider.matrix_world.inverted()
    chains,ankles,knees={},{},{}
    for index,(side,sign) in enumerate((('L',1),('R',-1))):
        foot=composite.bone_point(rider,'Bip01 Foot.'+side)
        hip=composite.bone_point(rider,'Bip01 Thigh.'+side)
        knee=composite.bone_point(rider,'Bip01 Calf.'+side)
        desired=(hip+foot)*.5+saddle.to_3x3()@Vector((0,30,sign*16))
        ankles[side]=inverse@foot
        strength=amount[index] if isinstance(amount,list) else amount
        knees[side]=inverse@knee.lerp(desired,strength)
        chains[side]=tuple('Bip01 '+part+'.'+side for part in ('Thigh','Calf','Foot'))
    _apply_chain_ik_targets(rider,set(rider.pose.bones.keys()),chains,ankles,knees)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--search',action='store_true')
    args=parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    install()
    work=ROOT/'build/horse-stance-inertia'
    source=work/'baseline/meshes'
    _,_,_,attachment,_,_=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
    horse,rider=bpy.data.objects['Horse'],bpy.data.objects['Rider']
    report={}
    selection={} if args.search else json.loads((work/'stance-selection.json').read_text())
    for gait,file in GAITS.items():
        paths=[source/'drivables/hap_horse'/(file+'.kf'),
               source/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')]
        actions=[composite.import_kf(actor,str(path),sample_fps=960) for actor,path in zip((horse,rider),paths)]
        ranges=[composite.frame_range(action) for action in actions]
        duration=(ranges[1][1]-ranges[1][0])/30
        count=8 if args.search else round(duration*240)
        samples=[]
        for index in range(count):
            samples.append([composite.sample_basis(actor,action,start+(end-start)*index/count)
                            for actor,action,(start,end) in zip((horse,rider),actions,ranges)])
        amounts=[0,.2,.4,.6,.8,1] if args.search else [selection[gait]]
        for amount in amounts:
            values={'clearance':{},'knee_width':[1e9,0],'ankle_error':0,'limb_error':0}
            rows=[]
            for index in range(count+int(not args.search)):
                for actor,pose in zip((horse,rider),samples[index%count]):composite.apply_basis(actor,pose)
                saddle=node_matrix(horse,'DrvHorseSaddle')
                attachment.place_rider(rider,saddle)
                original=pose_metrics(rider,saddle)
                feet={side:composite.bone_point(rider,'Bip01 Foot.'+side) for side in ('L','R')}
                if amount:fit(rider,saddle,amount)
                current=pose_metrics(rider,saddle)
                for name,value in clearance(rider,bpy.data.objects['UpperBody'],bpy.data.objects['Horse Body']).items():
                    values['clearance'][name]=min(values['clearance'].get(name,1e9),value)
                knee=[saddle.inverted()@composite.bone_point(rider,'Bip01 Calf.'+side) for side in ('L','R')]
                width=abs(knee[0].z-knee[1].z)
                values['knee_width']=[min(values['knee_width'][0],width),max(values['knee_width'][1],width)]
                values['ankle_error']=max(values['ankle_error'],max((composite.bone_point(rider,'Bip01 Foot.'+side)-feet[side]).length for side in ('L','R')))
                values['limb_error']=max(values['limb_error'],max(abs(a-b) for name,lengths in current['limb_lengths'].items() for a,b in zip(lengths,original['limb_lengths'][name])))
                if not args.search:
                    rows.append({'time':index*duration/count,'rider':{name:pose for name,pose in local_transforms(rider).items() if name in LEG_NAMES}})
                    if index==0 and gait in ('Idle','Canter','CanterLeft','Walk'):
                        for view in ('front','side'):
                            camera_at(bpy.context.scene.camera,view)
                            bpy.context.scene.render.resolution_percentage=65
                            bpy.context.scene.render.filepath=str(work/'inspection'/(gait+'_'+view+'.png'))
                            bpy.ops.render.render(write_still=True)
            report[gait+'_'+str(amount)]=values
            if not args.search:(work/(gait+'.json')).write_text(json.dumps(rows,separators=(',',':'))+'\n')
            print('STANCE FIT',gait,amount,values,flush=True)
    (work/('stance-search.json' if args.search else 'stance-fit.json')).write_text(json.dumps(report,indent=2)+'\n')


if __name__=='__main__':main()
