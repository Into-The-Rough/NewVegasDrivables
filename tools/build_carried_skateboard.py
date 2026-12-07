"""Build the carryable board and its inventory silhouette from the ride mesh."""

from pathlib import Path
import argparse

import numpy as np
from PIL import Image, ImageDraw
from pyffi.formats.nif import NifFormat as N

from build_vehicle_onebody import ROOT, load
from build_phys_proxy import set_mass_properties


def inventory_icon(meshes, output):
	triangles = np.concatenate(meshes)
	view = np.array([0.42, -0.86, -0.53])
	view /= np.linalg.norm(view)
	right = np.cross([0, 0, 1], view)
	right /= np.linalg.norm(right)
	up = np.cross(view, right)
	pixels = triangles @ np.array([right, -up]).T
	low = pixels.min(axis=(0, 1))
	high = pixels.max(axis=(0, 1))
	pixels = (pixels - (low + high) / 2) * (462 / max(high - low)) + 256
	normals = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0])
	normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-10)
	light = -0.35 * right + 0.6 * up + 0.72 * view
	shade = (85 + 165 * np.clip(normals @ light, 0, 1)).astype(int)
	alpha = Image.new('L', (512, 512))
	draw = ImageDraw.Draw(alpha)
	for i in np.argsort(triangles.mean(axis=1) @ view):
		draw.polygon([tuple(p) for p in pixels[i]], fill=int(shade[i]))
	icon = Image.new('RGBA', (128, 128), 'white')
	icon.putalpha(alpha.resize(icon.size, Image.Resampling.LANCZOS))
	icon.save(output)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--icon-png', type=Path, required=True)
	args = parser.parse_args()
	meshes = ROOT / 'mod/meshes/drivables'
	board = load(meshes / 'skateboard/skateboard_onebody.nif').roots[0]
	model = load(meshes / 'clutter/car_repair_tools.nif')
	root = model.roots[0]
	root.name = b'DrvCarriedSkateboard'
	root.set_children([])
	triangles = []
	for part in board.tree():
		if not isinstance(part, N.NiTriBasedGeom):
			continue
		assert not part.skin_instance and not part.controller
		transform = part.get_transform(board)
		part.set_transform(transform)
		root.add_child(part)
		points = np.array([v.as_list() for v in part.data.vertices])
		matrix = np.array(transform.as_list())
		points = points @ matrix[:3, :3] + matrix[3, :3]
		triangles.append(points[np.array(part.data.get_triangles())])
	assert len(triangles) == 3
	body = root.collision_object.body
	body.shape = board.collision_object.body.shape
	vertices = np.array([v.as_list()[:3] for v in body.shape.vertices])
	set_mass_properties(body, vertices, 2.268)
	target = meshes / 'clutter/skateboard.nif'
	with target.open('wb') as stream:
		model.write(stream)
	inventory_icon(triangles, args.icon_png)


if __name__ == '__main__':
	main()
