"""Fit the established seated motorcycle animation to each imported bike."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).parent))
import build_motorcycle_rider_kf as rider

ROOT = Path(__file__).resolve().parents[1]


def grasp_centre(armature, side):
	centres = []
	for digit in ('Finger2', 'Finger3'):
		p, q, r = [armature.pose.bones[f'Bip01 {digit}{suffix}.{side}'].head.copy()
			for suffix in ('', '1', '2')]
		u, v = q - p, r - p
		normal = u.cross(v).normalized()
		centres.append(p + Matrix((2 * u, 2 * v, normal)).inverted() @ Vector((u.length_squared, v.length_squared, 0)))
	return sum(centres, Vector()) / len(centres)


def fit_grasps(armature, result):
	for side, names in rider.ARM_BONES.items():
		hand = armature.pose.bones[names[2]]
		rotation = hand.matrix.to_3x3().copy()
		target = rider.to_body(armature, rider.GRIPS[side]) - (grasp_centre(armature, side) - hand.head)
		shoulder = armature.pose.bones[names[0]].head.copy()
		pole = shoulder + Vector((.2, -1.2 if side == 'L' else 1.2, -1.2))
		rider.solve_chain(armature, *names, target, pole)
		rider.set_global_rotation(hand, rotation)
		bpy.context.view_layer.update()
		pelvis = armature.pose.bones['Bip01 Pelvis'].head
		result[f'wrist_{side}'] = {'vehicle': list(rider.PELVIS_VEHICLE + hand.head - pelvis),
			'error': (hand.head - target).length}
		result['wrist_targets_vehicle'][side] = list(rider.PELVIS_VEHICLE + target - pelvis)
		result[f'elbow_{side}'] = list(rider.PELVIS_VEHICLE + armature.pose.bones[names[1]].head - pelvis)
		error = (grasp_centre(armature, side) - rider.to_body(armature, rider.GRIPS[side])).length
		assert error < .002, (side, 'grasp misses bar', error)


def main():
	for name in ('shuriken', 'scrambler'):
		work = ROOT / 'assets/work/new_bikes' / name
		spec = json.loads((work / 'build_report.json').read_text())
		def point(values, side=1):
			return Vector((-values[0] / 10, -side * values[1] / 10, values[2] / 10))
		rider.SEQUENCE = 'SpecialIdle_Drv' + name.title() + 'Rider'
		#undo the donor's crouch before fitting these closer, higher handlebars
		#the scrambler sits up from the hips, rounds the upper back and drops its face
		rider.SPINE_LEAN = (('Bip01 Spine', -8), ('Bip01 Spine1', -6), ('Bip01 Spine2', -4)) if name == 'shuriken' \
			else (('Bip01 Spine', -28), ('Bip01 Spine1', 2), ('Bip01 Spine2', 6))
		rider.NECK_COUNTER = (('Bip01 Neck', 1), ('Bip01 Neck1', 1),
			('Bip01 Head', 4 if name == 'shuriken' else -8))
		rider.PELVIS_VEHICLE = point(spec['pelvis'])
		rider.GRIPS = {side: point(spec['grip'], sign) for side, sign in (('L', 1), ('R', -1))}
		rider.WRISTS = {side: grip + Vector((.65, .08 if side == 'L' else -.08, 1.25)) for side, grip in rider.GRIPS.items()}
		rider.BOARDS = {side: point(spec['foot'], sign) for side, sign in (('L', 1), ('R', -1))}
		rider.ANKLES = {side: foot + Vector((.35, 0, .65)) for side, foot in rider.BOARDS.items()}
		rider.clear_scene()
		sources = ROOT / 'assets/work/wheelchair/rider_sources'
		armature = rider.import_player(str(sources / 'vanilla_skeleton.nif'),
			str(ROOT / 'assets/work/j3x-rider/j3x_sit_template.kf'), rider.TEMPLATE_ACTION)
		result = rider.solve_pose(armature)
		fit_grasps(armature, result)
		rider.make_action(armature)
		rider.select_only(armature)
		bpy.ops.object.mode_set(mode='OBJECT')
		bpy.ops.export_scene.kf(filepath=str(work / 'rider.raw.kf'), scale_correction=.1)
		rider.make_preview(armature, str(sources / 'vanilla_vaultsuit.nif'),
			str(work / 'rider_preview.nif'), str(work), 'rider',
			views={'side': ((0, -23, 9), (-.5, 0, 6)),
				'threequarter': ((12, -19, 12), (-.5, 0, 6)),
				'front': ((-18, -15, 12), (-.5, 0, 6))},
			hidden=('Headlight', 'Headlamp', 'TireSmoke', 'DrvMotorcycleStandDown'))
		(work / 'rider_report.json').write_text(json.dumps(result, indent=2) + '\n', newline='\n')
		bpy.ops.wm.save_as_mainfile(filepath=str(work / 'rider.blend'))


if __name__ == '__main__':
	main()
