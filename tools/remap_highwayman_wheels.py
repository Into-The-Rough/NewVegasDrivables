#!/usr/bin/env python3
"""Give the Highwayman wheels a sheet of their own.

The four wheel shapes sample two flat cells of atlas 1 on islands about 150
texels across, so the rims and tyres carry no detail. This maps every wheel
across highwayman_wheel_d.dds: u is the angle around the axle folded at the top
and bottom of the wheel, so no triangle crosses a seam and the tread pattern
mirrors where it meets itself, and v is the distance along the cross-section
highwayman_wheel_profile.PROFILE describes, from the hub centre out over the tyre
and back inside. The right side shapes carry their hub face toward the car, so
their mapping is read from the far side of the profile and all four wheels show
the wheel face outward. Vertex and triangle counts do not change. The same mapping goes
into the one-body model, the static model and the hulk."""

import argparse
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat

from highwayman_wheel_profile import profile_lengths


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables/highwayman"
MODELS = ("highwayman_onebody.nif", "highwayman.nif", "highwayman_hulk.nif")
SHAPES = ("HighwaymanWheelFL", "HighwaymanWheelFR", "HighwaymanWheelRL", "HighwaymanWheelRR")
#the right side shapes sit with their hub face toward the car, so their mapping reads the profile from the other side
MIRRORED = ("HighwaymanWheelFR", "HighwaymanWheelRR")
TEXTURES = ("textures\\drivables\\highwayman_wheel_d.dds", "textures\\drivables\\highwayman_wheel_n.dds",
	"textures\\drivables\\highwayman_wheel_m.dds")


def arc_position(radius, offset):
	#arc length along the profile polyline of the nearest point to each (radius, offset)
	points, cumulative = profile_lengths()
	best = np.full(len(radius), np.inf)
	arc = np.zeros(len(radius))
	sample = np.stack([radius, offset], 1)
	for index in range(len(points) - 1):
		a, b = points[index], points[index + 1]
		direction = b - a
		length = float(np.linalg.norm(direction))
		t = np.clip(((sample - a) @ direction) / (length * length), 0, 1)
		nearest = a + t[:, None] * direction
		distance = np.linalg.norm(sample - nearest, axis=1)
		closer = distance < best
		best[closer] = distance[closer]
		arc[closer] = cumulative[index] + t[closer] * length
	return arc / cumulative[-1]


def remap(shape, mirrored):
	data = shape.data
	points = np.array([[p.x, p.y, p.z] for p in data.vertices])
	radius = np.hypot(points[:, 0], points[:, 2])
	angle = np.abs(np.arctan2(points[:, 2], points[:, 0])) / np.pi
	along = arc_position(radius, -points[:, 1] if mirrored else points[:, 1])
	for index in range(len(points)):
		data.uv_sets[0][index].u = float(angle[index])
		data.uv_sets[0][index].v = float(along[index])
	shape.update_tangent_space()
	for prop in shape.properties:
		if isinstance(prop, NifFormat.BSShaderPPLightingProperty) and prop.texture_set:
			textures = prop.texture_set.textures
			textures[0], textures[1], textures[5] = (t.encode() for t in TEXTURES)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--output", type=Path, help="write the models here instead of in place")
	parser.add_argument("--force", action="store_true", help="remap shapes already on the wheel sheet")
	args = parser.parse_args()
	for name in MODELS:
		path = MESHES / name
		model = NifFormat.Data()
		with path.open("rb") as stream:
			model.read(stream)
		done = []
		for block in model.blocks:
			if isinstance(block, NifFormat.NiGeometry) and block.name.decode() in SHAPES:
				diffuse = next(p.texture_set.textures[0].decode() for p in block.properties
					if isinstance(p, NifFormat.BSShaderPPLightingProperty))
				if diffuse == TEXTURES[0] and not args.force:
					continue
				remap(block, block.name.decode() in MIRRORED)
				done.append(block.name.decode())
		target = (args.output / name) if args.output else path
		if done or args.output:
			target.parent.mkdir(parents=True, exist_ok=True)
			with target.open("wb") as stream:
				model.write(stream)
		print(f"{name}: {'remapped ' + ', '.join(done) if done else 'already on the wheel sheet'}")


if __name__ == "__main__":
	main()
