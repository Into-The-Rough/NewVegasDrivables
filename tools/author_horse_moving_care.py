"""Author an isolated, skinned trot-care study; never touch deployed assets."""
import configparser
import hashlib
import json
import math
import shutil
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/horse-moving-care'
FITTED = ROOT / 'build/horse-motion-implementation/reins/fitted.blend'
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as comp
from horse_motion_import import install
from horse_riding_preview_frame import SaddleFrame, node_matrix
from horse_riding_posture_study import evaluated_points
from horse_affinity_scene import surface, snapshot, smooth, fit_wrist_skin
from build_pogo_rider_kf import solve_chain, set_global_rotation
from horse_motion_asset_fit import local_transforms
from render_horse_motion_studies import bake
from fit_horse_mounted_reins import position_bone, clear_neck

HORSE_KF = ROOT / 'mod/meshes/drivables/hap_horse/locomotion/mtfastforward.kf'
RIDER_KF = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Trot.kf'
DURATION, FPS, STRIDE = 3.2, 60, .8


class Study:
    def __init__(self):
        WORK.mkdir(parents=True, exist_ok=True)
        source = WORK / 'source-fitted.blend'
        if not source.exists():
            shutil.copyfile(FITTED, source)
        bpy.ops.wm.open_mainfile(filepath=str(source))
        install()
        self.horse, self.rider = bpy.data.objects['Horse'], bpy.data.objects['Rider']
        self.body, self.hand = bpy.data.objects['Horse Body'], bpy.data.objects['RightHand:0']
        old_saddle=bpy.data.objects['Saddle']
        materials=list(old_saddle.data.materials)
        comp.select_only(self.horse)
        before=set(bpy.context.scene.objects)
        bpy.ops.import_scene.nif(filepath=str(ROOT/'mod/meshes/drivables/hap_horse/horse_creature.nif'),
            process='GEOMETRY_ONLY',animation=False,scale_correction=1.0)
        created=[o for o in bpy.context.scene.objects if o not in before]
        saddle=next(o for o in created if o.type=='MESH' and o.name.startswith('Saddle'))
        for obj in created:
            if obj!=saddle: bpy.data.objects.remove(obj,do_unlink=True)
        bpy.data.objects.remove(old_saddle,do_unlink=True)
        saddle.name='Saddle';saddle.data.materials.clear()
        for mat in materials: saddle.data.materials.append(mat)
        for obj in bpy.context.scene.objects:
            if obj.type == 'MESH' and ('meat' in obj.name.lower() or obj.name.startswith(('BSBound', 'Tether', 'PipBoyOn'))):
                obj.hide_render = True
                obj.hide_set(True)
        for actor in (self.horse, self.rider):
            actor.animation_data_clear()
            actor.animation_data_create()
            actor.matrix_world = Matrix.Identity(4)
        idle = comp.import_kf(self.horse, str(ROOT/'mod/meshes/drivables/hap_horse/mtidle.kf'))
        comp.apply_basis(self.horse, comp.sample_basis(self.horse, idle, comp.frame_range(idle)[0]))
        config = configparser.ConfigParser(interpolation=None, strict=False)
        config.read(ROOT/'config/NewVegasDrivables.ini')
        self.attachment = SaddleFrame(node_matrix(self.horse, 'DrvHorseSaddle'), config['Vehicle21'])
        self.actions = [comp.import_kf(actor, str(path)) for actor, path in zip((self.horse,self.rider),(HORSE_KF,RIDER_KF))]
        comp.apply_basis(self.horse, comp.sample_basis(self.horse,self.actions[0],comp.frame_range(self.actions[0])[0]))
        self.root_origin = self.horse.pose.bones['Bip01 NonAccum'].head.copy()
        self.base(0)
        self.rein=bpy.data.objects['Mounted Reins R']
        grip=self.horse.matrix_world@self.horse.pose.bones['DrvHorseReinGripR'].matrix
        points=evaluated_points(self.rein)
        group=self.rein.vertex_groups['DrvHorseReinGripR'].index
        rigid=[v.index for v in self.rein.data.vertices if any(g.group==group and g.weight>.999 for g in v.groups)]
        self.grip_indices=sorted(rigid,key=lambda i:(points[i]-grip.translation).length)[:4]
        self.grip_offset=sum((grip.inverted()@points[i] for i in self.grip_indices),Vector())/4
        self.palm_frame, self.palm_local, self.palm_normal = self.find_palm()
        points = evaluated_points(self.body)
        self.patch_faces = [tuple(p.vertices) for p in self.body.data.polygons
            if all(points[i].x > 1 and 22 < points[i].y < 52 and 102 < points[i].z < 132 for i in p.vertices)]
        patch = BVHTree.FromPolygons(points,self.patch_faces)
        shoulder = self.rider.matrix_world @ self.rider.pose.bones['Bip01 UpperArm.R'].head
        self.spot,self.normal,self.face,_ = patch.find_nearest(shoulder)
        self.triangle = self.patch_faces[self.face]
        from mathutils.geometry import barycentric_transform
        a,b,c = [points[i] for i in self.triangle]
        self.bary = barycentric_transform(self.spot,a,b,c,Vector((1,0,0)),Vector((0,1,0)),Vector((0,0,1)))

    def base(self, time):
        phase = (time / STRIDE) % 1
        poses = []
        for actor, action in zip((self.horse,self.rider), self.actions):
            start, end = comp.frame_range(action)
            poses.append(comp.sample_basis(actor, action, start + phase*(end-start)))
        for actor, pose in zip((self.horse,self.rider), poses):
            comp.apply_basis(actor, pose)
        shift = self.horse.pose.bones['Bip01 NonAccum'].head.y - self.root_origin.y
        self.horse.matrix_world = Matrix.Translation(Vector((0,-shift,0)))
        self.attachment.place_rider(self.rider,node_matrix(self.horse,'DrvHorseSaddle'))
        bpy.context.view_layer.update()
        return poses

    def find_palm(self):
        actor = self.rider
        hand = actor.pose.bones['Bip01 Hand.R']
        fingers = [actor.pose.bones[f'Bip01 Finger{i}.R'].head.copy() for i in range(1,5)]
        up = (sum(fingers, Vector())/4-hand.head).normalized()
        across = fingers[0]-fingers[3]
        across = (across-up*up.dot(across)).normalized()
        dorsal = up.cross(across)
        centre = actor.matrix_world @ (hand.head + (sum(fingers,Vector())/4-hand.head)*.58)
        ray = actor.matrix_world.to_3x3() @ dorsal
        palm, normal, face, _ = surface(self.hand).ray_cast(centre-ray*12,ray,24)
        if palm is None:
            raise ValueError('actual right-palm ray missed')
        inverse = (actor.matrix_world @ hand.matrix).inverted()
        local = inverse @ palm
        normal_local = inverse.to_3x3() @ normal
        up_local = hand.matrix.to_3x3().inverted() @ up
        up_local = (up_local-normal_local*up_local.dot(normal_local)).normalized()
        frame = Matrix((up_local,normal_local.cross(up_local),normal_local)).transposed()
        return frame, local, normal_local

    def probe(self):
        rows = []
        for time in (0,.2,.4,.6):
            self.base(time)
            row = {'time': time,'rider':{},'horse':{}}
            for kind,actor,names in [('rider',self.rider,['Bip01 UpperArm.R','Bip01 Forearm.R','Bip01 Hand.R','Bip01 Hand.L']),
                                     ('horse',self.horse,['Bip01 Neck','Bip01 Neck1','Bip01 Neck2','Bip01 Head'])]:
                row[kind] = {n:list(actor.matrix_world@actor.pose.bones[n].head) for n in names}
            rows.append(row)
        self.base(0)
        points = evaluated_points(self.body)
        report={'phases':rows,'palm_local':list(self.palm_local),'palm_normal':list(self.palm_normal),
                'spot':list(self.spot),'normal':list(self.normal),'patch_faces':self.patch_faces,
                'neck_points':[(i,list(v)) for i,v in enumerate(points) if v.x>0 and 35<v.y<70 and 80<v.z<120]}
        (WORK/'probe.json').write_text(json.dumps(report,indent=2)+'\n')
        bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'probe.blend'))
        print('MOVING_CARE_PROBE',json.dumps(rows))

    def candidate(self,time):
        hp,rp = self.base(time)
        base_grip=self.horse.matrix_world@self.horse.pose.bones['DrvHorseReinGripR'].matrix
        horse_matrix,placement = self.horse.matrix_world.copy(),self.rider.matrix_world.copy()
        rider = self.rider
        hand = rider.pose.bones['Bip01 Hand.R']
        base_wrist,base_elbow = hand.head.copy(),rider.pose.bones['Bip01 Forearm.R'].head.copy()
        base_rotation = hand.matrix.to_quaternion()
        relative_hand = rider.pose.bones['Bip01 Forearm.R'].matrix.to_3x3().inverted() @ hand.matrix.to_3x3()
        left_hand=rider.pose.bones['Bip01 Hand.L']
        left_wrist,left_rotation,left_elbow=left_hand.head.copy(),left_hand.matrix.to_3x3().copy(),rider.pose.bones['Bip01 Forearm.L'].head.copy()
        reach = smooth((time-.16)/.74)*(1-smooth((time-2.18)/.86))
        for name,angle in [('Bip01 Spine1',-9),('Bip01 Spine2',-6)]:
            bone=rider.pose.bones[name]
            world_rotation=placement.to_3x3()
            delta=Matrix.Rotation(math.radians(angle)*reach,3,'X')
            set_global_rotation(bone,world_rotation.inverted()@delta@world_rotation@bone.matrix.to_3x3())
            bpy.context.view_layer.update()
        clavicle=rider.pose.bones['Bip01 Clavicle.R']
        world_rotation=placement.to_3x3()
        delta=Matrix.Rotation(math.radians(5)*reach,3,'Z') @ Matrix.Rotation(math.radians(2)*reach,3,'Y')
        set_global_rotation(clavicle,world_rotation.inverted()@delta@world_rotation@clavicle.matrix.to_3x3())
        bpy.context.view_layer.update()
        shoulder=placement@rider.pose.bones['Bip01 UpperArm.R'].head
        vertices = evaluated_points(self.body)
        a,b,c = [vertices[i] for i in self.triangle]
        stroke = math.sin(2*math.pi*(time-.9)/1.25)*.12 if .9<=time<=2.15 else 0
        bary = self.bary.lerp(Vector((1/3,1/3,1/3)),.2+stroke)
        target = a*bary.x+b*bary.y+c*bary.z
        normal = (b-a).cross(c-a).normalized()
        toward = target-shoulder
        up = (toward-normal*toward.dot(normal)).normalized()
        rotation = placement.to_3x3().inverted() @ Matrix((up,(-normal).cross(up),-normal)).transposed() @ self.palm_frame.transposed()
        clearance = 1.6 + 5*(1-smooth((time-.6)/.3)) + 6*smooth((time-2.18)/.25)*(1-smooth((time-2.6)/.5))
        contact = target+normal*clearance
        wrist = placement.inverted() @ contact - rotation @ self.palm_local
        wrist = base_wrist.lerp(wrist,reach)
        wrist += placement.to_3x3().inverted() @ normal * (7*math.sin(math.pi*reach)**2)
        pole_world = shoulder + Vector((25,7,-18))
        pole = base_elbow.lerp(placement.inverted()@pole_world,reach)
        length = (rider.pose.bones['Bip01 Forearm.R'].head-rider.pose.bones['Bip01 UpperArm.R'].head).length + (hand.head-rider.pose.bones['Bip01 Forearm.R'].head).length
        ratio = (wrist-rider.pose.bones['Bip01 UpperArm.R'].head).length/length
        if ratio > 1.01:
            raise ValueError(f'no natural reach at {time:.3f}s: {ratio:.5f}; shoulder={list(shoulder)}, wrist={list(placement@wrist)}, target={list(target)}')
        solve_chain(rider,'Bip01 UpperArm.R','Bip01 Forearm.R','Bip01 Hand.R',wrist,pole)
        goal = base_rotation.slerp(rotation.to_quaternion(),reach)
        set_global_rotation(hand,goal.to_matrix())
        bpy.context.view_layer.update()
        fit_wrist_skin(rider,relative_hand)
        for bone in rider.pose.bones:
            if bone.name.startswith(('Bip01 Finger','Bip01 Thumb')) and bone.name.endswith('.R'):
                p,q,s=rp[bone.name].decompose()
                opening=.9 if 'Finger' in bone.name else .6
                bone.matrix_basis=Matrix.LocRotScale(p,q.slerp(Quaternion((1,0,0,0)),reach*opening),s)
        bpy.context.view_layer.update()
        thumb=rider.pose.bones['Bip01 Thumb1.R']
        tip=rider.pose.bones['Bip01 Thumb12.R'].tail
        index=rider.pose.bones['Bip01 Finger11.R'].head
        desired=index+placement.to_3x3().inverted()@normal*1.7
        delta=(tip-thumb.head).rotation_difference(desired-thumb.head)
        rotation=thumb.matrix.to_quaternion()
        set_global_rotation(thumb,rotation.slerp(delta@rotation,reach).to_matrix())
        solve_chain(rider,'Bip01 UpperArm.L','Bip01 Forearm.L','Bip01 Hand.L',left_wrist,left_elbow)
        set_global_rotation(left_hand,left_rotation)
        bpy.context.view_layer.update()
        pinch=placement@(rider.pose.bones['Bip01 Thumb12.R'].tail.lerp(rider.pose.bones['Bip01 Finger11.R'].head,.5))
        grip=(base_grip@self.grip_offset).lerp(pinch+normal*1.5,reach)
        rotation=base_grip.to_3x3()
        position_bone(self.horse,'DrvHorseReinGripR',rotation,grip,self.grip_offset)
        bit=self.horse.matrix_world@self.horse.pose.bones['Reins_Bn_Head_R'].head
        guide=self.horse.pose.bones['DrvHorseReinGuideR']
        current=self.horse.matrix_world@guide.matrix
        desired=bit.lerp(grip,.5)+Vector((8,0,-3))
        guide_rotation=Matrix.Rotation(math.radians(50)*reach,3,'X')@current.to_3x3()
        position_bone(self.horse,guide.name,guide_rotation,current.translation.lerp(desired,reach),Vector())
        bpy.context.view_layer.update()
        if reach>.001:
            clear_neck(self.horse,self.rein,self.body,'R',bit)
        actual = placement @ hand.matrix @ self.palm_local
        return {'horse_base':hp,'rider_base':rp,'horse':snapshot(self.horse),'rider':snapshot(rider),
            'horse_matrix':horse_matrix,'rider_matrix':placement,'target':list(target),'normal':list(normal),
            'palm':list(actual),'reach':ratio,'weight':reach,'wrist_excursion':(hand.head-base_wrist).length,
            'fit_error':(actual-contact).length if .9<=time<=2.18 else None}

    def build(self):
        samples = []
        baked = {name:[] for name in ('horse_base','rider_base','horse','rider')}
        max_excursion,max_reach,fit_error = 0,0,0
        for index in range(round(DURATION*FPS)+1):
            time = index/FPS
            row = self.candidate(time)
            frame = index+1
            for key in baked:
                baked[key].append((frame,row[key.split('_')[0]+'_matrix'].copy(),row[key]))
            maximum = row['fit_error']
            max_excursion,max_reach = max(max_excursion,row['wrist_excursion']),max(max_reach,row['reach'])
            if maximum is not None: fit_error=max(fit_error,maximum)
            samples.append({'time':time,'horse':local_transforms(self.horse),'rider':local_transforms(self.rider),
                'target':row['target'],'normal':row['normal'],'palm':row['palm'],'reach_fraction':row['reach']})
            if index%30==0: print('MOVING_CARE_SAMPLE',index,'reach',row['reach'],'excursion',row['wrist_excursion'],flush=True)
        names={'horse_base':'MC_Horse_Trot_Base','rider_base':'MC_Rider_Trot_Base',
               'horse':'MC_Horse_Trot_Care','rider':'MC_Rider_Trot_Care'}
        actions={key:bake(self.horse if key.startswith('horse') else self.rider,name,baked[key]) for key,name in names.items()}
        self.horse.animation_data.action,self.rider.animation_data.action=actions['horse'],actions['rider']
        scene=bpy.context.scene
        scene.name='MovingCareTrot'
        scene.frame_start,scene.frame_end,scene.render.fps=1,round(DURATION*FPS)+1,FPS
        scene['moving_care_scope']='offline trot contact with upper-spine lean, left-arm grip compensation and right-rein companion tracks; no native playback or arbitrary gait-phase start claim'
        scene['game_units_per_blender_unit']=1.0
        scene.frame_set(91)
        scene.render.engine='BLENDER_WORKBENCH'
        scene.display.shading.color_type='MATERIAL'
        scene.render.resolution_x,scene.render.resolution_y,scene.render.resolution_percentage=1000,900,100
        camera=scene.camera
        camera.location=(290,-65,165)
        camera.data.type='ORTHO';camera.data.ortho_scale=220
        comp.look_at(camera,Vector((0,15,94)))
        scene.render.image_settings.file_format='PNG'
        scene.render.filepath=str(WORK/'authoring-contact.png')
        sources=([WORK/'source-fitted.blend',HORSE_KF,RIDER_KF,ROOT/'mod/meshes/drivables/hap_horse/horse_creature.nif',
            ROOT/'mod/meshes/drivables/hap_horse/skeleton.nif',ROOT/'config/NewVegasDrivables.ini',Path(__file__)]+
            [ROOT/'tools'/name for name in ('horse_riding_preview_frame.py','horse_affinity_scene.py','build_pogo_rider_kf.py',
                'fit_horse_mounted_reins.py','horse_motion_asset_fit.py','horse_motion_import.py','render_horse_motion_studies.py')])
        report={'scope':scene['moving_care_scope'],'duration':DURATION,'fps':FPS,'frames':[1,scene.frame_end],
            'gait':'Trot','gait_seconds':STRIDE,'start_phase':0,'native_gait_frequency':1,'actions':names,
            'units':'1 Blender unit per game unit; native quaternion wxyz',
            'preview_accumulation':'subtract native Bip01 NonAccum forward Y from horse object; identical compensation and accepted SaddleFrame on both variants',
            'horse_mask':['DrvHorseReinGripR','DrvHorseReinGuideR'],
            'rider_mask':['Bip01 Spine1','Bip01 Spine2','Bip01 R Clavicle','Bip01 R UpperArm','Bip01 R Forearm','Bip01 R Hand','Bip01 R ForeTwist',
                          'Bip01 L UpperArm','Bip01 L Forearm','Bip01 L Hand']+
                         ['Bip01 R '+bone.name[6:-2] for bone in self.rider.pose.bones if bone.name.startswith(('Bip01 Finger','Bip01 Thumb')) and bone.name.endswith('.R')],
            'torso_degrees':{'Spine1':9,'Spine2':6},
            'right_rein':'held loosely between thumb and index; grip ring sits 1.5 game units toward the outside palm normal to clear the source strip behind the ring; dedicated right grip/guide companion tracks, left rein unchanged',
            'contact':{'interval':[.9,2.18],'mesh':self.body.name,'triangle':self.triangle,'barycentric':list(self.bary),
                'palm_mesh':self.hand.name,'palm_hand_local':list(self.palm_local),'palm_normal_hand_local':list(self.palm_normal),
                'separation':1.6,'max_solver_residual':fit_error,'max_arm_reach_fraction':max_reach,'max_wrist_excursion':max_excursion},
            'input_provenance':[{'path':p.relative_to(ROOT).as_posix(),'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p in sources],
            'limitations':['One male body, level ground, gait phase zero and frequency1 only.',
                'Runtime requires independent3.2s gesture clock and matching ongoing trot phase; existing0.8s wrapping wrist clock is incompatible.',
                'Actual skin penetration, tack clearance and release still require independent sweep and visual review.'],
            'samples':samples}
        (WORK/'authoring.json').write_text(json.dumps(report,separators=(',',':'))+'\n')
        for action in list(bpy.data.actions):
            if action not in actions.values():
                bpy.data.actions.remove(action)
        bpy.ops.outliner.orphans_purge(do_recursive=True)
        bpy.ops.file.pack_all()
        bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'moving-care-trot.blend'))
        bpy.ops.render.render(write_still=True)
        print('MOVING_CARE_AUTHORED',json.dumps(report['contact']),flush=True)


def inspect():
    WORK.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(FITTED))
    report = {'objects': [], 'bones': {}, 'scene': {}}
    scene = bpy.context.scene
    report['scene'] = {'fps': scene.render.fps, 'scale': scene.niftools_scene.scale_correction}
    for obj in scene.objects:
        report['objects'].append({'name': obj.name, 'type': obj.type,
            'vertices': len(obj.data.vertices) if obj.type == 'MESH' else 0,
            'parent': obj.parent.name if obj.parent else None,
            'modifiers': [(m.type, m.object.name if m.type == 'ARMATURE' and m.object else None) for m in obj.modifiers],
            'hidden': obj.hide_render, 'scale': list(obj.scale),
            'custom': {str(k): str(v) for k, v in obj.items()}})
        if obj.type == 'ARMATURE':
            report['bones'][obj.name] = {b.name: list(b.head) for b in obj.pose.bones}
    (WORK / 'inspection.json').write_text(json.dumps(report, indent=2) + '\n')
    print('MOVING_CARE_INSPECT', str(WORK / 'inspection.json'))


if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else []
    if '--inspect' in args:
        inspect()
    elif '--probe' in args:
        Study().probe()
    else:
        Study().build()
