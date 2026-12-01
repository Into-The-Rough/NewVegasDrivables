import json
import os
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_pogo_rider_kf import (clear_scene, import_player, select_only,
    solve_chain, set_global_rotation, key_pose)

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/horse-petting'
SEQUENCE = 'SpecialIdle_DrvHorse_Pet'


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    clear_scene()
    arm = import_player(str(ROOT / 'assets/work/wheelchair/vanilla_skeleton.nif'),
        str(ROOT / 'assets/work/skateboard/vanilla_mtidle.kf'), 'Idle')
    rest = {b.name: b.matrix_basis.copy() for b in arm.pose.bones}
    print('pet idle right hand', list(arm.pose.bones['Bip01 Hand.R'].head))
    #the importer uses one blender unit per ten game units, with the standing player facing +y
    poses = []
    errors = []
    for frame, forward, height in ((0, None, 0), (12, None, 0), (30, 2.8, 10.4),
        (42, 3.0, 10.7), (54, 3.0, 10.1), (66, 3.0, 10.7),
        (78, 3.0, 10.1), (90, 2.8, 10.4), (108, None, 0)):
        for bone in arm.pose.bones:
            bone.matrix_basis = rest[bone.name].copy()
        bpy.context.view_layer.update()
        if forward is not None:
            hand = arm.pose.bones['Bip01 Hand.R']
            target = Vector((0.0, forward, height + arm.pose.bones['Bip01'].head.z))
            solve_chain(arm, 'Bip01 UpperArm.R', 'Bip01 Forearm.R', 'Bip01 Hand.R',
                target, Vector((2.6, 1.0, 8.8 + arm.pose.bones['Bip01'].head.z)))
            bpy.context.view_layer.update()
            fingers = [arm.pose.bones[f'Bip01 Finger{i}.R'].head.copy() for i in range(1, 5)]
            up = (sum(fingers, Vector()) / 4 - hand.head).normalized()
            across = fingers[0] - fingers[3]
            across = (across - up * across.dot(up)).normalized()
            normal = up.cross(across)
            current = Matrix((up, across, normal)).transposed()
            desired = Matrix(((0, 0, 1), (1, 0, 0), (0, 1, 0))).transposed()
            set_global_rotation(hand, desired @ current.transposed() @ hand.matrix.to_3x3())
            bpy.context.view_layer.update()
            errors.append((hand.head - target).length)
        poses.append((frame, {b.name: b.matrix_basis.copy() for b in arm.pose.bones}))
    arm.animation_data_clear()
    action = bpy.data.actions.new(SEQUENCE)
    action['nifanimation.sequence_name'] = SEQUENCE
    action['nifanimation.cycle_type'] = 'CYCLE_CLAMP'
    arm.animation_data_create()
    arm.animation_data.action = action
    for frame, basis in poses:
        key_pose(arm, frame, basis)
    scene = bpy.context.scene
    scene.frame_start = 0
    scene.frame_end = 108
    scene.render.fps = 30
    scene.frame_set(0)
    select_only(arm)
    bpy.ops.export_scene.kf(filepath=str(WORK / (SEQUENCE + '.raw.kf')), scale_correction=0.1)
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'petting.blend'))
    (WORK / 'build_report.json').write_text(json.dumps({
        'duration': 3.6, 'max_wrist_error_game_units': max(errors) * 10,
        'contact_forward_game_units': 30, 'contact_height_game_units': [101,107],
        'source': 'vanilla standing idle; authored right-arm neck strokes',
        'frames': [p[0] for p in poses]}, indent=2))
    if max(errors) > 0.05:
        raise RuntimeError('petting wrist cannot reach the authored neck target')


if __name__ == '__main__':
    try:
        main()
    except Exception:
        import traceback
        traceback.print_exc()
        os._exit(1)
