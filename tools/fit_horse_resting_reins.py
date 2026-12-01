"""Fit one resting rein pose against every ordinary gait, without runtime solving."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from horse_riding_posture_study import evaluated_points
from horse_motion_asset_fit import local_transforms
from fit_horse_mounted_reins import position_bone,rigid_ring


def main():
    install()
    work=ROOT/'build/horse-motion-implementation'
    bpy.ops.wm.open_mainfile(filepath=str(work/'reins/fitted.blend'))
    horse=bpy.data.objects['Horse'];body=bpy.data.objects['Horse Body']
    reins={side:bpy.data.objects['Mounted Reins '+side] for side in ('L','R')}
    report=json.loads((work/'reins/report.json').read_text())
    poses={}
    for gait,entry in report.items():
        path=work/'full-staged/meshes/drivables/hap_horse'/entry['horse_clip']
        action=composite.import_kf(horse,str(path),sample_fps=120)
        start,end=composite.frame_range(action)
        poses[gait]=[composite.sample_basis(horse,action,start+(end-start)*i/32) for i in range(32)]
    #grip offsets are the exact bind-space ring offsets from the native mesh
    from mathutils import Matrix
    for bone in horse.pose.bones:bone.matrix_basis=Matrix.Identity(4)
    bpy.context.view_layer.update()
    offsets={side:rigid_ring(mesh,horse,'DrvHorseReinGrip'+side)[1] for side,mesh in reins.items()}
    trials=[]
    for spread in (8,12,16,20,24):
        composite.apply_basis(horse,poses['Idle'][0])
        for side in ('L','R'):
            matrix=horse.matrix_world@horse.pose.bones['Reins_Bn_Hand_'+side].matrix
            grip=matrix.translation+Vector((-spread if side=='L' else spread,0,-5))
            position_bone(horse,'DrvHorseReinGrip'+side,matrix.to_3x3(),grip,offsets[side])
            matrix=horse.matrix_world@horse.pose.bones['Reins_Bn_Neck_'+side].matrix
            guide=matrix.translation+Vector((-spread if side=='L' else spread,0,0))
            position_bone(horse,'DrvHorseReinGuide'+side,matrix.to_3x3(),guide,Vector())
        bpy.context.view_layer.update()
        rest={bone.name:bone.matrix_basis.copy() for bone in horse.pose.bones if bone.name.startswith('DrvHorseRein')}
        transforms={name:value for name,value in local_transforms(horse).items() if name.startswith('DrvHorseRein')}
        minimum=1e9;worst=None
        for gait,samples in poses.items():
            for frame,pose in enumerate(samples):
                composite.apply_basis(horse,{**pose,**rest})
                bvh=BVHTree.FromObject(body,bpy.context.evaluated_depsgraph_get())
                inverse=body.matrix_world.inverted()
                for side,mesh in reins.items():
                    bit=composite.bone_point(horse,'Reins_Bn_Head_'+side)
                    for vertex,point in enumerate(evaluated_points(mesh)):
                        if (point-bit).length<4:continue
                        local=inverse@point
                        nearest,normal,face,distance=bvh.find_nearest(local)
                        signed=(local-nearest).dot(normal)
                        if signed<minimum:
                            minimum=signed;worst={'gait':gait,'phase':frame/32,'side':side,'vertex':vertex,'point':list(point)}
        trial={'spread':spread,'clearance':minimum,'worst':worst};trials.append(trial)
        print('RESTING REIN FIT',trial,flush=True)
        if minimum>.25:
            rows=[{'time':time,'horse':transforms} for time in (0,1)]
            (work/'reins/Stowed.json').write_text(json.dumps(rows,separators=(',',':'))+'\n')
            (work/'reins/resting-fit.json').write_text(json.dumps(trials,indent=2)+'\n')
            print('RESTING REIN FIT PASS',flush=True)
            return
    (work/'reins/resting-fit.json').write_text(json.dumps(trials,indent=2)+'\n')
    raise AssertionError('no resting pose cleared the ordinary gait sample set')


if __name__=='__main__':main()
