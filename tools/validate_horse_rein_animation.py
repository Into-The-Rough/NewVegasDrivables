"""Reimport baked native reins and check actual mesh grips through paired motion."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Matrix,Vector
from mathutils.bvhtree import BVHTree

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from horse_riding_preview_frame import SaddleFrame,node_matrix
from horse_riding_posture_study import evaluated_points
from fit_horse_mounted_reins import rigid_ring
from render_horse_motion_studies import camera_at
from horse_canter_curves import Cycle,blend
from render_horse_canter_sequence import prepare


def main():
    install()
    w=ROOT/'build/horse-motion-implementation'
    rider_root=w/('arm-staged' if '--arm-staged' in sys.argv else 'full-staged')
    _,_,_,attachment,_,_ = prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    bpy.ops.wm.open_mainfile(filepath=str(w/'reins/fitted.blend'))
    horse,rider=bpy.data.objects['Horse'],bpy.data.objects['Rider']
    reins={side:bpy.data.objects['Mounted Reins '+side] for side in ('L','R')}
    hands={side:bpy.data.objects['LeftHand:0' if side=='L' else 'RightHand:0'] for side in ('L','R')}
    report=json.loads((w/'reins/report.json').read_text())
    for bone in horse.pose.bones:
        bone.matrix_basis=Matrix.Identity(4)
    bpy.context.view_layer.update()
    rings={side:rigid_ring(mesh,horse,'DrvHorseReinGrip'+side)[0] for side,mesh in reins.items()}
    body=bpy.data.objects['Horse Body']
    stow_action=composite.import_kf(horse,str(w/'full-staged/meshes/drivables/hap_horse/reins_stowed.kf'),sample_fps=120)
    stow_pose={name:pose for name,pose in composite.sample_basis(horse,stow_action,0).items() if name.startswith('DrvHorseRein')}
    cycles,measured={},{}
    for gait,entry in report.items():
        hp=w/'full-staged/meshes/drivables/hap_horse'/entry['horse_clip']
        rp=rider_root/'meshes/characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        actions=[composite.import_kf(horse,str(hp),sample_fps=120),composite.import_kf(rider,str(rp),sample_fps=120)]
        start,end=composite.frame_range(actions[0]);poses=[[],[]]
        values={'grip_contact':0,'hand_surface_signed':[1e9,-1e9],'hand_separation':0,'body_clearance':1e9,'stowed_clearance':1e9,'handoff_clearance':1e9,'worst_clearance':None}
        for index in range(65):
            for actor,act,samples in zip((horse,rider),actions,poses):
                pose=composite.sample_basis(actor,act,start+(end-start)*(index%64)/64)
                composite.apply_basis(actor,pose)
                if index<64:samples.append(pose)
            attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
            bvh=BVHTree.FromObject(body,bpy.context.evaluated_depsgraph_get())
            inverse=body.matrix_world.inverted()
            for side,mesh in reins.items():
                points=evaluated_points(mesh)
                hand=composite.bone_point(rider,'Bip01 Hand.'+side)
                finger=composite.bone_point(rider,'Bip01 Finger1.'+side)
                grip=hand.lerp(finger,.65)
                actual=sum((points[i] for i in rings[side]),Vector())/len(rings[side])
                values['grip_contact']=max(values['grip_contact'],(actual-grip).length)
                hand_mesh=hands[side]
                hand_tree=BVHTree.FromObject(hand_mesh,bpy.context.evaluated_depsgraph_get())
                hand_local=hand_mesh.matrix_world.inverted()@actual
                closest,normal,face,distance=hand_tree.find_nearest(hand_local)
                signed=(hand_local-closest).dot(normal)
                values['hand_surface_signed'][0]=min(values['hand_surface_signed'][0],signed)
                values['hand_surface_signed'][1]=max(values['hand_surface_signed'][1],signed)
                distances=[]
                for vertex in rings[side]:
                    local=hand_mesh.matrix_world.inverted()@points[vertex]
                    closest,normal,face,distance=hand_tree.find_nearest(local)
                    distances.append((local-closest).dot(normal))
                values['hand_separation']=max(values['hand_separation'],min(distances))
                bit=composite.bone_point(horse,'Reins_Bn_Head_'+side)
                for vertex,point in enumerate(points):
                    if (point-bit).length<4:continue
                    local=inverse@point
                    nearest,normal,face,distance=bvh.find_nearest(local)
                    signed=(local-nearest).dot(normal)
                    if signed<values['body_clearance']:
                        values['body_clearance']=signed
                        values['worst_clearance']={'phase':index/64,'side':side,'vertex':vertex,'point':list(point)}
            if index==0 and gait in ('Canter','Walk','Sprint'):
                for view in ('side','rear','front'):
                    camera_at(bpy.context.scene.camera,view)
                    bpy.context.scene.render.filepath=str(w/'reins/inspection'/f'{gait}-{view}.png')
                    bpy.ops.render.render(write_still=True)
            held_pose={bone.name:bone.matrix_basis.copy() for bone in horse.pose.bones}
            if index%8==0:
                for step in range(1,10):
                    composite.apply_basis(horse,blend([held_pose,{**held_pose,**stow_pose}],[1-step/10,step/10]))
                    for side,mesh in reins.items():
                        bit=composite.bone_point(horse,'Reins_Bn_Head_'+side)
                        for point in evaluated_points(mesh):
                            if (point-bit).length<4:continue
                            local=inverse@point
                            nearest,normal,face,distance=bvh.find_nearest(local)
                            values['handoff_clearance']=min(values['handoff_clearance'],(local-nearest).dot(normal))
            composite.apply_basis(horse,{**held_pose,**stow_pose})
            for side,mesh in reins.items():
                bit=composite.bone_point(horse,'Reins_Bn_Head_'+side)
                for point in evaluated_points(mesh):
                    if (point-bit).length<4:continue
                    local=inverse@point
                    nearest,normal,face,distance=bvh.find_nearest(local)
                    values['stowed_clearance']=min(values['stowed_clearance'],(local-nearest).dot(normal))
            if index==0 and gait=='Idle':
                camera_at(bpy.context.scene.camera,'side')
                bpy.context.scene.render.filepath=str(w/'reins/inspection/Stowed-side.png')
                bpy.ops.render.render(write_still=True)
        cycles[gait]=[Cycle.fitted(samples) for samples in poses]
        measured[gait]=values
        print('REIN READBACK',gait,values,flush=True)
    blends={}
    for first,second in [('Canter','CanterLeft'),('Canter','CanterRight'),('Trot','Canter'),('Canter','Gallop')]:
        worst=0
        hand_distance=[1e9,-1e9]
        hand_separation=0
        body_clearance=1e9
        for phase in range(16):
            for step in range(11):
                for kind,actor in enumerate((horse,rider)):
                    composite.apply_basis(actor,blend([cycles[first][kind].sample(phase/16),cycles[second][kind].sample(phase/16)],[1-step/10,step/10]))
                attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
                body_tree=BVHTree.FromObject(body,bpy.context.evaluated_depsgraph_get())
                body_inverse=body.matrix_world.inverted()
                for side,mesh in reins.items():
                    points=evaluated_points(mesh)
                    bit=composite.bone_point(horse,'Reins_Bn_Head_'+side)
                    for point in points:
                        if (point-bit).length<4:continue
                        local=body_inverse@point
                        near,normal,face,distance=body_tree.find_nearest(local)
                        body_clearance=min(body_clearance,(local-near).dot(normal))
                    actual=sum((points[i] for i in rings[side]),Vector())/len(rings[side])
                    grip=composite.bone_point(rider,'Bip01 Hand.'+side).lerp(composite.bone_point(rider,'Bip01 Finger1.'+side),.65)
                    worst=max(worst,(actual-grip).length)
                    hand_mesh=hands[side]
                    hand_tree=BVHTree.FromObject(hand_mesh,bpy.context.evaluated_depsgraph_get())
                    hand_local=hand_mesh.matrix_world.inverted()@actual
                    closest,normal,face,distance=hand_tree.find_nearest(hand_local)
                    signed=(hand_local-closest).dot(normal)
                    hand_distance[0]=min(hand_distance[0],signed)
                    hand_distance[1]=max(hand_distance[1],signed)
                    distances=[]
                    for vertex in rings[side]:
                        local=hand_mesh.matrix_world.inverted()@points[vertex]
                        closest,normal,face,distance=hand_tree.find_nearest(local)
                        distances.append((local-closest).dot(normal))
                    hand_separation=max(hand_separation,min(distances))
        blends[first+'-'+second]={'landmark_error':worst,'hand_surface_signed':hand_distance,'hand_separation':hand_separation,'body_clearance':body_clearance}
        print('REIN BLEND',first,second,blends[first+'-'+second],flush=True)
    (w/'reins-blends.json').write_text(json.dumps(blends,indent=2)+'\n')
    (w/'reins-roundtrip.json').write_text(json.dumps(measured,indent=2)+'\n')
    assert all(row['grip_contact']<.1 and row['hand_separation']<.05 and row['body_clearance']>0 and row['stowed_clearance']>0 and row['handoff_clearance']>0 for row in measured.values())
    assert max(row['hand_separation'] for row in blends.values())<.05
    assert min(row['body_clearance'] for row in blends.values())>0
    print('REIN ROUNDTRIP PASS',flush=True)


if __name__=='__main__':main()
