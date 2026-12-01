"""Add the lantern's breast strap to the HAP horse creature meshes as a hidden skinned shape.

A light collar runs round the breast from shoulder to shoulder and a neck strap over the withers joins its
ends, with a ring under the collar's middle where the lantern's handle hooks on. The straps copy the skin of
the coat under them as the cart harness does. The shape is named LanternStrap and hidden, the lantern code
shows it on a horse that carries a lantern. The handle's point is printed as the weighted bone-local table
the lantern code blends, so the lantern stays on the ring as the breast flexes."""
import math
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import load
from build_horse_harness import (HORSE, NECK_X, SOURCE, TRUNK_BONES, Body, Builder, bind_pose, bone_transforms, heading,
	inject, matrix, skin_weights, yawed)

SHAPE = 'LanternStrap'
COATS = ('', '_black', '_gray', '_gray2', '_palomino', '_white', '_ghoul', '_ghoul2', '_ghoul3')
TARGETS = [f'horse_creature{coat}.nif' for coat in COATS]
#straps sit this far off the coat
OFFSET = 1.6
COLLAR = 3.0
NECK = 2.4
THICK = 0.6
COLLAR_Z = 79.0
#the ring under the collar's middle, its hoop and the gap the handle hangs in
RING = 1.6
HOOP = 0.5
HOOK = 0.35
#bones the handle's point is blended from at most
BLEND = 4


def design(body):
	build = Builder()
	angles = np.linspace(math.radians(100), math.radians(-100), 40)
	collar, normals = body.ring((NECK_X - 2, 0, COLLAR_Z), 2, angles, OFFSET)
	build.ribbon(collar, normals, COLLAR, THICK)
	angles = np.linspace(math.radians(-16), math.radians(196), 36)
	neck, normals = body.ring((NECK_X, 0, 86), 0, angles, OFFSET)
	build.ribbon(neck, normals, NECK, THICK)
	middle = (collar[len(collar) // 2 - 1] + collar[len(collar) // 2]) / 2
	centre = middle + np.array((THICK, 0, -(COLLAR / 2 + RING - HOOP)))
	build.loop(centre, RING, HOOP, HOOP, axis=0, segments=16)
	pivot = centre + np.array((0, 0, -(RING - HOOP / 2 - HOOK)))
	return build, pivot


def blend(pivot, body_points, body_weights):
	nearest = int(((body_points - pivot) ** 2).sum(axis=1).argmin())
	top = sorted(body_weights[nearest], key=lambda item: -item[1])[:BLEND]
	total = sum(weight for _, weight in top)
	return [(name, weight / total) for name, weight in top]


def handle(path, pivot, weights, source_heading):
	"""the handle's point in each blended bone's own frame, in the mesh at path"""
	bones = bone_transforms(load(path).roots[0])
	at = yawed([pivot], heading(bones) - source_heading)[0]
	rows = []
	for name, weight in weights:
		key = name if name in bones else 'Bip01 ' + name
		m, origin = matrix(bones[key][1])
		rows.append((key, weight, (at - origin) @ m.T))
	return at, rows


def plan():
	source = load(SOURCE)
	root = source.roots[0]
	bones = bone_transforms(root)
	shapes = {s.name.decode(): s for s in root.tree() if isinstance(s, N.NiTriBasedGeom)}
	body_points, body_weights = bind_pose(shapes['Horse Body'], bones)
	build, pivot = design(Body(body_points))
	trunk = [(name, matrix(bones[name][1])[1][0]) for name in TRUNK_BONES]
	weights = skin_weights(build.positions, body_points, body_weights, trunk)
	return dict(build=build, pivot=pivot, weights=weights, blend=blend(pivot, body_points, body_weights),
		heading=heading(bones), saddle=shapes['Saddle'], body=body_points)


def main():
	made = plan()
	for name in TARGETS:
		report = inject(HORSE / name, made['build'], made['weights'], made['saddle'], made['heading'], SHAPE)
		print(report['file'], report['turn'], report['partitions'])
	at, rows = handle(HORSE / TARGETS[0], made['pivot'], made['blend'], made['heading'])
	print(f"{len(made['build'].positions)} vertices, {len(made['build'].tris)} triangles, handle at {np.round(at, 2).tolist()}")
	for name, weight, local in rows:
		print(f'\t\t{{"{name}", {weight:.4f}f, {{{local[0]:.2f}f, {local[1]:.2f}f, {local[2]:.2f}f}}}},')
	if '--preview' in sys.argv:
		import matplotlib
		matplotlib.use('Agg')
		import matplotlib.pyplot as plt
		pos = np.array(made['build'].positions)
		body = made['body']
		fig, axes = plt.subplots(1, 3, figsize=(24, 8))
		for ax, (i, j, title) in zip(axes, ((0, 2, 'side'), (0, 1, 'top'), (1, 2, 'front'))):
			ax.scatter(body[:, i], body[:, j], s=1, c='#bbbbbb')
			ax.scatter(pos[:, i], pos[:, j], s=2, c='#7a3b14')
			ax.scatter([made['pivot'][i]], [made['pivot'][j]], s=40, c='#ffaa00')
			ax.set_aspect('equal')
			ax.set_title(title)
		fig.savefig(sys.argv[sys.argv.index('--preview') + 1], dpi=80)


if __name__ == '__main__':
	main()
