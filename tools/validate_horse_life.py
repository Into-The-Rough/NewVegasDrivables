"""Reimport game files and measure skinned contact, support and blend boundaries."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from horse_riding_posture_study import evaluated_points
from fit_horse_mounted_reins import rigid_ring
from horse_canter_curves import blend
from render_horse_motion_studies import camera_at


def main():
    install()
    work = ROOT/'build/horse-life'
    source = ROOT/'assets/game/horse-motion-native-candidate/meshes'
    _,_,_,attachment,_,_ = prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
    actors = [bpy.data.objects['Horse'], bpy.data.objects['Rider']]
    horse, rider = actors
    reins = {side: bpy.data.objects['Mounted Reins '+side] for side in ('L','R')}
    hands = {side: bpy.data.objects['LeftHand:0' if side == 'L' else 'RightHand:0'] for side in ('L','R')}
    for bone in horse.pose.bones: bone.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()
    rings = {side: rigid_ring(mesh,horse,'DrvHorseReinGrip'+side)[0] for side,mesh in reins.items()}
    body = bpy.data.objects['Horse Body']
    authoring = json.loads((work/'authoring.json').read_text())
    gait_files = {key.split('_')[0]: value['horse_source'] for key,value in authoring.items()}
    actions, bases = {}, {}
    measured = {}
    supports = ['Bip01 Pelvis','Bip01 Thigh.L','Bip01 Thigh.R','Bip01 Calf.L','Bip01 Calf.R',
                'Bip01 Foot.L','Bip01 Foot.R','Bip01 Toe0.L','Bip01 Toe0.R']
    arms = ['Bip01 UpperArm.L','Bip01 UpperArm.R','Bip01 Forearm.L','Bip01 Forearm.R',
            'Bip01 Hand.L','Bip01 Hand.R']

    def sample(actor,action,phase):
        start,end = composite.frame_range(action)
        return composite.sample_basis(actor,action,start+(end-start)*phase)

    def put(poses):
        for actor,pose in zip(actors,poses): composite.apply_basis(actor,pose)
        attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))

    def merged(gait,mode,phase):
        base_phase = (phase*9)%1 if gait == 'Idle' else phase
        base = [sample(actor,action,base_phase) for actor,action in zip(actors,bases[gait])]
        overlays = [sample(actor,action,phase) for actor,action in zip(actors,actions[gait,mode])]
        result = []
        for kind,(a,b) in enumerate(zip(base,overlays)):
            owned = [name for name in b if name not in ('Bip01','Bip01 NonAccum') and
                     (gait == 'Idle' or (name in ('Bip01 Spine','Bip01 Head') if kind else name.startswith('DrvHorseRein')))]
            result.append({**a,**{name:b[name] for name in owned}})
        return base,result

    def inspect(values,base,poses):
        put(base)
        support = [composite.bone_point(rider,name) for name in supports]
        horse_feet = {bone.name: composite.bone_point(horse,bone.name) for bone in horse.pose.bones
                      if 'Foot' in bone.name or 'Toe' in bone.name}
        original_arms = {name:rider.pose.bones[name].matrix_basis.copy() for name in arms}
        put(poses)
        values['support_error'] = max(values['support_error'], max(
            (composite.bone_point(rider,name)-point).length for name,point in zip(supports,support)))
        values['horse_foot_error'] = max(values['horse_foot_error'], max(
            [(composite.bone_point(horse,name)-point).length for name,point in horse_feet.items()] or [0]))
        values['arm_local_error'] = max(values['arm_local_error'], max(
            max(abs(a-b) for ar,br in zip(original_arms[name],rider.pose.bones[name].matrix_basis) for a,b in zip(ar,br)) for name in arms))
        tree = BVHTree.FromObject(body,bpy.context.evaluated_depsgraph_get())
        inverse = body.matrix_world.inverted()
        for side,mesh in reins.items():
            points = evaluated_points(mesh)
            actual = sum((points[i] for i in rings[side]),Vector())/len(rings[side])
            grip = composite.bone_point(rider,'Bip01 Hand.'+side).lerp(composite.bone_point(rider,'Bip01 Finger1.'+side),.65)
            values['grip_error'] = max(values['grip_error'],(actual-grip).length)
            hand = hands[side]
            hand_tree = BVHTree.FromObject(hand,bpy.context.evaluated_depsgraph_get())
            signed = []
            for index in rings[side]:
                p = hand.matrix_world.inverted()@points[index]
                near,normal,_,_ = hand_tree.find_nearest(p)
                signed.append((p-near).dot(normal))
            values['hand_separation'] = max(values['hand_separation'],min(signed))
            bit = composite.bone_point(horse,'Reins_Bn_Head_'+side)
            for point in points:
                if (point-bit).length < 4: continue
                local = inverse@point
                near,normal,_,_ = tree.find_nearest(local)
                values['body_clearance'] = min(values['body_clearance'],(local-near).dot(normal))
        values['samples'] += 1

    def empty():
        return dict(support_error=0,horse_foot_error=0,arm_local_error=0,grip_error=0,
                    hand_separation=0,body_clearance=1e9,samples=0)

    for gait,file in gait_files.items():
        paths = [source/'drivables/hap_horse'/file,
                 source/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')]
        bases[gait] = [composite.import_kf(actor,str(path),sample_fps=960) for actor,path in zip(actors,paths)]
        modes = ('Neutral','Drive','Brake','Recovery') if gait == 'Idle' else ('Neutral','Drive','Brake')
        for mode in modes:
            actions[gait,mode] = [composite.import_kf(actor,str(work/'staged/meshes/drivables/hap_horse/life'/
                (kind+'_'+gait+'_'+mode+'.kf')),sample_fps=960) for actor,kind in zip(actors,('horse','rider'))]
            values = empty()
            count = 120 if gait == 'Idle' else 32
            for index in range(count+1):
                base,poses = merged(gait,mode,index/count)
                inspect(values,base,poses)
            measured[gait+'_'+mode] = values
            print('LIFE READBACK',gait,mode,values,flush=True)
        values = empty()
        for index in range(16):
            pairs = [merged(gait,mode,index/16) for mode in modes]
            for weights in ([.5,.5,0],[.5,0,.5],[0,.5,.5]) if gait != 'Idle' else (
                    [.5,.5,0,0],[.5,0,.5,0],[.5,0,0,.5],[0,.25,.25,.5]):
                poses = [blend([pair[1][kind] for pair in pairs],weights) for kind in range(2)]
                inspect(values,pairs[0][0],poses)
        measured[gait+'_blends'] = values
        print('LIFE BLENDS',gait,values,flush=True)
    for turn in ('CanterLeft','CanterRight'):
        values = empty()
        for index in range(16):
            for strength in (.25,.5,.75):
                entries = [merged(gait,mode,index/16) for gait in ('Canter',turn) for mode in ('Neutral','Drive','Brake')]
                for balance in (-.5,.5):
                    modes = [1-abs(balance),max(balance,0),max(-balance,0)]
                    weights = [curve*mode for curve in (1-strength,strength) for mode in modes]
                    base = [blend([entries[0][0][kind],entries[3][0][kind]],[1-strength,strength]) for kind in range(2)]
                    poses = [blend([entry[1][kind] for entry in entries],weights) for kind in range(2)]
                    inspect(values,base,poses)
        measured[turn+'_curve_blends'] = values
        print('LIFE CURVE BLENDS',turn,values,flush=True)
    (work/'roundtrip.json').write_text(json.dumps(measured,indent=2)+'\n')
    for gait,mode,phase in [('Idle','Neutral',.35),('Idle','Recovery',.62),('Idle','Brake',.35),('Canter','Brake',.25)]:
        _,poses = merged(gait,mode,phase)
        put(poses)
        for view in ('side','front'):
            camera_at(bpy.context.scene.camera,view)
            bpy.context.scene.render.resolution_percentage = 65
            bpy.context.scene.render.filepath = str(work/'inspection'/(gait+'_'+mode+'_'+view+'.png'))
            bpy.ops.render.render(write_still=True)
    assert all(row['support_error'] < .03 and row['horse_foot_error'] < .03 and row['arm_local_error'] < .003
               and row['hand_separation'] < .05 and row['body_clearance'] > 0 for row in measured.values())
    assert all(row['grip_error'] < .1 for name,row in measured.items() if not name.endswith('blends'))
    print('LIFE NATIVE READBACK PASS',flush=True)


if __name__ == '__main__': main()
