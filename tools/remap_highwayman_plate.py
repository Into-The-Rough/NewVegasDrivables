#!/usr/bin/env python3
"""Give the Highwayman number plate faces a sheet of their own.

The two bumper detail shapes carry the plate on a 22 by 69 pixel corner of atlas
3's Humber cell, too small to read. This maps them across the whole of
highwayman_plate_d.dds instead, y along the sheet and z down it, in the one-body
model and the front bumper prop. make_highwayman_showroom.py writes that sheet
from the same source art through the same mapping, so the car looks as before
until a livery swaps the plate. The vertex and triangle counts do not change."""

import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables/highwayman"
MODELS = ("highwayman_onebody.nif", "highwayman_bumper_front.nif")
SHAPES = ("HighwaymanFrontBumperPanelDetail", "HighwaymanFrontBumperInnerDetail")
TEXTURES = ("textures\\drivables\\highwayman_plate_d.dds", "textures\\drivables\\highwayman_plate_n.dds",
	"textures\\drivables\\highwayman_plate_m.dds")
#plate extents, the prop keeps the same spans at its own origin
PLATE_WIDTH, PLATE_HEIGHT = 42.75, 13.37


def remap(shape):
	data = shape.data
	points = np.array([[p.x, p.y, p.z] for p in data.vertices])
	y0, y1 = points[:, 1].min(), points[:, 1].max()
	z0, z1 = points[:, 2].min(), points[:, 2].max()
	assert abs((y1 - y0) - PLATE_WIDTH) < 0.1 and abs((z1 - z0) - PLATE_HEIGHT) < 0.1, (y1 - y0, z1 - z0)
	for index, point in enumerate(points):
		data.uv_sets[0][index].u = float((point[1] - y0) / (y1 - y0))
		data.uv_sets[0][index].v = float((z1 - point[2]) / (z1 - z0))
	shape.update_tangent_space()
	for prop in shape.properties:
		if isinstance(prop, NifFormat.BSShaderPPLightingProperty) and prop.texture_set:
			textures = prop.texture_set.textures
			textures[0], textures[1], textures[5] = (t.encode() for t in TEXTURES)


def main():
	for name in MODELS:
		path = MESHES / name
		model = NifFormat.Data()
		with path.open("rb") as stream:
			model.read(stream)
		done = []
		for block in model.blocks:
			if isinstance(block, NifFormat.NiGeometry) and block.name.decode().split("_BumperFront")[0] in SHAPES:
				diffuse = next(p.texture_set.textures[0].decode() for p in block.properties
					if isinstance(p, NifFormat.BSShaderPPLightingProperty))
				if diffuse == TEXTURES[0]:
					continue
				remap(block)
				done.append(block.name.decode())
		if done:
			with path.open("wb") as stream:
				model.write(stream)
		print(f"{name}: {'remapped ' + ', '.join(done) if done else 'already on the plate sheet'}")


if __name__ == "__main__":
	main()
