#!/usr/bin/env python3
"""Build each car's tinted glass part from the panes in its body model: build_tint_films.py [car ...]"""

import re
import shutil
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from scipy.spatial import cKDTree

from build_highwayman_bonnet import copy_properties
from build_highwayman_lamps import fill


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables"
TEXTURES = ROOT / "mod/textures/drivables/kits"
SOURCE = ROOT / "assets/source/tint-film"
PANES = ROOT / "drivables/VehicleGlass.h"
TEXTURE = "tintfilm_d.dds"
#body folder to kit folder
CARS = {
	"highwayman": "highwayman",
	"buggy_736": "buggy736",
	"corvega": "corvega",
	"hotrod": "hotrod",
	"old_rusty_car": "rustycar",
	"patrol_car": "patrolcar",
	"death_car": "deathcar",
	"desoto": "desoto",
	"interceptor": "interceptor",
	"truck_army": "armytruck",
	"truck_fire": "firetruck",
	"truck_flatbed": "flatbed",
	"hummer": "hummer",
	"jeep_army": "jeeparmy",
}
FILM, RIDER = "KitTint_", "KitOn_"
INSET = 0.35
#a car's glass is weighted toward its windscreen, the seats sit this far behind its middle
BEHIND_GLASS = 25.0
EDGE_ON = 0.15


def load(path):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def matrix(block, ancestor):
	return np.array(block.get_transform(ancestor).as_list())


def node(name, flags):
	made = N.NiNode()
	made.name = name.encode()
	made.flags = flags
	made.scale = 1.0
	made.rotation.set_identity()
	return made


def hang(parent, children):
	parent.num_children = len(children)
	parent.children.update_size()
	for i, child in enumerate(children):
		parent.children[i] = child


def build(car, registered):
	model = load(MESHES / car / f"{car}_onebody.nif")
	kit = load(SOURCE / "film.nif")
	donor = next(block for block in kit.roots[0].tree() if isinstance(block, N.NiTriShape))
	body = next(block for block in model.roots[0].tree() if isinstance(block, N.NiNode) and block.name == b"Body")
	panes = []
	for parent in body.tree():
		if not isinstance(parent, N.NiNode):
			continue
		for shape in parent.children:
			if isinstance(shape, N.NiTriBasedGeom) and shape.name.decode() in registered:
				to_body = matrix(shape, body)
				points = np.array([p.as_list() for p in shape.data.vertices]) @ to_body[:3, :3] + to_body[3, :3]
				normals = np.array([n.as_list() for n in shape.data.normals]) @ to_body[:3, :3]
				panes.append((shape, parent, points, normals))
	assert panes, car
	cabin = np.concatenate([points for _, _, points, _ in panes]).mean(0) - (BEHIND_GLASS, 0, 0)
	root = node(f"DrvKit_{CARS[car]}_tint", kit.roots[0].flags)
	root.__class__ = N.BSFadeNode
	hung, riders, clear = [], {}, []
	for shape, parent, points, normals in panes:
		#off the pane along its own normal, on the side the seats are
		facing = normals / np.maximum(np.linalg.norm(normals, axis=1), 1e-9)[:, None]
		toward = ((cabin - points) * facing).sum(1) / np.linalg.norm(cabin - points, axis=1)
		inward = facing * np.where(toward < 0, -1.0, 1.0)[:, None]
		#a rim that sees the seats edge on moves with the face beside it
		sure = np.abs(toward) >= EDGE_ON
		inward[~sure] = inward[sure][cKDTree(points[sure]).query(points[~sure])[1]]
		clear.append(int((~sure).sum()))
		film = N.NiTriShape()
		film.name = (FILM + shape.name.decode()).encode()
		film.flags = donor.flags
		film.scale = 1.0
		film.rotation.set_identity()
		film.data = N.NiTriShapeData()
		film.data.consistency_flags = donor.data.consistency_flags
		copy_properties(film, donor, kit)
		shader = next(p for p in film.properties if isinstance(p, N.BSShaderPPLightingProperty))
		shader.texture_set.textures[0] = f"textures\\drivables\\kits\\{TEXTURE}".encode()
		back = np.linalg.inv(matrix(parent, body))
		uvs = [(t.u, t.v) for t in shape.data.uv_sets[0]] if shape.data.num_uv_sets else [(0.0, 0.0)] * len(points)
		fill(film, (points + INSET * inward) @ back[:3, :3] + back[3, :3], normals @ back[:3, :3], list(shape.data.get_triangles()), uvs, tangents=True)
		if parent is body:
			hung.append(film)
			continue
		name = parent.name.decode()
		if name not in riders:
			riders[name] = node(RIDER + name, root.flags)
			hung.append(riders[name])
		hang(riders[name], [child for child in riders[name].children if child is not None] + [film])
	hang(root, hung)
	kit.roots = [root]
	out = MESHES / "kits" / CARS[car] / "tint.nif"
	out.parent.mkdir(parents=True, exist_ok=True)
	with out.open("wb") as stream:
		kit.write(stream)
	print(f"{car}: {len(panes)} films, {len(riders)} on doors, cabin {np.round(cabin).astype(int).tolist()}, {sum(clear)} rim vertices led by their faces")


def main():
	registered = set(re.findall(r'\{"(\w+)", k', PANES.read_text()))
	TEXTURES.mkdir(parents=True, exist_ok=True)
	shutil.copyfile(SOURCE / TEXTURE, TEXTURES / TEXTURE)
	for car in sys.argv[1:] or CARS:
		build(car, registered)


if __name__ == "__main__":
	main()
