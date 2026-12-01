import math
import hashlib
import json
import re
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat

from build_companion_seat_assets import DOG_KF, DOG_NAME, HUMAN_KF, HUMAN_NAME, HUMAN_SKELETON, ROOT, WORK
from finalize_motorcycle_rider_kf import load_nif
from validate_motorcycle_rider_kf import animation_pose
from validate_profiles import parse_ini


def near(actual, expected, tolerance=0.02):
	assert abs(actual - expected) <= tolerance, (actual, expected)


def check_sequence(path, name, skeleton_path):
	data = load_nif(path)
	assert len(data.roots) == 1
	seq = data.roots[0]
	assert isinstance(seq, NifFormat.NiControllerSequence)
	assert seq.name == name and seq.cycle_type == NifFormat.CycleType.CYCLELOOP
	names = [link.node_name for link in seq.controlled_blocks]
	assert len(names) == len(set(names))
	assert b'Bip01' not in names and b'Bip01 NonAccum' in names
	bones = {node.name for node in load_nif(skeleton_path).get_global_iterator()
		if isinstance(node, NifFormat.NiAVObject)}
	assert set(names) <= bones, set(names) - bones
	for link in seq.controlled_blocks:
		assert link.priority == (0 if link.node_name == b'Bip01 NonAccum' else 90)
	keys = list(seq.text_keys.text_keys)
	assert [key.value for key in keys] == [b'start', b'end']
	near(keys[0].time, seq.start_time)
	near(keys[-1].time, seq.stop_time)
	return data, seq


def main():
	_, dog = check_sequence(DOG_KF, DOG_NAME, WORK / 'dog_skeleton.nif')
	source = load_nif(WORK / 'dog_sit_source.kf').roots[0]
	old = {link.node_name: link.interpolator for link in source.controlled_blocks}
	assert len(dog.controlled_blocks) == len(old) - 1
	for link in dog.controlled_blocks:
		assert link.interpolator.get_hash() == old[link.node_name].get_hash(), link.node_name
	near(dog.start_time, 1.5)
	near(dog.stop_time, 2.83333349)
	print('PASS dog controls bind to the vanilla rig; interpolators unchanged; only seated interval loops')
	_, human = check_sequence(HUMAN_KF, HUMAN_NAME, HUMAN_SKELETON)
	near(human.start_time, 0)
	near(human.stop_time, 600)
	pose = animation_pose(load_nif(HUMAN_SKELETON), human)
	profiles = parse_ini()
	chariot = profiles['Vehicle33']
	assert chariot.getint('iNumCompanions') == 2
	assert chariot['sPassengerSkeleton'].lower() == r'creatures\dog\skeleton.nif'
	assert int(chariot['sPassengerIdleID'], 16) == 0xC12
	assert int(chariot['sPassenger2IdleID'], 16) == 0xE0D
	yaw = math.radians(90 + chariot.getfloat('fPassenger2YawOffset'))
	origin = [-185 + chariot.getfloat('fPassenger2FwdOffset'),
		chariot.getfloat('fPassenger2SideOffset'), 28.8 + chariot.getfloat('fPassenger2ZOffset', fallback=0)]
	def vehicle(name):
		x,y,z = pose(name)[1]
		return [origin[0] + math.cos(yaw)*x + math.sin(yaw)*y,
			origin[1] - math.sin(yaw)*x + math.cos(yaw)*y, origin[2] + z]
	for name, target in [(b'Bip01 L Toe0', [-235,46,41.8]),
		(b'Bip01 R Toe0', [-249,24,41.8]), (b'Bip01 L Finger1', [-241,61,97.98]),
		(b'Bip01 R Finger1', [-234,21,104.98])]:
		for actual, expected in zip(vehicle(name), target):
			near(actual, expected, 0.15)
	print('PASS final human KF puts staggered feet and braced hands at authored vehicle coordinates')
	highway = profiles['Vehicle13']
	assert highway.getint('iNumCompanions') == 3
	for slot, side in [(2,0), (3,-76)]:
		near(highway.getfloat(f'fPassenger{slot}FwdOffset'), -73.4)
		near(highway.getfloat(f'fPassenger{slot}SideOffset'), side)
	assert highway['sPassenger3CreatureSkeleton'].lower() == r'creatures\dog\skeleton.nif'
	assert int(highway['sPassenger3CreatureIdleID'], 16) == 0xC12
	near(highway.getfloat('fPassenger3CreatureFwdOffset'), -65)
	near(38 + highway.getfloat('fPassenger3CreatureSideOffset'), -24)
	near(10 + highway.getfloat('fPassenger3CreatureZOffset'), 41)
	near(highway.getfloat('fPassenger3CreatureYawOffset'), -55)
	print('PASS Highwayman rear bench positions and Chariot independent creature/human records')
	drivers = (ROOT / 'drivables/RiderAnim.cpp').read_text()
	fleet = json.loads((ROOT / 'tools/fleet_passenger_seats.json').read_text())
	for section, authored in fleet.items():
		match = re.search(r'case ' + authored['driver_case'] + r':\s*seat = \{([^}]+)\}', drivers)
		assert match, authored['name']
		anchor = [float(value.strip().rstrip('f')) for value in match[1].split(',')]
		assert anchor == authored['driver'], (authored['name'], anchor)
		profile = profiles[section]
		assert profile.getint('iNumCompanions') == 3
		assert not any(key.startswith('fDriverSeat') for key in profile)
		audit = json.loads((ROOT / 'assets/work/fleet-passengers' / (authored['mesh'] + '.json')).read_text())
		assert hashlib.sha256((ROOT / audit['source']).read_bytes()).hexdigest() == audit['sha256']
		for number, expected in enumerate(authored['humans'], 1):
			prefix = 'fPassenger' + (str(number) if number > 1 else '')
			for axis, value, base in zip(('Fwd', 'Side', 'Z'), expected, anchor):
				near(base + profile.getfloat(prefix + axis + 'Offset', fallback=0), value)
		for axis, value, base in zip(('Fwd', 'Side', 'Z'), authored['dog'], anchor):
			near(base + profile.getfloat('fPassenger3Creature' + axis + 'Offset'), value)
		near(profile.getfloat('fPassenger3CreatureYawOffset'), authored['dog_yaw'])
		assert profile['sPassenger3CreatureSkeleton'].lower() == r'creatures\dog\skeleton.nif'
		assert int(profile['sPassenger3CreatureIdleID'], 16) == 0xC12
		print(f'PASS {authored["name"]}: final mesh hash, live driver anchor and three authored passenger positions')
	print('companion seat assets: PASS (offline; game playback and clothing fit require runtime acceptance)')


if __name__ == '__main__':
	main()
