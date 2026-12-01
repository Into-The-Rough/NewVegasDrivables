"""Finalize native rider clips and author steering wrist targets from their pose."""
import json
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
import finalize_motorcycle_rider_kf as finalize
from author_motorcycle_grips import AXIS, palm_offset
from validate_motorcycle_rider_kf import animation_pose
from build_vertibird_onebody import load, find, make_node

ROOT = Path(__file__).resolve().parents[1]


def main():
	for name in ('shuriken', 'scrambler'):
		work = ROOT / 'assets/work/new_bikes' / name
		spec = json.loads((work / 'build_report.json').read_text())
		title = name.title()
		body = ROOT / f'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_Drv{title}Rider.kf'
		arms = ROOT / f'mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_Drv{title}Arms.kf'
		finalize.SEQUENCE = ('SpecialIdle_Drv' + title + 'Rider').encode()
		finalize.ARMS_SEQUENCE = ('SpecialIdle_Drv' + title + 'Arms').encode()
		sys.argv = [__file__, '--raw', str(work / 'rider.raw.kf'),
			'--template', str(ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvSkateboardRider.kf'),
			'--arms-template', str(ROOT / 'mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_DrvSkateboardArms.kf'),
			'--output', str(body), '--arms-output', str(arms)]
		finalize.main()
		pose = animation_pose(load(ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif').roots[0], load(body).roots[0])
		seat = np.array([0, spec['pelvis'][0], spec['pelvis'][2] - finalize.RIDER_ROOT_HEIGHT])
		def bone(key):
			rotation, position = pose(key.encode())
			matrix = np.eye(4)
			matrix[:3, :3] = AXIS @ rotation
			matrix[:3, 3] = AXIS @ (np.array(position) + seat)
			return matrix
		path = ROOT / f'mod/meshes/drivables/{name}/{name}_onebody.nif'
		data = load(path)
		root = data.roots[0]
		steer = find(root, 'SteerFL')
		for side, sign in (('L', 1), ('R', -1)):
			hand = bone('Bip01 ' + side + ' Hand')
			grasp = np.array(spec['grip']) * [1, sign, 1]
			target = hand.copy()
			target[:3, 3] = grasp - hand[:3, :3] @ palm_offset(bone, side)
			grip = make_node('BicycleGrip' + side, target[:3, 3] - spec['steer'])
			for row in range(3):
				for column in range(3):
					setattr(grip.rotation, f'm_{row+1}{column+1}', float(target[column, row]))
			old = find(root, 'BicycleGrip' + side)
			if old:
				steer.remove_child(old)
			steer.add_child(grip)
		with path.open('wb') as stream:
			data.write(stream)


if __name__ == '__main__':
	main()
