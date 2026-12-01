"""Neutralise static motorcycle control frames without moving their descendants."""
import argparse
import io
import os
from pathlib import Path
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable, *sys.argv], dict(os.environ, PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
VEHICLES = ('motorcycle', 'shuriken', 'scrambler')
IDENTITY = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]


def normalize(root):
	bip, = [n for n in root.children if isinstance(n, N.NiNode) and n.name == b'Bip01']
	base, = [n for n in bip.children if n]
	rot, = [n for n in base.children if n]
	assert base.name == b'Base' and rot.name == b'RotControl'
	controls = (bip, base, rot)
	for node in controls:
		assert not node.controller and not node.collision_object and node.scale == 1, node.name
		assert all(not child.controller for child in node.children if child), node.name
	for skin in root.tree(block_type=N.NiSkinInstance):
		assert skin.skeleton_root not in controls and not any(b in controls for b in skin.bones)
	changed = False
	for node in controls:
		if node.rotation.as_list() == IDENTITY:
			continue
		rotation = node.rotation.get_copy()
		for child in node.children:
			if child:
				#nif row transforms compose child then parent
				child.rotation = child.rotation * rotation
				child.translation = child.translation * rotation
		node.rotation.set_identity()
		changed = True
	return changed


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('vehicles', nargs='*', metavar='VEHICLE')
	parser.add_argument('--check', action='store_true')
	args = parser.parse_args()
	if any(name not in VEHICLES for name in args.vehicles):
		parser.error('vehicles must be motorcycle, shuriken or scrambler')
	for name in args.vehicles or VEHICLES:
		for suffix in ('onebody',) if name == 'motorcycle' else ('onebody', 'hulk'):
			path = ROOT / f'mod/meshes/drivables/{name}/{name}_{suffix}.nif'
			data = N.Data()
			with path.open('rb') as stream:
				data.read(stream)
			changed = normalize(data.roots[0])
			if args.check:
				assert not changed, f'{path}: control rotations are not neutral'
			elif changed:
				stream = io.BytesIO()
				data.write(stream)
				from make_esp import write_atomic
				write_atomic(path, stream.getvalue())
			print(f'{name} {suffix}: {"normalised" if changed else "neutral"}')


if __name__ == '__main__':
	main()
