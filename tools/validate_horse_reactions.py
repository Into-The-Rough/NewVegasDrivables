"""Reimport partial reactions and measure them on the accepted skinned riding rig."""
import configparser
import json
import sys
from pathlib import Path
import bpy
from mathutils import Matrix
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as comp
from horse_motion_import import install
from horse_riding_preview_frame import SaddleFrame,node_matrix
from render_horse_motion_studies import camera_at
from horse_riding_posture_study import evaluated_points

def main():
    install()
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
    horse,rider=bpy.data.objects['Horse'],bpy.data.objects['Rider']
    actors=(horse,rider)
    for actor in actors:
        actor.animation_data.action=None
        actor.matrix_world=Matrix.Identity(4)
    config=configparser.ConfigParser(interpolation=None,strict=False)
    config.read(ROOT/'config/NewVegasDrivables.ini')
    profile=config['Vehicle21']
    manifest=json.loads((ROOT/'assets/game/horse-reactions/manifest.json').read_text())
    horse_root=ROOT/'mod/meshes/drivables/hap_horse'
    rider_root=ROOT/'mod/meshes/characters/_male/idleanims/drivables/horse_pack'
    idle=comp.import_kf(horse,str(horse_root/'mtidle.kf'),sample_fps=960)
    comp.apply_basis(horse,comp.sample_basis(horse,idle,comp.frame_range(idle)[0]))
    attachment=SaddleFrame(node_matrix(horse,'DrvHorseSaddle'),profile)
    def sample(actor,action,phase):
        start,end=comp.frame_range(action)
        return comp.sample_basis(actor,action,start+(end-start)*phase)
    def mapped(name):
        for side in ('L','R'):
            if name.startswith('Bip01 '+side+' '):return 'Bip01 '+name[8:]+'.'+side
            if name.endswith(' '+side):return name[:-2]+'.'+side
        return name
    clips={}
    for row in manifest['files']:
        name=Path(row['path']).stem
        actor=rider if name.startswith('Calm') else horse
        clips[name]=(comp.import_kf(actor,str(ROOT/'mod'/row['path']),sample_fps=960),[n if n in actor.pose.bones else mapped(n) for n in row['tracks']])
        assert all(n in actor.pose.bones for n in clips[name][1]),(name,clips[name][1])
    authoring=json.loads((ROOT/'build/horse-life/authoring.json').read_text())
    gaits={key.split('_')[0]:value['horse_source'] for key,value in authoring.items()}
    supports=['Bip01 Pelvis','Bip01 Foot.L','Bip01 Foot.R','Bip01 Toe0.L','Bip01 Toe0.R']
    horse_support=['DrvHorseSaddle','StirrupL','StirrupR','Bip01 Foot.L','Bip01 Foot.R']
    def put(poses):
        for actor,pose in zip(actors,poses):comp.apply_basis(actor,pose)
        attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
        bpy.context.view_layer.update()
    rows={}
    work=ROOT/'build/horse-reactions';work.mkdir(parents=True,exist_ok=True)
    for gait,file in gaits.items():
        paths=[horse_root/file,rider_root/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')]
        actions=[comp.import_kf(actor,str(path),sample_fps=960) for actor,path in zip(actors,paths)]
        maximum=0;hand_travel=0;wrist_angle=0;grip_motion=0
        for i in range(13):
            phase=i/12
            base=[sample(actor,action,phase) for actor,action in zip(actors,actions)]
            put(base)
            before=[comp.bone_point(rider,n) for n in supports]+[comp.bone_point(horse,n) for n in horse_support]
            hand=comp.bone_point(rider,'Bip01 Hand.R')
            finger=comp.bone_point(rider,'Bip01 Finger1.R')
            wrist=rider.pose.bones['Bip01 Hand.R'].matrix_basis.to_quaternion()
            changed=[dict(base[0]),dict(base[1])]
            for name,kind in [('Tail',0),('CareRide',0),('Calm'+gait,1)]:
                action,owned=clips[name]
                pose=sample(actors[kind],action,phase)
                changed[kind].update({n:pose[n] for n in owned})
            put(changed)
            after=[comp.bone_point(rider,n) for n in supports]+[comp.bone_point(horse,n) for n in horse_support]
            maximum=max(maximum,max((a-b).length for a,b in zip(after,before)))
            hand_travel=max(hand_travel,(comp.bone_point(rider,'Bip01 Hand.R')-hand).length)
            grip_motion=max(grip_motion,(comp.bone_point(rider,'Bip01 Finger1.R')-finger).length)
            wrist_angle=max(wrist_angle,wrist.rotation_difference(rider.pose.bones['Bip01 Hand.R'].matrix_basis.to_quaternion()).angle*180/3.141592653589793)
            if gait in ('Walk','Trot','Canter','Sprint') and i==6:
                scene=bpy.context.scene;scene.render.engine='BLENDER_WORKBENCH';scene.render.resolution_x=900;scene.render.resolution_y=900;scene.render.resolution_percentage=100
                scene.display.shading.light='STUDIO';scene.display.shading.color_type='MATERIAL'
                camera_at(scene.camera,'side');scene.render.filepath=str(work/(gait+'_calm.png'));bpy.ops.render.render(write_still=True)
        assert maximum<.002 and hand_travel<.002 and wrist_angle<7.1,(gait,maximum,hand_travel,wrist_angle)
        rows[gait]={'support_error':maximum,'right_hand_excursion':hand_travel,'wrist_degrees':wrist_angle,'finger_excursion':grip_motion,'samples':13}
        print('REACTION',gait,rows[gait],flush=True)
    (work/'skinned-readback.json').write_text(json.dumps(rows,indent=2)+'\n')
    print('PASS: saddle, stirrups, rider feet and horse support unchanged across',len(rows),'gaits')
if __name__=='__main__':main()
