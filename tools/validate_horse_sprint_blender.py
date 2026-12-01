"""Independent Niftools/Blender readback of the sprint grip and elbow geometry."""
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from validate_horse_arm_bend import points


def main():
    install()
    work = ROOT/'build/horse-rider-polish'
    relative = Path('meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Sprint.kf')
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'build/horse-motion-implementation/reins/fitted.blend'))
    rider = bpy.data.objects['Rider']
    rider.matrix_world = Matrix.Identity(4)
    actions = [composite.import_kf(rider, str(work/directory/relative), sample_fps=960)
               for directory in ('baseline', 'candidate')]
    start, end = composite.frame_range(actions[0])
    count = round((end-start)*1920/30)
    report = {'samples': count+1, 'maximum_hand_error_units': 0,
              'minimum_bend': 1, 'maximum_hand_orientation_error_degrees': 0}
    for i in range(count+1):
        poses, rotations = [], []
        for index, action in enumerate(actions):
            composite.apply_basis(rider, composite.sample_basis(rider, action, start+(end-start)*i/count))
            pose, bend = points(rider)
            poses.append(pose)
            rotations.append({side: rider.pose.bones['Bip01 Hand.'+side].matrix.to_quaternion() for side in ('L', 'R')})
            if index:
                report['minimum_bend'] = min(report['minimum_bend'], *bend.values())
        for side in ('L', 'R'):
            report['maximum_hand_error_units'] = max(report['maximum_hand_error_units'], (poses[0][side]['Hand']-poses[1][side]['Hand']).length)
            #acos in float32 is noisy near identity; compare the vector part instead.
            delta = rotations[0][side].rotation_difference(rotations[1][side])
            angle = math.degrees(2*math.asin(min(1, math.sqrt(delta.x**2+delta.y**2+delta.z**2))))
            report['maximum_hand_orientation_error_degrees'] = max(report['maximum_hand_orientation_error_degrees'], angle)
    assert report['maximum_hand_error_units'] < .02
    assert report['maximum_hand_orientation_error_degrees'] < .05
    assert report['minimum_bend'] > 0
    (work/'sprint-arms-blender.json').write_text(json.dumps(report, indent=2)+'\n')
    print('SPRINT BLENDER PASS', report, flush=True)


if __name__ == '__main__':
    main()
