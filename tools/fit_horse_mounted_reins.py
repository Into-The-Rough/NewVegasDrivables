"""Bake paired hand grips into dedicated horse rein bones, using the native mesh."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from horse_motion_sources import SOURCE
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare
from horse_riding_preview_frame import node_matrix
from horse_riding_posture_study import evaluated_points
from horse_motion_asset_fit import local_transforms
from horse_motion_import import install
from fit_horse_shared_tack import GAITS


def add_bones(horse):
    composite.select_only(horse)
    bpy.ops.object.mode_set(mode='EDIT')
    for side in ('L','R'):
        for kind,source in (('Grip','Hand'),('Guide','Neck')):
            original = horse.data.edit_bones['Reins_Bn_'+source+'_'+side]
            bone = horse.data.edit_bones.new('DrvHorseRein'+kind+side)
            bone.matrix = original.matrix.copy()
            bone.length = original.length
            bone.parent = original.parent
    bpy.ops.object.mode_set(mode='OBJECT')


def import_reins(horse,path):
    composite.select_only(horse)
    before = set(bpy.context.scene.objects)
    bpy.ops.import_scene.nif(filepath=str(path),process='GEOMETRY_ONLY',animation=False,scale_correction=1.0)
    created = set(bpy.context.scene.objects)-before
    result = {}
    for obj in created:
        if obj.type=='MESH' and obj.name.startswith('Mounted Reins '):
            side = obj.name.split(' ')[2][0]
            result[side] = obj
            obj.hide_render = False
            obj.hide_set(False)
        else:
            bpy.data.objects.remove(obj,do_unlink=True)
    assert set(result)=={'L','R'}
    return result


def rigid_ring(mesh,horse,bone_name):
    group = mesh.vertex_groups[bone_name].index
    inverse = (horse.matrix_world@horse.pose.bones[bone_name].matrix).inverted()
    candidates = {}
    for vertex in mesh.data.vertices:
        if any(g.group==group and g.weight>.999 for g in vertex.groups):
            point = inverse@mesh.matrix_world@vertex.co
            candidates.setdefault(tuple(round(v,4) for v in point),(vertex.index,point))
    nearest = sorted(candidates.values(),key=lambda item:item[1].length)[:4]
    assert len(nearest)==4
    return [index for index,point in nearest],sum((point for index,point in nearest),Vector())/4


def position_bone(horse,name,rotation,point,offset):
    matrix = rotation.to_4x4()
    matrix.translation = point-rotation@offset
    horse.pose.bones[name].matrix = horse.matrix_world.inverted()@matrix


def clear_neck(horse,mesh,body,side,bit):
    bvh=BVHTree.FromObject(body,bpy.context.evaluated_depsgraph_get())
    inverse=body.matrix_world.inverted()
    group=mesh.vertex_groups['DrvHorseReinGuide'+side].index
    influence=[next((g.weight for g in v.groups if g.group==group),0) for v in mesh.data.vertices]
    bone=horse.pose.bones['DrvHorseReinGuide'+side]
    start=bone.matrix.translation.copy()
    minimum=0
    for iteration in range(12):
        worst=None
        for i,point in enumerate(evaluated_points(mesh)):
            if (point-bit).length<4: continue
            local=inverse@point
            nearest,normal,face,distance=bvh.find_nearest(local)
            signed=(local-nearest).dot(normal)
            if worst is None or signed<worst[0]:worst=(signed,normal,i)
        minimum,normal,index=worst
        if minimum>=1 or influence[index]<.02:break
        shift=horse.matrix_world.to_3x3().inverted()@body.matrix_world.to_3x3()@normal
        shift*=min(8,(1-minimum)/influence[index])
        matrix=bone.matrix.copy()
        desired=matrix.translation+shift-start
        if desired.length>20:desired*=20/desired.length
        matrix.translation=start+desired
        bone.matrix=matrix
        bpy.context.view_layer.update()
    return minimum,(bone.matrix.translation-start).length


def main():
    install()
    work = ROOT/'build/horse-motion-implementation'
    staged = work/'full-staged/meshes'
    output = work/'reins'
    output.mkdir(parents=True,exist_ok=True)
    horse,rider,unused,attachment,supports,paths = prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    supports.key.value = 1
    add_bones(horse)
    for actor in (horse,rider):
        for bone in actor.pose.bones:
            bone.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()
    reins = import_reins(horse,staged/'drivables/hap_horse/horse_creature.nif')
    grip_rings = {side:rigid_ring(mesh,horse,'DrvHorseReinGrip'+side) for side,mesh in reins.items()}
    grip_rest = {side:(horse.matrix_world@horse.pose.bones['DrvHorseReinGrip'+side].matrix).to_3x3() for side in reins}
    gaits = {'Canter':'locomotion/mtdodgeforward','CanterLeft':'locomotion/mtjumploopleft',
             'CanterRight':'locomotion/mtjumploopright',**GAITS}
    correction,report = {},{}
    stowed = None
    for gait,file in gaits.items():
        hp = staged/'drivables/hap_horse'/(file+'.kf')
        if not hp.exists(): hp = SOURCE/'meshes/drivables/hap_horse'/(file+'.kf')
        rp = staged/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
        actions = [composite.import_kf(horse,str(hp),sample_fps=120),composite.import_kf(rider,str(rp),sample_fps=120)]
        start,end = composite.frame_range(actions[0])
        count = round((end-start)*8)
        if gait=='Idle':
            composite.apply_basis(horse,composite.sample_basis(horse,actions[0],start))
            for side in ('L','R'):
                original=horse.pose.bones['Reins_Bn_Hand_'+side]
                matrix=horse.matrix_world@original.matrix
                grip=matrix.translation+Vector((-8 if side=='L' else 8,0,-5))
                position_bone(horse,'DrvHorseReinGrip'+side,matrix.to_3x3(),grip,grip_rings[side][1])
                guide=horse.pose.bones['Reins_Bn_Neck_'+side]
                matrix=horse.matrix_world@guide.matrix
                point=matrix.translation+Vector((-8 if side=='L' else 8,0,0))
                position_bone(horse,'DrvHorseReinGuide'+side,matrix.to_3x3(),point,Vector())
                bpy.context.view_layer.update()
                clear_neck(horse,reins[side],bpy.data.objects['Horse Body'],side,
                           composite.bone_point(horse,'Reins_Bn_Head_'+side))
            stowed={name:pose for name,pose in local_transforms(horse).items() if name.startswith('DrvHorseRein')}
            (output/'Stowed.json').write_text(json.dumps([{'time':time,'horse':stowed} for time in (0,1)],separators=(',',':'))+'\n')
        rows,maximum,clearance,correction_distance = [],0,1e9,0
        for index in range(count+1):
            frame = start+(end-start)*(index%count)/count
            for actor,action in zip((horse,rider),actions):
                composite.apply_basis(actor,composite.sample_basis(actor,action,frame))
            attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
            for side in ('L','R'):
                hand = rider.matrix_world@rider.pose.bones['Bip01 Hand.'+side].matrix
                finger = composite.bone_point(rider,'Bip01 Finger1.'+side)
                grip = hand.translation.lerp(finger,.65)
                if side not in correction:
                    correction[side] = hand.to_3x3().inverted()@grip_rest[side]
                rotation = hand.to_3x3()@correction[side]
                position_bone(horse,'DrvHorseReinGrip'+side,rotation,grip,grip_rings[side][1])
                bit = composite.bone_point(horse,'Reins_Bn_Head_'+side)
                guide = bit.lerp(grip,.5)+Vector((-8 if side=='L' else 8,0,-3))
                guide_rotation = (horse.matrix_world@horse.pose.bones['Reins_Bn_Neck_'+side].matrix).to_3x3()
                position_bone(horse,'DrvHorseReinGuide'+side,guide_rotation,guide,Vector())
                bpy.context.view_layer.update()
                distance,adjustment = clear_neck(horse,reins[side],bpy.data.objects['Horse Body'],side,bit)
                clearance = min(clearance,distance)
                correction_distance = max(correction_distance,adjustment)
                points = evaluated_points(reins[side])
                actual = sum((points[i] for i in grip_rings[side][0]),Vector())/4
                maximum = max(maximum,(actual-grip).length)
            rows.append({'time':index/240,'horse':{name:pose for name,pose in local_transforms(horse).items() if name.startswith('DrvHorseRein')}})
        report[gait] = {'grip_contact':maximum,'body_clearance':clearance,'guide_correction':correction_distance,'samples':len(rows),'horse_clip':file+'.kf'}
        (output/(gait+'.json')).write_text(json.dumps(rows,separators=(',',':'))+'\n')
        print('REIN FIT',gait,report[gait],flush=True)
    (output/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    assert all(row['grip_contact']<.01 for row in report.values())
    bpy.ops.wm.save_as_mainfile(filepath=str(output/'fitted.blend'))
    print('REIN FIT PASS',flush=True)


if __name__=='__main__':
    main()
