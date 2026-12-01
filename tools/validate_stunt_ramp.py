#!/usr/bin/env python3
import argparse
import json
import math
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat


FORM_ID = 0x01000B1B
TEXTURES = {
	"textures\\drivables\\stunt_ramp_planks.dds",
	"textures\\drivables\\stunt_ramp_frame.dds",
	"textures\\drivables\\stunt_ramp_n.dds",
}


def record(data, signature, form_id):
	needle = struct.pack("<I", form_id)
	position = 0
	while True:
		position = data.find(needle, position)
		if position < 0:
			raise RuntimeError(f"{signature.decode()} {form_id:08X} is missing")
		start = position - 12
		if start >= 0 and data[start:start + 4] == signature:
			size = struct.unpack_from("<I", data, start + 4)[0]
			return data[start:start + 24 + size]
		position += 1


def subrecords(value):
	body = value[24:24 + struct.unpack_from("<I", value, 4)[0]]
	result = {}
	offset = 0
	while offset < len(body):
		name = body[offset:offset + 4]
		size = struct.unpack_from("<H", body, offset + 4)[0]
		result.setdefault(name, []).append(body[offset + 6:offset + 6 + size])
		offset += 6 + size
	if offset != len(body):
		raise RuntimeError("record subrecords are truncated")
	return result


def one(values, name):
	items = values.get(name, [])
	if len(items) != 1:
		raise RuntimeError(f"{name.decode()} count is {len(items)}")
	return items[0]


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--nif", required=True)
	parser.add_argument("--esp", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()

	report = json.loads(Path(args.report).read_text())
	if report["visual_triangles"] < 400 or report["collision_triangles"] != 12:
		raise RuntimeError(f"unexpected build report: {report}")
	minimum, maximum = report["visual_bounds"]
	expected_minimum = (-346.6, -1431.3, 0.0)
	expected_maximum = (346.6, 0.0, 306.2)
	for actual, expected in zip(minimum, expected_minimum):
		if abs(actual - expected) > 1.0:
			raise RuntimeError(f"visual minimum {minimum} does not match {expected_minimum}")
	for actual, expected in zip(maximum, expected_maximum):
		if abs(actual - expected) > 1.0:
			raise RuntimeError(f"visual maximum {maximum} does not match {expected_maximum}")

	nif = NifFormat.Data()
	with Path(args.nif).open("rb") as stream:
		nif.read(stream)
	blocks = list(nif.get_global_iterator())
	shapes = [block for block in blocks if isinstance(block, NifFormat.NiTriShape)]
	bodies = [block for block in blocks if isinstance(block, NifFormat.bhkRigidBody)]
	flags = [block for block in blocks if isinstance(block, NifFormat.BSXFlags)]
	if len(shapes) != 2 or sum(shape.data.num_triangles for shape in shapes) != report["visual_triangles"]:
		raise RuntimeError("render shape count or triangle count changed")
	if len(bodies) != 1 or type(bodies[0].shape).__name__ != "bhkMoppBvTreeShape":
		raise RuntimeError("expected one fixed MOPP collision body")
	body = bodies[0]
	if body.havok_col_filter.layer != 1 or body.motion_system != 7 or body.quality_type != 1 or body.mass != 0:
		raise RuntimeError("fixed collision body properties are invalid")
	if not flags or flags[0].integer_data & 2 == 0:
		raise RuntimeError("BSX Havok flag is missing")
	mopp = body.shape
	if mopp.mopp_data_size == 0 or mopp.shape.data.num_triangles != 12:
		raise RuntimeError("MOPP data or collision triangle count is invalid")

	texture_paths = set()
	for block in blocks:
		if isinstance(block, NifFormat.BSShaderTextureSet):
			texture_paths.update(value.decode().lower() for value in block.textures if value)
	if texture_paths != TEXTURES:
		raise RuntimeError(f"unexpected texture paths: {sorted(texture_paths)}")

	esp_data = Path(args.esp).read_bytes()
	subs = subrecords(record(esp_data, b"STAT", FORM_ID))
	if one(subs, b"EDID") != b"DrvStuntRamp\0":
		raise RuntimeError("stunt ramp EDID is wrong")
	if one(subs, b"FULL") != b"Wooden Stunt Ramp\0":
		raise RuntimeError("stunt ramp name is wrong")
	if one(subs, b"OBND") != struct.pack("<6h", -347, -1432, 0, 347, 0, 306):
		raise RuntimeError("stunt ramp OBND is wrong")
	if one(subs, b"MODL") != b"drivables\\stunt_ramp.nif\0":
		raise RuntimeError("stunt ramp model path is wrong")
	print(f"stunt ramp passed: {report['visual_triangles']} render triangles, 12 collision triangles")


if __name__ == "__main__":
	main()
