"""Fit the reviewed footwork to the current horse, seat, stirrups and rider."""
import configparser
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as comp
from horse_motion_import import install
from horse_motion_asset_fit import local_transforms
from horse_riding_preview_frame import SaddleFrame, node_matrix
from render_horse_canter_sequence import translate_body
from build_pogo_rider_kf import solve_chain, set_global_rotation
import horse_motion_grips as grips
from fit_horse_mounted_reins import rigid_ring, position_bone, clear_neck
from horse_riding_posture_study import evaluated_points

WORK = ROOT / 'build/horse-footwork'
HORSE = ROOT / 'mod/meshes/drivables/hap_horse'
RIDER = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/horse_pack'
DURATION = 1.2
STEPS = 144


def main():
	install()
	for obj in list(bpy.data.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	bpy.context.scene.niftools_scene.game = 'FALLOUT_NV'
	horse, horse_meshes = comp.import_rider(str(HORSE / 'skeleton.nif'), str(HORSE / 'horse_creature.nif'))
	horse.name = 'Horse'
	rider, rider_meshes = comp.import_rider(str(ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'),
		str(ROOT / 'assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif'))
	rider.name = 'Rider'
	reins = {side: bpy.data.objects['Mounted Reins ' + side] for side in ('L', 'R')}
	rings = {side: rigid_ring(mesh, horse, 'DrvHorseReinGrip' + side) for side, mesh in reins.items()}
	rest = {side: (horse.matrix_world @ horse.pose.bones['DrvHorseReinGrip' + side].matrix).to_3x3() for side in reins}
	correction = {}

	horse.animation_data_create()
	rider.animation_data_create()
	ha = comp.import_kf(horse, str(HORSE / 'mtidle.kf'), sample_fps=960)
	ra = comp.import_kf(rider, str(RIDER / 'SpecialIdle_DrvHorse_Rider_Idle.kf'), sample_fps=960)
	base = comp.sample_basis(horse, ha, comp.frame_range(ha)[0])
	rbase = comp.sample_basis(rider, ra, comp.frame_range(ra)[0])
	comp.apply_basis(horse, base)
	comp.apply_basis(rider, rbase)
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.read(ROOT / 'config/NewVegasDrivables.ini')
	attachment = SaddleFrame(node_matrix(horse, 'DrvHorseSaddle'), config['Vehicle21'])
	saddle = node_matrix(horse, 'DrvHorseSaddle')
	attachment.place_rider(rider, saddle)
	seat = saddle.inverted() @ comp.bone_point(rider, 'Bip01 Pelvis')
	hands = grips.capture(rider, saddle)
	feet = {side: node_matrix(horse, 'Stirrup' + side).inverted()
		@ rider.matrix_world @ rider.pose.bones['Bip01 Foot.' + side].matrix for side in ('L', 'R')}
	points = {b.name: b.head.copy() for b in horse.pose.bones}
	rotations = {b.name: b.matrix.to_3x3().copy() for b in horse.pose.bones}
	chains = [('UpperArm', 'Forearm', 'Hand', 13, 3, 0), ('Thigh', 'Calf', 'HorseLink', 8, 2, .5)]

	def piaffe(phase):
		comp.apply_basis(horse, base)
		root = horse.pose.bones['Bip01 Spine0']
		matrix = root.matrix.copy()
		matrix.translation += Vector((0, -1.5, -1.8 + .55 * math.cos(4 * math.pi * phase)))
		root.matrix = matrix
		bpy.context.view_layer.update()
		for side, offset in [('L', 0), ('R', .5)]:
			for upper, middle, end, height, travel, diagonal in chains:
				lift = max(0, math.sin(2 * math.pi * (phase + offset + diagonal))) ** 2
				names = ['Bip01 ' + n + '.' + side for n in (upper, middle, end)]
				target = points[names[2]] + Vector((0, travel * lift, height * lift))
				pole = horse.pose.bones[names[0]].head + Vector((0, 35 if upper == 'UpperArm' else 45, -10 if upper == 'UpperArm' else -15))
				solve_chain(horse, *names, target, pole)
				set_global_rotation(horse.pose.bones[names[2]], rotations[names[2]])
				bpy.context.view_layer.update()
		for name, degrees in [('Bip01 Neck1', -3), ('Bip01 Head', 5)]:
			bone = horse.pose.bones[name]
			set_global_rotation(bone, Matrix.Rotation(math.radians(degrees), 3, 'X') @ bone.matrix.to_3x3())
			bpy.context.view_layer.update()

	report = {}
	for name, side in [('Piaffe', None), ('SidestepLeft', 'Left'), ('SidestepRight', 'Right')]:
		if side:
			ha = comp.import_kf(horse, str(HORSE / ('library/walk_strafe_' + side.lower() + '.kf')), sample_fps=960)
			ra = comp.import_kf(rider, str(WORK / ('sidestep_' + side.lower()) / ('SpecialIdle_DrvHorse_Rider_' + name + '.kf')), sample_fps=960)
		rows, errors = [], []
		for i in range(STEPS + 1):
			phase = (i % STEPS) / STEPS
			if side:
				for actor, action in [(horse, ha), (rider, ra)]:
					a, b = comp.frame_range(action)
					comp.apply_basis(actor, comp.sample_basis(actor, action, a + (b - a) * phase))
			else:
				piaffe(phase)
				comp.apply_basis(rider, rbase)
			saddle = node_matrix(horse, 'DrvHorseSaddle')
			attachment.place_rider(rider, saddle)
			current = saddle.inverted() @ comp.bone_point(rider, 'Bip01 Pelvis')
			translate_body(rider, saddle.to_3x3() @ (seat - current))
			inverse = rider.matrix_world.inverted()
			foot_error = 0
			for foot_side in ('L', 'R'):
				target = inverse @ node_matrix(horse, 'Stirrup' + foot_side) @ feet[foot_side]
				names = ['Bip01 ' + n + '.' + foot_side for n in ('Thigh', 'Calf', 'Foot')]
				pole = rider.pose.bones[names[1]].head.copy()
				solve_chain(rider, *names, target.translation, pole)
				set_global_rotation(rider.pose.bones[names[2]], target.to_3x3())
				bpy.context.view_layer.update()
				foot_error = max(foot_error, (rider.pose.bones[names[2]].head - target.translation).length)
			hand_error, adjustment = grips.fit(rider, saddle, hands)
			rein_error = 0
			for rein_side in ('L', 'R'):
				hand = rider.matrix_world @ rider.pose.bones['Bip01 Hand.' + rein_side].matrix
				grip = hand.translation.lerp(comp.bone_point(rider, 'Bip01 Finger1.' + rein_side), .65)
				if rein_side not in correction:
					correction[rein_side] = hand.to_3x3().inverted() @ rest[rein_side]
				position_bone(horse, 'DrvHorseReinGrip' + rein_side, hand.to_3x3() @ correction[rein_side], grip, rings[rein_side][1])
				bit = comp.bone_point(horse, 'Reins_Bn_Head_' + rein_side)
				guide = bit.lerp(grip, .5) + Vector((-8 if rein_side == 'L' else 8, 0, -3))
				rotation = (horse.matrix_world @ horse.pose.bones['Reins_Bn_Neck_' + rein_side].matrix).to_3x3()
				position_bone(horse, 'DrvHorseReinGuide' + rein_side, rotation, guide, Vector())
				bpy.context.view_layer.update()
				clear_neck(horse, reins[rein_side], bpy.data.objects['Horse Body'], rein_side, bit)
				vertices = evaluated_points(reins[rein_side])
				actual = sum((vertices[i] for i in rings[rein_side][0]), Vector()) / 4
				rein_error = max(rein_error, (actual - grip).length)
			assert rein_error < .02, (name, rein_error)

			errors.append({'feet': foot_error, 'hands': hand_error, 'grip_adjustment': adjustment, 'reins': rein_error})
			rows.append({'time': i * DURATION / STEPS, 'horse': local_transforms(horse), 'rider': local_transforms(rider)})
		assert max(r['feet'] for r in errors) < .02, (name, 'feet', max(r['feet'] for r in errors))
		assert max(r['hands'] for r in errors) < .02, (name, 'hands')
		(WORK / (name + '.json')).write_text(json.dumps(rows, separators=(',', ':')))
		report[name] = {'duration': DURATION, 'samples': len(rows), 'max_foot_error': max(r['feet'] for r in errors),
			'max_rein_error': max(r['reins'] for r in errors), 'max_hand_error': max(r['hands'] for r in errors), 'max_grip_adjustment': max(r['grip_adjustment'] for r in errors)}
		print('FITTED', name, report[name], flush=True)
	(WORK / 'fit-report.json').write_text(json.dumps(report, indent=2))
	bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'fitted.blend'))


if __name__ == '__main__':
	main()
