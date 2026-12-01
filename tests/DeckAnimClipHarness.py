"""The skateboard pack table against its clips: every file is there, a looping row is a looping clip with no length, a
one-shot row is a clamped clip carrying that clip's own length, and the wrapper ends a one-shot at that length."""
import math
import re
import subprocess
import tempfile
from pathlib import Path

from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/skateboard_pack'
ROW = re.compile(r'\{\s*(kG\w+),\s*(true|false),\s*"([^"]+)"(?:,\s*([0-9.]+)f)?\s*\}')


def clip(relative):
	path = PACK
	for part in relative.split('\\\\'):
		match = [entry for entry in path.iterdir() if entry.name.lower() == part.lower()]
		assert match, f'{relative} is not in the pack'
		path = match[0]
	data = N.Data()
	with open(path, 'rb') as stream:
		data.read(stream)
	sequence = [block for block in data.roots if isinstance(block, N.NiControllerSequence)][0]
	return sequence.cycle_type, sequence.stop_time - sequence.start_time


LEG = ('Bip01 NonAccum', 'Bip01 Pelvis', 'Bip01 {} Thigh', 'Bip01 {} Calf', 'Bip01 {} Foot', 'Bip01 {} Toe0')
AIR = ('kGAirNormal', 'kGAirFlip', 'kGAirRoll')
#the skeleton's Bip01 over its scene root, the leg walk starts under it
BIP01_HEIGHT = 67.77
STANCE = ('kGJumpStart', 'kGLandTouch', 'kGLandSoft', 'kGLandHard')
#a lean stands on the foot of its own side and lifts the other, 0 the left foot and 1 the right
LEAN = {'kGGrindLeanL': 0, 'kGGrindLeanR': 1, 'kGGrindCrouchLeanL': 0, 'kGGrindCrouchLeanR': 1}


def turn(q, v):
	"""v turned by the quaternion w, x, y, z."""
	w, x, y, z = q
	rows = ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
		(2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
		(2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))
	return tuple(sum(row[i] * v[i] for i in range(3)) for row in rows)


def toe_heights(relative, links=6):
	"""Each toe's height over the clip's root at its first and last key, the leg chain's own keys walked down from the
	root, each ankle's with five links. The skeleton's Bip01 above it only turns about the vertical."""
	path = PACK
	for part in relative.split('\\\\'):
		path = [entry for entry in path.iterdir() if entry.name.lower() == part.lower()][0]
	data = N.Data()
	with open(path, 'rb') as stream:
		data.read(stream)
	sequence = [block for block in data.roots if isinstance(block, N.NiControllerSequence)][0]
	tracks = {}
	for block in sequence.controlled_blocks:
		name = block.node_name.decode() if block.node_name else ''
		it = block.interpolator
		keys = it.data.quaternion_keys if it is not None and it.data and it.data.num_rotation_keys else []
		moves = it.data.translations.keys if it is not None and it.data and it.data.translations.num_keys else []
		if it is not None:
			tracks[name] = ([(k.time, (k.value.w, k.value.x, k.value.y, k.value.z)) for k in keys],
				(it.rotation.w, it.rotation.x, it.rotation.y, it.rotation.z),
				[(k.time, (k.value.x, k.value.y, k.value.z)) for k in moves], (it.translation.x, it.translation.y, it.translation.z))
	out = []
	for side in 'LR':
		chain = [name.format(side) for name in LEG]
		assert all(name in tracks for name in chain), f'{relative} keys its {side} leg'
		times = [time for time, _ in tracks[chain[4]][0]]
		ends = []
		for moment in (times[0], times[-1]):
			height = 0.0
			frame = (1.0, 0.0, 0.0, 0.0)
			for name in chain[:links]:
				keys, still, moves, offset = tracks[name]
				q = min(keys, key=lambda k: abs(k[0] - moment))[1] if keys else still
				if moves:
					offset = min(moves, key=lambda k: abs(k[0] - moment))[1]
				height += turn(frame, offset)[2]
				w1, x1, y1, z1 = frame
				w2, x2, y2, z2 = q
				frame = (w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2, w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
					w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2)
			ends.append(height)
		out.append(ends)
	return out


