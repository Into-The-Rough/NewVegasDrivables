#!/usr/bin/env python3

import argparse
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	environment = os.environ.copy()
	environment["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable, *sys.argv], environment)

from pyffi.formats.nif import NifFormat


PROJECT = Path(__file__).resolve().parents[1]


def targets(vehicle):
	directory = PROJECT / "mod/meshes/drivables" / vehicle
	return (directory / "skeleton.nif", directory / f"{vehicle}.nif",
		directory / f"{vehicle}_hulk.nif", directory / f"{vehicle}_onebody.nif")
PAIRS = (
	("SteerFL", "SteerFR"),
	("WheelFL", "WheelFR"),
	("WheelRL", "WheelRR"),
	("WheelR2L", "WheelR2R"),
	("TyreFL", "TyreFR"),
	("TyreRL", "TyreRR"),
	("TyreR2L", "TyreR2R"),
	("TireSmokeFL", "TireSmokeFR"),
	("TireSmokeRL", "TireSmokeRR"),
	("TireDustFL", "TireDustFR"),
	("TireDustRL", "TireDustRR"),
	("WheelFL_Chassis", "WheelFR_Chassis"),
	("WheelFL_Tire", "WheelFR_Tire"),
	("WheelRL_Chassis", "WheelRR_Chassis"),
	("WheelRL_Tire", "WheelRR_Tire"),
	("WheelR2L_Chassis", "WheelR2R_Chassis"),
	("WheelR2L_Tire", "WheelR2R_Tire"),
)
SWAPS = {name: other for pair in PAIRS for name, other in (pair, pair[::-1])}


def read_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def mat3(rotation):
	return ((rotation.m_11, rotation.m_12, rotation.m_13),
		(rotation.m_21, rotation.m_22, rotation.m_23),
		(rotation.m_31, rotation.m_32, rotation.m_33))


def mat3_mul(a, b):
	return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3))
		for j in range(3)) for i in range(3))


def mat3_vec(matrix, value):
	return tuple(sum(matrix[i][k] * value[k] for k in range(3)) for i in range(3))


def world_map(root):
	result = {}

	def walk(node, rotation, translation, scale):
		local = (node.translation.x, node.translation.y, node.translation.z)
		rotated = mat3_vec(rotation, local)
		world_translation = tuple(translation[i] + scale * rotated[i] for i in range(3))
		world_rotation = mat3_mul(rotation, mat3(node.rotation))
		world_scale = scale * node.scale
		result[id(node)] = (world_rotation, world_translation, world_scale)
		for child in getattr(node, "children", []):
			if child is not None:
				walk(child, world_rotation, world_translation, world_scale)

	walk(root, ((1, 0, 0), (0, 1, 0), (0, 0, 1)), (0, 0, 0), 1.0)
	return result


def world_y(data, side):
	root = data.roots[0]
	worlds = world_map(root)
	for block in data.get_global_iterator():
		if getattr(block, "name", b"") == f"SteerF{side}".encode():
			return block.translation.y
	for block in data.get_global_iterator():
		if getattr(block, "name", b"") == f"WheelF{side}".encode():
			if abs(block.translation.y) > 1.0:
				return block.translation.y
	for block in data.get_global_iterator():
		if getattr(block, "name", b"") != f"WheelF{side}_Tire".encode():
			continue
		world = worlds[id(block)]
		vertices = block.data.vertices
		return sum(world[1][1] + world[2] * mat3_vec(world[0],
			(vertex.x, vertex.y, vertex.z))[1] for vertex in vertices) / len(vertices)
	raise ValueError(f"{side} front wheel is missing")


def correct(path, check):
	data = read_nif(path)
	left_y = world_y(data, "L")
	right_y = world_y(data, "R")
	if left_y > 0.0 and right_y < 0.0:
		print(f"{path.name}: correct ({left_y:.2f}/{right_y:.2f})")
		return
	if check:
		raise ValueError(f"{path.name}: wheel sides are reversed ({left_y:.2f}/{right_y:.2f})")
	if left_y >= 0.0 or right_y <= 0.0:
		raise ValueError(f"{path.name}: ambiguous wheel sides ({left_y:.2f}/{right_y:.2f})")
	changed = 0
	for block in data.get_global_iterator():
		name = getattr(block, "name", b"")
		if not name:
			continue
		decoded = name.decode("latin1")
		if decoded in SWAPS:
			block.name = SWAPS[decoded].encode("ascii")
			changed += 1
	temporary = path.with_suffix(".nif.tmp")
	with temporary.open("wb") as stream:
		data.write(stream)
	os.replace(temporary, path)
	corrected = read_nif(path)
	left_y = world_y(corrected, "L")
	right_y = world_y(corrected, "R")
	if left_y <= 0.0 or right_y >= 0.0:
		raise ValueError(f"{path.name}: correction failed ({left_y:.2f}/{right_y:.2f})")
	print(f"{path.name}: corrected {changed} names ({left_y:.2f}/{right_y:.2f})")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	parser.add_argument("--vehicle", default="truck_flatbed", choices=("truck_flatbed", "truck_army", "truck_fire"))
	args = parser.parse_args()
	for path in targets(args.vehicle):
		if path.exists():
			correct(path, args.check)


if __name__ == "__main__":
	main()
