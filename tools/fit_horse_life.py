"""Author supported idle and load-response poses from the accepted native pair."""
import json
import math
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Matrix,Vector

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from render_horse_canter_sequence import prepare
from horse_motion_asset_fit import local_transforms
from horse_riding_preview_frame import node_matrix
from fit_horse_shared_tack import GAITS

GAITS={**GAITS,'Canter':'locomotion/mtdodgeforward','CanterLeft':'locomotion/mtjumploopleft',
       'CanterRight':'locomotion/mtjumploopright'}
MODES=('Neutral','Drive','Brake','Recovery')


def pulse(time,start,length):
    x=(time-start)/length
    return math.sin(math.pi*x)**2 if 0<x<1 else 0


def rotate_world(actor,name,angle,axis):
    bone=actor.pose.bones[name]
    world=actor.matrix_world@bone.matrix
    rotation=Matrix.Rotation(math.radians(angle),3,axis)@world.to_3x3()
    matrix=rotation.to_4x4();matrix.translation=world.translation
    bone.matrix=actor.matrix_world.inverted()@matrix
    bpy.context.view_layer.update()


def main():
    install()
    work=ROOT/'build/horse-life';work.mkdir(exist_ok=True)
    _,_,_,attachment,_,_=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
    horse,rider=bpy.data.objects['Horse'],bpy.data.objects['Rider']
    source=ROOT/'assets/game/horse-motion-native-candidate/meshes'
    report={}
    for gait,file in GAITS.items():
        hp=source/'drivables/hap_horse'/(file+'.kf')
        rp=source/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        actions=[composite.import_kf(actor,str(path),sample_fps=960) for actor,path in ((horse,hp),(rider,rp))]
        start,end=composite.frame_range(actions[0]);base_duration=(end-start)/30
        idle=gait=='Idle';duration=30 if idle else base_duration;rate=60 if idle else 240
        count=round(duration*rate)
        for mode in MODES if idle else MODES[:3]:
            rows=[];maximum_hand_delta=0
            for index in range(count+1):
                time=duration*(index%count)/count
                frame=start+(time%base_duration)*30
                for actor,action in zip((horse,rider),actions):
                    composite.apply_basis(actor,composite.sample_basis(actor,action,frame))
                attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
                old_hands={side:rider.matrix_world@rider.pose.bones['Bip01 Hand.'+side].matrix for side in ('L','R')}
                old_bits={side:composite.bone_point(horse,'Reins_Bn_Head_'+side) for side in ('L','R')}
                old_grips={side:horse.matrix_world@horse.pose.bones['DrvHorseReinGrip'+side].matrix for side in ('L','R')}
                old_guides={side:horse.matrix_world@horse.pose.bones['DrvHorseReinGuide'+side].matrix for side in ('L','R')}
                pitch={'Neutral':0,'Drive':3.5,'Brake':-4.5,'Recovery':0}[mode]
                roll=0
                if idle:
                    recovery=mode=='Recovery'
                    breath=math.sin(2*math.pi*time*(12 if recovery else 5)/30)
                    pitch+=(.65 if recovery else .25)*breath
                    roll=.45*(pulse(time,8,4)-pulse(time,20,5))
                    rotate_world(horse,'Bip01 Neck1',(.65 if recovery else .22)*breath,'X')
                    rotate_world(horse,'Bip01 Head',-.3*breath,'X')
                    rotate_world(horse,'Bip01 Ear L',12*pulse(time,4,2.8)-6*pulse(time,22,2),'Z')
                    rotate_world(horse,'Bip01 Ear R',-10*pulse(time,12,2.2)+5*pulse(time,23,2.5),'Z')
                    for part in range(1,6):
                        lag=(part-1)*.12
                        flick=math.sin((time-16-lag)*math.pi*2)*pulse(time,16+lag,2.5)
                        rotate_world(horse,'Bip01 Tail0'+str(part),flick*5/part,'Y')
                rotate_world(rider,'Bip01 Spine',-pitch,'X')
                if roll:rotate_world(rider,'Bip01 Spine',roll,'Y')
                rotate_world(rider,'Bip01 Head',pitch*.65,'X')
                for side in ('L','R'):
                    hand=rider.matrix_world@rider.pose.bones['Bip01 Hand.'+side].matrix
                    delta=hand@old_hands[side].inverted()
                    grip=delta@old_grips[side]
                    guide=old_guides[side].copy()
                    bit=composite.bone_point(horse,'Reins_Bn_Head_'+side)
                    guide.translation+=(grip.translation-old_grips[side].translation+bit-old_bits[side])*.5
                    horse.pose.bones['DrvHorseReinGrip'+side].matrix=horse.matrix_world.inverted()@grip
                    horse.pose.bones['DrvHorseReinGuide'+side].matrix=horse.matrix_world.inverted()@guide
                    maximum_hand_delta=max(maximum_hand_delta,(hand.translation-old_hands[side].translation).length)
                bpy.context.view_layer.update()
                poses={'horse':local_transforms(horse),'rider':local_transforms(rider)}
                for kind in poses:
                    poses[kind]={name:value for name,value in poses[kind].items()
                        if name not in ('Bip01','Bip01 NonAccum') and (idle or
                           (name.startswith('DrvHorseRein') if kind=='horse' else name in ('Bip01 Spine','Bip01 Head')))}
                rows.append({'time':index*duration/count,**poses})
            (work/(gait+'_'+mode+'.json')).write_text(json.dumps(rows,separators=(',',':'))+'\n')
            report[gait+'_'+mode]={'duration':duration,'rate':rate,'horse_source':file+'.kf',
                                  'samples':len(rows),'maximum_hand_displacement':maximum_hand_delta}
            print('LIFE FIT',gait,mode,report[gait+'_'+mode],flush=True)
    (work/'authoring.json').write_text(json.dumps(report,indent=2)+'\n')
    print('LIFE AUTHORING COMPLETE',flush=True)


if __name__=='__main__':main()