def foot_levels(groups):
	"""DeckPolicy::FootLevel for each named group."""
	program = '#include "dynamics/DeckPolicy.h"\n#include <cstdio>\nint main(){' + ''.join(
		f'std::printf("{name} %.3f\\n",DeckPolicy::FootLevel(DeckPolicy::{name}));' for name in groups) + '}'
	with tempfile.TemporaryDirectory() as scratch:
		source, binary = Path(scratch) / 'levels.cpp', Path(scratch) / 'levels'
		source.write_text(program)
		subprocess.run(['g++', '-std=c++17', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
		lines = subprocess.run([str(binary)], check=True, capture_output=True, text=True).stdout.split()
	return {lines[i]: float(lines[i + 1]) for i in range(0, len(lines), 2)}


def check_feet(rows):
	"""A clip stands its feet as far over the stand pose's as its group's foot level says, taken where it joins its
	neighbours: the mean of both toes at its first and last key."""
	levels = foot_levels(sorted({group for group, _, _, _ in rows} | {'kGRide'}))
	stand = [relative for group, _, relative, _ in rows if group == 'kGStand']
	assert len(stand) == 1, 'one stand pose sets the trim'
	floor = sum(sum(ends) for ends in toe_heights(stand[0])) / 4
	assert levels['kGStand'] == 0, 'the stand pose is the trim itself'
	plant = (ROOT / 'dynamics/DeckFootPlant.h').read_text()
	ankles = [float(value) for value in re.search(r'kStandAnkleL = ([0-9.]+)f, kStandAnkleR = ([0-9.]+)f', plant).groups()]
	hold = float(re.search(r'kHold = ([0-9.]+)f', plant).group(1))
	sunk = float(re.search(r'kSunkHold = ([0-9.]+)f', plant).group(1))
	stood = toe_heights(stand[0], 5)
	assert all(abs(stood[side][0] + BIP01_HEIGHT - ankles[side]) < 0.15 for side in (0, 1)), f'the planted ankle heights are the stand pose\'s, {stood}'
	worst = 0.0
	for group, _, relative, _ in rows:
		if group in AIR:
			assert levels[group] == 0, f'{group} keeps its own height over the board'
		elif group in STANCE:
			assert levels[group] == levels['kGRide'], f'{group} leaves from or lands in the ride stance'
		elif group in LEAN:
			stands, lifted = toe_heights(relative)[LEAN[group]], toe_heights(relative)[1 - LEAN[group]]
			measured = sum(stands) / 2 - floor
			assert abs(measured - levels[group]) < 0.3, f'{relative} stands its {"LR"[LEAN[group]]} foot {measured:.2f} over the stand pose, {group} says {levels[group]}'
			assert min(lifted) - max(stands) > 4, f'{relative} lifts its other foot clear of the deck'
			worst = max(worst, abs(measured - levels[group]))
			for ankle in toe_heights(relative, 5)[LEAN[group]]:
				excess = ankle + BIP01_HEIGHT - levels[group] - ankles[LEAN[group]]
				assert -sunk < excess < hold, f'{relative} stands on a foot {excess:.1f} off the deck, outside the hold'
		else:
			measured = sum(sum(ends) for ends in toe_heights(relative)) / 4 - floor
			assert abs(measured - levels[group]) < 0.3, f'{relative} stands {measured:.2f} over the stand pose, {group} says {levels[group]}'
			worst = max(worst, abs(measured - levels[group]))
			left, right = toe_heights(relative)
			assert abs(left[0] - right[0]) < 3 and abs(left[1] - right[1]) < 3, f'{relative} joins its neighbours with both feet near one height'
			for side, ends in enumerate(toe_heights(relative, 5)):
				for ankle in ends:
					excess = ankle + BIP01_HEIGHT - levels[group] - ankles[side]
					assert -sunk < excess < hold, f'{relative} joins its neighbours with a foot {excess:.1f} off the deck, outside the hold'
	return worst


def main():
	source = (ROOT / 'drivables/DeckAnim.cpp').read_text()
	rows = ROW.findall(source)
	assert len(rows) > 30, 'the pack table is read'
	assert sum(group == 'kGRide' for group, _, _, _ in rows) == 1, 'one ride stance, its variant stands the front foot on its toe'
	assert sum(group == 'kGGrind' for group, _, _, _ in rows) == 1, 'one rail stance, the pack\'s other rail idles lift a foot or sit lower'
	assert all(sum(group == lean for group, _, _, _ in rows) == 1 for lean in LEAN), 'each lean has its one clip'
	policy = re.sub(r'\s+', '', (ROOT / 'dynamics/DeckPolicy.h').read_text())
	assert 'if(group<kGGrind||group>kGGrindCrouchLeanR||!across)return0;' in policy, 'only the rail poses turn the rider from the board'
	names = re.search(r'kStateNames\[\] = \{([^}]*)\}', source).group(1).count('"') // 2
	states = re.search(r'enum State : std::uint8_t\s*\{([^}]*)\}', (ROOT / 'dynamics/DeckPolicy.h').read_text()).group(1).count(',') + 1
	assert names == states, f'every policy state has a log name, {names} names for {states} states'
	worst = check_feet(rows)
	shots = 0
	for group, loop, relative, seconds in rows:
		cycle, length = clip(relative)
		if loop == 'true':
			assert cycle == 0 and not seconds, f'{relative} loops and carries no length'
		else:
			assert cycle == 2, f'{relative} is a clamped clip'
			assert seconds and abs(float(seconds) - length) < 0.02, f'{relative} is {length:.2f}s, the table says {seconds}'
			shots += 1
	assert shots == 8, 'every one-shot is checked'
	for group in ('kGJumpStart', 'kGLandSoft', 'kGLandHard', 'kGDrag'):
		assert sum(g == group for g, _, _, _ in rows) == 1, f'{group} keeps the one variant that throws the body about least'
	squashed = re.sub(r'\s+', '', source)
	stroke = float(re.search(r'kPushStroke = ([0-9.]+)f', (ROOT / 'dynamics/DeckPolicy.h').read_text()).group(1))
	pushes = [(group, relative, clip(relative)[1]) for group, _, relative, _ in rows if group in ('kGPushL', 'kGPushR')]
	assert [(group, relative.endswith('Right_leg.kf')) for group, relative, _ in pushes] == [('kGPushR', True)], 'the rider pushes with the back leg alone'
	assert all(abs(length - stroke) < 0.1 for _, _, length in pushes), 'a push stroke is a push clip long'
	assert 'PacePush(r,animData,in.pushRate);' in squashed, 'the push clip plays at the profile\'s pace'
	assert 'r.oneshotCap=entry->seconds;' in squashed, 'a one-shot ends at its own length'
	core = re.sub(r'\s+', '', (ROOT / 'Drivables.cpp').read_text())
	assert '{dt,throttle,serviceBrake,handbrake,inclineAccX+DeckSlopeRuntime::Grade(),boost,' in core, 'the board\'s model reads the back key from the throttle'
	runtime = re.sub(r'\s+', '', (ROOT / 'drivables/DeckRideRuntime.cpp').read_text())
	assert 'command.throttle>0.05f,command.throttle<-0.05f,command.boost,command.brake>0.05f,' in runtime, 'back is the brake or the backward push'
	rider = re.sub(r'\s+', '', (ROOT / 'drivables/RiderAnim.cpp').read_text())
	assert 'CarveLean::Step(r.carve,s_cur->planarMotion.fvWX,s_cur->planarMotion.fvWY,' in rider, 'the carve lean follows the travel line'
	assert 's_fSpeedAlpha' not in rider[rider.index('//carvelean'):rider.index('voidApplyRiderAmbientMotion(PlayerCharacter*pc)')], 'the carve lean reads no body yaw rate'
	assert 'if(carveLean!=0&&r.nodes.spine' in rider, 'the carve lean has no threshold to step over'
	assert 'floattrimZ=DeckPackZ(r);' in rider and 'floattrimZ=DeckPackZ(*rider);' in rider, 'the rider and its capsule sit by the clip\'s foot level'
	assert 'r.footLevel=FollowFootLevel(r.footLevel,GroupOf(r.current),dt);' in squashed, 'the foot level follows the clip on the channel'
	print(f'DeckAnimClipHarness passed: {len(rows)} rows, {shots} one-shots, foot levels within {worst:.2f} units')


if __name__ == '__main__':
	main()
