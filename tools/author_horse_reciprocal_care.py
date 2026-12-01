"""Author isolated reciprocal-care candidates on the shipped horse/player meshes."""
import hashlib
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from horse_affinity_scene import (ROOT, HORSE, PET, setup, comp, snapshot, smooth,
                                 rotate_world, player_placement, surface)
from build_pogo_rider_kf import solve_chain, set_global_rotation
from horse_motion_asset_fit import local_transforms
from render_horse_motion_studies import bake

WORK = ROOT/'assets/work/horse-reciprocal-care'
MASK = ('Bip01 Ear L', 'Bip01 Ear R', 'Bip01 Neck2', 'Bip01 Head')
DURATION = 3.6
FEET_SIDE = 42


def horse_pose(horse, base, name, t):
    comp.apply_basis(horse, base)
    mounted = name.startswith('Mounted')
    relaxed = name.startswith('CareEnjoy') or name == 'MountedRelax'
    side = 'R' if name.endswith('_R') else 'L'
    sign = -1 if side == 'R' else 1
    seconds = 3 if mounted else DURATION
    hold = smooth((t-.22)/.75) * (1-smooth((t-(2.25 if relaxed else 1.9))/(seconds-(2.25 if relaxed else 1.9))))
    if not mounted:
        for bone, part in [('Bip01 Neck2', .3), ('Bip01 Head', .7)]:
            rotate_world(horse, bone, sign*(7 if relaxed else 4)*part*hold, 'Z')
            rotate_world(horse, bone, -(2 if relaxed else .7)*part*hold, 'X')
    for ear, delay, amount in [('Bip01 Ear '+side, 0, -12 if relaxed else -7),
                             ('Bip01 Ear '+('L' if side == 'R' else 'R'), .16, 8 if relaxed else 5)]:
        weight = smooth((t-delay)/.6) * (1-smooth((t-(seconds-1.05))/1.05))
        rotate_world(horse, ear, sign*amount*weight, 'Y')
    return snapshot(horse)


