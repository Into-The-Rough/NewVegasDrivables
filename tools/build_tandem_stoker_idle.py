#!/usr/bin/env python3
"""The tandem stoker's seat idle: the cyclist pack's slow ride loop with its root keyed like the pillion's."""
from pathlib import Path

from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/cyclist_pack/SpecialIdle_DrvCy_RideLoop_01.kf'
#the motorcycle pillion's seat clip, whose copy faces along its ride
PILLION = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvPillion.kf'
OUTPUT = ROOT / 'mod/meshes/Characters/_male/IdleAnims/Drivables/SpecialIdle_DrvTandemStoker.kf'
NAME = b'SpecialIdle_DrvTandemStoker'
#a passenger copy holds its seat by Bip01 NonAccum, the pack leaves it at priority 0 for the skeleton's own height
ROOT_PRIORITY = 35
#bip01's rest height in the vanilla _male skeleton, the copy's seat pivot replaces bip01 and its quarter turn, which
#the pillion's clip carries on its root
ROOT_HEIGHT = 67.771


def read(path):
	data = N.Data()
	with path.open('rb') as stream:
		data.read(stream)
	return data


def root_block(sequence):
	blocks = [block for block in sequence.controlled_blocks if block.get_node_name() == b'Bip01 NonAccum']
	assert len(blocks) == 1
	return blocks[0]


def main():
	data = read(SOURCE)
	sequence = data.roots[0]
	assert isinstance(sequence, N.NiControllerSequence)
	block = root_block(sequence)
	assert block.priority == 0
	block.priority = ROOT_PRIORITY
	keys = root_block(read(PILLION).roots[0]).interpolator.data
	assert keys.num_rotation_keys and len({(k.value.w, k.value.z) for k in keys.quaternion_keys}) == 1
	turn = keys.quaternion_keys[0].value
	assert abs(abs(turn.w) - 0.7071) < 1e-3 and abs(abs(turn.z) - 0.7071) < 1e-3, 'the pillion root is no longer a quarter turn'
	rest = block.interpolator
	assert not rest.data or not (rest.data.translations.num_keys or rest.data.num_rotation_keys)
	assert rest.translation.as_list() == [0.0, 0.0, 0.0]
	rest.translation.z = ROOT_HEIGHT
	rest.rotation.w, rest.rotation.x, rest.rotation.y, rest.rotation.z = turn.w, turn.x, turn.y, turn.z
	sequence.name = NAME
	with OUTPUT.open('wb') as stream:
		data.write(stream)
	print(OUTPUT.relative_to(ROOT), len(sequence.controlled_blocks), 'blocks')


if __name__ == '__main__':
	main()
