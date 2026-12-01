"""Author one isolated, skinned left-side contact study; never deploys assets."""
import hashlib
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from horse_affinity_scene import *
from horse_motion_asset_fit import local_transforms
from render_horse_motion_studies import bake


def build():
    WORK.mkdir(parents=True, exist_ok=True)
    horse, player, horse_meshes, player_meshes, horse_base, player_base = setup()
    placement = player.matrix_world.copy()
    body = next(o for o in horse_meshes if o.name == 'Horse Body')
    hand_mesh = next(o for o in player_meshes if o.get('affinity_role') == 'right_hand')
    rest_vertices = evaluated_points(body)
    patch_faces = [tuple(p.vertices) for p in body.data.polygons
                   if all(rest_vertices[i].x < -.5 and 94 < rest_vertices[i].y
                          and 98 < rest_vertices[i].z < 113 for i in p.vertices)]
    if not patch_faces:
        raise ValueError('muzzle patch has no surface triangles')
    tree = BVHTree.FromPolygons(rest_vertices, patch_faces)
    spot, normal, face, distance = tree.find_nearest(Vector((-8, 100, 102)))
    tri = patch_faces[face]
    from mathutils.geometry import barycentric_transform
    a, b, c = [rest_vertices[i] for i in tri]
    bary = barycentric_transform(spot, a, b, c, Vector((1,0,0)), Vector((0,1,0)), Vector((0,0,1)))
    hand = player.pose.bones['Bip01 Hand.R']
    fingers = [player.pose.bones[f'Bip01 Finger{i}.R'].head.copy() for i in range(1,5)]
    up = (sum(fingers, Vector())/4-hand.head).normalized()
    across = fingers[0]-fingers[3]
    across = (across-up*up.dot(across)).normalized()
    dorsal = up.cross(across)
    hand_reference = hand.matrix.to_3x3().copy()
    fore_reference = player.pose.bones['Bip01 Forearm.R'].matrix.to_3x3().copy()
    relative_hand = fore_reference.inverted() @ hand_reference
    wrist_reference = hand.head.copy()
    elbow_reference = player.pose.bones['Bip01 Forearm.R'].head.copy()
    centre = player.matrix_world @ (hand.head+(sum(fingers,Vector())/4-hand.head)*.58)
    world_normal = player.matrix_world.to_3x3() @ dorsal
    palm, palm_normal, palm_face, _ = surface(hand_mesh).ray_cast(centre-world_normal*12, world_normal, 24)
    if palm is None:
        raise ValueError('the anatomical palm ray missed the actual hand mesh')
    palm_local = (player.matrix_world@hand.matrix).inverted() @ palm
    palm_normal_local = (player.matrix_world@hand.matrix).to_3x3().inverted() @ palm_normal
    palm_up_local = hand.matrix.to_3x3().inverted() @ up
    palm_up_local = (palm_up_local-palm_normal_local*palm_up_local.dot(palm_normal_local)).normalized()
    palm_across_local = palm_normal_local.cross(palm_up_local)
    palm_frame = Matrix((palm_up_local,palm_across_local,palm_normal_local)).transposed()
    samples, horse_poses, player_poses, errors, reach_ratios = [], [], [], [], []
    contact_interval = (1.25, 2.35)
    separation = 2.9
    previous_goal = hand_reference.to_quaternion()
    for index in range(241):
        time = index/60
        comp.apply_basis(horse, horse_base)
        comp.apply_basis(player, player_base)
        player.matrix_world = placement
        reach = smooth((time-.38)/.87) * (1-smooth((time-2.35)/1.0))
        nuzzle = smooth((time-1.35)/.37)*(1-smooth((time-1.94)/.38))
        for bone, yaw, pitch in [('Bip01 Neck',4,-1), ('Bip01 Neck1',4,-2),
                                 ('Bip01 Neck2',4,-2), ('Bip01 Head',2,-1)]:
            rotate_world(horse, bone, yaw*reach + .6*nuzzle, 'Z')
            rotate_world(horse, bone, pitch*reach + .35*nuzzle, 'X')
        for bone, delay, degrees in [('Bip01 Ear L',0,-9), ('Bip01 Ear R',.14,5)]:
            ear = smooth((time-delay)/.55)*(1-smooth((time-2.6)/1.15))
            rotate_world(horse, bone, degrees*ear, 'Y')
        vertices = evaluated_points(body)
        a, b, c = [vertices[i] for i in tri]
        target = a*bary.x+b*bary.y+c*bary.z
        normal = (b-a).cross(c-a).normalized()
        if normal.x > 0:
            normal.negate()
        up = Vector((0,.75,.66))
        up = (up-normal*up.dot(normal)).normalized()
        across = (-normal).cross(up)
        desired = Matrix((up, across, -normal)).transposed()
        target_rotation = placement.to_3x3().inverted() @ desired @ palm_frame.transposed()
        clearance = 6*(1-smooth((time-.85)/.40))
        clearance += 6*smooth((time-2.35)/.30)*(1-smooth((time-3.25)/.6))
        centre_target = target+normal*(separation+clearance)
        wrist = placement.inverted() @ centre_target - target_rotation @ palm_local
        hand_weight = smooth((time-.10)/1.05)*(1-smooth((time-2.62)/1.23))
        wrist = wrist_reference.lerp(wrist, hand_weight)
        wrist += placement.to_3x3().inverted() @ normal * (8*math.sin(math.pi*hand_weight)**2)
        goal = target_rotation.to_quaternion()
        if goal.dot(previous_goal)<0:goal.negate()
        previous_goal = goal.copy()
        start = hand_reference.to_quaternion()
        angle = math.acos(max(-1,min(1,start.dot(goal))))
        #keep one rotation arc when the moving surface crosses 180 degrees from rest.
        if abs(math.sin(angle))>.00001:
            qa=math.sin((1-hand_weight)*angle)/math.sin(angle)
            qb=math.sin(hand_weight*angle)/math.sin(angle)
            target_rotation=Quaternion([qa*a+qb*b for a,b in zip(start,goal)]).normalized().to_matrix()
        else:
            target_rotation=start.to_matrix()
        pole = elbow_reference.lerp(placement.inverted() @ Vector((-35.5, 79, 83)), hand_weight)
        shoulder = player.pose.bones['Bip01 UpperArm.R'].head
        elbow = player.pose.bones['Bip01 Forearm.R'].head
        reach_ratio = (wrist-shoulder).length/((elbow-shoulder).length+(hand.head-elbow).length)
        reach_ratios.append(reach_ratio)
        if reach_ratio > .999 or (hand_weight>.2 and reach_ratio>.97):
            raise ValueError(f'arm reaches its straightening singularity at {time}: {reach_ratio}')
        solve_chain(player, 'Bip01 UpperArm.R', 'Bip01 Forearm.R', 'Bip01 Hand.R', wrist, pole)
        set_global_rotation(hand, target_rotation)
        bpy.context.view_layer.update()
        fit_wrist_skin(player, relative_hand)
        player.matrix_world = placement
        actual = player.matrix_world @ hand.matrix @ palm_local
        if contact_interval[0] <= time <= contact_interval[1]:
            errors.append((actual-centre_target).length)
        hp, pp = snapshot(horse), snapshot(player)
        horse_poses.append((index*.5, Matrix.Identity(4), hp))
        player_poses.append((index*.5, placement, pp))
        samples.append({'time':time, 'horse':local_transforms(horse), 'player':local_transforms(player),
                        'muzzle':list(target), 'palm':list(actual)})
    player_mask = [n for n in samples[0]['player'] if n not in ('Bip01','Camera3rd','Weapon')]
    inputs = [HORSE/'skeleton.nif', HORSE/'horse_creature.nif', HORSE/'mtidle.kf',
              HORSE/'reins_stowed.kf', PET, ROOT/'assets/source/horse-affinity/samples/manifest.json',
              Path(__file__),ROOT/'tools/horse_affinity_scene.py',ROOT/'tools/horse_affinity_samples.py']
    report = {'side':'left', 'duration':4.0, 'sample_hz':60, 'units':'one Blender unit per game unit',
              'blender_version':bpy.app.version_string,
              'axes':{o.name:[o.data.nif_armature.axis_forward,o.data.nif_armature.axis_up] for o in (horse,player)},
              'horse_mask':list(HORSE_MASK), 'player_mask':player_mask, 'samples':samples,
              'inputs':[{'path':str(p.relative_to(ROOT)), 'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p in inputs],
              'contact':{'interval':contact_interval, 'horse_mesh':body.name, 'muzzle_triangles':patch_faces,
                         'muzzle_triangle':tri, 'barycentric':list(bary), 'palm_hand_local':list(palm_local),
                         'palm_normal_hand_local':list(palm_normal_local), 'palm_triangle':palm_face,
                         'player_anchor':[-39.5,107,0], 'player_yaw_degrees':-90,
                         'preview_player_matrix':list(map(list,placement)),
                         'separation_target':separation, 'fit_residual':max(errors),
                         'maximum_arm_reach_fraction':max(reach_ratios)},
              'status':'offline left-side candidate; visual and exported readback gate pending'}
    (WORK/'contact-authoring.json').write_text(json.dumps(report,separators=(',',':'))+'\n')
    horse_action = bake(horse, 'NuzzleHorse_L authoring', horse_poses)
    player_action = bake(player, 'NuzzlePlayer_L authoring', player_poses)
    horse.animation_data.action = horse_action
    player.animation_data.action = player_action
    scene = bpy.context.scene
    scene.frame_start, scene.frame_end, scene.render.fps = 0,120,30
    scene['contact_study'] = 'package A left-side candidate; native playback not tested'
    scene['game_units_per_blender_unit'] = 1.0
    scene.frame_set(51)
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'contact-left.blend'))
    for view in ('three-quarter','front','side','contact'):
        camera_at(view)
        scene.render.filepath = str(WORK/(view+'.png'))
        bpy.ops.render.render(write_still=True)
    print('contact fit residual',max(errors), 'muzzle triangle',tri, 'palm local',list(palm_local))


if __name__ == '__main__':
    build()