def author_player(horse, player, horse_meshes, player_meshes, player_base, side, anchor=None):
    player.animation_data.action = None
    comp.apply_basis(player, player_base)
    sign = -1 if side == 'L' else 1
    arm_side = 'R' if side == 'L' else 'L'
    player.matrix_world = player_placement(player, anchor or (sign*FEET_SIDE, 59, 0), sign*math.pi/2)
    placement = player.matrix_world.copy()
    rest = snapshot(player)
    hand = player.pose.bones['Bip01 Hand.'+arm_side]
    fore = player.pose.bones['Bip01 Forearm.'+arm_side]
    relative_hand = fore.matrix.to_3x3().inverted() @ hand.matrix.to_3x3()
    wrist_rest, elbow_rest = hand.head.copy(), fore.head.copy()
    upper = player.pose.bones['Bip01 UpperArm.'+arm_side]
    shoulder_rest = upper.head.copy()
    upper_rest, fore_rest = upper.matrix.to_3x3().copy(), fore.matrix.to_3x3().copy()

    def frame(direction, normal):
        direction = direction.normalized()
        normal = normal.normalized()
        return Matrix((direction, normal.cross(direction), normal)).transposed()

    rest_normal = (elbow_rest-shoulder_rest).cross(wrist_rest-elbow_rest)
    upper_frame = frame(elbow_rest-shoulder_rest, rest_normal)
    fore_frame = frame(wrist_rest-elbow_rest, rest_normal)

    def arm(wrist, pole, rotation, wrist_weight=None, target_wrist=None):
        joint = solve_chain(player, upper.name, fore.name, hand.name, wrist, pole)
        normal = (joint-upper.head).cross(wrist-joint)
        #keep the elbow hinge plane; shortest-arc aiming alone leaves arm roll arbitrary.
        set_global_rotation(upper, frame(joint-upper.head, normal) @ upper_frame.transposed() @ upper_rest)
        bpy.context.view_layer.update()
        set_global_rotation(fore, frame(wrist-joint, normal) @ fore_frame.transposed() @ fore_rest)
        bpy.context.view_layer.update()
        #spread palm roll through the arm; foretwist alone collapses the vanilla skin.
        roll = math.radians(-90 if arm_side == 'R' else 90) * (1 if wrist_weight is None else wrist_weight)
        upper_rotation, fore_rotation = upper.matrix.to_3x3().copy(), fore.matrix.to_3x3().copy()
        set_global_rotation(upper, Matrix.Rotation(roll,3,(joint-upper.head).normalized()) @ upper_rotation)
        bpy.context.view_layer.update()
        set_global_rotation(fore, Matrix.Rotation(roll*4/3,3,(wrist-joint).normalized()) @ fore_rotation)
        bpy.context.view_layer.update()
        if wrist_weight is not None:
            rotation = fore.matrix.to_quaternion() @ relative_hand.to_quaternion().slerp(target_wrist, wrist_weight)
        set_global_rotation(hand, rotation.to_matrix())
        bpy.context.view_layer.update()
        twist = player.pose.bones['Bip01 ForeTwist.'+arm_side]
        expected = fore.matrix.to_3x3() @ relative_hand
        delta = hand.matrix.to_quaternion() @ expected.to_quaternion().inverted()
        if delta.w < 0:
            delta.negate()
        axis = (hand.head-fore.head).normalized()
        angle = 2*math.atan2(Vector(delta[1:]).dot(axis),delta.w)
        set_global_rotation(twist, Matrix.Rotation(angle,3,axis) @ twist.matrix.to_3x3())
        bpy.context.view_layer.update()
    fingers = [player.pose.bones[f'Bip01 Finger{i}.{arm_side}'].head.copy() for i in range(1, 5)]
    up = (sum(fingers, Vector())/4-hand.head).normalized()
    across = fingers[0]-fingers[3]
    across = (across-up*up.dot(across)).normalized()
    normal = placement.to_3x3() @ up.cross(across) * (1 if arm_side == 'R' else -1)
    centre = placement @ (hand.head+(sum(fingers, Vector())/4-hand.head)*.58)
    hand_mesh = next(o for o in player_meshes if o.get('affinity_role') == ('right_hand' if arm_side == 'R' else 'left_hand'))
    palm, palm_normal, _, _ = surface(hand_mesh).ray_cast(centre-normal*12, normal, 24)
    if palm is None:
        raise RuntimeError('palm ray missed the actual hand skin')
    palm_local = (placement @ hand.matrix).inverted() @ palm
    local_normal = (placement @ hand.matrix).to_3x3().inverted() @ palm_normal
    local_up = hand.matrix.to_3x3().inverted() @ up
    local_up = (local_up-local_normal*local_up.dot(local_normal)).normalized()
    palm_frame = Matrix((local_up, local_normal.cross(local_up), local_normal)).transposed()
    body = next(o for o in horse_meshes if o.name == 'Horse Body')
    body_tree = surface(body)
    _, normal_contact, _, _ = body_tree.find_nearest(Vector((sign*18, 59, 90)))
    up_contact = Vector((0, math.cos(math.radians(20)), math.sin(math.radians(20))))
    up_contact = (up_contact-normal_contact*up_contact.dot(normal_contact)).normalized()
    desired = Matrix((up_contact, (-normal_contact).cross(up_contact), -normal_contact)).transposed()
    desired = Matrix.Rotation(math.radians(10), 3, (-normal_contact).cross(up_contact)) @ desired
    rotation_contact = (placement.to_3x3().inverted() @ desired @ palm_frame.transposed()).to_quaternion()

    def contact(t):
        weight = smooth((t-1.2)/1.2)
        skin, normal, _, _ = body_tree.find_nearest(Vector((sign*18, 59+3*weight, 90-1.2*weight)))
        if normal.x*sign < 0:
            raise RuntimeError('wrong neck surface side')
        target = skin + normal*3.3
        return placement.inverted() @ target - rotation_contact @ palm_local

    first, last = contact(1.2), contact(2.4)
    away = placement.to_3x3().inverted() @ Vector((sign, 0, 0))
    elbow_contact = first - (placement.to_3x3().inverted() @ desired.col[0])*(wrist_rest-elbow_rest).length
    rest_direction = (wrist_rest-shoulder_rest).normalized()
    rest_pole = elbow_rest-shoulder_rest
    rest_pole = (rest_pole-rest_direction*rest_pole.dot(rest_direction)).normalized()
    end_direction = (first-shoulder_rest).normalized()
    end_pole = elbow_contact-shoulder_rest
    end_pole = (end_pole-end_direction*end_pole.dot(end_direction)).normalized()
    transported = rest_direction.rotation_difference(end_direction) @ rest_pole
    pole_angle = math.atan2(end_direction.dot(transported.cross(end_pole)), transported.dot(end_pole))

    def pole_for(wrist, weight):
        direction = (wrist-shoulder_rest).normalized()
        transported = rest_direction.rotation_difference(direction) @ rest_pole
        return shoulder_rest + (Quaternion(direction, pole_angle*weight) @ transported)*30

    def curve(a, b, c, d, u):
        return a*(1-u)**3+b*(3*(1-u)**2*u)+c*(3*(1-u)*u*u)+d*u**3
    comp.apply_basis(player, rest)
    arm(first, pole_for(first, 1), rotation_contact)
    first_wrist = fore.matrix.to_quaternion().inverted() @ rotation_contact
    comp.apply_basis(player, rest)
    arm(last, pole_for(last, 1), rotation_contact)
    last_wrist = fore.matrix.to_quaternion().inverted() @ rotation_contact
    poses, samples, errors = [], [], []
    for i in range(round(DURATION*60)+1):
        t = i/60
        comp.apply_basis(player, rest)
        player.matrix_world = placement
        if t < 1.2:
            weight = smooth(t/1.2)
            wrist = curve(wrist_rest, wrist_rest+Vector((0,0,10)),
                          first+away*8-Vector((0,0,3)), first, weight)
            hand_weight = smooth(t/1.2)
        elif t <= 2.4:
            wrist = contact(t)
            hand_weight = None
        else:
            weight = smooth((t-2.4)/1.2)
            wrist = curve(last, last+away*10, wrist_rest+Vector((0,0,10)), wrist_rest, weight)
            hand_weight = 1-smooth((t-2.4)/1.2)
        if 0 < t < DURATION:
            pole_weight = smooth(t/1.2)*(1-smooth((t-2.4)/1.2))
            pole = pole_for(wrist, pole_weight)
            arm(wrist, pole, rotation_contact, hand_weight, first_wrist if t < 1.2 else last_wrist)
            errors.append((hand.head-wrist).length)
        samples.append({'time': t, 'player': local_transforms(player)})
        poses.append((t*30, placement, snapshot(player)))
    bake(player, 'Reciprocal pet player '+side, poses)
    clip = {'actor': 'player', 'side': side, 'arm_side': arm_side, 'duration': DURATION,
              'samples': samples, 'contact': [1.2, 2.4], 'palm_hand_local': list(palm_local),
              'palm_normal_hand_local': list(local_normal), 'palm_landmark_clearance': 3.3,
              'maximum_ik_error': max(errors), 'elbow_plane_turn_degrees': math.degrees(pole_angle)}
    if max(errors) > .05:
        raise RuntimeError('hand target is outside the arm reach')
    print('authored player '+side+'; maximum IK error',max(errors),flush=True)
    return clip


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    horse, player, horse_meshes, player_meshes, horse_base, player_base = setup()
    clips = {}
    for side in ('L','R'):
        clips['SpecialIdle_DrvHorse_ReciprocalPet_'+side] = author_player(horse,player,horse_meshes,player_meshes,player_base,side)
    for name in ('CareAccept_L', 'CareAccept_R', 'CareEnjoy_L', 'CareEnjoy_R', 'MountedAttend', 'MountedRelax'):
        seconds = 3 if name.startswith('Mounted') else DURATION
        mask = MASK[:2] if name.startswith('Mounted') else MASK
        poses, samples = [], []
        for i in range(round(seconds*60)+1):
            t = i/60
            pose = horse_pose(horse, horse_base, name, t)
            local = local_transforms(horse)
            samples.append({'time': t, 'horse': {n: local[n] for n in mask}})
            poses.append((t*30, Matrix.Identity(4), pose))
        bake(horse, name, poses)
        clips[name] = {'actor': 'horse', 'duration': seconds, 'mask': mask,
                       'samples': samples, 'contact': None if name.startswith('Mounted') else [1.2, 2.4]}
    inputs = [Path(__file__), ROOT/'tools/horse_affinity_scene.py', HORSE/'skeleton.nif',
              HORSE/'horse_creature.nif', HORSE/'mtidle.kf', HORSE/'reins_stowed.kf', PET,
              ROOT/'assets/source/horse-affinity/samples/manifest.json']
    document = {'scope': 'offline reciprocal care candidate; native timing/release not approved',
                'units': 'one Blender unit per game unit', 'sample_hz': 60,
                'player_anchors': {'L': [-FEET_SIDE, 59, 0], 'R': [FEET_SIDE, 59, 0]},
                'player_preview_yaw': {'L': -90, 'R': 90},
                'clips': clips, 'inputs': {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}}
    (WORK/'authoring.json').write_text(json.dumps(document, separators=(',', ':'))+'\n')
    horse.animation_data.action = bpy.data.actions['CareEnjoy_L']
    player.animation_data.action = bpy.data.actions['Reciprocal pet player L']
    player.matrix_world = player_placement(player, (-FEET_SIDE,59,0), -math.pi/2)
    bpy.context.scene.render.fps = 30
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 0, 108
    bpy.context.scene.frame_set(42)
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'reciprocal-care.blend'))
    print('authored six unchanged horse responses and two player candidates',flush=True)


if __name__ == '__main__':
    main()
